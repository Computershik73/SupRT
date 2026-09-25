"""Tile and logo images for both packages.

Like Lovit-WP: the tiles are a white glyph on a transparent background; the
colour comes from the manifest's BackgroundColor (phone: the theme accent).
Only the store logo is coloured, because the store shows it on white.

    python tools/make-tiles.py
"""
import os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GREEN = (0x25, 0xD3, 0x66, 255)


def glyph(size, color=(255, 255, 255, 255), scale=0.62):
    """A speech bubble with a handset: drawn big, then scaled down smoothly."""
    big = size * 4
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = big * scale
    cx, cy = big / 2, big / 2
    r = s / 2
    w = max(2, int(s * 0.075))
    # bubble ring
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=color, width=w)
    # tail, bottom left
    tail = [(cx - r * 0.78, cy + r * 0.45), (cx - r * 1.02, cy + r * 1.02), (cx - r * 0.35, cy + r * 0.86)]
    d.polygon(tail, fill=color)
    # handset: two rounded ends joined by an arc
    hr = r * 0.55
    d.arc([cx - hr, cy - hr, cx + hr, cy + hr], start=110, end=250, fill=color, width=int(w * 1.6))
    end = r * 0.2
    d.ellipse([cx - hr * 0.62 - end, cy - hr * 0.9 - end, cx - hr * 0.62 + end, cy - hr * 0.9 + end], fill=color)
    d.ellipse([cx - hr * 0.62 - end, cy + hr * 0.9 - end, cx - hr * 0.62 + end, cy + hr * 0.9 + end], fill=color)
    return img.resize((size, size), Image.LANCZOS)


def tile(width, height, glyph_size):
    img = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    g = glyph(glyph_size)
    img.paste(g, ((width - glyph_size) // 2, (height - glyph_size) // 2), g)
    return img


def store_logo(size):
    img = Image.new("RGBA", (size, size), GREEN)
    g = glyph(size, scale=0.7)
    img.paste(g, (0, 0), g)
    return img


def save(img, *path):
    full = os.path.join(ROOT, *path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    img.save(full)


# Windows Phone 8.1: scale-240 (720p and up); the system scales the rest.
phone = ("src", "WhatsApp", "Assets")
save(tile(360, 360, 216), *phone, "Logo.scale-240.png")
save(tile(106, 106, 84), *phone, "SmallLogo.scale-240.png")
save(tile(170, 170, 110), *phone, "Square71x71Logo.scale-240.png")
save(tile(744, 360, 216), *phone, "WideLogo.scale-240.png")
save(tile(1152, 1920, 400), *phone, "SplashScreen.scale-240.png")
save(store_logo(120), *phone, "StoreLogo.scale-240.png")

# Windows 10: scale-100 and scale-200.
uwp = ("src", "WhatsApp.Uwp", "Assets")
for scale, k in (("scale-100", 1), ("scale-200", 2)):
    save(tile(150 * k, 150 * k, 90 * k), *uwp, "Square150x150Logo." + scale + ".png")
    save(tile(44 * k, 44 * k, 34 * k), *uwp, "Square44x44Logo." + scale + ".png")
    save(tile(310 * k, 150 * k, 90 * k), *uwp, "Wide310x150Logo." + scale + ".png")
    save(tile(620 * k, 300 * k, 160 * k), *uwp, "SplashScreen." + scale + ".png")
    save(store_logo(50 * k), *uwp, "StoreLogo." + scale + ".png")
    save(tile(24 * k, 24 * k, 20 * k), *uwp, "LockScreenLogo." + scale + ".png")
save(tile(24, 24, 20), *uwp, "Square44x44Logo.targetsize-24_altform-unplated.png")
print("tiles written")
