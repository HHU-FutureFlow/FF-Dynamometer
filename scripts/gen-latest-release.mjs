#!/usr/bin/env node
/**
 * Generate latest-release.json describing packaged host-app installers so
 * non-auto-updating installs (unsigned macOS, Windows portable, Linux .deb)
 * and custom flat mirrors can check for updates without hitting GitHub API limits.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { extractChangelogSection } from './changelog.mjs';

const __filename = fileURLToPath(import.meta.url);

const ASSET_MATCHERS = [
  { key: 'win-x64-portable', re: /-win-x64-portable\.exe$/i },
  { key: 'win-x64-nsis', re: /-win-x64\.exe$/i },
  { key: 'mac-arm64-dmg', re: /-mac-arm64\.dmg$/i },
  { key: 'mac-x64-dmg', re: /-mac-x64\.dmg$/i },
  { key: 'linux-x64-appimage', re: /-linux-x64\.AppImage$/i },
  { key: 'linux-x64-deb', re: /-linux-x64\.deb$/i },
];

export function buildLatestReleaseManifest({
  version,
  repo = 'HHU-FutureFlow/FF-Dynamometer',
  files = [],
  releaseDate = new Date().toISOString().slice(0, 10),
  releaseNotes = '',
}) {
  const cleanVer = String(version ?? '').trim().replace(/^v/i, '');
  const tag = `v${cleanVer}`;
  const baseUrl = `https://github.com/${repo}/releases/download/${tag}`;
  const assets = {};

  for (const fileName of files) {
    const base = path.basename(fileName);
    for (const m of ASSET_MATCHERS) {
      if (m.re.test(base) && !assets[m.key]) {
        assets[m.key] = {
          file: base,
          url: `${baseUrl}/${base}`,
        };
      }
    }
  }

  return {
    schemaVersion: 1,
    version: cleanVer,
    releaseDate,
    notesUrl: `https://github.com/${repo}/releases/tag/${tag}`,
    releaseNotes: String(releaseNotes ?? '').trim(),
    assets,
  };
}

function runCli(argv) {
  const args = {};
  for (let i = 0; i < argv.length; i++) {
    const key = argv[i];
    if (key.startsWith('--') && i + 1 < argv.length && !argv[i + 1].startsWith('--')) {
      args[key.slice(2)] = argv[++i];
    }
  }
  if (!args.version || !args.dir || !args.out) {
    console.error('Usage: node scripts/gen-latest-release.mjs --version <X.Y.Z> --dir <dist-dir> --out <latest-release.json> [--repo owner/name] [--changelog CHANGELOG.md]');
    process.exit(1);
  }
  const files = fs.readdirSync(args.dir).filter((name) => {
    const full = path.join(args.dir, name);
    return fs.statSync(full).isFile();
  });
  let releaseNotes = '';
  if (args.changelog && fs.existsSync(args.changelog)) {
    releaseNotes = extractChangelogSection(fs.readFileSync(args.changelog, 'utf8'), args.version);
  }
  const manifest = buildLatestReleaseManifest({
    version: args.version,
    repo: args.repo || 'HHU-FutureFlow/FF-Dynamometer',
    files,
    releaseNotes,
  });
  fs.mkdirSync(path.dirname(path.resolve(args.out)), { recursive: true });
  fs.writeFileSync(args.out, `${JSON.stringify(manifest, null, 2)}\n`, 'utf8');
  console.log(`[LATEST-RELEASE OK] ${args.out} (${Object.keys(manifest.assets).length} platform assets)`);
}

if (process.argv[1] && path.resolve(process.argv[1]) === __filename) {
  try {
    runCli(process.argv.slice(2));
  } catch (err) {
    console.error(`[ERROR] ${err.message}`);
    process.exit(1);
  }
}
