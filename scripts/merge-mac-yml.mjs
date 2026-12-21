#!/usr/bin/env node
/**
 * Merge multiple electron-builder latest-mac.yml files (e.g. arm64 + x64)
 * into a single latest-mac.yml containing all unique file entries.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);

export function parseLatestMacYml(text) {
  const lines = String(text ?? '').replace(/\r\n/g, '\n').split('\n');
  let version = '';
  let releaseDate = '';
  const files = [];
  let inFiles = false;
  let cur = null;

  for (const line of lines) {
    if (line.startsWith('version:')) {
      inFiles = false;
      version = line.slice('version:'.length).trim().replace(/^['"]|['"]$/g, '');
    } else if (line.startsWith('releaseDate:')) {
      inFiles = false;
      releaseDate = line.slice('releaseDate:'.length).trim().replace(/^['"]|['"]$/g, '');
    } else if (line.trim() === 'files:') {
      inFiles = true;
    } else if (inFiles && /^\s*-\s+url:/.test(line)) {
      if (cur) files.push(cur);
      cur = { url: line.replace(/^\s*-\s+url:\s*/, '').trim().replace(/^['"]|['"]$/g, '') };
    } else if (inFiles && cur && /^\s+sha512:/.test(line)) {
      cur.sha512 = line.replace(/^\s+sha512:\s*/, '').trim().replace(/^['"]|['"]$/g, '');
    } else if (inFiles && cur && /^\s+size:/.test(line)) {
      cur.size = Number(line.replace(/^\s+size:\s*/, '').trim());
    } else if (inFiles && /^\S/.test(line) && line.trim() !== '') {
      if (cur) files.push(cur);
      cur = null;
      inFiles = false;
    }
  }
  if (cur) files.push(cur);
  return { version, releaseDate, files };
}

export function mergeLatestMacYmls(yamlTexts) {
  let version = '';
  let releaseDate = '';
  const seen = new Set();
  const files = [];

  for (const text of yamlTexts) {
    const parsed = parseLatestMacYml(text);
    if (!version && parsed.version) version = parsed.version;
    if (!releaseDate && parsed.releaseDate) releaseDate = parsed.releaseDate;
    for (const f of parsed.files) {
      if (f.url && !seen.has(f.url)) {
        seen.add(f.url);
        files.push(f);
      }
    }
  }

  const out = [`version: ${version}`, 'files:'];
  for (const f of files) {
    out.push(`  - url: ${f.url}`);
    if (f.sha512) out.push(`    sha512: ${f.sha512}`);
    if (Number.isFinite(f.size)) out.push(`    size: ${f.size}`);
  }
  if (files[0]) {
    out.push(`path: ${files[0].url}`);
    if (files[0].sha512) out.push(`sha512: ${files[0].sha512}`);
  }
  if (releaseDate) out.push(`releaseDate: '${releaseDate}'`);
  return `${out.join('\n')}\n`;
}

function runCli(argv) {
  let outPath = null;
  const inputs = [];
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--out' && argv[i + 1]) {
      outPath = argv[++i];
    } else {
      inputs.push(argv[i]);
    }
  }
  if (!outPath || inputs.length === 0) {
    console.error('Usage: node scripts/merge-mac-yml.mjs --out <latest-mac.yml> <file1.yml> [file2.yml ...]');
    process.exit(1);
  }
  const texts = inputs.map((p) => fs.readFileSync(p, 'utf8'));
  const merged = mergeLatestMacYmls(texts);
  fs.mkdirSync(path.dirname(path.resolve(outPath)), { recursive: true });
  fs.writeFileSync(outPath, merged, 'utf8');
  console.log(`[MERGE-MAC OK] merged ${inputs.length} file(s) -> ${outPath}`);
}

if (process.argv[1] && path.resolve(process.argv[1]) === __filename) {
  try {
    runCli(process.argv.slice(2));
  } catch (err) {
    console.error(`[ERROR] ${err.message}`);
    process.exit(1);
  }
}
