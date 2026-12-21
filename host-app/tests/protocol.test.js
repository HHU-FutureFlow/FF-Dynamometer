'use strict';

const assert = require('assert');
const proto = require('../electron/protocol');
const { SerialManager } = require('../electron/serial-manager');
const { inspectFirmwareFile, parseVersionString, runOtaUpdate } = require('../electron/ota-service');
const fs = require('fs');
const os = require('os');
const path = require('path');

let passed = 0;
function check(cond, msg) {
  assert.ok(cond, msg);
  passed++;
}

function createOtaLoopback() {
  let state = null;
  return {
    async sendCommand(cmd, payload = Buffer.alloc(0)) {
      if (cmd === proto.CMD.STREAM_CTRL) {
        return Buffer.from([proto.STATUS.OK]);
      }
      if (cmd === proto.CMD.OTA_BEGIN) {
        const size = payload.readUInt32LE(0);
        const crc = payload.readUInt32LE(4);
        const version = payload.readUInt32LE(8);
        if (size === 0 || size > proto.APP_MAX_SIZE) {
          return Buffer.from([proto.STATUS.BAD_PARAM]);
        }
        state = { size, crc, version, buf: Buffer.alloc(size), nextOff: 0 };
        return Buffer.from([proto.STATUS.OK]);
      }
      if (cmd === proto.CMD.OTA_DATA) {
        if (!state || payload.length < 5) return Buffer.from([proto.STATUS.BAD_PARAM]);
        const off = payload.readUInt32LE(0);
        const chunk = payload.subarray(4);
        if (off !== state.nextOff || off + chunk.length > state.size) {
          return Buffer.from([proto.STATUS.BAD_PARAM]);
        }
        chunk.copy(state.buf, off);
        state.nextOff += chunk.length;
        const rsp = Buffer.alloc(5);
        rsp[0] = proto.STATUS.OK;
        rsp.writeUInt32LE(state.nextOff >>> 0, 1);
        return rsp;
      }
      if (cmd === proto.CMD.OTA_COMMIT) {
        if (!state || state.nextOff !== state.size) return Buffer.from([proto.STATUS.BAD_PARAM]);
        const ok = proto.crc32(state.buf) === state.crc;
        state = null;
        return Buffer.from([ok ? proto.STATUS.OK : proto.STATUS.BAD_CRC]);
      }
      return Buffer.from([proto.STATUS.UNKNOWN_CMD]);
    },
  };
}

async function main() {
  // 1. CRC32 IEEE vector ("123456789" -> 0xCBF43926)
  check(proto.crc32(Buffer.from('123456789')) === 0xCBF43926, 'CRC32 IEEE standard vector');

  // 2. CRC16-CCITT vector ("123456789" -> 0x29B1)
  check(proto.crc16Ccitt(Buffer.from('123456789')) === 0x29B1, 'CRC16-CCITT standard vector');

  // 3. Config 64-byte roundtrip
  const cfg = proto.defaultConfig();
  cfg.backlight_pct = 70;
  cfg.lcd_rotation = 1;
  cfg.boot_anim_disable = 1;
  cfg.ovp_mv = 28500;
  cfg.otp_01c = 550;
  const enc = proto.encodeConfig(cfg);
  check(enc.length === 64, 'encoded config is 64 bytes');
  check(enc[46] === 1, 'boot_anim_disable encoded at offset 46');
  const dec = proto.decodeConfig(Buffer.concat([Buffer.from([0]), enc])).config;
  check(dec.backlight_pct === 70, 'backlight roundtrip');
  check(dec.lcd_rotation === 1, 'rotation roundtrip');
  check(dec.boot_anim_disable === 1, 'boot_anim_disable roundtrip');
  check(dec.ovp_mv === 28500, 'ovp_mv roundtrip');
  check(dec.otp_01c === 550, 'otp_01c roundtrip');
  check(dec.crc32 === proto.crc32(enc, 0, 60), 'config CRC32 matches bytes 0..59');

  // 4. Frame parser handles leading noise + 0xAA + split chunks + coalesced frames
  const received = [];
  const parser = new proto.FrameParser((f) => received.push(f));
  const f1 = proto.buildFrame(proto.CMD.GET_INFO);
  const f2 = proto.buildFrame(proto.CMD.STREAM_CTRL, Buffer.from([1]));
  const stream = Buffer.concat([Buffer.from([0x00, 0x13, 0xAA]), f1, f2]);
  parser.feed(stream.subarray(0, 6));
  check(received.length === 0, 'partial chunk emits nothing');
  parser.feed(stream.subarray(6));
  check(received.length === 2, 'coalesced frames decoded');
  check(received[0].validCrc && received[0].cmd === proto.CMD.GET_INFO, 'first frame GET_INFO');
  check(received[1].validCrc && received[1].cmd === proto.CMD.STREAM_CTRL && received[1].payload[0] === 1, 'second frame STREAM_CTRL');

  // 5. Payload decoders (GET_INFO, GET_LIVE, LOG_INFO, LOG_READ)
  const infoPl = Buffer.alloc(32, 0);
  infoPl[0] = proto.STATUS.OK;
  infoPl.writeUInt32LE(0x00010100, 1);
  infoPl.writeUInt16LE(0x0100, 5);
  infoPl[19] = 0x14; infoPl[20] = 0x40; infoPl[21] = 0xEF;
  infoPl.writeUInt32LE(600, 23);
  const info = proto.decodeInfo(infoPl);
  check(info.fwVersion === 'v1.1.0', 'decodeInfo FW version');
  check(info.blVersion === 'v1.0', 'decodeInfo BL version');
  check(info.flashOk && info.jedecId === 0xEF4014, 'decodeInfo W25Q80 JEDEC ID');

  const livePl = Buffer.alloc(33, 0);
  livePl[0] = proto.STATUS.OK;
  livePl.writeUInt32LE(125, 1);
  livePl.writeUInt16LE(24150, 5);
  livePl.writeInt16LE(352, 7);
  livePl.writeInt32LE(5200, 9);
  livePl.writeInt32LE(125580, 13);
  livePl[32] = 2;
  const live = proto.decodeLive(livePl);
  check(live.voltageV === 24.15 && live.currentA === 5.2 && live.uiPageName === 'WAVE', 'decodeLive fields');

  const logPl = Buffer.alloc(5 + 16, 0);
  logPl[0] = proto.STATUS.OK;
  logPl[1] = 1;
  logPl.writeUInt32LE(42, 5);
  logPl.writeUInt32LE(100, 9);
  logPl.writeInt32LE(2000, 13);
  logPl.writeUInt16LE(12000, 17);
  logPl.writeInt16LE(305, 19);
  const lr = proto.decodeLogRead(logPl);
  check(lr.count === 1 && lr.records[0].seq === 42 && lr.records[0].powerW === 24, 'decodeLogRead slice');

  // 6. SerialManager lifecycle & port enumeration
  const sm = new SerialManager();
  const ports = await sm.listPorts();
  check(!ports.some((p) => p.path === 'SIMULATOR'), 'SerialManager does not expose SIMULATOR');
  check(!sm.isConnected(), 'SerialManager starts disconnected');

  // 7. OTA inspect + version parsing + loopback transfer
  check(parseVersionString('v1.2.3') === 0x00010203, 'parseVersionString');
  const tmpBin = path.join(os.tmpdir(), 'ff-dyn-ota-test.bin');
  const fakeFw = Buffer.alloc(1024);
  for (let i = 0; i < fakeFw.length; i++) fakeFw[i] = (i * 37 + 11) & 0xFF;
  fs.writeFileSync(tmpBin, fakeFw);

  const meta = inspectFirmwareFile(tmpBin);
  check(meta.validSize && meta.chunks === 4, 'inspectFirmwareFile metadata');

  const stages = [];
  const otaRes = await runOtaUpdate(createOtaLoopback(), tmpBin, 'v1.2.0', (p) => stages.push(p.stage));
  fs.unlinkSync(tmpBin);
  check(otaRes.ok && otaRes.size === 1024, 'OTA update succeeded over loopback');
  check(stages.includes('begin') && stages.includes('data') && stages.includes('commit') && stages.includes('done'), 'OTA reported all stages');

  console.log(`[PASS] host-app protocol tests (${passed} assertions)`);
}

main().catch((err) => {
  console.error('[FAIL]', err);
  process.exit(1);
});
