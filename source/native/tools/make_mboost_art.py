"""MBoost "Option A" art (2026-11-23): matte charcoal tiles, 16-segment LED bars, round dials, bottom strips.

Rewrites only MBoost's own images inside plugin/MBoost_ALL_Images.zip, all within MBoost's existing ranges:
  55000 + palette*16 + step   horizontal 16-segment bar (194x20); 55000 = all segments off; palettes 0-15
  55500                       bottom strip, normal (1172x43)
  56100 + palette*16 + step   vertical 16-segment bar (36x316); 56100 = all off; palettes 0-8 (8 = gradient)
  56300                       page background with the nine tiles (1172x400, drawn at 24,13)
  58399                       bottom strip, alert (1172x43)
  58400                       transparent 1x1 (unchanged)
  58401 + palette*13 + step   round dial (96x96), 12 steps; palettes 0-15
  55300 + palette*16 + step   tall tile's boost arc (62x290), 16 steps; 55300 = unlit; palettes 0-8 (8 = gradient)
  55450 + unit                tall tile's small unit caption (96x26), UNITS order (mboost.cpp kUnitNames)
Palettes 0-7 = kColorNames (BMW Orange, Blue, Green, White, Purple, Pink, Cyan, Red); 8-15 = the per-gauge
Multicolor swatches. The "Range" colour (9) needs no art of its own: it picks Blue/White/BMW Orange/Red by value.
Older images in the same ranges that the code no longer references are removed.

Usage: python tools/make_mboost_art.py   (from native/)
The tile grid here must match plugin/MBoost.xml page 100 (TILE_* below)."""
import io
import math
import zipfile
from pathlib import Path

from png_small import check_size, small_png
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ZIP = ROOT / "plugin" / "MBoost_ALL_Images.zip"
SS = 4  # supersampling for smooth edges

PALETTE = ["#F28C00", "#3D8BFF", "#3DCB7A", "#D8DEE4", "#A57CFF", "#FF5FAE", "#22D3E6", "#E4002B"]
MULTICOLOR = ["#3D8BFF", "#36D1B0", "#B89CFF", "#FFB25C", "#3DCB7A", "#5FB8FF", "#FF9F45", "#5FD6B0"]
COLORS = PALETTE + MULTICOLOR                      # 16 palettes
GRADIENT = (["#2F6FD6"] * 2 + ["#3D8BFF"] * 3 + ["#AFC3D6"] * 2 + ["#D8DEE4"] * 3 +
            ["#FFB25C"] * 2 + ["#F28C00"] * 2 + ["#E4002B"] * 2)   # vertical palette 8, bottom to top
STEPS, DIAL_STEPS = 16, 12

# Page geometry (page origin 24,13). Tiles 222x192, hero 220x400, gap 16.
PAGE_X, PAGE_Y, PAGE_W, PAGE_H = 24, 13, 1172, 400
TILE_W, TILE_H, GAP, HERO_W = 222, 192, 16, 220
BAR_W, BAR_H, VBAR_W, VBAR_H, DIAL = 194, 20, 36, 316, 96
ARC_W, ARC_H, UNIT_W, UNIT_H = 62, 290, 96, 26
# Must match kUnitNames in src/mboost.cpp (the strings gauge_core.c's bd_unit_selected returns).
UNITS = ["psi", "bar", "kPa", "deg", "°C", "°F", "%", "V", "rpm", "km/h", "mph", "g/s", "L/h"]

CHARCOAL_TOP, CHARCOAL_BOTTOM = (26, 30, 35), (17, 20, 23)
EDGE, HIGHLIGHT, OFF_SEGMENT, WELL = (44, 50, 58), (255, 255, 255, 34), (36, 41, 48), (11, 13, 16)


def rgb(hex_colour):
    h = hex_colour.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def lighter(colour, amount):
    return tuple(min(255, int(c + (255 - c) * amount)) for c in colour)


def darker(colour, amount):
    return tuple(int(c * (1 - amount)) for c in colour)


def png(image):
    return small_png(image)   # tools/png_small.py: small enough for the head unit


def finish(big, size):
    return big.resize(size, Image.LANCZOS)


def tile(image, draw, x, y, w, h, accent=None):
    """A matte charcoal panel with a 1 px top highlight (drawn at SS scale)."""
    s = SS
    r = 10 * s
    # vertical gradient fill: draw it as horizontal lines clipped by the rounded mask
    mask = Image.new("L", (w * s, h * s), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w * s - 1, h * s - 1], r, fill=255)
    fill = Image.new("RGBA", (w * s, h * s))
    fd = ImageDraw.Draw(fill)
    for row in range(h * s):
        t = row / max(1, h * s - 1)
        c = tuple(int(CHARCOAL_TOP[i] + (CHARCOAL_BOTTOM[i] - CHARCOAL_TOP[i]) * t) for i in range(3))
        fd.line([(0, row), (w * s, row)], fill=c + (255,))
    image.paste(fill, (x * s, y * s), mask)
    draw.rounded_rectangle([x * s, y * s, (x + w) * s - 1, (y + h) * s - 1], r, outline=EDGE + (255,), width=s)
    # crisp top inner highlight
    draw.line([((x + 10) * s, (y + 1) * s + s // 2), ((x + w - 10) * s, (y + 1) * s + s // 2)],
              fill=HIGHLIGHT, width=s)
    if accent:
        draw.line([((x + 14) * s, (y + 5) * s), ((x + 74) * s, (y + 5) * s)], fill=rgb(accent) + (255,), width=2 * s)


def background():
    big = Image.new("RGBA", (PAGE_W * SS, PAGE_H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    for row in range(2):
        for col in range(4):
            tile(big, d, col * (TILE_W + GAP), row * (TILE_H + GAP), TILE_W, TILE_H)
    tile(big, d, 4 * (TILE_W + GAP), 0, HERO_W, PAGE_H, accent=PALETTE[0])
    return finish(big, (PAGE_W, PAGE_H))


def segment(d, box, colour, lit):
    x0, y0, x1, y1 = box
    if not lit:
        d.rounded_rectangle(box, 2 * SS, fill=OFF_SEGMENT + (255,))
        return
    d.rounded_rectangle(box, 2 * SS, fill=colour + (255,))
    # brighter top edge and a slightly darker lower half: an LED look
    d.rectangle([x0 + SS, y0 + SS, x1 - SS, y0 + 2 * SS], fill=lighter(colour, 0.45) + (255,))
    d.rectangle([x0 + SS, (y0 + y1) // 2 + SS, x1 - SS, y1 - SS], fill=darker(colour, 0.12) + (255,))


def hbar(colours, lit):
    """colours: one per segment (left to right)."""
    w, h = BAR_W * SS, BAR_H * SS
    big = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 4 * SS, fill=WELL + (255,), outline=EDGE + (255,), width=SS)
    pad, gap = 3 * SS, 2 * SS
    seg_w = (w - 2 * pad - (STEPS - 1) * gap) / STEPS
    for i in range(STEPS):
        x0 = pad + i * (seg_w + gap)
        segment(d, (int(x0), pad, int(x0 + seg_w), h - pad - 1), colours[i], i < lit)
    return finish(big, (BAR_W, BAR_H))


def vbar(colours, lit):
    """colours: one per segment (bottom to top)."""
    w, h = VBAR_W * SS, VBAR_H * SS
    big = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 5 * SS, fill=WELL + (255,), outline=EDGE + (255,), width=SS)
    pad, gap = 4 * SS, 3 * SS
    seg_h = (h - 2 * pad - (STEPS - 1) * gap) / STEPS
    for i in range(STEPS):
        y1 = h - pad - i * (seg_h + gap)
        segment(d, (pad, int(y1 - seg_h), w - pad - 1, int(y1)), colours[i], i < lit)
    return finish(big, (VBAR_W, VBAR_H))


def dial(colour, step):
    s = DIAL * SS
    big = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    c = s / 2
    d.ellipse([2 * SS, 2 * SS, s - 2 * SS, s - 2 * SS], fill=(15, 18, 21, 255), outline=EDGE + (255,), width=SS)
    r = 37 * SS
    box = [c - r, c - r, c + r, c + r]
    start, sweep = 135, 270
    d.arc(box, start, start + sweep, fill=OFF_SEGMENT + (255,), width=7 * SS)
    if step:
        d.arc(box, start, start + sweep * step / DIAL_STEPS, fill=colour + (255,), width=7 * SS)
    for k in range(DIAL_STEPS + 1):   # ticks
        a = math.radians(start + sweep * k / DIAL_STEPS)
        r0, r1 = 27 * SS, (30 if k % 3 else 32) * SS
        d.line([(c + r0 * math.cos(a), c + r0 * math.sin(a)), (c + r1 * math.cos(a), c + r1 * math.sin(a))],
               fill=(120, 130, 142, 255), width=SS)
    a = math.radians(start + sweep * step / DIAL_STEPS)
    tip = 33 * SS
    d.line([(c, c), (c + tip * math.cos(a), c + tip * math.sin(a))], fill=(236, 240, 244, 255), width=3 * SS)
    d.ellipse([c - 5 * SS, c - 5 * SS, c + 5 * SS, c + 5 * SS], fill=colour + (255,))
    return finish(big, (DIAL, DIAL))


def hero_arc(colours, lit):
    """A ")" shaped arc for the tall tile: part of a large circle whose centre is far to the left. Segments light
    from the bottom up; colours one per segment (bottom to top)."""
    w, h = ARC_W * SS, ARC_H * SS
    big = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    radius = 240 * SS
    cx, cy = w - 14 * SS - radius, h / 2
    half = math.degrees(math.asin((h / 2 - 8 * SS) / radius))
    box = [cx - radius, cy - radius, cx + radius, cy + radius]
    gap = 1.1
    span = (2 * half - (STEPS - 1) * gap) / STEPS
    for i in range(STEPS):
        a1 = half - i * (span + gap)          # PIL angles: 0 = right, clockwise; bottom segment first
        a0 = a1 - span
        colour = colours[i] if i < lit else OFF_SEGMENT
        d.arc(box, a0, a1, fill=colour + (255,), width=9 * SS)
    # outer tick marks every 4 segments and a bright marker at the lit end
    for k in range(0, STEPS + 1, 4):
        a = math.radians(half - k * (span + gap) + gap / 2)
        r0, r1 = radius + 6 * SS, radius + 11 * SS
        d.line([(cx + r0 * math.cos(a), cy + r0 * math.sin(a)), (cx + r1 * math.cos(a), cy + r1 * math.sin(a))],
               fill=(120, 130, 142, 255), width=SS)
    if lit:
        a = math.radians(half - lit * (span + gap) + gap)
        r0, r1 = radius - 9 * SS, radius + 12 * SS
        d.line([(cx + r0 * math.cos(a), cy + r0 * math.sin(a)), (cx + r1 * math.cos(a), cy + r1 * math.sin(a))],
               fill=(240, 244, 248, 255), width=2 * SS)
    return finish(big, (ARC_W, ARC_H))


def unit_picture(text):
    w, h = UNIT_W * SS, UNIT_H * SS
    big = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    font = ImageFont.truetype(str(__import__("system_fonts").FONTS / "arial.ttf"), 20 * SS)
    ImageDraw.Draw(big).text((0, 1 * SS), text.upper().replace("KM/H", "km/h"), font=font,
                             fill=(160, 170, 182, 255))
    return finish(big, (UNIT_W, UNIT_H))


def strip(alert):
    w, h = PAGE_W * SS, 43 * SS
    big = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    top, bottom = ((122, 14, 30), (74, 8, 18)) if alert else ((24, 28, 33), (17, 20, 23))
    for row in range(h):
        t = row / (h - 1)
        d.line([(0, row), (w, row)], fill=tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3)) + (255,))
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], 8 * SS, fill=255)
    big.putalpha(mask)
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 8 * SS, outline=(rgb(PALETTE[7]) if alert else EDGE) + (255,),
                        width=SS)
    d.line([(10 * SS, SS + SS // 2), (w - 10 * SS, SS + SS // 2)], fill=HIGHLIGHT, width=SS)
    return finish(big, (PAGE_W, 43))


# Only the Range look is offered (owner, 2026-11-23: the Gauge color setting is gone so the image file stays small
# enough for the head unit): Range uses BMW Orange, Blue, White and Red for bars and dials, and those plus the
# gradient (8) for the tall tile.
RANGE_PALETTES = (0, 1, 3, 7)
RANGE_VERTICAL = (0, 1, 3, 7, 8)


def build():
    images = {56300: background(), 55500: strip(False), 58399: strip(True)}
    for p, colour in enumerate(COLORS):
        if p not in RANGE_PALETTES:
            continue
        for step in range(1, STEPS + 1):
            images[55000 + p * STEPS + step] = hbar([rgb(colour)] * STEPS, step)
        # No round dials: the Gauge style option is gone (bars only), so 58401+ is not drawn.
    images[55000] = hbar([OFF_SEGMENT] * STEPS, 0)
    vertical = [[rgb(c)] * STEPS for c in PALETTE] + [[rgb(c) for c in GRADIENT]]
    for p, colours in enumerate(vertical):
        if p not in RANGE_VERTICAL:
            continue
        for step in range(1, STEPS + 1):
            images[56100 + p * STEPS + step] = vbar(colours, step)
    images[56100] = vbar([OFF_SEGMENT] * STEPS, 0)
    for p, colours in enumerate(vertical):
        if p not in RANGE_VERTICAL:
            continue
        for step in range(1, STEPS + 1):
            images[55300 + p * STEPS + step] = hero_arc(colours, step)
    images[55300] = hero_arc([OFF_SEGMENT] * STEPS, 0)
    for k, unit in enumerate(UNITS):
        images[55450 + k] = unit_picture(unit)

    # Keep every image outside MBoost's redrawn ranges (58400 and anything else); drop stale ones inside them.
    redrawn = [range(55000, 55513), range(56100, 56281), range(56300, 56301), range(58399, 58610)]
    with zipfile.ZipFile(ZIP) as old:
        kept = {n: old.read(n) for n in old.namelist()
                if not (n.endswith(".png") and n[:-4].isdigit() and int(n[:-4]) != 58400 and
                        any(int(n[:-4]) in r for r in redrawn))}
    tmp = ZIP.with_suffix(".tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as out:
        for name in sorted(kept):
            out.writestr(name, kept[name])
        for image_id in sorted(images):
            out.writestr(f"{image_id}.png", png(images[image_id]))
    tmp.replace(ZIP)
    check_size(ZIP)
    print(f"MBoost art: {len(images)} images written, {len(kept)} kept")


if __name__ == "__main__":
    build()
