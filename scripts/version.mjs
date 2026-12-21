#!/usr/bin/env node
/**
 * Unified version checker & bumper for FF-Dynamometer.
 *
 * Syncs:
 *   - host-app/package.json         ("version")
 *   - host-app/package-lock.json    ("version" and packages[""].version)
 *   - firmware/Common/Inc/fw_layout.h (FW_VERSION_U32)
 * Validates:
 *   - release.config.json           (minHostVersion, minBootloaderVersion)
 *   - optional --tag vX.Y.Z
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
export const REPO_ROOT = path.resolve(__dirname, '..');

const SEMVER_RE = /^(\d+)\.(\d+)\.(\d+)$/;
const TAG_RE = /^v(\d+)\.(\d+)\.(\d+)$/;
const FW_VER_RE = /(#define\s+FW_VERSION_U32\s+)(0x[0-9A-Fa-f]{8})UL(\s*\/\*\s*v[^*]*\*\/)?/;

export function parseSemver(input) {
  const raw = String(input ?? '').trim();
  const m = SEMVER_RE.exec(raw);
  if (!m) return null;
  const major = Number(m[1]);
  const minor = Number(m[2]);
  const patch = Number(m[3]);
  if (
    !Number.isInteger(major) || major < 0 || major > 255 ||
    !Number.isInteger(minor) || minor < 0 || minor > 255 ||
    !Number.isInteger(patch) || patch < 0 || patch > 255
  ) {
    return null;
  }
  return { major, minor, patch, text: `${major}.${minor}.${patch}` };
}

export function semverToU32Hex(version) {
  const parsed = parseSemver(version);
  if (!parsed) {
    throw new Error(`Invalid firmware semver "${version}" (expected MAJOR.MINOR.PATCH, each 0..255)`);
  }
  const u32 = ((parsed.major << 16) | (parsed.minor << 8) | parsed.patch) >>> 0;
  return `0x${u32.toString(16).toUpperCase().padStart(8, '0')}`;
}

export function u32HexToSemver(hexStr) {
  const val = Number.parseInt(String(hexStr), 16) >>> 0;
  const major = (val >>> 16) & 0xff;
  const minor = (val >>> 8) & 0xff;
  const patch = val & 0xff;
  return `${major}.${minor}.${patch}`;
}

function readRepoPaths(rootDir) {
  return {
    pkgPath: path.join(rootDir, 'host-app', 'package.json'),
    lockPath: path.join(rootDir, 'host-app', 'package-lock.json'),
    fwHeaderPath: path.join(rootDir, 'firmware', 'Common', 'Inc', 'fw_layout.h'),
    releaseConfigPath: path.join(rootDir, 'release.config.json'),
  };
}

export function checkVersions({ rootDir = REPO_ROOT, tag = null } = {}) {
  const { pkgPath, lockPath, fwHeaderPath, releaseConfigPath } = readRepoPaths(rootDir);
  const errors = [];

  const pkg = JSON.parse(fs.readFileSync(pkgPath, 'utf8'));
  const pkgVer = pkg.version;
  if (!parseSemver(pkgVer)) {
    errors.push(`host-app/package.json version "${pkgVer}" is not a valid 0..255 X.Y.Z semver`);
  }

  let lockVer = null;
  let lockRootPkgVer = null;
  if (fs.existsSync(lockPath)) {
    const lock = JSON.parse(fs.readFileSync(lockPath, 'utf8'));
    lockVer = lock.version;
    lockRootPkgVer = lock.packages?.['']?.version ?? null;
    if (lockVer !== pkgVer) {
      errors.push(`host-app/package-lock.json version (${lockVer}) != host-app/package.json (${pkgVer})`);
    }
    if (lockRootPkgVer !== null && lockRootPkgVer !== pkgVer) {
      errors.push(`host-app/package-lock.json packages[""].version (${lockRootPkgVer}) != host-app/package.json (${pkgVer})`);
    }
  } else {
    errors.push('Missing host-app/package-lock.json');
  }

  const fwHeader = fs.readFileSync(fwHeaderPath, 'utf8');
  const fwMatch = FW_VER_RE.exec(fwHeader);
  let fwVer = null;
  let fwHex = null;
  if (!fwMatch) {
    errors.push('Could not find FW_VERSION_U32 definition in firmware/Common/Inc/fw_layout.h');
  } else {
    fwHex = `0x${fwMatch[2].slice(2).toUpperCase()}`;
    fwVer = u32HexToSemver(fwHex);
    if (fwVer !== pkgVer) {
      errors.push(`firmware/Common/Inc/fw_layout.h FW_VERSION_U32 (${fwHex} = ${fwVer}) != host-app/package.json (${pkgVer})`);
    }
  }

  let releaseConfig = null;
  if (fs.existsSync(releaseConfigPath)) {
    releaseConfig = JSON.parse(fs.readFileSync(releaseConfigPath, 'utf8'));
    if (!parseSemver(releaseConfig.minHostVersion)) {
      errors.push(`release.config.json minHostVersion "${releaseConfig.minHostVersion}" is invalid semver`);
    }
    if (!parseSemver(releaseConfig.minBootloaderVersion)) {
      errors.push(`release.config.json minBootloaderVersion "${releaseConfig.minBootloaderVersion}" is invalid semver`);
    }
  } else {
    errors.push('Missing release.config.json');
  }

  if (tag !== null) {
    const tagMatch = TAG_RE.exec(String(tag).trim());
    if (!tagMatch) {
      errors.push(`Tag "${tag}" must strictly match vMAJOR.MINOR.PATCH`);
    } else {
      const tagVer = `${tagMatch[1]}.${tagMatch[2]}.${tagMatch[3]}`;
      if (!parseSemver(tagVer)) {
        errors.push(`Tag "${tag}" components must each be within 0..255`);
      } else if (tagVer !== pkgVer) {
        errors.push(`Tag "${tag}" (${tagVer}) != repository version (${pkgVer})`);
      }
    }
  }

  return {
    ok: errors.length === 0,
    version: pkgVer,
    fwVersion: fwVer,
    fwHex,
    lockVersion: lockVer,
    releaseConfig,
    errors,
  };
}

export function bumpVersion(newVersion, { rootDir = REPO_ROOT, dryRun = false } = {}) {
  const parsed = parseSemver(newVersion);
  if (!parsed) {
    throw new Error(`Invalid version "${newVersion}". Expected MAJOR.MINOR.PATCH with each component in 0..255.`);
  }
  const { pkgPath, lockPath, fwHeaderPath } = readRepoPaths(rootDir);
  const fwHex = semverToU32Hex(parsed.text);

  const pkgText = fs.readFileSync(pkgPath, 'utf8');
  const pkg = JSON.parse(pkgText);
  const prevVersion = pkg.version;
  pkg.version = parsed.text;
  const nextPkgText = `${JSON.stringify(pkg, null, 2)}\n`;

  const lockText = fs.readFileSync(lockPath, 'utf8');
  const lock = JSON.parse(lockText);
  lock.version = parsed.text;
  if (lock.packages && lock.packages['']) {
    lock.packages[''].version = parsed.text;
  }
  const lockEol = lockText.includes('\r\n') ? '\r\n' : '\n';
  const nextLockText = `${JSON.stringify(lock, null, 2).replace(/\n/g, lockEol)}${lockEol}`;

  const fwText = fs.readFileSync(fwHeaderPath, 'utf8');
  if (!FW_VER_RE.test(fwText)) {
    throw new Error('Could not find FW_VERSION_U32 definition in firmware/Common/Inc/fw_layout.h');
  }
  const nextFwText = fwText.replace(FW_VER_RE, `$1${fwHex}UL /* v${parsed.text} */`);

  if (!dryRun) {
    fs.writeFileSync(pkgPath, nextPkgText, 'utf8');
    fs.writeFileSync(lockPath, nextLockText, 'utf8');
    fs.writeFileSync(fwHeaderPath, nextFwText, 'utf8');
  }

  return {
    previousVersion: prevVersion,
    version: parsed.text,
    fwHex,
    dryRun,
    updatedFiles: [
      'host-app/package.json',
      'host-app/package-lock.json',
      'firmware/Common/Inc/fw_layout.h',
    ],
  };
}

function runCli(argv) {
  const cmd = argv[0];
  if (cmd === 'check') {
    let tag = null;
    for (let i = 1; i < argv.length; i++) {
      if (argv[i] === '--tag' && argv[i + 1]) {
        tag = argv[++i];
      }
    }
    const res = checkVersions({ tag });
    if (!res.ok) {
      console.error('[VERSION CHECK FAILED]');
      for (const err of res.errors) console.error(`  - ${err}`);
      process.exit(1);
    }
    console.log(
      `[VERSION OK] version=${res.version} fw=${res.fwHex} ` +
      `minHost=${res.releaseConfig.minHostVersion} minBL=${res.releaseConfig.minBootloaderVersion}` +
      (tag ? ` tag=${tag}` : '')
    );
    return;
  }

  if (cmd === 'bump') {
    const newVer = argv[1];
    const dryRun = argv.includes('--dry-run');
    if (!newVer) {
      console.error('Usage: node scripts/version.mjs bump <X.Y.Z> [--dry-run]');
      process.exit(1);
    }
    const res = bumpVersion(newVer, { dryRun });
    const mode = dryRun ? 'DRY-RUN' : 'UPDATED';
    console.log(`[VERSION ${mode}] ${res.previousVersion} -> ${res.version} (FW_VERSION_U32=${res.fwHex})`);
    for (const f of res.updatedFiles) console.log(`  - ${f}`);
    if (!dryRun) {
      console.log('\nNext steps:');
      console.log(`  1. Update CHANGELOG.md with a "## [${res.version}] - YYYY-MM-DD" section`);
      console.log(`  2. git add host-app/package.json host-app/package-lock.json firmware/Common/Inc/fw_layout.h CHANGELOG.md`);
      console.log(`  3. git commit -m "chore(release): v${res.version}"`);
      console.log(`  4. git tag -a v${res.version} -m "Release v${res.version}"`);
      console.log(`  5. git push origin main --follow-tags`);
    }
    return;
  }

  console.error('Usage: node scripts/version.mjs <check [--tag vX.Y.Z] | bump <X.Y.Z> [--dry-run]>');
  process.exit(1);
}

if (process.argv[1] && path.resolve(process.argv[1]) === __filename) {
  try {
    runCli(process.argv.slice(2));
  } catch (err) {
    console.error(`[ERROR] ${err.message}`);
    process.exit(1);
  }
}
