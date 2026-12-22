"""The full-screen tiles and knob ring (owner-approved Previews/Fullscreen_four_2026-11-27, tools/preview_fs_four.py):
a rounded dark tile with a gentle top-to-bottom shade and a bold centred title (optional grey sub line, orange "On" /
"Active" badge and frame), and the blue knob ring with its glow, drawn as its own transparent picture so the
full-screen program can show it over whichever tile the knob is on."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

from system_fonts import FONTS  # Arial installed on this computer (not shipped)
TEXT, DIM, RING, ORANGE = (236, 240, 244), (140, 151, 166), (96, 170, 236), (236, 84, 32)
TILE_TOP, TILE_BOT = (36, 40, 48), (22, 24, 30)
BG = 0x08090B   # the pages' background
# list rows and bars behind text: corner, colour
PANELS = {"bar": (8, (26, 30, 38)), "status": (10, (26, 30, 38)), "row0": (6, (20, 23, 29)), "row1": (6, (16, 18, 23))}
RING_PAD = 10   # the ring picture is this much bigger than the tile on every side


def font(size, bold=False):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


def tile(w, h, title, sub=None, badge=None, title_size=26):
    """One tile picture, w x h, transparent outside the rounded corners."""
    t = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    g = Image.new("RGBA", (w, h))
    gd = ImageDraw.Draw(g)
    for y in range(h):
        k = y / max(1, h - 1)
        gd.line([(0, y), (w, y)], fill=tuple(int(a + (b - a) * k) for a, b in zip(TILE_TOP, TILE_BOT)) + (255,))
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], 12, fill=255)
    t.paste(g, (0, 0), mask)
    d = ImageDraw.Draw(t)
    if badge:
        d.rounded_rectangle([0, 0, w - 1, h - 1], 12, outline=ORANGE, width=2)
    cy = h / 2 - (14 if sub or badge else 0)
    lines = title.split("\n")
    for i, line in enumerate(lines):
        d.text((w / 2, cy + (i - (len(lines) - 1) / 2) * (title_size + 4)), line, font=font(title_size, True),
               fill=TEXT, anchor="mm")
    if sub:
        d.text((w / 2, cy + 22 + (len(lines) - 1) * 15), sub, font=font(18), fill=DIM, anchor="mt")
    if badge:
        bw = 70
        bx, by = w / 2 - bw / 2, h - 34
        d.rounded_rectangle([bx, by, bx + bw, by + 20], 10, fill=ORANGE)
        d.text((w / 2, by + 10), badge, font=font(13, True), fill=(255, 255, 255), anchor="mm")
    return t


def panel(im, box, kind):
    """A list row or a bar behind text on a page background (tools/menu_look.py has the looks' own)."""
    corner, colour = PANELS[kind]
    ImageDraw.Draw(im).rounded_rectangle(box, corner, fill=colour)


def chosen(w, h, title, size):
    """A chosen tile: a solid bar along the bottom (car 2026-12-19: a frame looked like the knob ring)."""
    t = tile(w, h, title, None, None, size)
    ImageDraw.Draw(t).rounded_rectangle([16, h - 13, w - 17, h - 7], 3, fill=ORANGE)
    return t


def ring(w, h):
    """The knob ring for a w x h tile: a (w + 2 RING_PAD) x (h + 2 RING_PAD) picture, to be drawn RING_PAD up and
    left of the tile (as the preview: 4 px outside the tile, 4 px wide, a soft glow)."""
    W, H = w + 2 * RING_PAD, h + 2 * RING_PAD
    p = RING_PAD
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(glow).rounded_rectangle([p - 4, p - 4, p + w + 3, p + h + 3], 15, outline=RING + (160,), width=6)
    out = glow.filter(ImageFilter.GaussianBlur(4))
    ImageDraw.Draw(out).rounded_rectangle([p - 4, p - 4, p + w + 3, p + h + 3], 15, outline=RING + (255,), width=4)
    return out
