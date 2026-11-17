"""The layers' shadow (modern Metro spec §4): WP 8.1 has no DropShadow, so
the shadow under Sup's own rectangles is a PNG stretched by Image.NineGrid
(Themes/Layers.xaml).

Each PNG is the blur of a half-plane on every side - the shadow of a
rectangle larger than the blur, which every layered rectangle is: its
corners stay transparent, its middle is the full opacity, and NineGrid
stretches the 2 middle pixels. The content's edge is pad/2 in from the
image's edge (3 sigma outside it, 3 inside); the offset down is not in the
picture - the styles' Margin gives it, so one PNG is even on all sides.

| level | sigma, DIP | down, DIP | opacity |
|   1   |    1.5     |     1     |  0.30   |
|   2   |    3.5     |     4     |  0.35   |

The numbers are Material's z1/z2 as remembered, not measured (spec §4).
Drawn at scale 240 only (an 8.1 phone has no scale 100):
sigma_px = sigma * 2.4, pad = ceil(6 sigma_px); NineGrid = pad / 2.4 - it is in
the image's DIP (probe D6 on the phone).

    python -I tools/make-shadows.py

Tests: python -I tools/test_make_shadows.py. The PNGs are committed: the
build does not run this.
"""

import math
import os
import struct
import zlib

LEVELS = {1: (1.5, 0.30), 2: (3.5, 0.35)}  # sigma DIP, opacity
SCALE = 2.4


def edge(d, s):
    """Coverage of a pixel d px inside a blurred edge (negative: outside)."""
    return 0.5 * (1 + math.erf(d / (s * math.sqrt(2))))


def shadow(sigma_px, opacity):
    """(size, rows of alpha 0-255) for one level."""
    pad = math.ceil(6 * sigma_px)
    size = 2 * pad + 2
    line = [edge(min(i, size - 1 - i) + 0.5 - pad / 2, sigma_px) for i in range(size)]
    rows = [[round(255 * opacity * a * b) for b in line] for a in line]
    return size, rows


def ring(sigma_px, opacity, down_px):
    """The call screen's tile shadow (M5): a rectangle's shadow moved down_px,
    drawn only outside the rectangle. A translucent tile over shadow() showed
    its inside through as a false bevel (the user's phone, 2026-11-18).

    Returns (width, height, rows, insets, grid): the rectangle stands insets
    (left, top, right, bottom) px in from the image's edges; NineGrid takes grid
    = 2e px on every side, so every band it stretches holds a profile that does
    not change along it - the shadow's top and bottom edges, moved down, lie
    inside the corner cells, which reach e px past the shadow's edges into the
    rectangle (down_px < e) on every side."""
    e = math.ceil(3 * sigma_px)
    inner = 4 * e + 2
    left = right = e
    top, bottom = e - down_px, e + down_px
    w, h = left + inner + right, top + inner + bottom
    rows = []
    for y in range(h):
        cy = y + 0.5
        vy = edge(min(cy - (top + down_px), (top + down_px + inner) - cy), sigma_px)
        row = []
        for x in range(w):
            cx = x + 0.5
            if left <= x < left + inner and top <= y < top + inner:
                row.append(0)  # the tile itself: nothing under it
                continue
            vx = edge(min(cx - left, left + inner - cx), sigma_px)
            row.append(round(255 * opacity * vx * vy))
        rows.append(row)
    return w, h, rows, (left, top, right, bottom), (2 * e, 2 * e, 2 * e, 2 * e)


def write_png(path, size, rows, height=None):
    """Black RGBA with the given alpha, filter 0 on every line; size is the
    width, and the height unless given."""
    raw = b"".join(b"\0" + b"".join(bytes((0, 0, 0, a)) for a in row) for row in rows)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size if height is None else height, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 9))
           + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


def main():
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Sup", "Assets", "Shadow")
    os.makedirs(out, exist_ok=True)
    for level, (sigma, opacity) in sorted(LEVELS.items()):
        sigma_px = round(sigma * SCALE, 1)
        size, rows = shadow(sigma_px, opacity)
        path = os.path.join(out, "layer%d.scale-240.png" % level)
        write_png(path, size, rows)
        print("%s: %dx%d, NineGrid %.3f DIP" % (os.path.normpath(path), size, size, math.ceil(6 * sigma_px) / SCALE))
    # The call screen's tiles (M5): the artifact's 0 2 4 rgba(0,0,0,.3) x1.6 -
    # sigma 3.2 DIP, 3.2 down - outside the tile only.
    w, h, rows, insets, grid = ring(3.2 * SCALE, 0.30, round(3.2 * SCALE))
    path = os.path.join(out, "tile.scale-240.png")
    write_png(path, w, rows, h)
    print("%s: %dx%d, Margin -%s, NineGrid %s DIP" % (os.path.normpath(path), w, h,
          ",-".join("%.3f" % (v / SCALE) for v in insets), ",".join("%.3f" % (v / SCALE) for v in grid)))


if __name__ == "__main__":
    main()
