#!/usr/bin/env node
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { extractChangelogSection } from '../../scripts/changelog.mjs';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT = path.resolve(__dirname, '..');

function sha256Hex(file) {
  return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

function sha512B64(file) {
  return crypto.createHash('sha512').update(fs.readFileSync(file)).digest('base64');
}

function readCargoVersion() {
  const toml = fs.readFileSync(path.join(ROOT, 'Cargo.toml'), 'utf8');
  const m = /^version\s*=\s*"([^"]+)"/m.exec(toml);
  if (!m) throw new Error('Cannot read version from Cargo.toml');
  return m[1];
}

function findMakensis() {
  const candidates = [
    'makensis',
    'C:\\Program Files (x86)\\NSIS\\makensis.exe',
    'C:\\Program Files\\NSIS\\makensis.exe',
  ];
  for (const c of candidates) {
    try {
      execFileSync(c, ['/VERSION'], { stdio: 'ignore' });
      return c;
    } catch {}
  }
  return null;
}

const args = process.argv.slice(2);
const version = args.includes('--version') ? args[args.indexOf('--version') + 1] : readCargoVersion();
const repo = args.includes('--repo') ? args[args.indexOf('--repo') + 1] : 'HHU-FutureFlow/FF-PowerMeter';
const prevExe = args.includes('--prev-exe') ? args[args.indexOf('--prev-exe') + 1] : null;
const prevVer = args.includes('--prev-ver') ? args[args.indexOf('--prev-ver') + 1] : null;
const skipBuild = args.includes('--skip-build');

const outDir = path.join(ROOT, 'release');
fs.mkdirSync(outDir, { recursive: true });

if (!skipBuild) {
  execFileSync('cargo', ['build', '--release', '--bin', 'ff-powermeter', '--bin', 'mkpatch'], {
    cwd: ROOT,
    stdio: 'inherit',
  });
}

const builtExe = path.join(ROOT, 'target', 'release', 'ff-powermeter.exe');
const portableName = `FF-PowerMeter-${version}-win-x64-portable.exe`;
const portablePath = path.join(outDir, portableName);
fs.copyFileSync(builtExe, portablePath);

const nsisName = `FF-PowerMeter-${version}-win-x64.exe`;
const nsisPath = path.join(outDir, nsisName);
const makensis = findMakensis();
if (!makensis) {
  throw new Error('NSIS makensis.exe not found');
}
execFileSync(
  makensis,
  [
    '/V2',
    `/DAPP_VERSION=${version}`,
    `/DEXE_PATH=${builtExe}`,
    `/DOUT_FILE=${nsisPath}`,
    `/DICON_PATH=${path.join(ROOT, 'icons', 'icon.ico')}`,
    path.join(ROOT, 'scripts', 'migrate-from-v1.2.nsi'),
  ],
  { stdio: 'inherit' },
);

const nsisStat = fs.statSync(nsisPath);
const nsisSha512 = sha512B64(nsisPath);
const latestYml = [
  `version: ${version}`,
  'files:',
  `  - url: ${nsisName}`,
  `    sha512: ${nsisSha512}`,
  `    size: ${nsisStat.size}`,
  `path: ${nsisName}`,
  `sha512: ${nsisSha512}`,
  `releaseDate: '${new Date().toISOString()}'`,
  '',
].join('\n');
fs.writeFileSync(path.join(outDir, 'latest.yml'), latestYml, 'utf8');

const tag = `v${version}`;
const baseUrl = `https://github.com/${repo}/releases/download/${tag}`;
const patches = {};
if (prevExe && prevVer && fs.existsSync(prevExe)) {
  const patchName = `FF-PowerMeter-${prevVer}-to-${version}.patch`;
  const patchPath = path.join(outDir, patchName);
  const mkpatch = path.join(ROOT, 'target', 'release', 'mkpatch.exe');
  execFileSync(mkpatch, [prevExe, builtExe, patchPath], { stdio: 'inherit' });
  patches[prevVer] = {
    file: patchName,
    size: fs.statSync(patchPath).size,
    sha256: sha256Hex(patchPath),
    url: `${baseUrl}/${patchName}`,
  };
}

const changelogPath = path.resolve(ROOT, '..', 'CHANGELOG.md');
const releaseNotes = fs.existsSync(changelogPath)
  ? extractChangelogSection(fs.readFileSync(changelogPath, 'utf8'), version)
  : '';

const portableStat = fs.statSync(portablePath);
const hostManifest = {
  schemaVersion: 1,
  releaseDate: new Date().toISOString().slice(0, 10),
  notesUrl: `https://github.com/${repo}/releases/tag/${tag}`,
  releaseNotes,
  shell: {
    version,
    file: portableName,
    size: portableStat.size,
    sha256: sha256Hex(portablePath),
    url: `${baseUrl}/${portableName}`,
    patches,
  },
};
fs.writeFileSync(path.join(outDir, 'host-manifest.json'), `${JSON.stringify(hostManifest, null, 2)}\n`, 'utf8');

console.log(`[RELEASE OK] version=${version}`);
console.log(`  portable: ${portableName} (${portableStat.size} B)`);
console.log(`  nsis:     ${nsisName} (${nsisStat.size} B)`);
console.log(`  latest.yml + host-manifest.json written to ${outDir}`);
