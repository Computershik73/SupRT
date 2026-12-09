"""Tests for patch-emoji-font.py: blank spaces and VS16-less ligatures added to
the packaged emoji font.

fontTools lives in the user's site-packages, so not -I:
    python -E tools/test_patch_emoji_font.py
"""

import importlib.util
import os
import shutil
import tempfile
import unittest

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.feaLib.builder import addOpenTypeFeaturesFromString

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "patch-emoji-font.py")


def load():
    spec = importlib.util.spec_from_file_location("patch_emoji_font", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def square():
    pen = TTGlyphPen(None)
    pen.moveTo((0, 0))
    pen.lineTo((0, 400))
    pen.lineTo((400, 400))
    pen.lineTo((400, 0))
    pen.closePath()
    return pen.glyph()


GLYPHS = {
    0x1F600: "u1f600", 0x1F3F3: "u1f3f3", 0xFE0F: "ufe0f", 0x200D: "u200d", 0x1F308: "u1f308",
    0x31: "u31", 0x20E3: "u20e3", 0x1F468: "u1f468", 0x1F469: "u1f469",
}
LIGATURES = ["u1f3f3_fe0f_200d_1f308", "u31_fe0f_20e3", "u1f468_200d_1f469"]
FEATURES = """
languagesystem DFLT dflt;
feature ccmp {
    sub u1f3f3 ufe0f u200d u1f308 by u1f3f3_fe0f_200d_1f308;
    sub u31 ufe0f u20e3 by u31_fe0f_20e3;
    sub u1f468 u200d u1f469 by u1f468_200d_1f469;
} ccmp;
"""


def make_font(path, upm=512):
    """A font like Twemoji Mozilla in what matters here: emoji, no space,
    sequences as ligatures of ccmp, some of them with U+FE0F."""
    names = [".notdef"] + sorted(GLYPHS.values()) + LIGATURES
    builder = FontBuilder(upm, isTTF=True)
    builder.setupGlyphOrder(names)
    builder.setupCharacterMap(GLYPHS)
    builder.setupGlyf(dict((name, square()) for name in names))
    builder.setupHorizontalMetrics(dict((name, (upm, 0)) for name in names))
    builder.setupHorizontalHeader(ascent=upm, descent=0)
    builder.setupNameTable({"familyName": "Test Emoji", "styleName": "Regular"})
    builder.setupOS2()
    builder.setupPost()
    addOpenTypeFeaturesFromString(builder.font, FEATURES)
    builder.save(path)


def ligatures(path):
    """{(first glyph, components...): ligature glyph} of the font's ccmp."""
    found = {}
    for lookup in TTFont(path)["GSUB"].table.LookupList.Lookup:
        for table in lookup.SubTable:
            for first, ligs in table.ligatures.items():
                for lig in ligs:
                    found[tuple([first] + lig.Component)] = lig.LigGlyph
    return found


class PatchEmojiFont(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.source = os.path.join(self.dir, "in.ttf")
        self.out = os.path.join(self.dir, "out.ttf")
        make_font(self.source)

    def tearDown(self):
        shutil.rmtree(self.dir)

    def test_spaces_are_blank_with_segoe_width(self):
        self.assertEqual(load().run(["--in", self.source, "--out", self.out]), 0)
        font = TTFont(self.out)
        cmap = font.getBestCmap()
        for code in (0x20, 0xA0):
            glyph = cmap[code]
            self.assertEqual(font["hmtx"][glyph][0], 140)  # 512 x 0.27393 (Segoe's 561/2048)
            self.assertEqual(font["glyf"][glyph].numberOfContours, 0)
        self.assertEqual(cmap[0x1F600], "u1f600")

    def test_every_unicode_subtable_gets_them(self):
        load().run(["--in", self.source, "--out", self.out])
        for table in TTFont(self.out)["cmap"].tables:
            if table.isUnicode():
                self.assertIn(0x20, table.cmap)

    def test_patching_twice_changes_nothing(self):
        load().run(["--in", self.source, "--out", self.out])
        again = os.path.join(self.dir, "again.ttf")
        self.assertEqual(load().run(["--in", self.out, "--out", again]), 0)
        self.assertEqual(TTFont(again)["maxp"].numGlyphs, TTFont(self.out)["maxp"].numGlyphs)
        self.assertEqual(ligatures(again), ligatures(self.out))

    def test_sequences_with_vs16_also_match_without_it(self):
        load().run(["--in", self.source, "--out", self.out])
        found = ligatures(self.out)
        self.assertEqual(found[("u1f3f3", "u200d", "u1f308")], "u1f3f3_fe0f_200d_1f308")
        self.assertEqual(found[("u31", "u20e3")], "u31_fe0f_20e3")
        self.assertEqual(found[("u1f3f3", "ufe0f", "u200d", "u1f308")], "u1f3f3_fe0f_200d_1f308")
        self.assertEqual(found[("u1f468", "u200d", "u1f469")], "u1f468_200d_1f469")
        self.assertEqual(len(found), 5)

    def test_keycap_bases_leave_the_cmap_for_private_codes(self):
        # Twemoji's 0-9 # * are empty: a text font falling back to it drew no
        # digits. The keycaps stay reachable at U+E100 + "0123456789#*".index.
        load().run(["--in", self.source, "--out", self.out])
        for table in TTFont(self.out)["cmap"].tables:
            if table.isUnicode():
                self.assertNotIn(0x31, table.cmap)
                self.assertEqual(table.cmap[0xE101], "u31_fe0f_20e3")
        self.assertEqual(TTFont(self.out).getBestCmap()[0x20E3], "u20e3")

    def test_longer_ligatures_come_first(self):
        load().run(["--in", self.source, "--out", self.out])
        for lookup in TTFont(self.out)["GSUB"].table.LookupList.Lookup:
            for table in lookup.SubTable:
                for ligs in table.ligatures.values():
                    counts = [len(lig.Component) for lig in ligs]
                    self.assertEqual(counts, sorted(counts, reverse=True))


if __name__ == "__main__":
    unittest.main()
