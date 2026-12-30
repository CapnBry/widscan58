#!/usr/bin/env python3
"""The C5 displays' hardware configuration: boards/<name>.json -> board.bin.
GPL-3.0-or-later.

board.bin is flashed to the "board" partition (partitions-8mb.csv), where the
firmware reads it at boot (components/display_ui/hw.c). Used by
board_upload.py (pio run -t upload) and ../../tools/pages_firmware.py (the web
flasher). By hand:

    tools/board_image.py nmcyd board.bin
"""
import json
import struct
import sys
import zlib
from pathlib import Path

DISPLAY = Path(__file__).resolve().parent.parent
BOARDS = DISPLAY / "boards"

# hw_t in components/display_ui/hw.h, which has the same magic and size.
MAGIC = 0x31485357  # "WSH1"
BODY = struct.Struct("<32sI7b3BB4b2B3x")
LCD_DRIVERS = {"st7789"}
TOUCH_DRIVERS = {"xpt2046": 1, "cst816d": 2}
# The C5's GPIOs without the flash and PSRAM (16-22) and USB (13, 14).
PINS = set(range(29)) - set(range(16, 23)) - {13, 14}


def take(d, where, keys):
    """d's values for exactly these keys, in order."""
    if set(d) != set(keys):
        raise ValueError(f"{where}: needs the keys {', '.join(keys)}, has {', '.join(d)}")
    return [d[k] for k in keys]


def pack(d):
    """The partition's content for one board's JSON; ValueError if it is wrong."""
    used = {}

    def pin(name, v, optional=False):
        if v is None and optional:
            return -1
        if type(v) is not int or v not in PINS:
            raise ValueError(f"{name}: {v!r} is not a usable GPIO")
        if v in used:
            raise ValueError(f"{name}: GPIO {v} is already {used[v]}")
        used[v] = name
        return v

    def flag(name, v):
        if type(v) is not bool:
            raise ValueError(f"{name}: must be true or false")
        return v

    name, lcd, backlight, button, touch, audio = take(
        d, "board", ("name", "lcd", "backlight", "button", "touch", "audio"))
    raw_name = name.encode()
    if not 0 < len(raw_name) < 32:
        raise ValueError("name: 1 to 31 bytes")
    driver, sclk, mosi, miso, cs, dc, pclk, rotation, bgr, invert = take(
        lcd, "lcd", ("driver", "sclk", "mosi", "miso", "cs", "dc", "pclk_hz", "rotation", "bgr", "invert"))
    if driver not in LCD_DRIVERS:
        raise ValueError(f"lcd.driver: {driver!r} is not one of {', '.join(LCD_DRIVERS)}")
    if type(pclk) is not int or not 1_000_000 <= pclk <= 80_000_000:
        raise ValueError("lcd.pclk_hz: 1 to 80 MHz")
    if rotation not in (90, 270):
        raise ValueError("lcd.rotation: 90 or 270")
    pins = [pin("lcd.sclk", sclk), pin("lcd.mosi", mosi), pin("lcd.miso", miso, True), pin("lcd.cs", cs),
            pin("lcd.dc", dc), pin("backlight", backlight), pin("button", button, True)]
    t_cs = t_sda = t_scl = -1
    address, calibrate = 0, False
    kind = touch.get("driver")
    if kind == "xpt2046":  # on the panel's SPI bus
        _, t_cs, calibrate = take(touch, "touch", ("driver", "cs", "calibrate_at_boot"))
        t_cs = pin("touch.cs", t_cs)
        if miso is None:
            raise ValueError("touch: the xpt2046 needs lcd.miso")
    elif kind == "cst816d":  # I2C
        _, t_sda, t_scl, address = take(touch, "touch", ("driver", "sda", "scl", "address"))
        t_sda, t_scl = pin("touch.sda", t_sda), pin("touch.scl", t_scl)
        if type(address) is not int or not 0x08 <= address <= 0x77:
            raise ValueError("touch.address: a 7-bit I2C address")
    else:
        raise ValueError(f"touch.driver: {kind!r} is not one of {', '.join(TOUCH_DRIVERS)}")
    body = BODY.pack(raw_name, pclk, *pins, rotation == 270, flag("lcd.bgr", bgr), flag("lcd.invert", invert),
                     TOUCH_DRIVERS[kind], t_cs, t_sda, t_scl, pin("audio", audio, True),
                     address, flag("touch.calibrate_at_boot", calibrate))
    return struct.pack("<II", MAGIC, zlib.crc32(body)) + body


def boards():
    """The boards' names (their files in boards/), sorted."""
    return sorted(p.stem for p in BOARDS.glob("*.json"))


def image(board):
    path = BOARDS / f"{board}.json"
    try:
        return pack(json.loads(path.read_text()))
    except ValueError as e:
        raise ValueError(f"{path}: {e}") from None


def partition_offset():
    """The board partition's offset, from the partition table."""
    for line in (DISPLAY / "partitions-8mb.csv").read_text().splitlines():
        f = [x.strip() for x in line.split(",")]
        if f[0] == "board":
            return int(f[3], 0)
    raise ValueError("partitions-8mb.csv has no board partition")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    Path(sys.argv[2]).write_bytes(image(sys.argv[1]))
