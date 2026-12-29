"""MLaunch "Drag-Tree Staging" (from a reference picture, 2026-11-23): draws every MLaunch image and lays out page 100 of
plugin/MLaunch.xml in three matte charcoal columns using the full page (the head unit draws the title above it).

Images (plugin/MLaunch_ALL_Images.zip, rewritten whole):
  58200 + mode      the page for each mode: three panels, "SEC", the LAST / PREV / THIRD labels with their "s",
                    the speed unit and a small mode tag in the mode's accent colour (model 50)
  58210 / 58230 + g big time glyphs, white / gold for a new best (models 60-64); g = 0-9, '.', blank
  58250 + g         small glyphs for the run history (models 75-89)
  58270 + status    the drag tree (model 51): idle, ready, running, done, best, aborted, no data, waiting
  58278 / 58279     the NEW BEST pill: none / shown (model 53, new)
  58280 + step      the 31-segment progress bar, step 0-31 (model 52)
  58312 + g         live speed glyphs (models 70-72): bigger than the history, so a set of their own
  58324 / 58325     the "s" after a history time / nothing for an empty row (models 55-57, new)
  58330 + 8 * mode + status   the status line under the speed, e.g. "READY 0-60 MPH" (model 54, new)
The 5-glyph times are always "s.hh" right-aligned, so the point is always in the middle slot: that slot is drawn
narrow (its picture overlaps its neighbours' empty edges), which keeps the digits tightly spaced.

Usage: python tools/make_mlaunch_art.py   (from native/)"""
import io
import re
import zipfile
from pathlib import Path

from png_small import check_size, small_png
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ZIP = ROOT / "plugin" / "MLaunch_ALL_Images.zip"
XML = ROOT / "plugin" / "MLaunch.xml"
from system_fonts import FONTS  # Arial installed on this computer (not shipped)
SS = 3
W, H = 1280, 480
KEEP = set()

TOP, PANEL_H = 14, 452
LEFT, CENTRE, RIGHT = (30, TOP, 238, PANEL_H), (284, TOP, 688, PANEL_H), (988, TOP, 262, PANEL_H)
MODES = [("0-60", "MPH", (238, 140, 44)), ("60-130", "MPH", (226, 60, 52)),
         ("0-100", "KM/H", (80, 156, 236)), ("100-200", "KM/H", (166, 120, 236))]
STATUS_WORDS = [("IDLE", (150, 156, 166)), ("READY", (88, 200, 104)), ("RUNNING", (238, 140, 44)),
                ("DONE", (236, 240, 244)), ("NEW BEST", (232, 196, 96)), ("ABORTED", (230, 64, 56)),
                ("NO DATA", (150, 156, 166)), ("WAITING", (226, 170, 60))]
GLYPHS = "0123456789. "

# Big time: 5 slots, the point always in slot 2 (narrow).
BIG_W, BIG_H, BIG_FONT = 88, 150, 150
BIG_Y = TOP + 62
BIG_DOT_GAP = 44                                 # how much room the point takes
BIG_X0 = CENTRE[0] + CENTRE[2] // 2 - (3 * BIG_W + BIG_DOT_GAP) // 2 - BIG_W   # "3.84" (slots 1-4) centred
# History rows: 5 small slots each, "s" drawn after them in the page.
SMALL_W, SMALL_H, SMALL_FONT, SMALL_DOT_GAP = 19, 36, 31, 9
ROWS_Y = (TOP + 30, TOP + 86, TOP + 142)
ROW_END = RIGHT[0] + RIGHT[2] - 34               # right edge of the digits; "s" follows
# Live speed: 3 slots right-aligned, unit after.
SPEED_W, SPEED_H, SPEED_FONT = 56, 104, 100
SPEED_END, SPEED_Y = RIGHT[0] + 172, TOP + 226
BAR = (CENTRE[0] + 34, TOP + 372, CENTRE[2] - 68, 46)
PILL = (CENTRE[0] + CENTRE[2] - 196, TOP + 16, 176, 42)
STATUS_LINE = (RIGHT[0] + 6, TOP + 394, RIGHT[2] - 12, 40)

WHITE, SOFT, DIM = (236, 240, 244), (176, 182, 192), (120, 126, 136)
GOLD = (232, 196, 96)
PANEL, PANEL_EDGE = (27, 30, 35), (56, 61, 69)


def font(size, bold=False):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


def canvas(w, h):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    return big, ImageDraw.Draw(big)


def done(big, w, h):
    return big.resize((w, h), Image.LANCZOS)


def s(points):
    return [(x * SS, y * SS) for x, y in points]


def glow(big, radius, strength):
    halo = big.filter(ImageFilter.GaussianBlur(radius * SS))
    halo.putalpha(halo.split()[3].point(lambda v: min(255, int(v * strength))))
    out = Image.new("RGBA", big.size, (0, 0, 0, 0))
    out.alpha_composite(halo)
    out.alpha_composite(big)
    return out


def panel(d, box, accent=None):
    x, y, w, h = box
    d.rounded_rectangle(s([(x, y), (x + w, y + h)]), radius=9 * SS, fill=PANEL + (255,), outline=PANEL_EDGE + (255,),
                        width=SS)
    d.line(s([(x + 10, y + 2), (x + w - 10, y + 2)]), fill=(70, 76, 86, 255), width=SS)   # top inner highlight
    if accent:
        d.line(s([(x + 14, y + 1), (x + 120, y + 1)]), fill=accent + (255,), width=2 * SS)


def page(mode):
    tag, unit, accent = MODES[mode]
    img = Image.new("RGBA", (W * SS, H * SS), (12, 14, 17, 255))
    d = ImageDraw.Draw(img)
    for box in (LEFT, CENTRE, RIGHT):
        panel(d, box, accent if box is CENTRE else None)
    # Centre: mode tag top left, "SEC" under the time, the bar's track.
    d.text(((CENTRE[0] + 22) * SS, (CENTRE[1] + 34) * SS), f"{tag} {unit}", font=font(24 * SS, True),
           fill=accent + (255,), anchor="lm")
    d.text(((CENTRE[0] + CENTRE[2] / 2) * SS, (TOP + 262) * SS), "SEC", font=font(34 * SS), fill=SOFT + (255,), anchor="mm")
    # Right: history labels and their "s", a divider, the speed unit.
    for label, y in zip(("LAST", "PREV", "THIRD"), ROWS_Y):
        d.text(((RIGHT[0] + 20) * SS, (y + SMALL_H / 2) * SS), label, font=font(27 * SS), fill=SOFT + (255,),
               anchor="lm")
    d.line(s([(RIGHT[0] + 18, TOP + 206), (RIGHT[0] + RIGHT[2] - 18, TOP + 206)]), fill=(62, 68, 78, 255), width=SS)
    d.text(((SPEED_END + 8) * SS, (SPEED_Y + 80) * SS), unit, font=font(26 * SS), fill=SOFT + (255,), anchor="ls")
    return img.resize((W, H), Image.LANCZOS).convert("RGB")


def glyph(c, w, h, size, colour, shadow=False):
    big, d = canvas(w, h)
    if c != " ":
        d.text((w / 2 * SS, h * 0.52 * SS), c, font=font(size * SS), fill=colour + (255,), anchor="mm")
        if shadow:
            big = glow(big, 4, 0.5)
    return done(big, w, h)


def bulb(d, layer, cx, cy, r, colour, lit, strength=1.0):
    """A bulb: a dark lens when off; lit, a bright core fading to its colour, with a glow drawn into `layer`."""
    if lit:
        ld = ImageDraw.Draw(layer)
        ld.ellipse(s([(cx - r, cy - r), (cx + r, cy + r)]), fill=colour + (int(255 * strength),))
        for k in range(10, 0, -1):
            t = k / 10
            c = tuple(int(colour[i] + (255 - colour[i]) * (1 - t) * 0.55 * strength) for i in range(3))
            rr = r * t
            d.ellipse(s([(cx - rr, cy - rr), (cx + rr, cy + rr)]), fill=c + (255,))
    else:
        dim = tuple(int(v * 0.26) + 8 for v in colour)
        d.ellipse(s([(cx - r, cy - r), (cx + r, cy + r)]), fill=dim + (255,), outline=(60, 64, 72, 255), width=SS)


def tree(status):
    """The drag tree for a status, drawn for the left panel."""
    w, h = LEFT[2], LEFT[3]
    big, d = canvas(w, h)
    layer, _ = canvas(w, h)
    amber, green, red = (250, 170, 40), (70, 230, 96), (240, 52, 46)
    staged_pre = status in (1, 2, 3, 4)
    staged = status in (1, 2, 3, 4)
    go = status in (2, 3, 4)
    ambers = 1.0 if status == 2 else 0          # lit only while the run is on, as the reference
    foul = 1.0 if status == 5 else 0.45 if status == 7 else 0
    cxl, cxr, post = 66, 172, w / 2
    fy = h / 396.0                               # drawn for 396 px, spread over the panel's height
    for label, y in (("PRE-STAGE", 26 * fy), ("STAGE", 88 * fy)):
        d.rounded_rectangle(s([(14, y - 14), (w - 14, y + 14)]), radius=5 * SS, fill=(38, 42, 48, 255),
                            outline=(66, 72, 80, 255), width=SS)
        d.text((post * SS, y * SS), label, font=font(22 * SS), fill=SOFT + (255,), anchor="mm")
    # Pre-stage and stage bulb pairs, two each side.
    for y, on in ((56 * fy, staged_pre), (118 * fy, staged)):
        for cx in (cxl, cxr):
            for dx in (-12, 12):
                bulb(d, layer, cx + dx, y, 8, amber, on)
    # The tree: a centre post, arms out to the bulbs.
    d.line(s([(post, 136 * fy), (post, h - 14)]), fill=(56, 61, 69, 255), width=2 * SS)
    for y in (172 * fy, 228 * fy, 284 * fy, 344 * fy):
        d.line(s([(cxl + 22, y), (cxr - 22, y)]), fill=(56, 61, 69, 255), width=2 * SS)
    for y in (172 * fy, 228 * fy, 284 * fy):
        for cx in (cxl, cxr):
            bulb(d, layer, cx, y, 20, amber, ambers > 0, ambers or 1.0)
    bulb(d, layer, cxl, 344 * fy, 20, red, foul > 0, foul or 1.0)
    bulb(d, layer, cxr, 344 * fy, 20, green, go)
    if go:
        d.text((cxr * SS, (344 * fy + 1) * SS), "GO", font=font(17 * SS, True), fill=(20, 80, 30, 255), anchor="mm")
    out, _ = canvas(w, h)
    halo = layer.filter(ImageFilter.GaussianBlur(9 * SS))
    halo.putalpha(halo.split()[3].point(lambda v: min(255, int(v * 1.3))))
    out.alpha_composite(halo)
    out.alpha_composite(big)
    return done(out, w, h)


def bar(step):
    x, y, w, h = BAR
    big, d = canvas(w, h)
    layer, ld = canvas(w, h)
    n, gap = 31, 4
    seg = (w - (n - 1) * gap) / n
    for k in range(n):
        a = k * (seg + gap)
        t = max(0.0, (k - 22) / 8)
        colour = tuple(int((255, 140, 20)[i] + ((232, 44, 36)[i] - (255, 140, 20)[i]) * min(1.0, t)) for i in range(3))
        box = s([(a, 4), (a + seg, h - 4)])
        if k < step:
            ld.rounded_rectangle(box, radius=3 * SS, fill=colour + (255,))
        else:
            d.rounded_rectangle(box, radius=3 * SS, fill=(40, 37, 34, 255), outline=(58, 54, 50, 255), width=SS)
    out = glow(layer, 5, 0.7) if step else layer
    out.alpha_composite(big)
    return done(out, w, h)


def pill(show):
    w, h = PILL[2], PILL[3]
    big, d = canvas(w, h)
    if show:
        d.rounded_rectangle(s([(2, 2), (w - 2, h - 2)]), radius=(h / 2 - 2) * SS, fill=(212, 178, 92, 255))
        d.text((w / 2 * SS, h / 2 * SS), "NEW BEST", font=font(25 * SS), fill=(40, 32, 14, 255), anchor="mm")
        big = glow(big, 6, 0.6)
    return done(big, w, h)


def status_line(mode, status):
    w, h = STATUS_LINE[2], STATUS_LINE[3]
    big, d = canvas(w, h)
    word, colour = STATUS_WORDS[status]
    tag, unit, _ = MODES[mode]
    text, size = f"{word} {tag} {unit}", 25
    while size > 14 and d.textlength(text, font=font(size * SS)) > (w - 8) * SS:   # shrink to fit
        size -= 1
    d.text((w / 2 * SS, h / 2 * SS), text, font=font(size * SS), fill=colour + (255,), anchor="mm")
    return done(big, w, h)


def build_images():
    images = {}
    for mode in range(4):
        images[58200 + mode] = page(mode)
    for g, c in enumerate(GLYPHS):
        images[58210 + g] = glyph(c, BIG_W, BIG_H, BIG_FONT, WHITE)
        images[58230 + g] = glyph(c, BIG_W, BIG_H, BIG_FONT, GOLD, shadow=True)
        images[58250 + g] = glyph(c, SMALL_W + 8, SMALL_H, SMALL_FONT, WHITE)
        images[58312 + g] = glyph(c, SPEED_W, SPEED_H, SPEED_FONT, WHITE)
    for status in range(8):
        images[58270 + status] = tree(status)
        for mode in range(4):
            images[58330 + 8 * mode + status] = status_line(mode, status)
    images[58278], images[58279] = pill(False), pill(True)
    images[58324], images[58325] = glyph("s", 18, SMALL_H, SMALL_FONT, WHITE), glyph(" ", 18, SMALL_H, SMALL_FONT, WHITE)
    for step in range(32):
        images[58280 + step] = bar(step)
    return images


def png(img):
    return small_png(img)   # tools/png_small.py: small enough for the head unit


def write_zip(images):
    tmp = ZIP.with_suffix(".tmp")
    with zipfile.ZipFile(ZIP) as old, zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as out:
        for name in old.namelist():
            if name[:-4].isdigit() and int(name[:-4]) in KEEP:
                out.writestr(name, old.read(name))
        for key in sorted(images):
            out.writestr(f"{key}.png", png(images[key]))
    tmp.replace(ZIP)
    check_size(ZIP)


def slots(first_x, width, dot_gap, count):
    """x of each glyph slot, the point (slot count-3) narrow: its picture is centred in a gap of dot_gap."""
    xs, x = [], first_x
    for i in range(count):
        if i == count - 3:
            xs.append(int(x + dot_gap / 2 - width / 2))
            x += dot_gap
        else:
            xs.append(int(x))
            x += width
    return xs


def layout():
    raw = XML.read_bytes()
    crlf = b"\r\n" in raw
    t = raw.decode("utf-8").replace("\r\n", "\n")
    geo = {50: (0, 0, W, H), 51: LEFT, 52: BAR, 53: PILL, 54: STATUS_LINE}
    for i, x in enumerate(slots(BIG_X0, BIG_W, BIG_DOT_GAP, 5)):
        geo[60 + i] = (x, BIG_Y, BIG_W, BIG_H)
    for i in range(3):
        geo[70 + i] = (SPEED_END - (3 - i) * SPEED_W, SPEED_Y, SPEED_W, SPEED_H)
    small_w = SMALL_W + 8
    first = ROW_END - (4 * SMALL_W + SMALL_DOT_GAP)
    for row, y in zip((75, 80, 85), ROWS_Y):
        for i, x in enumerate(slots(first, SMALL_W, SMALL_DOT_GAP, 5)):
            geo[row + i] = (x - 4, y, small_w, SMALL_H)
    for k, y in enumerate(ROWS_Y):
        geo[55 + k] = (ROW_END + 1, y + 1, 18, SMALL_H)
    defaults = {50: 58200, 51: 58276, 52: 58280, 53: 58278, 54: 58330 + 6, 55: 58325, 56: 58325, 57: 58325}
    for m in list(range(60, 65)):
        defaults[m] = 58221
    for m in list(range(70, 73)):
        defaults[m] = 58323
    for m in list(range(75, 90)):
        defaults[m] = 58261
    mm = re.search(r"\n( *)<models>.*?</models>", t, re.S)
    i = mm.group(1)
    keep = []
    lines = [f'{i}  <imageIdModel id="{m}" imageId="{defaults[m]}" />' for m in sorted(defaults)]
    lines += [f"{i}  {k}" for k in keep]
    t = t[:mm.start()] + f"\n{i}<models>\n" + "\n".join(lines) + f"\n{i}</models>" + t[mm.end():]

    m = re.search(r'(<hmiState id="100"[^>]*>.*?\n( *)<components>)(.*?)(\n *</components>)', t, re.S)
    ind = m.group(2) + "  "
    header = None
    parts, cid = [], 200
    for model in [50, 51, 52, 53, 54, 55, 56, 57] + list(range(60, 65)) + list(range(70, 73)) + list(range(75, 90)):
        x, y, w, h = geo[model]
        parts.append(f'{ind}<image id="{cid}" model="{model}">\n{ind}  <properties>\n'
                     f'{ind}    <property id="20" value="{x}" />\n{ind}    <property id="21" value="{y}" />\n'
                     f'{ind}    <property id="9" value="{w}" />\n{ind}    <property id="10" value="{h}" />\n'
                     f'{ind}    <property id="2" value="false" />\n{ind}    <property id="3" value="true" />\n'
                     f'{ind}  </properties>\n{ind}</image>')
        cid += 1
    body = "\n" + "\n".join(parts) + (header.group(0) if header else "")
    t = t[:m.end(1)] + body + t[m.start(4):]
    if crlf:
        t = t.replace("\n", "\r\n")
    XML.write_bytes(t.encode("utf-8"))


if __name__ == "__main__":
    imgs = build_images()
    write_zip(imgs)
    layout()
    print(f"MLaunch art: {len(imgs)} images, page 100 laid out")
