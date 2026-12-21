'use strict';

const assert = require('assert');
const crypto = require('crypto');
const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');
const proto = require('../electron/protocol');
const {
  compareSemver,
  validateSafeUrl,
  resolveAssetDownloadUrl,
  resolveUpdateMode,
  pickPlatformAssetKey,
  parseLatestReleaseManifest,
  parseFirmwareManifest,
  evaluateFirmwareUpdate,
  verifyFirmwareBuffer,
} = require('../electron/update-utils');
const { checkFirmwareUpdate, downloadAndVerifyFirmware } = require('../electron/fw-update-service');
const { loadSettings, saveSettings } = require('../electron/app-updater');

let passed = 0;
function check(cond, msg) {
  assert.ok(cond, msg);
  passed++;
}

function makeFakeFw(size = 512) {
  const buf = Buffer.alloc(size);
  for (let i = 0; i < buf.length; i++) buf[i] = (i * 53 + 7) & 0xFF;
  const sha256 = crypto.createHash('sha256').update(buf).digest('hex');
  const crc32 = `0x${proto.crc32(buf).toString(16).toUpperCase().padStart(8, '0')}`;
  return { buf, sha256, crc32 };
}

function makeManifest(fw, overrides = {}) {
  return {
    schemaVersion: 1,
    version: '1.2.0',
    versionU32: '0x00010200',
    releaseDate: '2026-12-21',
    minHostVersion: '1.1.0',
    minBootloaderVersion: '1.0.0',
    notesUrl: 'https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/tag/v1.2.0',
    changelog: 'New features',
    ota: {
      file: 'FF-dynamometer-ota.bin',
      size: fw.buf.length,
      maxSize: proto.APP_MAX_SIZE,
      crc32: fw.crc32,
      sha256: fw.sha256,
      url: 'https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/download/v1.2.0/FF-dynamometer-ota.bin',
    },
    ...overrides,
  };
}

async function runHttpFixtureTest() {
  const fw = makeFakeFw(1024);
  const badCrcFw = Buffer.from(fw.buf);
  badCrcFw[0] ^= 0xFF;
  const bigBuf = Buffer.alloc(proto.APP_MAX_SIZE + 128, 0xAA);
  let server;
  let port;
  let mode = 'ok';

  await new Promise((resolve) => {
    server = http.createServer((req, res) => {
      if (req.url === '/firmware-manifest.json') {
        const manifest = makeManifest(fw, {
          ota: {
            file: 'FF-dynamometer-ota.bin',
            size: fw.buf.length,
            maxSize: proto.APP_MAX_SIZE,
            crc32: fw.crc32,
            sha256: fw.sha256,
            url: `https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/download/v1.2.0/FF-dynamometer-ota.bin`,
          },
        });
        res.writeHead(200, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify(manifest));
        return;
      }
      if (req.url === '/FF-dynamometer-ota.bin') {
        if (mode === 'ok') {
          res.writeHead(200, { 'Content-Length': String(fw.buf.length) });
          res.end(fw.buf);
        } else if (mode === 'corrupt') {
          res.writeHead(200, { 'Content-Length': String(badCrcFw.length) });
          res.end(badCrcFw);
        } else if (mode === 'oversize') {
          res.writeHead(200, { 'Content-Length': String(bigBuf.length) });
          res.end(bigBuf);
        }
        return;
      }
      res.writeHead(404);
      res.end('not found');
    });
    server.listen(0, '127.0.0.1', () => {
      port = server.address().port;
      resolve();
    });
  });

  const mirrorBase = `http://127.0.0.1:${port}`;
  const cacheDir = fs.mkdtempSync(path.join(os.tmpdir(), 'ff-fw-cache-'));
  try {
    // checkFirmwareUpdate uses mirrorBase instead of GitHub
    const chk = await checkFirmwareUpdate({
      deviceInfo: { fwVersion: 'v1.1.0', blVersion: 'v1.0' },
      hostVersion: '1.1.0',
      updateBaseUrl: mirrorBase,
    });
    check(chk.manifestUrl === `${mirrorBase}/firmware-manifest.json`, 'manifestUrl uses custom mirror');
    check(chk.evaluation.canOta === true && chk.evaluation.state === 'update-available', 'update available over HTTP mirror');

    // downloadAndVerifyFirmware rewrites ota URL to mirrorBase and verifies hashes
    const progressEvents = [];
    const dl = await downloadAndVerifyFirmware({
      manifest: chk.manifest,
      cacheDir,
      updateBaseUrl: mirrorBase,
      onProgress: (p) => progressEvents.push(p),
    });
    check(dl.sourceUrl === `${mirrorBase}/FF-dynamometer-ota.bin`, 'firmware download rewrites to mirrorBase');
    check(dl.size === fw.buf.length && dl.crc32Hex === fw.crc32 && dl.sha256 === fw.sha256, 'downloaded firmware verified');
    check(fs.existsSync(dl.filePath), 'cached firmware file exists');
    check(progressEvents.length >= 1, 'download emitted progress events');

    // Corrupt firmware is rejected
    mode = 'corrupt';
    await assert.rejects(
      () => downloadAndVerifyFirmware({ manifest: chk.manifest, cacheDir, updateBaseUrl: mirrorBase }),
      /SHA256 校验失败/
    );
    passed++;

    // Oversized firmware is rejected
    mode = 'oversize';
    await assert.rejects(
      () => downloadAndVerifyFirmware({ manifest: chk.manifest, cacheDir, updateBaseUrl: mirrorBase }),
      /超过上限/
    );
    passed++;
  } finally {
    await new Promise((resolve) => server.close(resolve));
    fs.rmSync(cacheDir, { recursive: true, force: true });
  }
}

async function main() {
  // 1. Semver comparison (including 2-part bootloader version v1.0)
  check(compareSemver('v1.2.0', 'v1.1.9') === 1, '1.2.0 > 1.1.9');
  check(compareSemver('1.0', 'v1.0.0') === 0, '1.0 == 1.0.0');
  check(compareSemver('v1.0.1', '1.1.0') === -1, '1.0.1 < 1.1.0');

  // 2. URL safety & mirror rewriting
  check(validateSafeUrl('', { allowEmpty: true }) === '', 'empty URL allowed when allowEmpty');
  check(validateSafeUrl('https://example.com/mirror/') === 'https://example.com/mirror', 'strips trailing slash');
  check(validateSafeUrl('http://localhost:8080/dl') === 'http://localhost:8080/dl', 'allows localhost http');
  assert.throws(() => validateSafeUrl('http://insecure.example.com'), /https/);
  passed++;
  assert.throws(() => validateSafeUrl('javascript:alert(1)'), /https/);
  passed++;

  const asset = { file: 'FF-dynamometer-ota.bin', url: 'https://github.com/org/repo/releases/download/v1.2.0/FF-dynamometer-ota.bin' };
  check(resolveAssetDownloadUrl(asset, '') === asset.url, 'default URL kept verbatim');
  check(
    resolveAssetDownloadUrl(asset, 'https://mirror.example.com/ff/') === 'https://mirror.example.com/ff/FF-dynamometer-ota.bin',
    'mirror URL uses flat filename layout'
  );

  // 3. Update mode detection across OS/signing states
  check(resolveUpdateMode({ isPackaged: false, platform: 'win32' }) === 'dev', 'unpackaged is dev');
  check(resolveUpdateMode({ isPackaged: true, platform: 'win32', env: {} }) === 'auto', 'win NSIS is auto');
  check(resolveUpdateMode({ isPackaged: true, platform: 'win32', env: { PORTABLE_EXECUTABLE_FILE: 'x.exe' } }) === 'external', 'win portable is external');
  check(resolveUpdateMode({ isPackaged: true, platform: 'linux', env: { APPIMAGE: '/a.AppImage' } }) === 'auto', 'linux AppImage is auto');
  check(resolveUpdateMode({ isPackaged: true, platform: 'linux', env: {} }) === 'external', 'linux deb is external');
  check(resolveUpdateMode({ isPackaged: true, platform: 'darwin', macSigned: false }) === 'external', 'unsigned macOS is external');
  check(resolveUpdateMode({ isPackaged: true, platform: 'darwin', macSigned: true }) === 'auto', 'signed macOS is auto');
  check(pickPlatformAssetKey({ platform: 'darwin', arch: 'arm64' }) === 'mac-arm64-dmg', 'mac arm64 asset key');
  check(pickPlatformAssetKey({ platform: 'darwin', arch: 'x64' }) === 'mac-x64-dmg', 'mac x64 asset key');

  // 4. Firmware manifest parsing & evaluation
  const fw = makeFakeFw(2048);
  const manifest = parseFirmwareManifest(makeManifest(fw));
  check(manifest.version === '1.2.0' && manifest.ota.size === 2048, 'parseFirmwareManifest valid');

  const upToDate = evaluateFirmwareUpdate({ fwVersion: 'v1.2.0', blVersion: 'v1.0' }, manifest, '1.2.0');
  check(upToDate.state === 'up-to-date' && !upToDate.updateAvailable, 'up-to-date evaluation');

  const ahead = evaluateFirmwareUpdate({ fwVersion: 'v1.3.0', blVersion: 'v1.0' }, manifest, '1.2.0');
  check(ahead.state === 'ahead' && !ahead.updateAvailable, 'ahead evaluation');

  const oldBlManifest = parseFirmwareManifest(makeManifest(fw, { minBootloaderVersion: '2.0.0' }));
  const badBl = evaluateFirmwareUpdate({ fwVersion: 'v1.1.0', blVersion: 'v1.0' }, oldBlManifest, '1.2.0');
  check(badBl.state === 'incompatible' && !badBl.bootloaderCompatible && !badBl.canOta, 'incompatible bootloader flagged');

  const newHostManifest = parseFirmwareManifest(makeManifest(fw, { minHostVersion: '2.0.0' }));
  const badHost = evaluateFirmwareUpdate({ fwVersion: 'v1.1.0', blVersion: 'v1.0' }, newHostManifest, '1.1.0');
  check(badHost.state === 'incompatible' && !badHost.hostCompatible && !badHost.canOta, 'host too old flagged');

  // 5. Buffer verification checks
  const okVer = verifyFirmwareBuffer(fw.buf, manifest.ota);
  check(okVer.size === 2048 && okVer.crc32Hex === fw.crc32, 'verifyFirmwareBuffer passes valid buffer');
  assert.throws(() => verifyFirmwareBuffer(fw.buf.subarray(0, 100), manifest.ota), /大小不匹配/);
  passed++;
  assert.throws(() => verifyFirmwareBuffer(Buffer.alloc(proto.APP_MAX_SIZE + 1), manifest.ota), /大小无效/);
  passed++;
  const badSha = { ...manifest.ota, sha256: '0'.repeat(64) };
  assert.throws(() => verifyFirmwareBuffer(fw.buf, badSha), /SHA256 校验失败/);
  passed++;
  const badCrc = { ...manifest.ota, crc32: '0xDEADBEEF' };
  assert.throws(() => verifyFirmwareBuffer(fw.buf, badCrc), /CRC32 校验失败/);
  passed++;

  // 6. latest-release.json validation
  const lr = parseLatestReleaseManifest({
    schemaVersion: 1,
    version: '1.2.0',
    notesUrl: 'https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/tag/v1.2.0',
    releaseNotes: 'Notes',
    assets: {
      'mac-arm64-dmg': {
        file: 'FF-Dynamometer-1.2.0-mac-arm64.dmg',
        url: 'https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/download/v1.2.0/FF-Dynamometer-1.2.0-mac-arm64.dmg',
      },
    },
  });
  check(lr.assets['mac-arm64-dmg'].file === 'FF-Dynamometer-1.2.0-mac-arm64.dmg', 'parseLatestReleaseManifest asset');

  // 7. Settings persistence
  const tmpCfg = fs.mkdtempSync(path.join(os.tmpdir(), 'ff-settings-'));
  try {
    const def = loadSettings(tmpCfg);
    check(def.autoCheckUpdates === true && def.updateBaseUrl === '', 'default settings');
    const saved = saveSettings(tmpCfg, { autoCheckUpdates: false, updateBaseUrl: 'https://mirror.example.com/ff/' });
    check(saved.autoCheckUpdates === false && saved.updateBaseUrl === 'https://mirror.example.com/ff', 'saved settings normalized');
    const reloaded = loadSettings(tmpCfg);
    check(reloaded.autoCheckUpdates === false && reloaded.updateBaseUrl === 'https://mirror.example.com/ff', 'reloaded settings match');
  } finally {
    fs.rmSync(tmpCfg, { recursive: true, force: true });
  }

  // 8. End-to-end local HTTP mirror fixture
  await runHttpFixtureTest();

  console.log(`[PASS] host-app update tests (${passed} assertions)`);
}

main().catch((err) => {
  console.error('[FAIL]', err);
  process.exit(1);
});
