import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const pkg = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8'));
const t0 = Date.now();

execFileSync('pnpm', ['build'], { cwd: root, stdio: 'inherit', shell: true });
execFileSync('node', ['scripts/pack-ui.mjs'], { cwd: root, stdio: 'inherit' });
execFileSync('pnpm', ['tauri', 'build', '--no-bundle'], { cwd: root, stdio: 'inherit', shell: true });

const exeSrc = path.join(root, 'src-tauri', 'target', 'release', 'ff-powermeter.exe');
const outDir = path.join(root, 'release');
fs.mkdirSync(outDir, { recursive: true });
const exeName = `FF-PowerMeter-${pkg.version}-win-x64.exe`;
const exeDst = path.join(outDir, exeName);
fs.copyFileSync(exeSrc, exeDst);

const exeBuf = fs.readFileSync(exeDst);
const sha256 = crypto.createHash('sha256').update(exeBuf).digest('hex');
const uiMeta = JSON.parse(fs.readFileSync(path.join(outDir, 'ui-bundle.json'), 'utf8'));
const repo = 'HHU-FutureFlow/FF-PowerMeter';
const tag = `v${pkg.version}`;
const baseUrl = `https://github.com/${repo}/releases/download/${tag}`;

const manifest = {
  schemaVersion: 1,
  version: pkg.version,
  releaseDate: new Date().toISOString().slice(0, 10),
  notesUrl: `https://github.com/${repo}/releases/tag/${tag}`,
  releaseNotes: '',
  ui: { ...uiMeta, url: `${baseUrl}/${uiMeta.file}` },
  shell: {
    version: pkg.version,
    file: exeName,
    size: exeBuf.length,
    sha256,
    url: `${baseUrl}/${exeName}`,
    patches: {},
  },
};

fs.writeFileSync(path.join(outDir, 'host-manifest.json'), `${JSON.stringify(manifest, null, 2)}\n`);
const dt = ((Date.now() - t0) / 1000).toFixed(1);
console.log(`[RELEASE] ${exeName} -> ${(exeBuf.length / (1024 * 1024)).toFixed(2)} MB | built in ${dt}s`);
