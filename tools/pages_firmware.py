#!/usr/bin/env python3
"""Stage PlatformIO firmware builds for the web flasher. GPL-3.0-or-later.

Copies each env's bootloader, partition table and app into <out>/<env>/ (the
scanner's from firmware/, the displays' from display/) and writes
<out>/manifest.json in ESP Web Tools' manifest format, plus a sha256 per part
that the web UI checks before flashing, and the commit time (the one the
firmware's INFO reports) as "date". Display boards go under "displays", each
with its name in display/boards/: they share their chip with the scanner
boards, so the user picks them in the flash dialog. They all have the same
firmware (c5display), plus their own <out>/<board>/board.bin
(display/tools/board_image.py). Offsets come from the IDF build's flasher_args.json
(the bootloader is at 0x2000 on the C5, 0x0 on the S3; the scanner's app at
0x20000, in ota_0; the displays have a single app and no otadata).

    tools/pages_firmware.py --version "$(git describe --tags --always --dirty)" \\
        web/dist/firmware esp32c5 [esp32s3] [c5display]

For `npm run dev`, stage into web/public/firmware instead.
"""
import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "display" / "tools"))
import board_image  # noqa: E402

# esptool-js reports these names (ROM CHIP_NAME); the web UI matches on them.
CHIP_FAMILY = {"esp32c5": "ESP32-C5", "esp32s3": "ESP32-S3", "c5display": "ESP32-C5"}
# Built in display/, for every board in display/boards/ (the web UI's display
# presets name those).
DISPLAYS = {"c5display"}
# flasher_args.json section -> file name in the PlatformIO build directory.
# otadata resets the boot slot to ota_0, where the app goes.
PARTS = {"bootloader": "bootloader.bin", "partition-table": "partitions.bin",
         "otadata": "ota_data_initial.bin", "app": "firmware.bin"}


def stage(out: Path, path: str, data: bytes, offset: int) -> dict:
    """Write one part to <out>/<path>; its manifest entry."""
    (out / path).parent.mkdir(exist_ok=True)
    (out / path).write_bytes(data)
    return {"path": path, "offset": offset, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", required=True)
    ap.add_argument("--date", help="commit time, ISO 8601 (default: HEAD's, as the firmware's INFO has it)")
    ap.add_argument("out", type=Path)
    ap.add_argument("envs", nargs="+", choices=sorted(CHIP_FAMILY))
    a = ap.parse_args()
    if a.date is None:
        a.date = subprocess.run(["git", "log", "-1", "--format=%cI"], cwd=ROOT, capture_output=True,
                                text=True).stdout.strip() or None

    a.out.mkdir(parents=True, exist_ok=True)
    builds, displays = [], []
    for env in a.envs:
        display = env in DISPLAYS
        build = ROOT / ("display" if display else "firmware") / ".pio" / "build" / env
        args = json.loads((build / "flasher_args.json").read_text())
        parts = []
        for section, name in PARTS.items():
            if display and section == "otadata":
                continue
            parts.append(stage(a.out, f"{env}/{name}", (build / name).read_bytes(), int(args[section]["offset"], 16)))
        entry = {"chipFamily": CHIP_FAMILY[env], "parts": parts}
        if display:
            for board in board_image.boards():
                config = stage(a.out, f"{board}/board.bin", board_image.image(board), board_image.partition_offset())
                displays.append({"board": board, **entry, "parts": [*parts, config]})
        else:
            builds.append(entry)
        print(f"{env}: " + ", ".join(f"{p['path']} @ {p['offset']:#x}" for p in parts))

    manifest = {"name": "Widscan58", "version": a.version, "date": a.date, "builds": builds, "displays": displays}
    (a.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


if __name__ == "__main__":
    main()
