'use strict';

/**
 * FF-Dynamometer Binary USB CDC Protocol
 * Frame format: [0xAA, 0x55, cmd, len_L, len_H, payload..., crc16_L, crc16_H]
 * CRC16-CCITT (poly 0x1021, init 0xFFFF) over [cmd, len_L, len_H, payload...]
 */

const SYNC1 = 0xAA;
const SYNC2 = 0x55;
const MAX_PAYLOAD = 264;
const CFG_MAGIC = 0x43464731; // "CFG1"
const APP_MAX_SIZE = 61440;   // 60 KB
const W25Q_LOG_SECTOR_COUNT = 238;
const W25Q_LOG_RECORDS_PER_SECTOR = 256;
const W25Q_LOG_MAX_RECORDS = W25Q_LOG_SECTOR_COUNT * W25Q_LOG_RECORDS_PER_SECTOR;

const CMD = Object.freeze({
  GET_INFO: 0x01,
  GET_LIVE: 0x02,
  STREAM_CTRL: 0x03,
  LOG_INFO: 0x10,
  LOG_READ: 0x11,
  LOG_CLEAR: 0x12,
  CFG_GET: 0x20,
  CFG_SET: 0x21,
  ENERGY_RESET: 0x22,
  OTA_BEGIN: 0x30,
  OTA_DATA: 0x31,
  OTA_COMMIT: 0x32,
});

const STATUS = Object.freeze({
  OK: 0x00,
  BAD_CRC: 0x01,
  BAD_PARAM: 0x02,
  UNKNOWN_CMD: 0x03,
  BUSY: 0x04,
  FLASH_ERR: 0x05,
});

const STATUS_NAMES = Object.freeze({
  0x00: 'OK',
  0x01: 'BAD_CRC',
  0x02: 'BAD_PARAM',
  0x03: 'UNKNOWN_CMD',
  0x04: 'BUSY',
  0x05: 'FLASH_ERR',
});

const FLAGS = Object.freeze({
  OV: 1 << 0,
  OC: 1 << 1,
  OT: 1 << 2,
  ERR_INA226: 1 << 3,
  ERR_LM75: 1 << 4,
  ERR_FLASH: 1 << 5,
  LOG_ACTIVE: 1 << 6,
  USB_STREAM: 1 << 7,
  REV_CURRENT: 1 << 8,
  DEADBAND_NULL: 1 << 9,
  DISPLAY_HOLD: 1 << 10,
  LOG_PAUSED: 1 << 11,
});

const PAGE_NAMES = Object.freeze(['MAIN', 'STATS', 'WAVE', 'SET']);

// Precompute IEEE CRC32 table
const CRC32_TABLE = new Uint32Array(256);
for (let i = 0; i < 256; i++) {
  let c = i;
  for (let b = 0; b < 8; b++) {
    c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
  }
  CRC32_TABLE[i] = c >>> 0;
}

function crc16Ccitt(buf, offset = 0, length = buf.length - offset) {
  let crc = 0xFFFF;
  for (let i = 0; i < length; i++) {
    crc ^= (buf[offset + i] << 8);
    for (let b = 0; b < 8; b++) {
      if (crc & 0x8000) {
        crc = ((crc << 1) ^ 0x1021) & 0xFFFF;
      } else {
        crc = (crc << 1) & 0xFFFF;
      }
    }
  }
  return crc & 0xFFFF;
}

function crc32Update(crc, buf, offset = 0, length = buf.length - offset) {
  let c = crc >>> 0;
  for (let i = 0; i < length; i++) {
    c = CRC32_TABLE[(c ^ buf[offset + i]) & 0xFF] ^ (c >>> 8);
  }
  return c >>> 0;
}

function crc32(buf, offset = 0, length = buf.length - offset) {
  return (crc32Update(0xFFFFFFFF, buf, offset, length) ^ 0xFFFFFFFF) >>> 0;
}

function buildFrame(cmd, payload = Buffer.alloc(0)) {
  const pl = Buffer.isBuffer(payload) ? payload : Buffer.from(payload);
  if (pl.length > MAX_PAYLOAD) {
    throw new Error(`Payload too large: ${pl.length} > ${MAX_PAYLOAD}`);
  }
  const frame = Buffer.allocUnsafe(7 + pl.length);
  frame[0] = SYNC1;
  frame[1] = SYNC2;
  frame[2] = cmd & 0xFF;
  frame.writeUInt16LE(pl.length, 3);
  if (pl.length > 0) pl.copy(frame, 5);
  const crc = crc16Ccitt(frame, 2, 3 + pl.length);
  frame.writeUInt16LE(crc, 5 + pl.length);
  return frame;
}

class FrameParser {
  constructor(onFrame) {
    this.onFrame = onFrame;
    this.reset();
  }

  reset() {
    this.state = 0; // 0:S1 1:S2 2:CMD 3:LEN_L 4:LEN_H 5:PL 6:CRC_L 7:CRC_H
    this.cmd = 0;
    this.len = 0;
    this.pos = 0;
    this.crc = 0;
    this.buf = Buffer.allocUnsafe(3 + MAX_PAYLOAD);
  }

  feed(chunk) {
    for (let i = 0; i < chunk.length; i++) {
      const b = chunk[i];
      switch (this.state) {
        case 0:
          if (b === SYNC1) this.state = 1;
          break;
        case 1:
          if (b === SYNC2) this.state = 2;
          else if (b !== SYNC1) this.state = 0;
          break;
        case 2:
          this.cmd = b;
          this.buf[0] = b;
          this.state = 3;
          break;
        case 3:
          this.len = b;
          this.buf[1] = b;
          this.state = 4;
          break;
        case 4:
          this.len |= (b << 8);
          this.buf[2] = b;
          if (this.len > MAX_PAYLOAD) {
            this.state = 0;
          } else if (this.len === 0) {
            this.pos = 0;
            this.state = 6;
          } else {
            this.pos = 0;
            this.state = 5;
          }
          break;
        case 5:
          this.buf[3 + this.pos++] = b;
          if (this.pos >= this.len) this.state = 6;
          break;
        case 6:
          this.crc = b;
          this.state = 7;
          break;
        case 7: {
          this.crc |= (b << 8);
          const calc = crc16Ccitt(this.buf, 0, 3 + this.len);
          const cmd = this.cmd;
          const payload = Buffer.from(this.buf.subarray(3, 3 + this.len));
          this.state = 0;
          if (this.onFrame) {
            this.onFrame({ cmd, payload, validCrc: calc === this.crc, expectedCrc: calc, gotCrc: this.crc });
          }
          break;
        }
        default:
          this.state = 0;
      }
    }
  }
}

function decodeInfo(payload) {
  if (payload.length < 32) throw new Error(`Invalid GET_INFO payload length: ${payload.length}`);
  const status = payload[0];
  const fwVer = payload.readUInt32LE(1);
  const blVer = payload.readUInt16LE(5);
  const uidHex = payload.subarray(7, 19).toString('hex').toUpperCase();
  const jedecId = payload[19] | (payload[20] << 8) | (payload[21] << 16);
  const flagsLo = payload[22];
  const logCount = payload.readUInt32LE(23);
  const logNewest = payload.readUInt32LE(27);
  return {
    status,
    fwVersionRaw: fwVer,
    fwVersion: `v${(fwVer >>> 16) & 0xFF}.${(fwVer >>> 8) & 0xFF}.${fwVer & 0xFF}`,
    blVersionRaw: blVer,
    blVersion: `v${(blVer >>> 8) & 0xFF}.${blVer & 0xFF}`,
    uidHex,
    jedecId,
    jedecHex: `0x${jedecId.toString(16).toUpperCase().padStart(6, '0')}`,
    flashOk: jedecId !== 0 && jedecId !== 0xFFFFFF,
    flagsLo,
    logCount,
    logNewest,
  };
}

function decodeLive(payload) {
  if (payload.length < 33) throw new Error(`Invalid GET_LIVE payload length: ${payload.length}`);
  const status = payload[0];
  const uptime100ms = payload.readUInt32LE(1);
  const voltageMv = payload.readUInt16LE(5);
  const temp01c = payload.readInt16LE(7);
  const currentMa = payload.readInt32LE(9);
  const powerMw = payload.readInt32LE(13);
  const mah = payload.readUInt32LE(17);
  const mwh = payload.readUInt32LE(21);
  const logSeq = payload.readUInt32LE(25);
  const flags = payload.readUInt16LE(29);
  const keysRaw = payload[31];
  const uiPage = payload[32];
  return {
    status,
    uptime100ms,
    uptimeS: uptime100ms / 10,
    voltageMv,
    voltageV: voltageMv / 1000,
    temp01c,
    tempC: temp01c / 10,
    currentMa,
    currentA: currentMa / 1000,
    powerMw,
    powerW: powerMw / 1000,
    mah,
    mwh,
    ah: mah / 1000,
    wh: mwh / 1000,
    logSeq,
    flags,
    keysRaw,
    key1Down: (keysRaw & 0x01) !== 0,
    key2Down: (keysRaw & 0x02) !== 0,
    uiPage,
    uiPageName: PAGE_NAMES[uiPage] || 'MAIN',
  };
}

function decodeLogInfo(payload) {
  if (payload.length < 13) throw new Error(`Invalid LOG_INFO payload length: ${payload.length}`);
  return {
    status: payload[0],
    oldestSeq: payload.readUInt32LE(1),
    newestSeq: payload.readUInt32LE(5),
    count: payload.readUInt32LE(9),
    capacity: W25Q_LOG_MAX_RECORDS,
  };
}

function decodeLogRead(payload) {
  if (payload.length < 5) throw new Error(`Invalid LOG_READ payload length: ${payload.length}`);
  const status = payload[0];
  const count = payload[1];
  const records = [];
  let off = 5;
  for (let i = 0; i < count && off + 16 <= payload.length; i++, off += 16) {
    const seq = payload.readUInt32LE(off);
    const uptime100ms = payload.readUInt32LE(off + 4);
    const currentMa = payload.readInt32LE(off + 8);
    const voltageMv = payload.readUInt16LE(off + 12);
    const temp01c = payload.readInt16LE(off + 14);
    const powerMw = Math.trunc((voltageMv * currentMa) / 1000);
    records.push({
      seq,
      uptime100ms,
      uptimeS: uptime100ms / 10,
      voltageMv,
      voltageV: voltageMv / 1000,
      currentMa,
      currentA: currentMa / 1000,
      powerMw,
      powerW: powerMw / 1000,
      temp01c,
      tempC: temp01c / 10,
    });
  }
  return { status, count, records };
}

function defaultConfig() {
  return {
    magic: CFG_MAGIC,
    seq: 0,
    shunt_uohm: 500,
    v_gain_ppm: 1000000,
    v_offset_mv: 0,
    i_gain_ppm: 1000000,
    i_offset_ma: 0,
    ovp_mv: 34000,
    ocp_ma: 30000,
    otp_01c: 600,
    vp_min_mv: 10000,
    vp_max_mv: 29200,
    backlight_pct: 100,
    lcd_rotation: 0,
    lcd_invert: 1,
    lcd_bgr: 0,
    boot_anim_disable: 0,
  };
}

function decodeConfig(payload) {
  if (payload.length < 65) throw new Error(`Invalid CFG_GET payload length: ${payload.length}`);
  const status = payload[0];
  const b = payload.subarray(1, 65);
  return {
    status,
    config: {
      magic: b.readUInt32LE(0),
      seq: b.readUInt32LE(4),
      shunt_uohm: b.readUInt32LE(8),
      v_gain_ppm: b.readUInt32LE(12),
      v_offset_mv: b.readInt32LE(16),
      i_gain_ppm: b.readUInt32LE(20),
      i_offset_ma: b.readInt32LE(24),
      ovp_mv: b.readUInt32LE(28),
      ocp_ma: b.readUInt32LE(32),
      otp_01c: b.readInt16LE(36),
      vp_min_mv: b.readUInt16LE(38),
      vp_max_mv: b.readUInt16LE(40),
      backlight_pct: b[42],
      lcd_rotation: b[43],
      lcd_invert: b[44],
      lcd_bgr: b[45],
      boot_anim_disable: b[46],
      crc32: b.readUInt32LE(60),
    },
  };
}

function encodeConfig(cfg) {
  const b = Buffer.alloc(64, 0);
  b.writeUInt32LE(CFG_MAGIC, 0);
  b.writeUInt32LE((cfg.seq >>> 0) || 0, 4);
  b.writeUInt32LE(Math.max(1, Math.round(Number(cfg.shunt_uohm) || 500)), 8);
  b.writeUInt32LE(Math.max(1, Math.round(Number(cfg.v_gain_ppm) || 1000000)), 12);
  b.writeInt32LE(Math.round(Number(cfg.v_offset_mv) || 0), 16);
  b.writeUInt32LE(Math.max(1, Math.round(Number(cfg.i_gain_ppm) || 1000000)), 20);
  b.writeInt32LE(Math.round(Number(cfg.i_offset_ma) || 0), 24);
  b.writeUInt32LE(Math.max(0, Math.round(Number(cfg.ovp_mv) || 34000)), 28);
  b.writeUInt32LE(Math.max(0, Math.round(Number(cfg.ocp_ma) || 30000)), 32);
  b.writeInt16LE(Math.round(Number(cfg.otp_01c) || 600), 36);
  b.writeUInt16LE(Math.max(0, Math.min(65535, Math.round(Number(cfg.vp_min_mv) || 0))), 38);
  b.writeUInt16LE(Math.max(0, Math.min(65535, Math.round(Number(cfg.vp_max_mv) || 0))), 40);
  b[42] = Math.max(0, Math.min(100, Math.round(Number(cfg.backlight_pct ?? 100))));
  b[43] = cfg.lcd_rotation ? 1 : 0;
  b[44] = cfg.lcd_invert ? 1 : 0;
  b[45] = cfg.lcd_bgr ? 1 : 0;
  b[46] = cfg.boot_anim_disable ? 1 : 0;
  b.writeUInt32LE(crc32(b, 0, 60), 60);
  return b;
}

function encodeLogReadPayload(startSeq, count) {
  const pl = Buffer.alloc(6, 0);
  pl.writeUInt32LE(startSeq >>> 0, 0);
  pl[4] = Math.max(1, Math.min(15, count | 0));
  pl[5] = 0;
  return pl;
}

function encodeOtaBeginPayload(size, imageCrc32, versionRaw) {
  const pl = Buffer.allocUnsafe(12);
  pl.writeUInt32LE(size >>> 0, 0);
  pl.writeUInt32LE(imageCrc32 >>> 0, 4);
  pl.writeUInt32LE(versionRaw >>> 0, 8);
  return pl;
}

function encodeOtaDataPayload(offset, chunk) {
  const pl = Buffer.allocUnsafe(4 + chunk.length);
  pl.writeUInt32LE(offset >>> 0, 0);
  chunk.copy(pl, 4);
  return pl;
}

module.exports = {
  SYNC1,
  SYNC2,
  MAX_PAYLOAD,
  CFG_MAGIC,
  APP_MAX_SIZE,
  W25Q_LOG_MAX_RECORDS,
  CMD,
  STATUS,
  STATUS_NAMES,
  FLAGS,
  PAGE_NAMES,
  crc16Ccitt,
  crc32Update,
  crc32,
  buildFrame,
  FrameParser,
  decodeInfo,
  decodeLive,
  decodeLogInfo,
  decodeLogRead,
  defaultConfig,
  decodeConfig,
  encodeConfig,
  encodeLogReadPayload,
  encodeOtaBeginPayload,
  encodeOtaDataPayload,
};
