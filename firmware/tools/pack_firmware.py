#!/usr/bin/env python3
"""Verify Bootloader & Application sizes fit within 64 KB and pack combined image."""
import argparse
import os
import sys

BL_MAX_SIZE = 4096
APP_MAX_SIZE = 61440
FULL_MAX_SIZE = 65536


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bl", required=True, help="Path to bootloader.bin")
    ap.add_argument("--app", required=True, help="Path to app.bin")
    ap.add_argument("--full-out", required=True, help="Output combined <=64KB .bin")
    ap.add_argument("--ota-out", required=True, help="Output OTA app .bin")
    args = ap.parse_args()

    with open(args.bl, "rb") as f:
        bl = f.read()
    with open(args.app, "rb") as f:
        app = f.read()

    if len(bl) == 0 or len(bl) > BL_MAX_SIZE:
        print(f"ERROR: bootloader size {len(bl)} B exceeds limit {BL_MAX_SIZE} B", file=sys.stderr)
        return 1
    if len(app) == 0 or len(app) > APP_MAX_SIZE:
        print(f"ERROR: app size {len(app)} B exceeds limit {APP_MAX_SIZE} B", file=sys.stderr)
        return 1

    full = bl + (b"\xFF" * (BL_MAX_SIZE - len(bl))) + app
    if len(full) > FULL_MAX_SIZE:
        print(f"ERROR: combined size {len(full)} B exceeds {FULL_MAX_SIZE} B", file=sys.stderr)
        return 1

    os.makedirs(os.path.dirname(os.path.abspath(args.full_out)), exist_ok=True)
    with open(args.full_out, "wb") as f:
        f.write(full)
    with open(args.ota_out, "wb") as f:
        f.write(app)

    used_total = len(bl) + len(app)
    print(
        f"[PACK OK] Bootloader: {len(bl)}/{BL_MAX_SIZE} B ({100.0*len(bl)/BL_MAX_SIZE:.1f}%), "
        f"App: {len(app)}/{APP_MAX_SIZE} B ({100.0*len(app)/APP_MAX_SIZE:.1f}%), "
        f"Combined image: {len(full)}/{FULL_MAX_SIZE} B (code+rodata={used_total} B)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
