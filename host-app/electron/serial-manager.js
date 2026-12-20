'use strict';

const EventEmitter = require('events');
const proto = require('./protocol');
const { MockDevice } = require('./mock-device');

let SerialPort = null;
let serialportError = null;
try {
  ({ SerialPort } = require('serialport'));
} catch (err) {
  serialportError = err.message;
}

class SerialManager extends EventEmitter {
  constructor() {
    super();
    this.mode = null; // 'serial' | 'mock' | null
    this.port = null;
    this.portPath = null;
    this.mock = null;
    this.parser = new proto.FrameParser((frame) => this._onFrame(frame));
    this.pending = []; // queue of { rcmd, resolve, reject, timer }
  }

  getSerialSupport() {
    return { available: !!SerialPort, error: serialportError };
  }

  async listPorts() {
    const out = [
      {
        path: 'SIMULATOR',
        manufacturer: 'FF-OpenHW Virtual',
        friendlyName: '虚拟演示设备 (FF-Dynamometer Simulator)',
        vendorId: '0483',
        productId: '5740',
        isLikelyDevice: true,
        isSimulator: true,
      },
    ];
    if (!SerialPort) return out;
    try {
      const ports = await SerialPort.list();
      for (const p of ports) {
        const vid = (p.vendorId || '').toLowerCase();
        const pid = (p.productId || '').toLowerCase();
        const likely = (vid === '0483' && pid === '5740') ||
          /ff-dynamometer|pm01a|stm32/i.test(`${p.manufacturer || ''} ${p.friendlyName || ''}`);
        out.push({
          path: p.path,
          manufacturer: p.manufacturer || '',
          friendlyName: p.friendlyName || p.path,
          vendorId: p.vendorId || '',
          productId: p.productId || '',
          isLikelyDevice: likely,
          isSimulator: false,
        });
      }
    } catch (err) {
      this.emit('log', { dir: 'ERR', text: `枚举串口失败: ${err.message}` });
    }
    return out;
  }

  async connect(portPath, baudRate = 115200) {
    await this.disconnect();
    this.parser.reset();

    if (portPath === 'SIMULATOR') {
      this.mode = 'mock';
      this.portPath = 'SIMULATOR';
      this.mock = new MockDevice((frame) => {
        this._emitRaw('RX', frame);
        this.parser.feed(frame);
      });
      this.mock.start();
      this.emit('status', { connected: true, mode: 'mock', portPath: 'SIMULATOR' });
      return { connected: true, mode: 'mock', portPath: 'SIMULATOR' };
    }

    if (!SerialPort) {
      throw new Error(`serialport 模块未安装: ${serialportError || '请先运行 npm install'}`);
    }

    await new Promise((resolve, reject) => {
      const sp = new SerialPort({ path: portPath, baudRate, autoOpen: false });
      sp.open((err) => {
        if (err) return reject(err);
        this.port = sp;
        this.mode = 'serial';
        this.portPath = portPath;
        sp.on('data', (chunk) => {
          this._emitRaw('RX', chunk);
          this.parser.feed(chunk);
        });
        sp.on('close', () => {
          this._cleanupPending(new Error('串口已断开'));
          if (this.port === sp) {
            this.port = null;
            this.mode = null;
            this.portPath = null;
            this.emit('status', { connected: false, mode: null, portPath: null });
          }
        });
        sp.on('error', (e) => {
          this.emit('log', { dir: 'ERR', text: `串口错误: ${e.message}` });
        });
        resolve();
      });
    });

    this.emit('status', { connected: true, mode: 'serial', portPath });
    return { connected: true, mode: 'serial', portPath };
  }

  async disconnect() {
    this._cleanupPending(new Error('连接已关闭'));
    if (this.mock) {
      this.mock.stop();
      this.mock = null;
    }
    if (this.port) {
      const sp = this.port;
      this.port = null;
      await new Promise((resolve) => {
        if (!sp.isOpen) return resolve();
        sp.close(() => resolve());
      });
    }
    const wasConnected = this.mode !== null;
    this.mode = null;
    this.portPath = null;
    if (wasConnected) {
      this.emit('status', { connected: false, mode: null, portPath: null });
    }
  }

  isConnected() {
    return this.mode !== null;
  }

  setMockScenario(scenario) {
    if (this.mock) this.mock.setScenario(scenario);
  }

  setMockPage(page) {
    if (this.mock) this.mock.setUiPage(page);
  }

  _emitRaw(dir, buf) {
    const cmd = buf.length >= 3 ? buf[2] : null;
    this.emit('raw', {
      dir,
      cmd,
      len: buf.length,
      hex: Array.from(buf).map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' '),
      ts: Date.now(),
    });
  }

  _writeRaw(frame) {
    this._emitRaw('TX', frame);
    if (this.mode === 'mock' && this.mock) {
      setImmediate(() => this.mock && this.mock.writeFromHost(frame));
      return Promise.resolve();
    }
    if (this.mode === 'serial' && this.port && this.port.isOpen) {
      return new Promise((resolve, reject) => {
        this.port.write(frame, (err) => {
          if (err) return reject(err);
          this.port.drain((dErr) => (dErr ? reject(dErr) : resolve()));
        });
      });
    }
    return Promise.reject(new Error('设备未连接'));
  }

  sendCommand(cmd, payload = Buffer.alloc(0), timeoutMs = 1500) {
    const frame = proto.buildFrame(cmd, payload);
    const rcmd = (cmd | 0x80) & 0xFF;

    return new Promise((resolve, reject) => {
      const entry = { rcmd, resolve, reject, timer: null };
      entry.timer = setTimeout(() => {
        const idx = this.pending.indexOf(entry);
        if (idx >= 0) this.pending.splice(idx, 1);
        reject(new Error(`指令 0x${cmd.toString(16).toUpperCase().padStart(2, '0')} 响应超时`));
      }, timeoutMs);
      this.pending.push(entry);

      this._writeRaw(frame).catch((err) => {
        clearTimeout(entry.timer);
        const idx = this.pending.indexOf(entry);
        if (idx >= 0) this.pending.splice(idx, 1);
        reject(err);
      });
    });
  }

  _cleanupPending(err) {
    while (this.pending.length > 0) {
      const entry = this.pending.shift();
      clearTimeout(entry.timer);
      entry.reject(err);
    }
  }

  _onFrame(frame) {
    if (!frame.validCrc) {
      this.emit('log', { dir: 'ERR', text: `CRC 校验失败 (cmd=0x${frame.cmd.toString(16)})` });
      return;
    }

    // Check if a command waiter matches this response command
    const idx = this.pending.findIndex((p) => p.rcmd === frame.cmd);
    if (idx >= 0) {
      const entry = this.pending.splice(idx, 1)[0];
      clearTimeout(entry.timer);
      entry.resolve(frame.payload);
      // Also emit live frames so charts update seamlessly during GET_LIVE
      if (frame.cmd === (proto.CMD.GET_LIVE | 0x80) && frame.payload.length >= 33) {
        try {
          this.emit('live', proto.decodeLive(frame.payload));
        } catch (_) {}
      }
      return;
    }

    // Unsolicited stream packet (GET_LIVE | 0x80)
    if (frame.cmd === (proto.CMD.GET_LIVE | 0x80) && frame.payload.length >= 33) {
      try {
        this.emit('live', proto.decodeLive(frame.payload));
      } catch (err) {
        this.emit('log', { dir: 'ERR', text: `解析实时帧失败: ${err.message}` });
      }
    }
  }
}

module.exports = { SerialManager };
