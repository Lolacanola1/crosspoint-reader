#!/usr/bin/env python3
"""Build the XT-EZ SD-card bundle: sleep backgrounds and reading fonts.

  python tools/xtez/make_sd_bundle.py OUT_DIR

Writes OUT_DIR/sd-card/sleep/*.bmp (480x800, 4 native grays, so the X4 draws
them directly with no dithering pass) and OUT_DIR/sd-card/fonts/<Family>/*.cpfont
(downloaded from CrossPoint's own font releases and checked against their
manifest sizes and CRC32s), plus OUT_DIR/previews.png, a contact sheet.

The backgrounds are drawn procedurally here, so the bundle carries no
third-party artwork.
"""

import json
import math
import os
import random
import struct
import sys
import urllib.request
import zlib

from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 480, 800
SS = 2  # supersampling for smooth edges
LEVELS = (0, 85, 170, 255)

FONT_MANIFEST = (
    "https://github.com/crosspoint-reader/crosspoint-fonts/releases/download/sd-fonts-m1-b4/fonts.json"
)
# Highly rated, screen-tested reading faces (all SIL Open Font License).
FONT_FAMILIES = [
    "Literata",  # designed for e-readers (Google Play Books)
    "Bitter",  # slab serif made for screens
    "Merriweather",  # sturdy serif for low-resolution screens
    "Lora",  # calligraphic serif for long-form text
    "LibreBaskerville",  # classic book face tuned for body text
    "AtkinsonHyperlegibleNext",  # Braille Institute legibility sans
]


# ---------------------------------------------------------------- helpers


def canvas(fill=255):
    return Image.new("L", (W * SS, H * SS), fill)


def font(size, bold=True):
    names = ["DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf", "DejaVuSerif-Bold.ttf"]
    dirs = ["", "/usr/share/fonts/truetype/dejavu/"]
    for d in dirs:
        for n in names:
            try:
                return ImageFont.truetype(d + n, size)
            except OSError:
                pass
    return ImageFont.load_default()


def to_native(img, dither=True):
    """Downsample and map to the panel's four gray levels."""
    small = img.resize((W, H), Image.LANCZOS)
    pal = Image.new("P", (1, 1))
    flat = []
    for v in LEVELS:
        flat += [v, v, v]
    pal.putpalette(flat + [0] * (768 - len(flat)))
    q = small.convert("RGB").quantize(
        palette=pal, dither=Image.FLOYDSTEINBERG if dither else Image.NONE
    )
    # Keep a 4-entry palette so every entry is a native level.
    q.putpalette(flat)
    return q


def noise_field(seed, octaves=4, scale=1.0):
    rnd = random.Random(seed)
    waves = []
    for o in range(octaves):
        for _ in range(3):
            f = (0.004 + 0.006 * o) * scale
            a = rnd.uniform(0, 2 * math.pi)
            waves.append((f * math.cos(a), f * math.sin(a), rnd.uniform(0, 6.3), 1.0 / (o + 1)))

    def value(x, y):
        return sum(amp * math.sin(fx * x + fy * y + ph) for fx, fy, ph, amp in waves)

    return value


def save_bmp4(img, path):
    """4-bit BMP with a 4-entry palette of the panel's native grays: half the
    size of an 8-bit BMP and still a standard format any viewer opens."""
    w, h = img.size
    px = img.load()
    row_bytes = ((w * 4 + 31) // 32) * 4
    palette = b"".join(bytes((v, v, v, 0)) for v in LEVELS)
    offset = 14 + 40 + len(palette)
    out = bytearray()
    out += b"BM" + struct.pack("<IHHI", offset + row_bytes * h, 0, 0, offset)
    out += struct.pack("<IiiHHIIiiII", 40, w, h, 1, 4, 0, row_bytes * h, 2835, 2835, 4, 4)
    out += palette
    for y in range(h - 1, -1, -1):  # bottom-up rows
        row = bytearray(row_bytes)
        for x in range(0, w, 2):
            lo = px[x + 1, y] if x + 1 < w else 0
            row[x // 2] = (px[x, y] << 4) | lo
        out += row
    with open(path, "wb") as fh:
        fh.write(out)


# ---------------------------------------------------------------- designs


def topography():
    img = canvas(255)
    px = img.load()
    field = noise_field(7, scale=0.5)
    w, h = img.size
    for y in range(h):
        for x in range(w):
            v = field(x, y) * 6
            band = math.floor(v)
            frac = v - band
            if frac < 0.06:
                px[x, y] = 0
            elif band % 4 == 0:
                px[x, y] = 228
    return to_native(img, dither=False)


def mountains():
    img = canvas(0)
    d = ImageDraw.Draw(img)
    w, h = img.size
    for y in range(h):  # night sky gradient
        g = int(30 + 110 * (y / h) ** 1.6)
        d.line([(0, y), (w, y)], fill=g)
    rnd = random.Random(3)
    for _ in range(140):
        x, y = rnd.randrange(w), rnd.randrange(int(h * 0.5))
        r = rnd.choice((1, 1, 2, 3))
        d.ellipse([x - r, y - r, x + r, y + r], fill=255)
    d.ellipse([w * 0.62, h * 0.12, w * 0.62 + 150 * SS, h * 0.12 + 150 * SS], fill=250)
    layers = [(0.55, 150, 11), (0.66, 95, 12), (0.76, 45, 13), (0.86, 0, 14)]
    for base, shade, seed in layers:
        f = noise_field(seed, octaves=3, scale=0.6)
        pts = [(0, h)]
        for x in range(0, w + 8, 8):
            pts.append((x, h * base + f(x, 0) * 55 * SS))
        pts.append((w, h))
        d.polygon(pts, fill=shade)
    return to_native(img)


def waves():
    img = canvas(255)
    d = ImageDraw.Draw(img)
    w, h = img.size
    shades = [0, 85, 170, 255]
    rows = 26
    for i in range(rows):
        y0 = h * i / rows
        pts = []
        for x in range(0, w + 6, 6):
            pts.append((x, y0 + 26 * SS * math.sin(x / (55.0 * SS) + i * 0.7) + 8 * SS * math.sin(x / (17.0 * SS) + i)))
        pts += [(w, h), (0, h)]
        d.polygon(pts, fill=shades[i % 4])
    return to_native(img, dither=False)


def night_sky():
    img = canvas(0)
    d = ImageDraw.Draw(img)
    w, h = img.size
    rnd = random.Random(21)
    for _ in range(420):
        x, y = rnd.randrange(w), rnd.randrange(h)
        r = rnd.choice((1, 1, 1, 2, 2, 3))
        d.ellipse([x - r, y - r, x + r, y + r], fill=rnd.choice((170, 255)))
    cx, cy, r = w * 0.5, h * 0.36, 120 * SS
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=255)
    d.ellipse([cx - r + 70 * SS, cy - r - 25 * SS, cx + r + 70 * SS, cy + r - 25 * SS], fill=0)
    f = noise_field(5, octaves=2)
    pts = [(0, h)] + [(x, h * 0.9 + f(x, 0) * 20 * SS) for x in range(0, w + 8, 8)] + [(w, h)]
    d.polygon(pts, fill=85)
    return to_native(img, dither=False)


def truchet():
    img = canvas(255)
    d = ImageDraw.Draw(img)
    s = 60 * SS
    lw = 9 * SS
    rnd = random.Random(9)
    for gy in range(0, img.size[1] + s, s):
        for gx in range(0, img.size[0] + s, s):
            if rnd.random() < 0.5:
                d.arc([gx - s / 2, gy - s / 2, gx + s / 2, gy + s / 2], 0, 90, fill=0, width=lw)
                d.arc([gx + s / 2, gy + s / 2, gx + 1.5 * s, gy + 1.5 * s], 180, 270, fill=0, width=lw)
            else:
                d.arc([gx + s / 2, gy - s / 2, gx + 1.5 * s, gy + s / 2], 90, 180, fill=0, width=lw)
                d.arc([gx - s / 2, gy + s / 2, gx + s / 2, gy + 1.5 * s], 270, 360, fill=0, width=lw)
    return to_native(img, dither=False)


def sunrise():
    img = canvas(255)
    d = ImageDraw.Draw(img)
    w, h = img.size
    cx, cy = w / 2, h * 0.68
    for i in range(36):
        a0 = math.pi + i * math.pi / 36
        a1 = a0 + math.pi / 72
        R = 2 * h
        d.polygon([(cx, cy), (cx + R * math.cos(a0), cy + R * math.sin(a0)), (cx + R * math.cos(a1), cy + R * math.sin(a1))],
                  fill=170 if i % 2 else 255)
    r = 110 * SS
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=0)
    d.rectangle([0, cy, w, h], fill=85)
    for i in range(10):
        y = cy + (i + 1) * 22 * SS
        d.line([(0, y), (w, y)], fill=0 if i % 2 else 170, width=4 * SS)
    return to_native(img, dither=False)


def bookshelf():
    img = canvas(255)
    d = ImageDraw.Draw(img)
    w, h = img.size
    rnd = random.Random(42)
    shelf_h = h // 5
    for s in range(5):
        base = (s + 1) * shelf_h - 18 * SS
        x = 14 * SS
        while x < w - 30 * SS:
            bw = rnd.randint(22, 46) * SS
            bh = rnd.randint(int(shelf_h * 0.55), int(shelf_h * 0.85))
            shade = rnd.choice((0, 85, 170))
            if rnd.random() < 0.12 and x > 40 * SS:  # a leaning book
                d.polygon([(x, base), (x + bh * 0.35, base - bh * 0.94), (x + bh * 0.35 + bw, base - bh * 0.94), (x + bw, base)],
                          fill=shade, outline=0)
                x += int(bh * 0.35) + bw + 4 * SS
                continue
            d.rectangle([x, base - bh, x + bw, base], fill=shade, outline=0, width=2 * SS)
            band = 255 if shade < 170 else 0
            d.rectangle([x + 4 * SS, base - bh + 14 * SS, x + bw - 4 * SS, base - bh + 20 * SS], fill=band)
            d.rectangle([x + 4 * SS, base - 26 * SS, x + bw - 4 * SS, base - 20 * SS], fill=band)
            x += bw + rnd.randint(1, 4) * SS
        d.rectangle([0, base, w, base + 12 * SS], fill=0)
    return to_native(img, dither=False)


def halftone():
    img = canvas(255)
    d = ImageDraw.Draw(img)
    w, h = img.size
    step = 24 * SS
    for gy in range(0, h + step, step):
        for gx in range(0, w + step, step):
            ox = step / 2 if (gy // step) % 2 else 0
            x, y = gx + ox, gy
            t = 0.5 + 0.5 * math.sin(x / (90.0 * SS)) * math.cos(y / (130.0 * SS))
            r = step * 0.48 * t
            d.ellipse([x - r, y - r, x + r, y + r], fill=0)
    return to_native(img, dither=False)


def wordmark():
    img = canvas(255)
    d = ImageDraw.Draw(img)
    w, h = img.size
    f = font(118 * SS)
    text = "XT-EZ"
    bb = d.textbbox((0, 0), text, font=f)
    tx = (w - (bb[2] - bb[0])) / 2 - bb[0]
    ty = h * 0.40 - (bb[3] - bb[1]) / 2 - bb[1]
    d.text((tx, ty), text, font=f, fill=0)
    d.line([(w * 0.2, h * 0.53), (w * 0.8, h * 0.53)], fill=85, width=3 * SS)
    small = font(30 * SS, bold=False)
    sub = "read. rest. repeat."
    bb = d.textbbox((0, 0), sub, font=small)
    d.text(((w - (bb[2] - bb[0])) / 2 - bb[0], h * 0.56), sub, font=small, fill=85)
    for i in range(7):  # moon phases along the bottom
        cx = w * (0.14 + i * 0.12)
        cy = h * 0.82
        r = 18 * SS
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=0)
        off = (i - 3) * r * 0.66
        if i != 3:
            d.ellipse([cx - r + off, cy - r, cx + r + off, cy + r], fill=255)
    return to_native(img, dither=False)


DESIGNS = [
    ("01-wordmark", wordmark),
    ("02-bookshelf", bookshelf),
    ("03-mountains", mountains),
    ("04-night-sky", night_sky),
    ("05-topography", topography),
    ("06-waves", waves),
    ("07-sunrise", sunrise),
    ("08-truchet", truchet),
    ("09-halftone", halftone),
]


# ---------------------------------------------------------------- fonts


def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "xt-ez-bundle"})
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


def download_fonts(out):
    manifest = json.loads(fetch(FONT_MANIFEST))
    base = manifest["baseUrl"]
    families = {f["name"]: f for f in manifest["families"]}
    total = 0
    for name in FONT_FAMILIES:
        fam = families[name]
        d = os.path.join(out, "fonts", name)
        os.makedirs(d, exist_ok=True)
        for f in fam["files"]:
            data = fetch(base + f["name"])
            if len(data) != f["size"]:
                raise SystemExit(f"{f['name']}: size {len(data)} != {f['size']}")
            crc = zlib.crc32(data) & 0xFFFFFFFF
            want = f["crc32"] if isinstance(f["crc32"], int) else int(str(f["crc32"]), 16)
            if crc != want:
                raise SystemExit(f"{f['name']}: crc32 {crc:08x} != {want:08x}")
            with open(os.path.join(d, f["name"]), "wb") as fh:
                fh.write(data)
            total += len(data)
        print(f"font {name}: {len(fam['files'])} files ok")
    print(f"fonts total {total / 1e6:.1f} MB")


# ---------------------------------------------------------------- main


def main():
    out_root = sys.argv[1] if len(sys.argv) > 1 else "xtez-bundle"
    sd = os.path.join(out_root, "sd-card")
    sleep_dir = os.path.join(sd, "sleep")
    os.makedirs(sleep_dir, exist_ok=True)

    thumbs = []
    for name, fn in DESIGNS:
        img = fn()
        assert img.size == (W, H)
        used = {v for v in img.getdata()}
        assert used <= {0, 1, 2, 3}, used
        path = os.path.join(sleep_dir, name + ".bmp")
        save_bmp4(img, path)
        thumbs.append(img.convert("L").resize((W // 3, H // 3), Image.LANCZOS))
        print(f"background {name}: ok")

    sheet = Image.new("L", (3 * (W // 3) + 40, 3 * (H // 3) + 40), 255)
    for i, t in enumerate(thumbs):
        sheet.paste(t, (10 + (i % 3) * (W // 3 + 10), 10 + (i // 3) * (H // 3 + 10)))
    sheet.save(os.path.join(out_root, "previews.png"))

    if "--no-fonts" not in sys.argv:
        download_fonts(sd)


if __name__ == "__main__":
    main()
