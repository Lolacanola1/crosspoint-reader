"""Draw the XT-EZ home icons and write src/xtez/XtezIcons.h.

Original line-style icons, drawn at 4x with Pillow and reduced to crisp
1-bit 72x72 bitmaps (row-major, MSB first, bit 1 = ink). Run from the repo
root:  python tools/xtez/make_icons.py [preview.png]

With a path argument it also renders a full 480x800 mock of the home screen
for review on a PC.
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

N = 72          # final icon size
S = 4           # supersampling
B = N * S       # drawing canvas
W = 6 * S       # stroke width


def canvas():
    im = Image.new("L", (B, B), 0)
    return im, ImageDraw.Draw(im)


def rrect(d, box, r, width=W, fill=None):
    d.rounded_rectangle(box, radius=r, outline=255 if fill is None else None, width=width, fill=fill)


def line(d, pts, width=W):
    d.line(pts, fill=255, width=width, joint="curve")
    for x, y in (pts[0], pts[-1]):  # round caps
        d.ellipse((x - width / 2, y - width / 2, x + width / 2, y + width / 2), fill=255)


def icon_read():
    im, d = canvas()
    u = B / 72
    # Open book: two pages meeting at a spine, gently curved tops.
    left = [(36 * u, 20 * u), (24 * u, 14 * u), (8 * u, 15 * u), (8 * u, 56 * u), (24 * u, 55 * u), (36 * u, 61 * u)]
    right = [(36 * u, 20 * u), (48 * u, 14 * u), (64 * u, 15 * u), (64 * u, 56 * u), (48 * u, 55 * u), (36 * u, 61 * u)]
    d.line(left, fill=255, width=W, joint="curve")
    d.line(right, fill=255, width=W, joint="curve")
    line(d, [(36 * u, 20 * u), (36 * u, 61 * u)])
    for i, y in enumerate((26, 34, 42)):  # text lines on the left page
        line(d, [(15 * u, y * u), (29 * u, (y + 2) * u)], width=W * 2 // 3)
    # A ribbon bookmark on the right page.
    d.polygon([(50 * u, 14 * u), (57 * u, 14 * u), (57 * u, 32 * u), (53.5 * u, 28 * u), (50 * u, 32 * u)], fill=255)
    return im


def icon_today():
    im, d = canvas()
    u = B / 72
    rrect(d, (8 * u, 13 * u, 64 * u, 64 * u), 8 * u)
    d.rectangle((8 * u, 13 * u, 64 * u, 27 * u), fill=255)
    d.rounded_rectangle((8 * u, 13 * u, 64 * u, 27 * u), radius=8 * u, fill=255)
    for x in (22, 50):  # binder rings
        d.rounded_rectangle(((x - 3) * u, 6 * u, (x + 3) * u, 20 * u), radius=3 * u, fill=0)
        d.rounded_rectangle(((x - 2) * u, 7 * u, (x + 2) * u, 19 * u), radius=2 * u, fill=255)
    # A check mark for "today, done".
    line(d, [(23 * u, 45 * u), (32 * u, 54 * u), (50 * u, 36 * u)], width=int(W * 1.3))
    return im


def icon_tools():
    im, d = canvas()
    u = B / 72
    # Wrench, drawn upright then rotated 45 degrees.
    w, dw = Image.new("L", (B, B), 0), None
    dw = ImageDraw.Draw(w)
    cx = B / 2
    dw.rounded_rectangle((cx - 5 * u, 24 * u, cx + 5 * u, 66 * u), radius=5 * u, fill=255)
    dw.ellipse((cx - 15 * u, 2 * u, cx + 15 * u, 32 * u), fill=255)
    dw.rectangle((cx - 5 * u, 0, cx + 5 * u, 15 * u), fill=0)  # jaw opening
    dw.ellipse((cx - 5 * u, 10 * u, cx + 5 * u, 20 * u), fill=0)
    dw.ellipse((cx - 2.2 * u, 57 * u, cx + 2.2 * u, 61.4 * u), fill=0)  # hang hole
    w = w.rotate(-45, resample=Image.BICUBIC, center=(B / 2, B / 2))
    im.paste(255, (0, 0), w)
    return im


def icon_play():
    im, d = canvas()
    u = B / 72
    # Two solid dice with knocked-out pips; the back one tilted, set apart
    # from the front one by a clear gap.
    back = Image.new("L", (B, B), 0)
    db = ImageDraw.Draw(back)
    db.rounded_rectangle((36 * u, 6 * u, 64 * u, 34 * u), radius=6 * u, fill=255)
    for px, py in ((44, 14), (56, 26)):
        db.ellipse(((px - 3.4) * u, (py - 3.4) * u, (px + 3.4) * u, (py + 3.4) * u), fill=0)
    back = back.rotate(-15, resample=Image.BICUBIC, center=(50 * u, 20 * u))
    im.paste(255, (0, 0), back)
    d.rounded_rectangle((3 * u, 23 * u, 51 * u, 71 * u), radius=11 * u, fill=0)  # gap
    d.rounded_rectangle((7 * u, 27 * u, 47 * u, 67 * u), radius=8 * u, fill=255)
    for px, py in ((17, 37), (37, 37), (27, 47), (17, 57), (37, 57)):
        d.ellipse(((px - 4) * u, (py - 4) * u, (px + 4) * u, (py + 4) * u), fill=0)
    return im


def icon_photo():
    im, d = canvas()
    u = B / 72
    rrect(d, (6 * u, 12 * u, 66 * u, 60 * u), 7 * u)
    d.ellipse((46 * u, 19 * u, 56 * u, 29 * u), fill=255)  # sun
    d.polygon([(12 * u, 54 * u), (28 * u, 30 * u), (40 * u, 46 * u), (46 * u, 38 * u), (60 * u, 54 * u)], fill=255)
    return im


def icon_settings():
    im, d = canvas()
    u = B / 72
    c = B / 2
    teeth, ro, ri = 8, 31 * u, 24 * u
    pts = []
    for i in range(teeth * 4):
        a = (i / (teeth * 4)) * 2 * math.pi
        r = ro if (i % 4) in (1, 2) else ri
        pts.append((c + r * math.cos(a), c + r * math.sin(a)))
    d.polygon(pts, fill=255)
    d.ellipse((c - 11 * u, c - 11 * u, c + 11 * u, c + 11 * u), fill=0)
    return im


ICONS = [
    ("kIconRead", icon_read),
    ("kIconToday", icon_today),
    ("kIconTools", icon_tools),
    ("kIconPlay", icon_play),
    ("kIconPhoto", icon_photo),
    ("kIconSettings", icon_settings),
]


def reduce(im):
    small = im.resize((N, N), Image.LANCZOS)
    return small.point(lambda v: 255 if v >= 110 else 0)


def pack(im):
    out = []
    px = im.load()
    for y in range(N):
        for xb in range(0, N, 8):
            b = 0
            for k in range(8):
                if px[xb + k, y]:
                    b |= 0x80 >> k
            out.append(b)
    return out


def write_header(path, icons):
    lines = [
        "#pragma once",
        "// Generated by tools/xtez/make_icons.py - do not edit by hand.",
        "// XT-EZ home icons: 72x72, 1 bit per pixel, row-major, MSB first, 1 = ink.",
        "#include <cstdint>",
        "",
        "namespace xtez {",
        f"constexpr int kIconSize = {N};",
    ]
    for name, im in icons:
        data = pack(im)
        lines.append(f"inline constexpr uint8_t {name}[{len(data)}] = {{")
        for i in range(0, len(data), 18):
            lines.append("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 18]) + ",")
        lines.append("};")
    lines += ["}  // namespace xtez", ""]
    Path(path).write_text("\n".join(lines), newline="\n")


def preview(path, icons):
    """A 480x800 mock of the home screen, matching XtezHomeActivity's layout."""
    Wd, Ht = 480, 800
    im = Image.new("L", (Wd, Ht), 255)
    d = ImageDraw.Draw(im)
    fdir = Path("C:/Windows/Fonts")
    f = lambda n, s: ImageFont.truetype(str(fdir / n), s)
    small, label, big, title = f("segoeui.ttf", 15), f("segoeuib.ttf", 22), f("segoeuib.ttf", 28), f("segoeuib.ttf", 24)
    # Header: clock left, battery right, title centered.
    d.text((18, 14), "9:41 AM", font=small, fill=0)
    d.rectangle((420, 17, 450, 31), outline=0, width=2)
    d.rectangle((450, 21, 453, 27), fill=0)
    d.rectangle((423, 20, 442, 28), fill=0)
    d.text((Wd / 2, 54), "XT-EZ", font=title, fill=0, anchor="mm")
    # Hero card.
    top, side, gap = 84, 16, 12
    d.rounded_rectangle((side, top, Wd - side, top + 96), radius=12, outline=0, width=2)
    d.text((side + 18, top + 14), "Saturday, December 12", font=big, fill=0)
    d.text((side + 18, top + 58), "Continue: The Left Hand of Darkness", font=small, fill=0)
    # Grid.
    gtop = top + 96 + gap
    hints = 48
    th = (Ht - hints - gtop - 2 * gap) // 3
    tw = (Wd - 2 * side - gap) // 2
    labels = [("Read", "Library and books"), ("Today", "2 of 4 priorities"), ("Tools", "Measure, focus, more"),
              ("Play", "Daily Word, Sudoku"), ("Photo", "From your iPhone"), ("Settings", "Sleep, fonts, clock")]
    for i, ((name, ic), (lab, sub)) in enumerate(zip(icons, labels)):
        r, c = divmod(i, 2)
        x, y = side + c * (tw + gap), gtop + r * (th + gap)
        sel = i == 0
        ink = 255 if sel else 0
        if sel:
            d.rounded_rectangle((x, y, x + tw, y + th), radius=14, fill=0)
        else:
            d.rounded_rectangle((x, y, x + tw, y + th), radius=14, outline=0, width=2)
        ix, iy = x + (tw - N) // 2, y + 20
        mask = ic.point(lambda v: 255 if v else 0)
        im.paste(ink, (ix, iy), mask)
        d.text((x + tw / 2, iy + N + 22), lab, font=label, fill=ink, anchor="mm")
        d.text((x + tw / 2, iy + N + 50), sub, font=small, fill=ink, anchor="mm")
    # Button hints.
    for k, t in enumerate(("", "Open", "Left", "Right")):
        bx = 16 + k * 116
        d.rounded_rectangle((bx, Ht - 40, bx + 104, Ht - 6), radius=8, outline=0, width=1)
        d.text((bx + 52, Ht - 23), t, font=small, fill=0, anchor="mm")
    im.save(path)


def main():
    icons = [(name, reduce(fn())) for name, fn in ICONS]
    write_header("src/xtez/XtezIcons.h", icons)
    if len(sys.argv) > 1:
        preview(sys.argv[1], icons)


if __name__ == "__main__":
    main()
