"""Tests for make-icons.py: the letters sit where the design puts them.

fontTools lives in the user's site-packages, so not -I:
    python -E tools/test_make_icons.py
"""

import importlib.util
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "make-icons.py")


def load():
    spec = importlib.util.spec_from_file_location("make_icons", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class MarkTest(unittest.TestCase):
    def setUp(self):
        self.m = load()

    def centre(self, box):
        return ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)

    def test_s_on_its_rectangle(self):
        _, box = self.m.mark("s")
        x, y = self.centre(box)
        self.assertAlmostEqual(x, 50, places=2)
        self.assertAlmostEqual(y, 44, places=2)   # 16..72: the tail not counted

    def test_sup_on_s_and_u(self):
        _, box = self.m.mark("sup")
        x, y = self.centre(box)
        self.assertAlmostEqual(x, 50, places=2)
        self.assertAlmostEqual(y, 46, places=2)   # 22..70; p's tail below

    def test_letters_inside_the_rectangles(self):
        _, s = self.m.mark("s")
        self.assertTrue(12 < s[0] and s[2] < 88 and 16 < s[1] and s[3] < 72)
        pen = self.m.SVGPathPen(None)
        box = self.m.text_outline(lambda: pen, os.path.join(self.m.FONTS, "SegoeWP-Semibold.ttf"), "sup", 36, (50, 46))
        self.assertTrue(6 < box[0] and box[2] < 94 and 22 < box[1] and box[3] < 70)   # the whole word, p too

    def test_inc_is_closed_contours(self):
        inc = [l for l in self.m.glyphs_inc().splitlines() if l.startswith("{")]
        self.assertTrue(inc[0].startswith("{'M', 12.0f, 16.0f"))
        self.assertEqual(sum(1 for l in inc if l.startswith("{'M'")), sum(1 for l in inc if l.startswith("{'Z'")))
        self.assertGreater(sum(1 for l in inc if l.startswith("{'Q'")), 4)


if __name__ == "__main__":
    unittest.main()
