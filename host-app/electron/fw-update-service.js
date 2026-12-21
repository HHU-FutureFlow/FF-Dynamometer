'use strict';

const fs = require('fs');
const path = require('path');
const proto = require('./protocol');
const {
  getDownloadBaseUrl,
  resolveAssetDownloadUrl,
  parseFirmwareManifest,
  evaluateFirmwareUpdate,
  verifyFirmwareBuffer,
} = require('./update-utils');

async function fetchJsonWithTimeout(url, timeoutMs = 10000) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeoutMs);
  try {
    const res = await fetch(url, {
      signal: controller.signal,
      headers: { 'Accept': 'application/json', 'Cache-Control': 'no-cache' },
    });
    if (!res.ok) {
      throw new Error(`HTTP ${res.status}`);
    }
    return await res.json();
  } catch (err) {
    if (err.name === 'AbortError') {
      throw new Error('请求超时');
    }
    throw err;
  } finally {
    clearTimeout(timer);
  }
}

async function checkFirmwareUpdate({ deviceInfo = null, hostVersion, updateBaseUrl = '' }) {
  const base = getDownloadBaseUrl(updateBaseUrl);
  const manifestUrl = `${base}/firmware-manifest.json`;
  const raw = await fetchJsonWithTimeout(manifestUrl, 10000);
  const manifest = parseFirmwareManifest(raw);
  const evaluation = evaluateFirmwareUpdate(deviceInfo, manifest, hostVersion);
  return {
    manifestUrl,
    manifest,
    evaluation,
  };
}

async function downloadAndVerifyFirmware({ manifest, cacheDir, updateBaseUrl = '', onProgress = null }) {
  const validated = parseFirmwareManifest(manifest);
  const url = resolveAssetDownloadUrl(validated.ota, updateBaseUrl);
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 15000);

  let buf;
  try {
    const res = await fetch(url, { signal: controller.signal });
    if (!res.ok) {
      throw new Error(`下载失败: HTTP ${res.status}`);
    }
    const contentLen = Number(res.headers.get('content-length') || 0);
    if (contentLen > proto.APP_MAX_SIZE) {
      throw new Error(`远端文件过大 (${contentLen} B)，超过上限 ${proto.APP_MAX_SIZE} B`);
    }

    const total = contentLen > 0 ? contentLen : validated.ota.size;
    const chunks = [];
    let received = 0;

    if (res.body && typeof res.body.getReader === 'function') {
      const reader = res.body.getReader();
      while (true) {
        const { done, value } = await reader.read();
        if (done) break;
        const part = Buffer.from(value);
        received += part.length;
        if (received > proto.APP_MAX_SIZE) {
          await reader.cancel();
          throw new Error(`下载数据超过固件上限 ${proto.APP_MAX_SIZE} B`);
        }
        chunks.push(part);
        if (onProgress) {
          onProgress({
            received,
            total,
            pct: Math.min(100, Math.round((received / Math.max(1, total)) * 100)),
          });
        }
      }
      buf = Buffer.concat(chunks, received);
    } else {
      buf = Buffer.from(await res.arrayBuffer());
      if (buf.length > proto.APP_MAX_SIZE) {
        throw new Error(`下载数据超过固件上限 ${proto.APP_MAX_SIZE} B`);
      }
      if (onProgress) {
        onProgress({ received: buf.length, total: buf.length, pct: 100 });
      }
    }
  } catch (err) {
    if (err.name === 'AbortError') {
      throw new Error('固件下载超时');
    }
    throw err;
  } finally {
    clearTimeout(timer);
  }

  const verified = verifyFirmwareBuffer(buf, validated.ota);

  fs.mkdirSync(cacheDir, { recursive: true });
  const targetPath = path.join(cacheDir, `FF-dynamometer-ota-${validated.version}.bin`);
  const tmpPath = `${targetPath}.tmp`;
  fs.writeFileSync(tmpPath, buf);
  fs.renameSync(tmpPath, targetPath);

  return {
    filePath: targetPath,
    size: verified.size,
    maxSize: proto.APP_MAX_SIZE,
    validSize: true,
    crc32: verified.crc32,
    crc32Hex: verified.crc32Hex,
    sha256: verified.sha256,
    chunks: Math.ceil(verified.size / 256),
    version: `v${validated.version}`,
    sourceUrl: url,
  };
}

module.exports = {
  checkFirmwareUpdate,
  downloadAndVerifyFirmware,
};
