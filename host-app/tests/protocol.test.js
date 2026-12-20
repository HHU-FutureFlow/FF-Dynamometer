'use strict';

const assert = require('assert');
const proto = require('../electron/protocol');
const { MockDevice } = require('../electron/mock-device');
const { SerialManager } = require('../electron/serial-manager');
const { runOtaUpdate } = require('../electron/ota-service');
const fs = require('fs');
const os = require('os');
const path = require('path');

let passed = 0;
function check(cond, msg) {
  assert.ok(cond, msg);
  passed++;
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
  cfg.ovp_mv = 28500;
  cfg.otp_01c = 550;
  const enc = proto.encodeConfig(cfg);
  check(enc.length === 64, 'encoded config is 64 bytes');
  const dec = proto.decodeConfig(Buffer.concat([Buffer.from([0]), enc])).config;
  check(dec.backlight_pct === 70, 'backlight roundtrip');
  check(dec.lcd_rotation === 1, 'rotation roundtrip');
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

  // 5. MockDevice direct protocol test (GET_INFO, GET_LIVE, LOG_INFO, LOG_READ, CFG_SET)
  const replies = [];
  const mock = new MockDevice((buf) => replies.push(buf));
  const p2 = new proto.FrameParser((f) => {
    if (f.cmd === (proto.CMD.GET_INFO | 0x80)) {
      const info = proto.decodeInfo(f.payload);
      check(info.fwVersion === 'v1.1.0', 'mock FW version v1.1.0');
      check(info.flashOk && info.jedecId === 0xEF4014, 'mock W25Q80 JEDEC ID');
      check(info.logCount === 600, 'mock seeded 600 logs');
    } else if (f.cmd === (proto.CMD.GET_LIVE | 0x80)) {
      const live = proto.decodeLive(f.payload);
      check(live.voltageMv > 0 && live.uiPageName === 'MAIN', 'mock live payload valid');
    } else if (f.cmd === (proto.CMD.LOG_READ | 0x80)) {
      const lr = proto.decodeLogRead(f.payload);
      check(lr.count === 10 && lr.records[0].seq === 5, 'mock log read slice');
    }
  });
  mock.writeFromHost(proto.buildFrame(proto.CMD.GET_INFO));
  mock.writeFromHost(proto.buildFrame(proto.CMD.GET_LIVE));
  mock.writeFromHost(proto.buildFrame(proto.CMD.LOG_READ, proto.encodeLogReadPayload(5, 10)));
  for (const r of replies) p2.feed(r);

  // 6. SerialManager simulator + full OTA roundtrip
  const sm = new SerialManager();
  await sm.connect('SIMULATOR');
  check(sm.isConnected(), 'simulator connected');

  const tmpBin = path.join(os.tmpdir(), 'ff-dyn-ota-test.bin');
  const fakeFw = Buffer.alloc(1024);
  for (let i = 0; i < fakeFw.length; i++) fakeFw[i] = (i * 37 + 11) & 0xFF;
  fs.writeFileSync(tmpBin, fakeFw);

  const stages = [];
  const otaRes = await runOtaUpdate(sm, tmpBin, 'v1.2.0', (p) => stages.push(p.stage));
  fs.unlinkSync(tmpBin);
  check(otaRes.ok && otaRes.size === 1024, 'OTA update succeeded over simulator');
  check(stages.includes('begin') && stages.includes('data') && stages.includes('commit') && stages.includes('done'), 'OTA reported all stages');

  // Verify CFG_SET + CFG_GET through SerialManager
  await sm.sendCommand(proto.CMD.CFG_SET, proto.encodeConfig({ ...cfg, backlight_pct: 45 }));
  const gotCfg = proto.decodeConfig(await sm.sendCommand(proto.CMD.CFG_GET)).config;
  check(gotCfg.backlight_pct === 45 && gotCfg.seq >= 2, 'CFG_SET persisted in simulator');

  await sm.disconnect();
  console.log(`[PASS] host-app protocol tests (${passed} assertions)`);
}

main().catch((err) => {
  console.error('[FAIL]', err);
  process.exit(1);
});
