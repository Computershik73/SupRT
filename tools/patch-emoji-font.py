"""Blank spaces and VS16-less sequences for the packaged emoji font (spec UI
§6.8, §12.1).

Twemoji Mozilla (Sup/Assets/Fonts/TwemojiMozilla.ttf, from
https://github.com/mozilla/twemoji-colr/releases/download/v0.7.0/Twemoji.Mozilla.ttf)
has no glyph for U+0020 or U+00A0. XAML 8.1 keeps a space that follows an
emoji in the emoji's font run, so every "emoji space" drew a .notdef box
(probe S2 on the 8.1 emulators). Added here: two empty glyphs as wide as
Segoe WP's space - Segoe UI's 561/2048 em, the phone font's metrics being
Segoe UI's - in every Unicode cmap subtable.

DirectWrite 8.1 never applies a ligature that has U+FE0F among its
components: the rainbow flag (1F3F3 FE0F 200D 1F308), the keycaps
(31 FE0F 20E3) and every gendered person (1F926 200D 2642 FE0F) came apart,
in a run of this font alone too, while the families (no FE0F) joined. So
each such ligature gets a twin without its FE0Fs, to the same glyph, in the
same subtable; a sequence typed without them (as phones often send) joins
too. Longer ligatures stay first under each first glyph, or a shorter one
would win.

Its 0-9 # * (the keycaps' bases) are empty glyphs: wherever the text font
("Segoe WP, Twemoji Mozilla") fell back to it for a digit - Segoe WP is a
composite whose map follows the app's language, and some languages' maps
leave the digits out - the digits were invisible. They leave the cmap, so a
digit always comes from a system font; each keycap stays reachable at a
private code, U+E100 + "0123456789#*".index (Data/emoji's emojiFontText
puts it there in an emoji run).

Running it again changes nothing.

fontTools lives in the user's site-packages, so not -I:
    python -E tools/patch-emoji-font.py --in Twemoji.Mozilla.ttf --out Sup/Assets/Fonts/TwemojiMozilla.ttf
"""

import argparse
import sys

from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables import otTables

SPACE_EM = 561.0 / 2048  # Segoe UI's space; Segoe WP has the same
SPACES = ((0x20, "space"), (0xA0, "uni00A0"))
VS16 = 0xFE0F
KEYCAP = 0x20E3
KEYCAP_BASES = "0123456789#*"
KEYCAP_PUA = 0xE100


def add_spaces(font):
    upm = font["head"].unitsPerEm
    width = int(round(upm * SPACE_EM))
    order = font.getGlyphOrder()
    cmap = font.getBestCmap()
    for code, name in SPACES:
        if code in cmap:
            continue
        if name not in order:
            order.append(name)
            font["glyf"][name] = TTGlyphPen(None).glyph()
            font["hmtx"][name] = (width, 0)
        for table in font["cmap"].tables:
            if table.isUnicode():
                table.cmap[code] = name
    font.setGlyphOrder(order)
    font["maxp"].numGlyphs = len(order)


def ligature_tables(font):
    for lookup in font["GSUB"].table.LookupList.Lookup:
        for table in lookup.SubTable:
            if lookup.LookupType == 7:
                table = table.ExtSubTable
            if hasattr(table, "ligatures"):
                yield table


def add_vs16_less(font):
    vs16 = font.getBestCmap().get(VS16)
    if vs16 is None:
        return
    for table in ligature_tables(font):
        for first, ligs in table.ligatures.items():
            have = set(tuple(lig.Component) for lig in ligs)
            for lig in list(ligs):
                stripped = [glyph for glyph in lig.Component if glyph != vs16]
                # Nothing left (2764 FE0F): text-style ❤ must stay text.
                if not stripped or len(stripped) == len(lig.Component) or tuple(stripped) in have:
                    continue
                twin = otTables.Ligature()
                twin.Component = stripped
                twin.CompCount = len(stripped) + 1
                twin.LigGlyph = lig.LigGlyph
                ligs.append(twin)
                have.add(tuple(stripped))
            ligs.sort(key=lambda lig: -len(lig.Component))


def keycaps_to_private_codes(font):
    cmap = font.getBestCmap()
    keycap = cmap.get(KEYCAP)
    found = {}
    for table in ligature_tables(font):
        for first, ligs in table.ligatures.items():
            for lig in ligs:
                if lig.Component and lig.Component[-1] == keycap:
                    found[first] = lig.LigGlyph
    for i, base in enumerate(KEYCAP_BASES):
        glyph = cmap.get(ord(base))
        for table in font["cmap"].tables:
            if not table.isUnicode():
                continue
            if glyph in found:
                table.cmap[KEYCAP_PUA + i] = found[glyph]
            table.cmap.pop(ord(base), None)


def patch(font):
    add_spaces(font)
    add_vs16_less(font)
    keycaps_to_private_codes(font)


def run(argv):
    parser = argparse.ArgumentParser(description="blank spaces and VS16-less sequences for the emoji font")
    parser.add_argument("--in", dest="source", required=True)
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)
    font = TTFont(args.source)
    patch(font)
    font.save(args.out)
    return 0


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
