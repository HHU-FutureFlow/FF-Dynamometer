'use strict';

const crypto = require('crypto');
const fs = require('fs');
const path = require('path');
const proto = require('./protocol');

const DEFAULT_REPO = 'HHU-FutureFlow/FF-Dynamometer';
const DEFAULT_RELEASE_BASE = `https://github.com/${DEFAULT_REPO}/releases/latest/download`;
const SEMVER_RE = /^v?(\d+)\.(\d+)(?:\.(\d+))?$/i;
const HEX32_RE = /^0x[0-9a-fA-F]{8}$/;
const SHA256_RE = /^[0-9a-fA-F]{64}$/;

function parseSemver(raw) {
  const m = SEMVER_RE.exec(String(raw ?? '').trim());
  if (!m) return null;
  const major = Number(m[1]);
  const minor = Number(m[2]);
  const patch = m[3] === undefined ? 0 : Number(m[3]);
  if (
    !Number.isInteger(major) || major < 0 ||
    !Number.isInteger(minor) || minor < 0 ||
    !Number.isInteger(patch) || patch < 0
  ) {
    return null;
  }
  return [major, minor, patch];
}

function normalizeSemver(raw) {
  const parts = parseSemver(raw);
  return parts ? `${parts[0]}.${parts[1]}.${parts[2]}` : null;
}

function compareSemver(a, b) {
  const pa = parseSemver(a);
  const pb = parseSemver(b);
  if (!pa || !pb) {
    throw new Error(`无法比较版本号: "${a}" vs "${b}"`);
  }
  for (let i = 0; i < 3; i++) {
    if (pa[i] !== pb[i]) return pa[i] > pb[i] ? 1 : -1;
  }
  return 0;
}

function validateSafeUrl(urlStr, { allowEmpty = false } = {}) {
  const trimmed = String(urlStr ?? '').trim();
  if (!trimmed) {
    if (allowEmpty) return '';
    throw new Error('URL 不能为空');
  }
  let parsed;
  try {
    parsed = new URL(trimmed);
  } catch (_) {
    throw new Error(`URL 格式无效: ${trimmed}`);
  }
  const isLocalHttp =
    parsed.protocol === 'http:' &&
    (parsed.hostname === 'localhost' || parsed.hostname === '127.0.0.1');
  if (parsed.protocol !== 'https:' && !isLocalHttp) {
    throw new Error('仅允许 https://（或本地调试用 http://localhost）地址');
  }
  return trimmed.replace(/\/+$/, '');
}

function getDownloadBaseUrl(updateBaseUrl) {
  const custom = validateSafeUrl(updateBaseUrl || '', { allowEmpty: true });
  return custom || DEFAULT_RELEASE_BASE;
}

function resolveAssetDownloadUrl(asset, updateBaseUrl) {
  const custom = validateSafeUrl(updateBaseUrl || '', { allowEmpty: true });
  if (custom) {
    return `${custom}/${encodeURIComponent(asset.file)}`;
  }
  return validateSafeUrl(asset.url);
}

function resolveUpdateMode({ isPackaged, platform, env = {}, macSigned = false }) {
  if (!isPackaged) return 'dev';
  if (platform === 'win32') {
    return env.PORTABLE_EXECUTABLE_FILE ? 'external' : 'auto';
  }
  if (platform === 'linux') {
    return env.APPIMAGE ? 'auto' : 'external';
  }
  if (platform === 'darwin') {
    return macSigned ? 'auto' : 'external';
  }
  return 'external';
}

function pickPlatformAssetKey({ platform, arch, env = {} }) {
  if (platform === 'win32') {
    return env.PORTABLE_EXECUTABLE_FILE ? 'win-x64-portable' : 'win-x64-nsis';
  }
  if (platform === 'darwin') {
    return arch === 'arm64' ? 'mac-arm64-dmg' : 'mac-x64-dmg';
  }
  if (platform === 'linux') {
    return env.APPIMAGE ? 'linux-x64-appimage' : 'linux-x64-deb';
  }
  return null;
}

function readUpdaterMeta(resourcesPath) {
  if (!resourcesPath) return { macSigned: false };
  try {
    const metaPath = path.join(resourcesPath, 'updater-meta.json');
    if (!fs.existsSync(metaPath)) return { macSigned: false };
    const raw = JSON.parse(fs.readFileSync(metaPath, 'utf8'));
    return {
      macSigned: Boolean(raw.macSigned),
      buildTarget: raw.buildTarget || null,
    };
  } catch (_) {
    return { macSigned: false };
  }
}

function parseLatestReleaseManifest(raw) {
  if (!raw || typeof raw !== 'object') {
    throw new Error('latest-release.json 格式无效');
  }
  if (raw.schemaVersion !== 1) {
    throw new Error(`不支持的 latest-release.json schemaVersion: ${raw.schemaVersion}`);
  }
  const version = normalizeSemver(raw.version);
  if (!version) {
    throw new Error(`latest-release.json 版本号无效: ${raw.version}`);
  }
  const notesUrl = validateSafeUrl(raw.notesUrl);
  const assets = {};
  if (raw.assets && typeof raw.assets === 'object') {
    for (const [k, v] of Object.entries(raw.assets)) {
      if (v && typeof v.file === 'string' && v.file && typeof v.url === 'string') {
        validateSafeUrl(v.url);
        assets[k] = { file: path.basename(v.file), url: v.url };
      }
    }
  }
  return {
    schemaVersion: 1,
    version,
    releaseDate: typeof raw.releaseDate === 'string' ? raw.releaseDate : '',
    notesUrl,
    releaseNotes: typeof raw.releaseNotes === 'string' ? raw.releaseNotes : '',
    assets,
  };
}

function parseFirmwareManifest(raw) {
  if (!raw || typeof raw !== 'object') {
    throw new Error('固件清单格式无效');
  }
  if (raw.schemaVersion !== 1) {
    throw new Error(`不支持的固件清单 schemaVersion: ${raw.schemaVersion}`);
  }
  const version = normalizeSemver(raw.version);
  const minHostVersion = normalizeSemver(raw.minHostVersion);
  const minBootloaderVersion = normalizeSemver(raw.minBootloaderVersion);
  if (!version || !minHostVersion || !minBootloaderVersion) {
    throw new Error('固件清单版本号字段无效');
  }
  const ota = raw.ota;
  if (!ota || typeof ota !== 'object') {
    throw new Error('固件清单缺少 ota 字段');
  }
  if (typeof ota.file !== 'string' || !ota.file.trim()) {
    throw new Error('固件清单 ota.file 无效');
  }
  if (!Number.isInteger(ota.size) || ota.size <= 0 || ota.size > proto.APP_MAX_SIZE) {
    throw new Error(`固件清单 ota.size (${ota.size}) 超出 1 ~ ${proto.APP_MAX_SIZE} B 范围`);
  }
  if (!HEX32_RE.test(String(ota.crc32 || ''))) {
    throw new Error(`固件清单 ota.crc32 无效: ${ota.crc32}`);
  }
  if (!SHA256_RE.test(String(ota.sha256 || ''))) {
    throw new Error(`固件清单 ota.sha256 无效: ${ota.sha256}`);
  }
  const otaUrl = validateSafeUrl(ota.url);
  const notesUrl = validateSafeUrl(raw.notesUrl);
  return {
    schemaVersion: 1,
    version,
    versionU32: typeof raw.versionU32 === 'string' ? raw.versionU32.toUpperCase() : '',
    releaseDate: typeof raw.releaseDate === 'string' ? raw.releaseDate : '',
    minHostVersion,
    minBootloaderVersion,
    notesUrl,
    changelog: typeof raw.changelog === 'string' ? raw.changelog : '',
    ota: {
      file: path.basename(ota.file),
      size: ota.size,
      maxSize: proto.APP_MAX_SIZE,
      crc32: ota.crc32.toUpperCase().replace(/^0X/, '0x'),
      sha256: ota.sha256.toLowerCase(),
      url: otaUrl,
    },
    full: raw.full && typeof raw.full === 'object' ? raw.full : null,
  };
}

function evaluateFirmwareUpdate(deviceInfo, manifest, hostVersion) {
  const latestVersion = manifest.version;
  const currentVersion = deviceInfo && deviceInfo.fwVersion ? normalizeSemver(deviceInfo.fwVersion) : null;
  const blVersion = deviceInfo && deviceInfo.blVersion ? normalizeSemver(deviceInfo.blVersion) : null;
  const hostVer = normalizeSemver(hostVersion);

  const hostCompatible = hostVer ? compareSemver(hostVer, manifest.minHostVersion) >= 0 : true;
  const bootloaderCompatible = blVersion
    ? compareSemver(blVersion, manifest.minBootloaderVersion) >= 0
    : true;

  if (!currentVersion) {
    return {
      state: 'unknown-device',
      updateAvailable: false,
      bootloaderCompatible: true,
      hostCompatible,
      canOta: false,
      currentVersion: null,
      latestVersion,
      blVersion,
      minBootloaderVersion: manifest.minBootloaderVersion,
      minHostVersion: manifest.minHostVersion,
      reason: '连接设备后可自动对比当前固件版本',
    };
  }

  const cmp = compareSemver(latestVersion, currentVersion);
  if (cmp === 0) {
    return {
      state: 'up-to-date',
      updateAvailable: false,
      bootloaderCompatible,
      hostCompatible,
      canOta: false,
      currentVersion,
      latestVersion,
      blVersion,
      minBootloaderVersion: manifest.minBootloaderVersion,
      minHostVersion: manifest.minHostVersion,
      reason: '设备固件已是最新版本',
    };
  }
  if (cmp < 0) {
    return {
      state: 'ahead',
      updateAvailable: false,
      bootloaderCompatible,
      hostCompatible,
      canOta: false,
      currentVersion,
      latestVersion,
      blVersion,
      minBootloaderVersion: manifest.minBootloaderVersion,
      minHostVersion: manifest.minHostVersion,
      reason: `设备固件 (v${currentVersion}) 高于当前发布版 (v${latestVersion})`,
    };
  }

  const reasons = [];
  if (!bootloaderCompatible) {
    reasons.push(`Bootloader 版本过低 (当前 v${blVersion}，要求 >= v${manifest.minBootloaderVersion})，请使用 ST-Link 刷写 full.bin`);
  }
  if (!hostCompatible) {
    reasons.push(`上位机版本过低 (当前 v${hostVer}，要求 >= v${manifest.minHostVersion})，请先升级上位机`);
  }

  const compatible = bootloaderCompatible && hostCompatible;
  return {
    state: compatible ? 'update-available' : 'incompatible',
    updateAvailable: true,
    bootloaderCompatible,
    hostCompatible,
    canOta: compatible,
    currentVersion,
    latestVersion,
    blVersion,
    minBootloaderVersion: manifest.minBootloaderVersion,
    minHostVersion: manifest.minHostVersion,
    reason: compatible ? `发现新固件 v${latestVersion}` : reasons.join('；'),
  };
}

function verifyFirmwareBuffer(buf, otaMeta) {
  if (!Buffer.isBuffer(buf)) {
    throw new Error('固件数据不是有效的 Buffer');
  }
  if (buf.length <= 0 || buf.length > proto.APP_MAX_SIZE) {
    throw new Error(`固件大小无效 (${buf.length} B)，必须在 1 ~ ${proto.APP_MAX_SIZE} B 之间`);
  }
  if (buf.length !== otaMeta.size) {
    throw new Error(`固件大小不匹配: 期望 ${otaMeta.size} B，实际 ${buf.length} B`);
  }
  const sha256 = crypto.createHash('sha256').update(buf).digest('hex');
  if (sha256 !== otaMeta.sha256.toLowerCase()) {
    throw new Error(`SHA256 校验失败: 期望 ${otaMeta.sha256.toLowerCase()}，实际 ${sha256}`);
  }
  const crc = proto.crc32(buf);
  const crcHex = `0x${crc.toString(16).toUpperCase().padStart(8, '0')}`;
  const expectedCrc = `0x${String(otaMeta.crc32).replace(/^0x/i, '').toUpperCase().padStart(8, '0')}`;
  if (crcHex !== expectedCrc) {
    throw new Error(`CRC32 校验失败: 期望 ${expectedCrc}，实际 ${crcHex}`);
  }
  return { size: buf.length, sha256, crc32: crc, crc32Hex: crcHex };
}

module.exports = {
  DEFAULT_REPO,
  DEFAULT_RELEASE_BASE,
  parseSemver,
  normalizeSemver,
  compareSemver,
  validateSafeUrl,
  getDownloadBaseUrl,
  resolveAssetDownloadUrl,
  resolveUpdateMode,
  pickPlatformAssetKey,
  readUpdaterMeta,
  parseLatestReleaseManifest,
  parseFirmwareManifest,
  evaluateFirmwareUpdate,
  verifyFirmwareBuffer,
};
