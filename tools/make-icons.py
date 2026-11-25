"""Sup's icon (design 2026-11-12 §2): every logo of the manifest, and the
bubble the core's tile renderer draws, from one drawing.

The mark is a square Metro bubble with its letters cut out: `sup` (Segoe WP
Semibold) on the large tiles and the splash, one `s` (Segoe WP Bold) where
the word would blur. White on transparent: the tile's background (the
accent, a Start photo, W10M's see-through tiles) shows through the holes.
The letters are the font's outlines, not text, so the picture does not
depend on what renders it.

Centring is the design's: `s` sits on the centre of its bubble's rectangle
(the tail not counted); in `sup` the centre of `s` and `u` does, and the
tail of `p` hangs - the person saw the whole word's box centred as too high.

    python -E tools/make-icons.py [--out Sup/Assets] [--inc SupCore/tile/glyphs.inc] [--items]

fontTools lives in the user's site-packages, so not -I. rsvg-convert comes
from MSYS2 (C:\\msys64\\ucrt64\\bin, like the build's CMake); RSVG overrides.
The PNGs are committed: the build does not run this.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

from fontTools.pens.basePen import BasePen
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

FONTS = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts")
RSVG = os.environ.get("RSVG", r"C:\msys64\ucrt64\bin\rsvg-convert.exe")

# The bubbles in a 100x100 box: a rectangle and a tail at the bottom left.
WORD_BUBBLE = "M6 22H94V70H40L24 86V70H6Z"   # the rectangle: 6..94 x 22..70
S_BUBBLE = "M12 16H88V72H42L24 88V72H12Z"    # the rectangle: 12..88 x 16..72
WORD_CENTRE = (50, 46)
S_CENTRE = (50, 44)

SCALES = (100, 140, 240)
# The manifest's checker wants Microsoft's table, which rounds this one down (24 x 1.4 = 33.6).
PIXELS = {("BadgeLogo", 140): (33, 33)}

# name: (width, height, mark, box) - logical pixels at scale 100; box: the
# mark's 100x100 square on the asset, centred. The shares of the tile are the
# mock-up's (52% of a medium tile, 64% of a small one, 70% in the app list).
ASSETS = {
    "Logo": (150, 150, "sup", 78),
    "WideLogo": (310, 150, "sup", 78),
    "Square71x71Logo": (71, 71, "s", 45.5),
    "SmallLogo": (44, 44, "s", 31),
    "StoreLogo": (50, 50, "s", 40),
    "BadgeLogo": (24, 24, "s", 28),   # the system badges fill their square more: 38 px against 48 on the phone (2026-11-23)
    "SplashScreen": (480, 800, "sup", 200),
}


def _fmt(v):
    return ("%.2f" % v).rstrip("0").rstrip(".")


def text_outline(pen_for, font_file, text, size, centre, vcentre=None):
    """Draws `text` (font_file at `size` units per em) into pen_for(transform),
    its ink box centred on `centre`; vertically only the letters in `vcentre`
    count (a descender hangs). Returns the centred box (x0, y0, x1, y1), y down."""
    font = TTFont(font_file)
    glyphs, cmap = font.getGlyphSet(), font.getBestCmap()
    s = size / font["head"].unitsPerEm
    names, x, origins = [cmap[ord(c)] for c in text], 0, []
    for n in names:
        origins.append(x)
        x += font["hmtx"][n][0]

    def bounds(only=None):
        p = BoundsPen(glyphs)
        for n, ox in zip(names, origins):
            if only is None or n in only:
                glyphs[n].draw(TransformPen(p, (1, 0, 0, 1, ox, 0)))
        return p.bounds

    x0, y0, x1, y1 = bounds()
    if vcentre:
        _, y0, _, y1 = bounds({cmap[ord(c)] for c in vcentre})
    tx = centre[0] - (x0 + x1) / 2 * s
    ty = centre[1] + (y0 + y1) / 2 * s   # the font's y is up
    for n, ox in zip(names, origins):
        glyphs[n].draw(TransformPen(pen_for(), (s, 0, 0, -s, tx + ox * s, ty)))
    return (x0 * s + tx, ty - y1 * s, x1 * s + tx, ty - y0 * s)


def mark(kind):
    """(path data in the 100x100 box, the letters' centred box)."""
    pen = SVGPathPen(None, ntos=_fmt)
    if kind == "sup":
        box = text_outline(lambda: pen, os.path.join(FONTS, "SegoeWP-Semibold.ttf"), "sup", 36, WORD_CENTRE, "su")
        return WORD_BUBBLE + pen.getCommands(), box
    box = text_outline(lambda: pen, os.path.join(FONTS, "SegoeWP-Bold.ttf"), "s", 66, S_CENTRE)
    return S_BUBBLE + pen.getCommands(), box


def svg(width, height, kind, box):
    d, _ = mark(kind)
    x, y = (width - box) / 2, (height - box) / 2
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%s" height="%s" viewBox="0 0 %s %s">'
            '<g transform="translate(%s %s) scale(%s)"><path fill="#fff" fill-rule="evenodd" d="%s"/></g></svg>'
            % (_fmt(width), _fmt(height), _fmt(width), _fmt(height), _fmt(x), _fmt(y), _fmt(box / 100), d))


def _float(v):
    """A C++ float literal: 12 -> 12.0f."""
    s = _fmt(v)
    return (s if "." in s else s + ".0") + "f"


class _Commands(BasePen):
    """Outlines as M/L/Q/Z commands (TrueType's runs of off-curve points split
    into single quadratics by BasePen), for an ID2D1GeometrySink."""

    def __init__(self):
        super().__init__(None)
        self.out = []

    def _moveTo(self, p):
        self.out.append(("M", p))

    def _lineTo(self, p):
        self.out.append(("L", p))

    def _qCurveToOne(self, p1, p2):
        self.out.append(("Q", p1, p2))

    def _curveToOne(self, p1, p2, p3):
        raise ValueError("a cubic in a TrueType font")

    def _closePath(self):
        self.out.append(("Z",))


def glyphs_inc():
    """The small bubble with its `s` for SupCore/tile: the bubble first, then
    the letter's contours; drawn with D2D1_FILL_MODE_ALTERNATE."""
    pen = _Commands()
    pen.moveTo((12, 16)); pen.lineTo((88, 16)); pen.lineTo((88, 72)); pen.lineTo((42, 72))
    pen.lineTo((24, 88)); pen.lineTo((24, 72)); pen.lineTo((12, 72)); pen.closePath()
    text_outline(lambda: pen, os.path.join(FONTS, "SegoeWP-Bold.ttf"), "s", 66, S_CENTRE)
    lines = ["// Generated by tools/make-icons.py - do not edit. The small bubble of",
             "// Sup's icon with its `s` cut out, in a 100x100 box: the bubble, then the",
             "// letter's contours (fill mode alternate). {op, x1, y1, x2, y2}; Q: control, end."]
    for c in pen.out:
        pts = [v for p in c[1:] for v in p] + [0] * (4 - 2 * (len(c) - 1))
        lines.append("{'%s', %s, %s, %s, %s}," % ((c[0],) + tuple(_float(v) for v in pts)))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description="Sup's icon in every size of the manifest")
    parser.add_argument("--out", default="Sup/Assets")
    parser.add_argument("--inc", default="SupCore/tile/glyphs.inc")
    parser.add_argument("--items", action="store_true", help="print the .vcxproj lines")
    args = parser.parse_args()
    if not os.path.exists(RSVG):
        sys.exit("rsvg-convert not found at %s (set RSVG)" % RSVG)
    tmp = tempfile.mkdtemp()
    try:
        for name, (w, h, kind, box) in ASSETS.items():
            src = os.path.join(tmp, name + ".svg")
            with open(src, "w", encoding="utf-8") as f:
                f.write(svg(w, h, kind, box))
            for scale in SCALES:
                out = os.path.join(args.out, "%s.scale-%d.png" % (name, scale))
                pw, ph = PIXELS.get((name, scale), (round(w * scale / 100), round(h * scale / 100)))
                subprocess.run([RSVG, "-w", str(pw), "-h", str(ph), "-o", out, src], check=True)
                if args.items:
                    print('    <Image Include="Assets\\%s.scale-%d.png" />' % (name, scale))
    finally:
        shutil.rmtree(tmp)
    with open(args.inc, "w", encoding="utf-8", newline="\n") as f:
        f.write(glyphs_inc())


if __name__ == "__main__":
    main()
