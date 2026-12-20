'use strict';

const proto = require('./protocol');

/**
 * High-fidelity virtual FF-Dynamometer PM01A device speaking the exact
 * binary USB CDC protocol (AA 55 + CMD + LEN + PAYLOAD + CRC16).
 */
class MockDevice {
  constructor(sendToHost) {
    this.sendToHost = sendToHost;
    this.parser = new proto.FrameParser((frame) => this._handleFrame(frame));
    this.config = proto.defaultConfig();
    this.config.seq = 1;
    this.streamEnabled = false;
    this.timer = null;
    this.uptime100ms = 0;
    this.mah = 128;
    this.mwh = 2950;
    this.mahAcc = 0;
    this.mwhAcc = 0;
    this.uiPage = 0;
    this.keysRaw = 0;
    this.scenario = 'normal'; // 'normal' | 'pulse' | 'regen' | 'fault'
    this.otaState = null;

    // Seed 600 realistic historical records in virtual W25Q80 flash
    this.logs = [];
    this.nextSeq = 0;
    for (let i = 0; i < 600; i++) {
      const t = i / 10;
      const v = Math.round(24000 + Math.sin(t * 0.25) * 800 - Math.cos(t * 0.08) * 350);
      const curr = Math.round(4500 + Math.max(0, Math.sin(t * 0.45)) * 11500 + Math.sin(t * 1.3) * 600);
      const temp = Math.round(310 + (curr / 1000) * 11 + Math.sin(t * 0.05) * 15);
      this.logs.push({
        seq: this.nextSeq++,
        uptime100ms: i + 1,
        currentMa: curr,
        voltageMv: v,
        temp01c: temp,
      });
    }
    this.uptime100ms = 600;
  }

  start() {
    if (this.timer) return;
    this.timer = setInterval(() => this._tick100ms(), 100);
  }

  stop() {
    if (this.timer) {
      clearInterval(this.timer);
      this.timer = null;
    }
  }

  setScenario(mode) {
    this.scenario = mode || 'normal';
  }

  setUiPage(page) {
    this.uiPage = Math.max(0, Math.min(3, page | 0));
  }

  writeFromHost(buf) {
    this.parser.feed(buf);
  }

  _sample() {
    const t = this.uptime100ms / 10;
    let voltageMv = 24200 + Math.round(Math.sin(t * 0.35) * 650 + Math.sin(t * 1.1) * 120);
    let currentMa = 6200 + Math.round(Math.sin(t * 0.5) * 3400 + Math.cos(t * 1.7) * 450);
    let temp01c = 345 + Math.round(Math.sin(t * 0.08) * 25 + Math.abs(currentMa) * 0.004);

    if (this.scenario === 'pulse') {
      const burst = (Math.floor(t * 1.5) % 4) === 0;
      currentMa = burst ? 24500 + Math.round(Math.sin(t * 6) * 1200) : 1800 + Math.round(Math.sin(t * 2) * 200);
      voltageMv = burst ? 22100 + Math.round(Math.cos(t * 4) * 300) : 24900;
      temp01c = 420 + (burst ? 45 : 0);
    } else if (this.scenario === 'regen') {
      currentMa = Math.round(Math.sin(t * 0.7) * 14000);
      voltageMv = 25200 - Math.round(currentMa * 0.08);
      temp01c = 380 + Math.round(Math.abs(currentMa) * 0.005);
    } else if (this.scenario === 'fault') {
      voltageMv = 34800 + Math.round(Math.sin(t * 2) * 300);
      currentMa = 32400 + Math.round(Math.cos(t * 3) * 800);
      temp01c = 635 + Math.round(Math.sin(t) * 15);
    }

    const powerMw = Math.trunc((voltageMv * currentMa) / 1000);
    let flags = proto.FLAGS.LOG_ACTIVE;
    if (this.streamEnabled) flags |= proto.FLAGS.USB_STREAM;
    if (Math.abs(currentMa) < 10) flags |= proto.FLAGS.DEADBAND_NULL;
    else if (currentMa < 0) flags |= proto.FLAGS.REV_CURRENT;
    if (voltageMv >= this.config.ovp_mv) flags |= proto.FLAGS.OV;
    if (Math.abs(currentMa) >= this.config.ocp_ma) flags |= proto.FLAGS.OC;
    if (temp01c >= this.config.otp_01c) flags |= proto.FLAGS.OT;

    return { voltageMv, currentMa, powerMw, temp01c, flags };
  }

  _tick100ms() {
    this.uptime100ms++;
    const s = this._sample();

    // Energy integration (100ms step)
    const absI = Math.abs(s.currentMa);
    if (absI >= 10) {
      this.mahAcc += absI * 100;
      this.mwhAcc += Math.abs(s.powerMw) * 100;
      this.mah += Math.floor(this.mahAcc / 3600000);
      this.mahAcc %= 3600000;
      this.mwh += Math.floor(this.mwhAcc / 3600000);
      this.mwhAcc %= 3600000;
    }

    this.logs.push({
      seq: this.nextSeq++,
      uptime100ms: this.uptime100ms,
      currentMa: s.currentMa,
      voltageMv: s.voltageMv,
      temp01c: s.temp01c,
    });
    if (this.logs.length > proto.W25Q_LOG_MAX_RECORDS) {
      this.logs.shift();
    }

    if (this.streamEnabled) {
      const pl = this._buildLivePayload(s);
      this._reply(proto.CMD.GET_LIVE | 0x80, pl);
    }
  }

  _buildLivePayload(s) {
    const dst = Buffer.alloc(33, 0);
    dst[0] = proto.STATUS.OK;
    dst.writeUInt32LE(this.uptime100ms >>> 0, 1);
    dst.writeUInt16LE(Math.max(0, Math.min(65535, s.voltageMv)), 5);
    dst.writeInt16LE(Math.max(-32768, Math.min(32767, s.temp01c)), 7);
    dst.writeInt32LE(s.currentMa, 9);
    dst.writeInt32LE(s.powerMw, 13);
    dst.writeUInt32LE(this.mah >>> 0, 17);
    dst.writeUInt32LE(this.mwh >>> 0, 21);
    const newest = this.logs.length > 0 ? this.logs[this.logs.length - 1].seq : 0;
    dst.writeUInt32LE(newest >>> 0, 25);
    dst.writeUInt16LE(s.flags & 0xFFFF, 29);
    dst[31] = this.keysRaw;
    dst[32] = this.uiPage;
    return dst;
  }

  _reply(rcmd, payload) {
    const frame = proto.buildFrame(rcmd, payload);
    if (this.sendToHost) this.sendToHost(frame);
  }

  _replyStatus(reqCmd, st) {
    this._reply(reqCmd | 0x80, Buffer.from([st]));
  }

  _handleFrame(frame) {
    const { cmd, payload, validCrc } = frame;
    if (!validCrc) {
      this._replyStatus(cmd, proto.STATUS.BAD_CRC);
      return;
    }

    switch (cmd) {
      case proto.CMD.GET_INFO: {
        const rsp = Buffer.alloc(32, 0);
        rsp[0] = proto.STATUS.OK;
        rsp.writeUInt32LE(0x00010100, 1); // v1.1.0
        rsp.writeUInt16LE(0x0100, 5);     // v1.0
        Buffer.from('464644594E414D4F30303031', 'hex').copy(rsp, 7);
        rsp[19] = 0x14; rsp[20] = 0x40; rsp[21] = 0xEF; // W25Q80 JEDEC 0xEF4014
        const s = this._sample();
        rsp[22] = s.flags & 0xFF;
        rsp.writeUInt32LE(this.logs.length, 23);
        const newest = this.logs.length > 0 ? this.logs[this.logs.length - 1].seq : 0;
        rsp.writeUInt32LE(newest, 27);
        this._reply(cmd | 0x80, rsp);
        break;
      }

      case proto.CMD.GET_LIVE: {
        const s = this._sample();
        this._reply(cmd | 0x80, this._buildLivePayload(s));
        break;
      }

      case proto.CMD.STREAM_CTRL: {
        if (payload.length !== 1) return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        this.streamEnabled = payload[0] !== 0;
        this._replyStatus(cmd, proto.STATUS.OK);
        break;
      }

      case proto.CMD.LOG_INFO: {
        const rsp = Buffer.alloc(13, 0);
        rsp[0] = proto.STATUS.OK;
        const oldest = this.logs.length > 0 ? this.logs[0].seq : 0;
        const newest = this.logs.length > 0 ? this.logs[this.logs.length - 1].seq : 0;
        rsp.writeUInt32LE(oldest, 1);
        rsp.writeUInt32LE(newest, 5);
        rsp.writeUInt32LE(this.logs.length, 9);
        this._reply(cmd | 0x80, rsp);
        break;
      }

      case proto.CMD.LOG_READ: {
        if (payload.length !== 6) return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        const startSeq = payload.readUInt32LE(0);
        const reqCnt = payload[4];
        if (reqCnt > 15) return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        const matched = [];
        for (const r of this.logs) {
          if (r.seq >= startSeq) {
            matched.push(r);
            if (matched.length >= reqCnt) break;
          }
        }
        const rsp = Buffer.alloc(5 + matched.length * 16, 0);
        rsp[0] = proto.STATUS.OK;
        rsp[1] = matched.length;
        let off = 5;
        for (const r of matched) {
          rsp.writeUInt32LE(r.seq >>> 0, off);
          rsp.writeUInt32LE(r.uptime100ms >>> 0, off + 4);
          rsp.writeInt32LE(r.currentMa, off + 8);
          rsp.writeUInt16LE(r.voltageMv, off + 12);
          rsp.writeInt16LE(r.temp01c, off + 14);
          off += 16;
        }
        this._reply(cmd | 0x80, rsp);
        break;
      }

      case proto.CMD.LOG_CLEAR: {
        this.logs = [];
        this.nextSeq = 0;
        this._replyStatus(cmd, proto.STATUS.OK);
        break;
      }

      case proto.CMD.CFG_GET: {
        const rsp = Buffer.alloc(65, 0);
        rsp[0] = proto.STATUS.OK;
        proto.encodeConfig(this.config).copy(rsp, 1);
        this._reply(cmd | 0x80, rsp);
        break;
      }

      case proto.CMD.CFG_SET: {
        if (payload.length !== 64) return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        const decoded = proto.decodeConfig(Buffer.concat([Buffer.from([0]), payload])).config;
        decoded.seq = (this.config.seq || 0) + 1;
        this.config = decoded;
        this._replyStatus(cmd, proto.STATUS.OK);
        break;
      }

      case proto.CMD.ENERGY_RESET: {
        this.mah = 0;
        this.mwh = 0;
        this.mahAcc = 0;
        this.mwhAcc = 0;
        this._replyStatus(cmd, proto.STATUS.OK);
        break;
      }

      case proto.CMD.OTA_BEGIN: {
        if (payload.length !== 12) return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        const size = payload.readUInt32LE(0);
        const crc = payload.readUInt32LE(4);
        const version = payload.readUInt32LE(8);
        if (size === 0 || size > proto.APP_MAX_SIZE) {
          return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        }
        this.otaState = {
          size,
          crc,
          version,
          buf: Buffer.alloc(size),
          nextOff: 0,
        };
        this._replyStatus(cmd, proto.STATUS.OK);
        break;
      }

      case proto.CMD.OTA_DATA: {
        if (!this.otaState || payload.length < 5 || payload.length > 260) {
          return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        }
        const off = payload.readUInt32LE(0);
        const chunk = payload.subarray(4);
        if (off !== this.otaState.nextOff || off + chunk.length > this.otaState.size) {
          return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        }
        chunk.copy(this.otaState.buf, off);
        this.otaState.nextOff += chunk.length;
        const rsp = Buffer.alloc(5);
        rsp[0] = proto.STATUS.OK;
        rsp.writeUInt32LE(this.otaState.nextOff >>> 0, 1);
        this._reply(cmd | 0x80, rsp);
        break;
      }

      case proto.CMD.OTA_COMMIT: {
        if (!this.otaState || this.otaState.nextOff !== this.otaState.size) {
          return this._replyStatus(cmd, proto.STATUS.BAD_PARAM);
        }
        const calc = proto.crc32(this.otaState.buf);
        const ok = calc === this.otaState.crc;
        this.otaState = null;
        if (!ok) return this._replyStatus(cmd, proto.STATUS.BAD_CRC);
        this._replyStatus(cmd, proto.STATUS.OK);
        break;
      }

      default:
        this._replyStatus(cmd, proto.STATUS.UNKNOWN_CMD);
        break;
    }
  }
}

module.exports = { MockDevice };
