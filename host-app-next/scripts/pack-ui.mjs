import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const distDir = path.join(root, 'dist');
const outDir = path.join(root, 'release');
const pkg = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8'));

if (!fs.existsSync(path.join(distDir, 'index.html'))) {
  throw new Error('dist/index.html missing — run `pnpm build` first');
}

fs.mkdirSync(outDir, { recursive: true });
const zipName = `FF-PowerMeter-ui-${pkg.version}.zip`;
const zipPath = path.join(outDir, zipName);
if (fs.existsSync(zipPath)) fs.unlinkSync(zipPath);

// Use Python zipfile or PowerShell Compress-Archive for deterministic zip
const pyScript = `
import os, sys, zipfile
dist, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    for dirpath, _, filenames in os.walk(dist):
        for name in sorted(filenames):
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, dist).replace('\\\\', '/')
            zf.write(full, rel)
`;
execFileSync('python', ['-c', pyScript, distDir, zipPath], { stdio: 'inherit' });

const buf = fs.readFileSync(zipPath);
const sha256 = crypto.createHash('sha256').update(buf).digest('hex');
const meta = {
  version: pkg.version,
  minShellVersion: pkg.version,
  file: zipName,
  size: buf.length,
  sha256,
};
fs.writeFileSync(path.join(outDir, 'ui-bundle.json'), `${JSON.stringify(meta, null, 2)}\n`);
console.log(`[UI BUNDLE] ${zipName} -> ${(buf.length / 1024).toFixed(1)} KB (sha256=${sha256.slice(0, 12)}...)`);
