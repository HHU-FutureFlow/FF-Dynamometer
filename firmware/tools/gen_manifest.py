#!/usr/bin/env python3
"""Generate firmware-manifest.json for FF-Dynamometer OTA update detection."""
import argparse
import datetime
import hashlib
import json
import os
import re
import sys
import zlib

APP_MAX_SIZE = 61440
FULL_MAX_SIZE = 65536
SEMVER_RE = re.compile(r"^v?(\d+)\.(\d+)\.(\d+)$")


def parse_semver(raw: str) -> tuple[int, int, int]:
    m = SEMVER_RE.match(raw.strip())
    if not m:
        raise ValueError(f"Invalid semver: {raw!r} (expected MAJOR.MINOR.PATCH)")
    parts = tuple(int(x) for x in m.groups())
    if any(p < 0 or p > 255 for p in parts):
        raise ValueError(f"Semver component out of 0..255 range: {raw!r}")
    return parts  # type: ignore[return-value]


def semver_to_u32_hex(raw: str) -> str:
    maj, mn, pat = parse_semver(raw)
    val = ((maj << 16) | (mn << 8) | pat) & 0xFFFFFFFF
    return f"0x{val:08X}"


def calc_hashes(data: bytes) -> tuple[str, str]:
    crc = zlib.crc32(data) & 0xFFFFFFFF
    sha = hashlib.sha256(data).hexdigest()
    return f"0x{crc:08X}", sha


def build_manifest(
    *,
    version: str,
    ota_path: str,
    full_path: str,
    repo: str,
    min_host_version: str,
    min_bootloader_version: str,
    changelog: str = "",
    release_date: str | None = None,
) -> dict:
    maj, mn, pat = parse_semver(version)
    clean_ver = f"{maj}.{mn}.{pat}"
    parse_semver(min_host_version)
    parse_semver(min_bootloader_version)

    with open(ota_path, "rb") as f:
        ota_bytes = f.read()
    with open(full_path, "rb") as f:
        full_bytes = f.read()

    if len(ota_bytes) == 0 or len(ota_bytes) > APP_MAX_SIZE:
        raise ValueError(f"OTA binary size {len(ota_bytes)} B out of 1..{APP_MAX_SIZE} B range")
    if len(full_bytes) == 0 or len(full_bytes) > FULL_MAX_SIZE:
        raise ValueError(f"Full binary size {len(full_bytes)} B out of 1..{FULL_MAX_SIZE} B range")

    ota_crc, ota_sha = calc_hashes(ota_bytes)
    _, full_sha = calc_hashes(full_bytes)

    ota_file = os.path.basename(ota_path)
    full_file = os.path.basename(full_path)
    tag = f"v{clean_ver}"
    dl_base = f"https://github.com/{repo}/releases/download/{tag}"

    return {
        "schemaVersion": 1,
        "version": clean_ver,
        "versionU32": semver_to_u32_hex(clean_ver),
        "releaseDate": release_date or datetime.date.today().isoformat(),
        "minHostVersion": min_host_version.lstrip("v"),
        "minBootloaderVersion": min_bootloader_version.lstrip("v"),
        "notesUrl": f"https://github.com/{repo}/releases/tag/{tag}",
        "changelog": changelog.strip(),
        "ota": {
            "file": ota_file,
            "size": len(ota_bytes),
            "maxSize": APP_MAX_SIZE,
            "crc32": ota_crc,
            "sha256": ota_sha,
            "url": f"{dl_base}/{ota_file}",
        },
        "full": {
            "file": full_file,
            "size": len(full_bytes),
            "sha256": full_sha,
            "url": f"{dl_base}/{full_file}",
        },
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate firmware-manifest.json")
    ap.add_argument("--version", required=True, help="Release version (e.g. 1.2.0 or v1.2.0)")
    ap.add_argument("--ota", required=True, help="Path to FF-dynamometer-ota.bin")
    ap.add_argument("--full", required=True, help="Path to FF-dynamometer-full.bin")
    ap.add_argument("--out", required=True, help="Output firmware-manifest.json path")
    ap.add_argument("--repo", default="HHU-FutureFlow/FF-Dynamometer", help="GitHub owner/repo")
    ap.add_argument("--config", default=None, help="Path to release.config.json")
    ap.add_argument("--min-host-version", default=None, help="Override minHostVersion")
    ap.add_argument("--min-bootloader-version", default=None, help="Override minBootloaderVersion")
    ap.add_argument("--changelog-file", default=None, help="Optional extracted changelog markdown file")
    args = ap.parse_args()

    cfg = {}
    if args.config:
        with open(args.config, "r", encoding="utf-8") as f:
            cfg = json.load(f)

    min_host = args.min_host_version or cfg.get("minHostVersion")
    min_bl = args.min_bootloader_version or cfg.get("minBootloaderVersion")
    if not min_host or not min_bl:
        print("ERROR: minHostVersion and minBootloaderVersion must be provided via --config or flags", file=sys.stderr)
        return 1

    changelog = ""
    if args.changelog_file and os.path.exists(args.changelog_file):
        with open(args.changelog_file, "r", encoding="utf-8") as f:
            changelog = f.read()

    manifest = build_manifest(
        version=args.version,
        ota_path=args.ota,
        full_path=args.full,
        repo=args.repo,
        min_host_version=min_host,
        min_bootloader_version=min_bl,
        changelog=changelog,
    )

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write("\n")

    print(
        f"[MANIFEST OK] v{manifest['version']} ({manifest['versionU32']}), "
        f"OTA={manifest['ota']['size']} B CRC32={manifest['ota']['crc32']} "
        f"minHost={manifest['minHostVersion']} minBL={manifest['minBootloaderVersion']}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
