#!/usr/bin/env node
/**
 * Extract a version section from CHANGELOG.md and format GitHub Release notes
 * with both CHANGELOG update content and SHA256 checksums.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);

export function extractChangelogSection(markdown, version) {
  const cleanVer = String(version ?? '').trim().replace(/^v/i, '');
  if (!cleanVer) return '';
  const escaped = cleanVer.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const lines = String(markdown ?? '').replace(/\r\n/g, '\n').split('\n');
  const headingRe = new RegExp(`^##\\s+\\[?v?${escaped}\\]?(?:\\s|$|\\s*-)`, 'i');

  let startIdx = -1;
  for (let i = 0; i < lines.length; i++) {
    if (headingRe.test(lines[i])) {
      startIdx = i + 1;
      break;
    }
  }
  if (startIdx < 0) return '';

  let endIdx = lines.length;
  for (let i = startIdx; i < lines.length; i++) {
    if (/^##\s+/.test(lines[i]) || /^\[[^\]]+\]:\s+https?:\/\//.test(lines[i])) {
      endIdx = i;
      break;
    }
  }
  return lines.slice(startIdx, endIdx).join('\n').trim();
}

export function buildReleaseBody({ version, changelogSection = '', sha256Sums = '', fwManifest = null } = {}) {
  const cleanVer = String(version ?? '').trim().replace(/^v/i, '');
  const parts = [];

  parts.push(`## 更新内容 (v${cleanVer})`);
  if (changelogSection && changelogSection.trim()) {
    parts.push(changelogSection.trim());
  } else {
    parts.push(`发布 FF-Dynamometer v${cleanVer}（未在 \`CHANGELOG.md\` 中找到对应版本段落，完整提交记录请参见下方对比链接）。`);
  }

  if (fwManifest && fwManifest.ota) {
    parts.push('');
    parts.push('## 固件信息');
    parts.push(`- **固件版本**: \`v${fwManifest.version}\` (\`${fwManifest.versionU32}\`)`);
    parts.push(`- **OTA 镜像**: \`${fwManifest.ota.file}\` (${fwManifest.ota.size.toLocaleString('en-US')} / ${fwManifest.ota.maxSize.toLocaleString('en-US')} B, CRC32: \`${fwManifest.ota.crc32}\`)`);
    if (fwManifest.full) {
      parts.push(`- **完整镜像 (ST-Link/SWD)**: \`${fwManifest.full.file}\` (${fwManifest.full.size.toLocaleString('en-US')} B)`);
    }
    parts.push(`- **兼容性要求**: 上位机 >= \`v${fwManifest.minHostVersion}\`, Bootloader >= \`v${fwManifest.minBootloaderVersion}\``);
  }

  if (sha256Sums && sha256Sums.trim()) {
    parts.push('');
    parts.push('## SHA256 校验值');
    parts.push('```text');
    parts.push(sha256Sums.trim());
    parts.push('```');
    parts.push('');
    parts.push('> 完整校验文件见附件 `SHA256SUMS.txt`。校验示例：`sha256sum -c SHA256SUMS.txt` 或 PowerShell `Get-FileHash <file> -Algorithm SHA256`。');
  }

  return `${parts.join('\n')}\n`;
}

function runCli(argv) {
  const cmd = argv[0];
  const args = {};
  for (let i = 1; i < argv.length; i++) {
    const key = argv[i];
    if (key.startsWith('--') && i + 1 < argv.length && !argv[i + 1].startsWith('--')) {
      args[key.slice(2)] = argv[++i];
    }
  }

  if (cmd === 'extract') {
    const file = args.file || 'CHANGELOG.md';
    const version = args.version;
    if (!version) throw new Error('--version is required');
    const md = fs.existsSync(file) ? fs.readFileSync(file, 'utf8') : '';
    const section = extractChangelogSection(md, version);
    if (args.out) {
      fs.writeFileSync(args.out, section ? `${section}\n` : '', 'utf8');
    } else {
      process.stdout.write(section ? `${section}\n` : '');
    }
    return;
  }

  if (cmd === 'build-body') {
    const version = args.version;
    if (!version) throw new Error('--version is required');
    const changelogFile = args.changelog || 'CHANGELOG.md';
    const md = fs.existsSync(changelogFile) ? fs.readFileSync(changelogFile, 'utf8') : '';
    const changelogSection = extractChangelogSection(md, version);
    const sha256Sums = args.sha256 && fs.existsSync(args.sha256) ? fs.readFileSync(args.sha256, 'utf8') : '';
    const fwManifest = args.manifest && fs.existsSync(args.manifest)
      ? JSON.parse(fs.readFileSync(args.manifest, 'utf8'))
      : null;
    const body = buildReleaseBody({ version, changelogSection, sha256Sums, fwManifest });
    if (args.out) {
      fs.writeFileSync(args.out, body, 'utf8');
    } else {
      process.stdout.write(body);
    }
    return;
  }

  console.error('Usage: node scripts/changelog.mjs <extract|build-body> --version <X.Y.Z> [--file|--changelog CHANGELOG.md] [--sha256 SHA256SUMS.txt] [--manifest firmware-manifest.json] [--out path]');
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
