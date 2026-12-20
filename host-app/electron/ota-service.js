'use strict';

const fs = require('fs');
const proto = require('./protocol');

function inspectFirmwareFile(filePath) {
  const data = fs.readFileSync(filePath);
  const crc = proto.crc32(data);
  const validSize = data.length > 0 && data.length <= proto.APP_MAX_SIZE;
  return {
    filePath,
    size: data.length,
    maxSize: proto.APP_MAX_SIZE,
    validSize,
    crc32: crc,
    crc32Hex: `0x${crc.toString(16).toUpperCase().padStart(8, '0')}`,
    chunks: Math.ceil(data.length / 256),
  };
}

function parseVersionString(verStr) {
  const m = /^v?(\d+)\.(\d+)\.(\d+)$/i.exec(String(verStr || '').trim());
  if (!m) return 0x00010100;
  const maj = Math.min(255, Number(m[1]));
  const min = Math.min(255, Number(m[2]));
  const pat = Math.min(255, Number(m[3]));
  return (((maj << 16) | (min << 8) | pat) >>> 0);
}

async function runOtaUpdate(serialManager, filePath, versionStr, onProgress) {
  const data = fs.readFileSync(filePath);
  if (data.length === 0 || data.length > proto.APP_MAX_SIZE) {
    throw new Error(`固件大小无效 (${data.length} B)，必须在 1 ~ ${proto.APP_MAX_SIZE} B 之间`);
  }

  const imageCrc = proto.crc32(data);
  const versionRaw = parseVersionString(versionStr);
  const startTime = Date.now();

  const report = (stage, sent, total, message) => {
    if (onProgress) {
      const elapsedS = Math.max(0.05, (Date.now() - startTime) / 1000);
      onProgress({
        stage,
        sent,
        total,
        pct: total > 0 ? Math.min(100, Math.round((sent / total) * 100)) : 0,
        speedBps: Math.round(sent / elapsedS),
        message,
      });
    }
  };

  // Stop live stream during OTA to avoid bandwidth contention
  try {
    await serialManager.sendCommand(proto.CMD.STREAM_CTRL, Buffer.from([0]), 1000);
  } catch (_) {}

  report('begin', 0, data.length, `发送 OTA_BEGIN (${data.length} B, CRC32=0x${imageCrc.toString(16).toUpperCase().padStart(8, '0')})...`);
  const beginRsp = await serialManager.sendCommand(
    proto.CMD.OTA_BEGIN,
    proto.encodeOtaBeginPayload(data.length, imageCrc, versionRaw),
    10000
  );
  if (beginRsp[0] !== proto.STATUS.OK) {
    throw new Error(`OTA_BEGIN 失败: ${proto.STATUS_NAMES[beginRsp[0]] || beginRsp[0]}`);
  }

  let offset = 0;
  while (offset < data.length) {
    const chunk = data.subarray(offset, Math.min(offset + 256, data.length));
    const rsp = await serialManager.sendCommand(
      proto.CMD.OTA_DATA,
      proto.encodeOtaDataPayload(offset, chunk),
      4000
    );
    if (rsp[0] !== proto.STATUS.OK) {
      throw new Error(`OTA_DATA 失败 @0x${offset.toString(16)}: ${proto.STATUS_NAMES[rsp[0]] || rsp[0]}`);
    }
    const ackOff = rsp.readUInt32LE(1);
    if (ackOff !== offset + chunk.length) {
      throw new Error(`OTA 偏移校验不匹配: 期望 ${offset + chunk.length}, 实际 ${ackOff}`);
    }
    offset = ackOff;
    report('data', offset, data.length, `正在写入外部 Flash: ${offset} / ${data.length} B`);
  }

  report('commit', data.length, data.length, '校验完整镜像 CRC32 并提交升级头...');
  const commitRsp = await serialManager.sendCommand(proto.CMD.OTA_COMMIT, Buffer.alloc(0), 10000);
  if (commitRsp[0] !== proto.STATUS.OK) {
    throw new Error(`OTA_COMMIT 失败: ${proto.STATUS_NAMES[commitRsp[0]] || commitRsp[0]}`);
  }

  report('done', data.length, data.length, 'OTA 提交成功，设备即将重启并由 Bootloader 刷写新固件！');
  return { ok: true, size: data.length, crc32Hex: `0x${imageCrc.toString(16).toUpperCase().padStart(8, '0')}` };
}

module.exports = { inspectFirmwareFile, parseVersionString, runOtaUpdate };
