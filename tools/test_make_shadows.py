"""Tests for make-shadows.py: the layers' shadow is a blurred edge, even on
every side, transparent at its corners and full inside.

    python -I tools/test_make_shadows.py
"""

import importlib.util
import math
import os
import struct
import tempfile
import unittest
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "make-shadows.py")


def load():
    spec = importlib.util.spec_from_file_location("make_shadows", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class ShadowTest(unittest.TestCase):
    def setUp(self):
        self.m = load()
        self.sigma = 3.6  # level 1 at scale 240
        self.size, self.rows = self.m.shadow(self.sigma, 0.30)
        self.pad = math.ceil(6 * self.sigma)

    def test_size(self):
        self.assertEqual(self.size, 2 * self.pad + 2)
        self.assertEqual(len(self.rows), self.size)
        self.assertTrue(all(len(r) == self.size for r in self.rows))

    def test_corner_clear(self):
        self.assertLessEqual(self.rows[0][0], 1)

    def test_centre_full(self):
        c = self.size // 2
        self.assertAlmostEqual(self.rows[c][c], round(255 * 0.30), delta=1)

    def test_half_at_content_edge(self):
        # The content's edge lies between pixels pad/2 - 1 and pad/2.
        c = self.size // 2
        x = self.pad // 2
        half = self.rows[c][c] / 2
        self.assertLess(self.rows[c][x - 1], half)
        self.assertGreater(self.rows[c][x], half)

    def test_symmetric(self):
        n = self.size - 1
        for y in range(self.size):
            for x in range(self.size):
                v = self.rows[y][x]
                self.assertEqual(v, self.rows[y][n - x])
                self.assertEqual(v, self.rows[n - y][x])

    def test_rises_to_centre(self):
        c = self.size // 2
        line = self.rows[c][: c + 1]
        self.assertEqual(line, sorted(line))

    def test_png_round_trip(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "s.png")
            self.m.write_png(path, self.size, self.rows)
            with open(path, "rb") as f:
                data = f.read()
        self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        w, h, depth, colour = struct.unpack(">IIBB", data[16:26])
        self.assertEqual((w, h, depth, colour), (self.size, self.size, 8, 6))
        idat = b""
        pos = 8
        while pos < len(data):
            n, kind = struct.unpack(">I4s", data[pos:pos + 8])
            if kind == b"IDAT":
                idat += data[pos + 8:pos + 8 + n]
            pos += 12 + n
        raw = zlib.decompress(idat)
        stride = 1 + 4 * self.size
        for y in range(self.size):
            line = raw[y * stride:(y + 1) * stride]
            self.assertEqual(line[0], 0)
            for x in range(self.size):
                r, g, b, a = line[1 + 4 * x:5 + 4 * x]
                self.assertEqual((r, g, b), (0, 0, 0))
                self.assertEqual(a, self.rows[y][x])


class RingTest(unittest.TestCase):
    """The call screen's tile shadow: outside the tile only (M5)."""

    def setUp(self):
        self.m = load()
        self.w, self.h, self.rows, self.insets, self.grid = self.m.ring(7.68, 0.30, 8)

    def test_nothing_inside(self):
        l, t, r, b = self.insets
        for y in range(t, self.h - b):
            for x in range(l, self.w - r):
                self.assertEqual(self.rows[y][x], 0)

    def test_shadow_below_more_than_above(self):
        l, t, r, b = self.insets
        cx = self.w // 2
        self.assertGreater(self.rows[self.h - b + 2][cx], self.rows[t - 2][cx])
        self.assertGreater(self.rows[self.h - b][cx], 0)

    def test_stretched_parts_constant(self):
        # NineGrid repeats its middle band: each side strip's rows are equal
        # there, and so are the top and bottom strips' columns.
        gl, gt, gr, gb = self.grid
        mid = self.rows[gt:self.h - gb]
        for row in mid:
            self.assertEqual(row[:gl], mid[0][:gl])
            self.assertEqual(row[self.w - gr:], mid[0][self.w - gr:])
        cols = [[self.rows[y][x] for y in range(self.h)] for x in range(gl, self.w - gr)]
        for col in cols:
            self.assertEqual(col[:gt], cols[0][:gt])
            self.assertEqual(col[self.h - gb:], cols[0][self.h - gb:])

    def test_png_size(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "t.png")
            self.m.write_png(path, self.w, self.rows, self.h)
            with open(path, "rb") as f:
                data = f.read()
        self.assertEqual(struct.unpack(">II", data[16:24]), (self.w, self.h))


if __name__ == "__main__":
    unittest.main()
