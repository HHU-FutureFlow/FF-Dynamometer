import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {
  parseSemver,
  semverToU32Hex,
  u32HexToSemver,
  checkVersions,
  bumpVersion,
} from './version.mjs';
import { extractChangelogSection, buildReleaseBody } from './changelog.mjs';
import { buildLatestReleaseManifest } from './gen-latest-release.mjs';
import { mergeLatestMacYmls } from './merge-mac-yml.mjs';

function makeTempRepo(version = '1.1.0', fwHex = '0x00010100') {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ff-ver-test-'));
  fs.mkdirSync(path.join(dir, 'host-app'), { recursive: true });
  fs.mkdirSync(path.join(dir, 'firmware', 'Common', 'Inc'), { recursive: true });

  fs.writeFileSync(
    path.join(dir, 'host-app', 'package.json'),
    `${JSON.stringify({ name: 'ff-dynamometer-host', version }, null, 2)}\n`,
    'utf8'
  );
  fs.writeFileSync(
    path.join(dir, 'host-app', 'package-lock.json'),
    `${JSON.stringify({ name: 'ff-dynamometer-host', version, packages: { '': { version } } }, null, 2)}\n`,
    'utf8'
  );
  fs.writeFileSync(
    path.join(dir, 'firmware', 'Common', 'Inc', 'fw_layout.h'),
    `#define FW_VERSION_U32  ${fwHex}UL /* v${version} */\n#define BL_VERSION_U16  0x0100U\n`,
    'utf8'
  );
  fs.writeFileSync(
    path.join(dir, 'release.config.json'),
    `${JSON.stringify({ minHostVersion: '1.1.0', minBootloaderVersion: '1.0.0' }, null, 2)}\n`,
    'utf8'
  );
  return dir;
}

test('parseSemver and U32 conversion', () => {
  assert.deepEqual(parseSemver('1.2.3'), { major: 1, minor: 2, patch: 3, text: '1.2.3' });
  assert.equal(parseSemver('v1.2.3'), null);
  assert.equal(parseSemver('1.2.3-rc.1'), null);
  assert.equal(parseSemver('256.0.0'), null);
  assert.equal(semverToU32Hex('1.2.3'), '0x00010203');
  assert.equal(u32HexToSemver('0x00010203'), '1.2.3');
  assert.equal(semverToU32Hex('255.10.20'), '0x00FF0A14');
});

test('checkVersions passes when aligned and matching tag', () => {
  const dir = makeTempRepo('1.1.0', '0x00010100');
  try {
    const res = checkVersions({ rootDir: dir, tag: 'v1.1.0' });
    assert.equal(res.ok, true);
    assert.equal(res.version, '1.1.0');
    assert.equal(res.fwHex, '0x00010100');
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('checkVersions catches mismatches and bad tags', () => {
  const dir = makeTempRepo('1.1.0', '0x00010000');
  try {
    const mismatch = checkVersions({ rootDir: dir, tag: 'v1.2.0' });
    assert.equal(mismatch.ok, false);
    assert.ok(mismatch.errors.some((e) => e.includes('FW_VERSION_U32')));
    assert.ok(mismatch.errors.some((e) => e.includes('Tag')));

    const preTag = checkVersions({ rootDir: dir, tag: 'v1.1.0-beta.1' });
    assert.equal(preTag.ok, false);
    assert.ok(preTag.errors.some((e) => e.includes('strictly match')));
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('bumpVersion updates all version files and respects dryRun', () => {
  const dir = makeTempRepo('1.1.0', '0x00010100');
  try {
    bumpVersion('1.2.5', { rootDir: dir, dryRun: true });
    assert.equal(checkVersions({ rootDir: dir }).version, '1.1.0');

    const res = bumpVersion('1.2.5', { rootDir: dir });
    assert.equal(res.previousVersion, '1.1.0');
    assert.equal(res.version, '1.2.5');
    assert.equal(res.fwHex, '0x00010205');

    const checked = checkVersions({ rootDir: dir, tag: 'v1.2.5' });
    assert.equal(checked.ok, true);

    assert.throws(() => bumpVersion('1.256.0', { rootDir: dir }), /Invalid version/);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('extractChangelogSection and buildReleaseBody include notes and SHA256', () => {
  const changelog = `# Changelog

## [Unreleased]

- Pending item

## [1.2.0] - 2026-12-21

### Added
- OTA auto update

### Fixed
- Minor UI bug

## [1.1.0] - 2026-12-08

- Initial release

[1.2.0]: https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/tag/v1.2.0
`;
  const section = extractChangelogSection(changelog, 'v1.2.0');
  assert.match(section, /OTA auto update/);
  assert.doesNotMatch(section, /Initial release/);
  assert.doesNotMatch(section, /Pending item/);

  const body = buildReleaseBody({
    version: '1.2.0',
    changelogSection: section,
    sha256Sums: 'abc123  FF-dynamometer-ota.bin\ndef456  FF-Dynamometer-1.2.0-win-x64.exe',
    fwManifest: {
      version: '1.2.0',
      versionU32: '0x00010200',
      minHostVersion: '1.1.0',
      minBootloaderVersion: '1.0.0',
      ota: { file: 'FF-dynamometer-ota.bin', size: 52224, maxSize: 61440, crc32: '0xAABBCCDD' },
      full: { file: 'FF-dynamometer-full.bin', size: 56320 },
    },
  });
  assert.match(body, /## 更新内容 \(v1\.2\.0\)/);
  assert.match(body, /OTA auto update/);
  assert.match(body, /## SHA256 校验值/);
  assert.match(body, /abc123  FF-dynamometer-ota\.bin/);
  assert.match(body, /0xAABBCCDD/);
});

test('buildLatestReleaseManifest maps all target platform assets', () => {
  const manifest = buildLatestReleaseManifest({
    version: '1.2.0',
    files: [
      'FF-Dynamometer-1.2.0-win-x64.exe',
      'FF-Dynamometer-1.2.0-win-x64-portable.exe',
      'FF-Dynamometer-1.2.0-mac-arm64.dmg',
      'FF-Dynamometer-1.2.0-mac-x64.dmg',
      'FF-Dynamometer-1.2.0-linux-x64.AppImage',
      'FF-Dynamometer-1.2.0-linux-x64.deb',
      'latest.yml',
    ],
    releaseDate: '2026-12-21',
    releaseNotes: 'Test notes',
  });
  assert.equal(manifest.version, '1.2.0');
  assert.equal(Object.keys(manifest.assets).length, 6);
  assert.equal(
    manifest.assets['win-x64-portable'].file,
    'FF-Dynamometer-1.2.0-win-x64-portable.exe'
  );
  assert.equal(
    manifest.assets['win-x64-nsis'].file,
    'FF-Dynamometer-1.2.0-win-x64.exe'
  );
  assert.equal(manifest.assets['mac-arm64-dmg'].file, 'FF-Dynamometer-1.2.0-mac-arm64.dmg');
  assert.equal(manifest.assets['linux-x64-appimage'].file, 'FF-Dynamometer-1.2.0-linux-x64.AppImage');
});

test('mergeLatestMacYmls combines arm64 and x64 entries without duplicates', () => {
  const arm = `version: 1.2.0
files:
  - url: FF-Dynamometer-1.2.0-mac-arm64.zip
    sha512: AAAA==
    size: 100
path: FF-Dynamometer-1.2.0-mac-arm64.zip
sha512: AAAA==
releaseDate: '2026-12-21T10:00:00.000Z'
`;
  const x64 = `version: 1.2.0
files:
  - url: FF-Dynamometer-1.2.0-mac-x64.zip
    sha512: BBBB==
    size: 120
  - url: FF-Dynamometer-1.2.0-mac-arm64.zip
    sha512: AAAA==
    size: 100
path: FF-Dynamometer-1.2.0-mac-x64.zip
sha512: BBBB==
releaseDate: '2026-12-21T10:05:00.000Z'
`;
  const merged = mergeLatestMacYmls([arm, x64]);
  assert.match(merged, /version: 1\.2\.0/);
  assert.equal((merged.match(/mac-arm64\.zip/g) || []).length, 2); // 1 in files + 1 in path
  assert.match(merged, /mac-x64\.zip/);
  assert.match(merged, /sha512: BBBB==/);
});
