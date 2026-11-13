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


def write_png(path, size, rows):
    """Black RGBA with the given alpha, filter 0 on every line."""
    raw = b"".join(b"\0" + b"".join(bytes((0, 0, 0, a)) for a in row) for row in rows)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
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


if __name__ == "__main__":
    main()
