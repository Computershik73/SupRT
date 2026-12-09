"""Tests of tools/emu.py's pure parts: the PNG it writes, the emulator's screen
found among XDE's windows, phone coordinates turned into the desktop's.

    python -I tools/test_emu.py
"""

import os
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emu  # noqa: E402


def read_png(path):
    """(width, height, rows of RGB bytes) of an 8-bit RGB PNG with filter 0 rows."""
    with open(path, "rb") as f:
        data = f.read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos, idat, ihdr = 8, b"", None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        crc, = struct.unpack(">I", data[pos + 8 + n:pos + 12 + n])
        assert crc == zlib.crc32(kind + body) & 0xFFFFFFFF, "bad CRC in " + kind.decode()
        if kind == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    w, h, depth, color = ihdr[:4]
    assert (depth, color) == (8, 2), "not 8-bit RGB"
    raw = zlib.decompress(idat)
    stride = 1 + 3 * w
    rows = [raw[i * stride:(i + 1) * stride] for i in range(h)]
    assert all(r[0] == 0 for r in rows), "filtered rows"
    return w, h, [r[1:] for r in rows]


class PngTest(unittest.TestCase):
    def test_bgra_top_down_becomes_rgb(self):
        # 2x2: red, green / blue, white - as GetDIBits gives them (BGRA, top-down).
        bgra = bytes([0, 0, 255, 0, 0, 255, 0, 0,
                      255, 0, 0, 0, 255, 255, 255, 0])
        path = os.path.join(tempfile.mkdtemp(), "t.png")
        emu.write_png(path, 2, 2, bgra)
        w, h, rows = read_png(path)
        self.assertEqual((w, h), (2, 2))
        self.assertEqual(rows[0], bytes([255, 0, 0, 0, 255, 0]))
        self.assertEqual(rows[1], bytes([0, 0, 255, 255, 255, 255]))
        os.remove(path)


class ScreenTest(unittest.TestCase):
    def test_largest_phone_shaped_child_wins(self):
        # the skinless WVGA window: the toolbar strip, the 480x800 screen, a tiny button
        rects = [(1000, 100, 1040, 900), (126, 178, 606, 978), (10, 10, 20, 20)]
        self.assertEqual(emu.pick_screen(rects), (126, 178, 606, 978))

    def test_zoomed_1080p_and_720p_shapes_count(self):
        self.assertEqual(emu.pick_screen([(0, 0, 360, 640)]), (0, 0, 360, 640))      # 9:16
        self.assertEqual(emu.pick_screen([(0, 0, 384, 640)]), (0, 0, 384, 640))      # WXGA 3:5

    def test_nothing_phone_shaped(self):
        self.assertIsNone(emu.pick_screen([(0, 0, 800, 480), (0, 0, 100, 100), (0, 0, 50, 300)]))

    def test_too_small_is_not_a_screen(self):
        self.assertIsNone(emu.pick_screen([(0, 0, 48, 80)]))


class CoordinatesTest(unittest.TestCase):
    def test_phone_point_to_desktop(self):
        screen = (126, 178, 606, 978)
        self.assertEqual(emu.to_desktop(screen, 0, 0), (126, 178))
        self.assertEqual(emu.to_desktop(screen, 240, 400), (366, 578))

    def test_out_of_screen_refused(self):
        with self.assertRaises(SystemExit):
            emu.to_desktop((126, 178, 606, 978), 480, 10)
        with self.assertRaises(SystemExit):
            emu.to_desktop((126, 178, 606, 978), 10, -1)

    def test_path_steps_end_on_target(self):
        pts = emu.path(0, 0, 100, 50, 5)
        self.assertEqual(len(pts), 5)
        self.assertEqual(pts[-1], (100, 50))
        self.assertEqual(pts[0], (20, 10))


if __name__ == "__main__":
    unittest.main()
