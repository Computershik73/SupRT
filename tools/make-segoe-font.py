"""Makes Sup/Assets/Fonts/SegoeWP.ttc - Windows Phone 8.1's Segoe WP for the package.

Windows 10 Mobile answers for "Segoe WP" with another font, so Sup carries
8.1's own. One collection, seven faces over shared tables (the copies cost
their name tables only):

- "Segoe WP": Light, Regular, Semibold, Bold as the phone has them - FontWeight
  picks among them (checked on the 8.1 emulator, experiments/bounds-probe).
- "Segoe WP L", "Segoe WP SL", "Segoe WP SB": Light, SemiLight and Semibold
  again, each a family of its own with one Regular face. XAML's FontFamily
  resources (PhoneFontFamilyLight / SemiLight / SemiBold) carry no weight, and
  the faces' own names do not work for them in a packaged font: of
  "#Segoe WP Light", "#Segoe WP SemiLight", "#Segoe WP Semibold" only the
  second resolved on 8.1 (DirectWrite files Light and Semibold under
  "Segoe WP"), and which do on Windows 10 is another question. Names with no
  weight word in them leave nothing to DirectWrite's grouping.

    python -E tools/make-segoe-font.py <folder with SegoeWP*.ttf>

The source is C:\\Windows\\Fonts of an 8.1 phone or of the SDK emulator's
Flash.vhd (7-Zip opens it; the fonts are in the first NTFS partition).
fontTools is in the user's site-packages, hence -E.
"""

import os
import sys

from fontTools.ttLib import TTCollection, TTFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Sup", "Assets", "Fonts", "SegoeWP.ttc")

FAMILY = ["SegoeWP-Light.ttf", "SegoeWP.ttf", "SegoeWP-Semibold.ttf", "SegoeWP-Bold.ttf"]
ALONE = [("SegoeWP-Light.ttf", "Segoe WP L"), ("SegoeWP-Semilight.ttf", "Segoe WP SL"),
         ("SegoeWP-Semibold.ttf", "Segoe WP SB")]


def alone(font, family):
    """The face as the one Regular of a family named `family`."""
    name = font["name"]
    name.names = [r for r in name.names if r.nameID not in (16, 17, 21, 22)]
    for r in name.names:
        if r.nameID in (1, 4):
            r.string = family
        elif r.nameID == 2:
            r.string = "Regular"
        elif r.nameID == 6:
            r.string = family.replace(" ", "")
    os2 = font["OS/2"]
    os2.usWeightClass = 400
    os2.fsSelection = (os2.fsSelection & ~0x21) | 0x40  # not bold, not italic: regular
    font["head"].macStyle &= ~3
    return font


def families(path):
    return [f["name"].getName(1, 3, 1, 0x409).toUnicode() for f in TTCollection(path).fonts]


def main(argv):
    if len(argv) != 2:
        sys.exit(__doc__)
    src = argv[1]
    ttc = TTCollection()
    ttc.fonts = [TTFont(os.path.join(src, f)) for f in FAMILY]
    ttc.fonts += [alone(TTFont(os.path.join(src, f)), family) for f, family in ALONE]
    ttc.save(OUT)
    got = families(OUT)
    assert got == ["Segoe WP Light", "Segoe WP", "Segoe WP Semibold", "Segoe WP",
                   "Segoe WP L", "Segoe WP SL", "Segoe WP SB"], got
    print("%s: %d faces, %d bytes" % (OUT, len(got), os.path.getsize(OUT)))


if __name__ == "__main__":
    main(sys.argv)
