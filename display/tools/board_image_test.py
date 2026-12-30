#!/usr/bin/env python3
"""Tests of board_image.py: python3 tools/board_image_test.py. GPL-3.0-or-later."""
import copy
import json
import struct
import unittest
import zlib

import board_image as bi


class BoardImage(unittest.TestCase):
    def setUp(self):
        self.d = json.loads((bi.BOARDS / "nmcyd.json").read_text())

    def bad(self, message, change):
        d = copy.deepcopy(self.d)
        change(d)
        with self.assertRaisesRegex(ValueError, message):
            bi.pack(d)

    def test_every_board(self):
        self.assertEqual(bi.boards(), ["nicemcu", "nmcyd"])
        for b in bi.boards():
            img = bi.image(b)
            magic, crc = struct.unpack_from("<II", img)
            self.assertEqual((magic, crc, len(img)), (bi.MAGIC, zlib.crc32(img[8:]), 64))

    def test_fields(self):
        f = bi.BODY.unpack(bi.image("nmcyd")[8:])
        self.assertEqual(f[0].rstrip(b"\0"), b"NM-CYD-C5")
        self.assertEqual(f[1:], (40000000, 6, 7, 2, 23, 24, 25, 28, 0, 0, 0, 1, 1, -1, -1, 26, 0, 1))
        f = bi.BODY.unpack(bi.image("nicemcu")[8:])
        self.assertEqual(f[1:], (40000000, 6, 7, -1, 5, 4, 25, 28, 0, 0, 1, 2, -1, 24, 23, -1, 0x15, 0))

    def test_refuses(self):
        self.bad("already lcd.sclk", lambda d: d.update(audio=6))
        self.bad("not a usable GPIO", lambda d: d.update(backlight=13))
        self.bad("not a usable GPIO", lambda d: d.update(backlight=None))
        self.bad("needs the keys", lambda d: d["lcd"].pop("dc"))
        self.bad("needs the keys", lambda d: d.update(bakclight=1))
        self.bad("needs lcd.miso", lambda d: d["lcd"].update(miso=None))
        self.bad("lcd.driver", lambda d: d["lcd"].update(driver="ili9341"))
        self.bad("touch.driver", lambda d: d["touch"].update(driver="gt911"))
        self.bad("rotation", lambda d: d["lcd"].update(rotation=0))

    def test_partition(self):
        self.assertEqual(bi.partition_offset(), 0x410000)


if __name__ == "__main__":
    unittest.main()
