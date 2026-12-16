"""MTemps "Option C" (OEM thermal dial trio, owner's reference 2026-11-23): draws every MTemps image and lays out
page 100 of plugin/MTemps.xml.

Images (plugin/MTemps_ALL_Images.zip, rewritten whole):
  58150            the page: background, the three dial rims, names and target marks, the divider line above the
                   status line (model 65, static). The head unit draws the app's title above the page itself.
  58100 + step     the dial arc's lit segments, step 0-20 (models 60-62, shared by the three dials; the unlit
                   segments are on the page underneath). 60 segments, 3 per step:
                   steps 0-14 run from cold up to the target mark (blue to white), 15-19 the green zone past the
                   target, 20 the red zone (overheat). src/mtemps.cpp maps each fluid onto these steps.
  58700 + g        the reading's cell pictures, g = 0-9, '-' (10), blank (11), "°C" (12), "°F" (13). Centred
                   2026-12-09 (owner: "102" sat left of the dial and touched the ring): each reading is four cells
                   (models 70-72 + 79 oil, 73-75 + 82 coolant, 76-78 + 85 gearbox) holding the digits AND the unit,
                   centred as one group; an even count of symbols uses these, an odd count
  58720 + g        the same pictures drawn half a cell to the right. No reading shows "--°C" (the XML default).
                   One shared set keeps the image file small for the head unit.
  58160 / 58161 / 58162   rev guide: blank / "WARM-UP GUIDE 2500 RPM" / "... 3500 RPM" in orange (model 54)
The status line (model 53) stays a text label.
Temperature units (2026-11-26, owner approved FULLSCREEN_DESIGN_2026-11-26.md), OPTIONS > "Temperature units":
  58151            the page for Fahrenheit (model 65 shows 58150 or 58151; since 2026-12-09 the same picture:
                   the unit is in the reading's cells, "°F" = 13)
  58152            the page with the third dial named DIFFERENTIAL, for a manual M car (issue 52)
  page 101         label (model 55) and two buttons: °C (action 41), °F (action 42)
Target temperatures (2026-12-07, owner approved MTEMPS_TARGETS_DESIGN_2026-12-07.md), OPTIONS > "Target temperatures":
  58740 + (t-30)/5 the target label "t°" next to each dial's mark, t = 30-120 °C in 5° steps (models 88-90)
  58760 + (t-30)/5 the same target in Fahrenheit ("185°" for 85 °C); the page no longer prints the targets
  page 102         label (model 56: the targets in use), Engine oil / Coolant / Gearbox (hmiActions 44-46 to pages
                   103-105) and "All back to default (85 / 75 / 40)" (raAction 47)
  pages 103-105    the same label and one button per value: oil 60-120 (raActions 200-212), coolant 50-100
                   (220-230), gearbox 30-105 (240-255), each in a combinedAction 400+ that also goes back to page
                   102 (hmiAction 500+, as MBoost's); each "85 C  /  185 F" (button texts cannot change; no degree sign: unproven in our iDrive texts)

Usage: python tools/make_mtemps_art.py   (from native/)"""
import io
import math
import re
import zipfile
from pathlib import Path

from png_small import check_size, small_png
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ZIP = ROOT / "plugin" / "MTemps_ALL_Images.zip"
XML = ROOT / "plugin" / "MTemps.xml"
from system_fonts import FONTS  # noqa: E402  Arial installed on this computer (not shipped)
SS = 3

W, H = 1280, 480
FOOTER_Y = 392                              # the divider line above the status line
DIAL_Y = 205
DIAL_X = (240, 640, 1040)
NAMES = ("ENGINE OIL", "COOLANT", "GEARBOX")
TARGETS = (85, 75, 40)                      # the defaults (src/warm_progress.h kWarmDefaultTarget)
# Choosable targets (src/mtemps.cpp kTargetMin/kTargetMax): (lowest, highest) in °C, 5° steps; first raAction.
TARGET_RANGES = ((60, 120), (50, 100), (30, 105))
TARGET_ACTION0 = (200, 220, 240)
LABEL_C, LABEL_F = 58740, 58760            # + (t - 30) / 5
LABEL_W, LABEL_H = 72, 34
ARC = 340                                   # arc image size; centred on the dial
R_OUT, R_IN = 150, 122                      # the segment band
SEGMENTS, SWEEP = 60, 276.0                 # degrees, centred on 12 o'clock
TARGET_SEGMENT = 42                         # the target mark sits after segment 41 (step 14)
GREEN_END = 57                              # segments 42-56 green zone, 57-59 red zone
VALUE_TOP, VALUE_H = DIAL_Y - 40, 100        # the reading's glyph row
GLYPH_W, SLOT_W = 56, 48                    # a digit's picture width / the cell pitch (digits sit tight)
CELLS = 4                                   # 3 characters at most (-40 .. 320) + the unit
CELL_W = GLYPH_W + SLOT_W // 2              # room for the half-cell shift
GLYPHS = "0123456789- "
UNITS = ("°C", "°F")                        # g = 12, 13
GUIDE_BOX = (470, 40)
STATUS_BOX = (30, 402, 720, 40)
GUIDE_AT = (W - 30 - GUIDE_BOX[0], 402)

WHITE = (236, 240, 244)
SOFT = (196, 202, 210)
ORANGE = (238, 140, 44)


def font(size, bold=False):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


def canvas(w, h):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    return big, ImageDraw.Draw(big)


def done(big, w, h):
    return big.resize((w, h), Image.LANCZOS)


def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def polar(cx, cy, r, deg):
    a = math.radians(deg)
    return cx + r * math.sin(a), cy - r * math.cos(a)


def arc_points(cx, cy, r, d0, d1, n=24):
    return [polar(cx, cy, r, d0 + (d1 - d0) * i / n) for i in range(n + 1)]


def seg_angles(k):
    pitch = SWEEP / SEGMENTS
    start = -SWEEP / 2 + k * pitch
    return start + 0.7, start + pitch - 0.7


def seg_colour(k, lit):
    if k < TARGET_SEGMENT:
        if lit:
            return mix((92, 168, 228), (236, 244, 250), (k / 30.0) ** 0.8), None
        return (30, 34, 40), (62, 68, 78)
    if k < GREEN_END:
        return ((64, 206, 118), None) if lit else ((18, 48, 32), (38, 98, 64))
    return ((232, 58, 58), None) if lit else ((52, 20, 22), (104, 42, 46))


def scaled(points):
    return [(x * SS, y * SS) for x, y in points]


def arc(step):
    """The dial arc with 3 * step segments lit; the lit ones glow softly."""
    c = ARC / 2
    lit_layer, ld = canvas(ARC, ARC)
    big, d = canvas(ARC, ARC)
    shapes = []
    for k in range(SEGMENTS):
        d0, d1 = seg_angles(k)
        poly = arc_points(c, c, R_OUT, d0, d1, 6) + arc_points(c, c, R_IN, d1, d0, 6)
        on = k < 3 * step
        fill, edge = seg_colour(k, on)
        shapes.append((poly, fill, edge))
        if on:
            ld.polygon(scaled(poly), fill=fill + (255,))
    if step:
        for radius, strength in ((9, 0.9), (3, 0.6)):
            halo = lit_layer.filter(ImageFilter.GaussianBlur(radius * SS))
            halo.putalpha(halo.split()[3].point(lambda v, s=strength: min(255, int(v * s))))
            big.alpha_composite(halo)
        d = ImageDraw.Draw(big)
    for k, (poly, fill, edge) in enumerate(shapes):
        if k < 3 * step:   # the unlit segments are on the page (background) underneath
            d.polygon(scaled(poly), fill=fill + (255,), outline=(edge + (255,)) if edge else None, width=SS)
    return done(big, ARC, ARC)


def background(unit="C", names=NAMES):
    """The static page: a dark background lit softly from the top centre, the dial rims, names and target marks,
    and the divider line."""
    img = Image.new("RGB", (W, H), (12, 15, 19))
    glow = Image.new("L", (W, H), 0)
    gd = ImageDraw.Draw(glow)
    for r in range(760, 0, -8):   # radial light from above the top centre
        gd.ellipse([640 - r * 1.3, -170 - r * 0.62, 640 + r * 1.3, -170 + r * 0.62], fill=int(46 * (1 - r / 760) ** 1.6))
    glow = glow.filter(ImageFilter.GaussianBlur(30))
    img = Image.composite(Image.new("RGB", (W, H), (52, 66, 78)), img, glow)
    big = img.convert("RGBA").resize((W * SS, H * SS))
    d = ImageDraw.Draw(big)

    d.line([(0, FOOTER_Y * SS), (W * SS, FOOTER_Y * SS)], fill=(58, 64, 72, 255), width=SS)

    for cx, name in zip(DIAL_X, names):
        # Rims: a thin outer ring and a fainter inner one round the segment band.
        for r, colour in ((R_OUT + 8, (70, 78, 88)), (R_IN - 7, (40, 46, 54))):
            pts = arc_points(cx, DIAL_Y, r, -SWEEP / 2 - 1.5, SWEEP / 2 + 1.5, 120)
            d.line(scaled(pts), fill=colour + (255,), width=int(1.6 * SS), joint="curve")
        # Target mark and its label outside the rim.
        deg = -SWEEP / 2 + TARGET_SEGMENT * SWEEP / SEGMENTS
        d.line(scaled([polar(cx, DIAL_Y, R_IN - 6, deg), polar(cx, DIAL_Y, R_OUT + 14, deg)]),
               fill=(206, 232, 214, 255), width=2 * SS)
        # (the target's label is its own picture now, models 88-90: label_at(k), target_label())
        d.text((cx * SS, (DIAL_Y - 62) * SS), name,
               font=font((25 if len(name) < 12 else 21) * SS), fill=SOFT + (255,), anchor="mm")
        # Every segment unlit (the live arc pictures draw the lit ones over these).
        for k in range(SEGMENTS):
            d0, d1 = seg_angles(k)
            poly = arc_points(cx, DIAL_Y, R_OUT, d0, d1, 6) + arc_points(cx, DIAL_Y, R_IN, d1, d0, 6)
            fill, edge = seg_colour(k, False)
            d.polygon(scaled(poly), fill=fill + (255,), outline=(edge + (255,)) if edge else None, width=SS)
        # (the unit is in the reading's cells since 2026-12-09, so the whole reading can be centred)
    return big.resize((W, H), Image.LANCZOS).convert("RGB")



def fahrenheit(t):
    return round(t * 9 / 5 + 32)


def label_at(k):
    """Top left of dial k's target label (centred where the page used to print it)."""
    deg = -SWEEP / 2 + TARGET_SEGMENT * SWEEP / SEGMENTS
    lx, ly = polar(DIAL_X[k], DIAL_Y, R_OUT + 32, deg)
    return round(lx - LABEL_W / 2), round(ly - LABEL_H / 2)


def target_label(t):
    big, d = canvas(LABEL_W, LABEL_H)
    d.text((LABEL_W / 2 * SS, LABEL_H / 2 * SS), f"{t}°", font=font(26 * SS), fill=SOFT + (255,), anchor="mm")
    return done(big, LABEL_W, LABEL_H)


def glyph(c, half=False):
    """One cell: a big digit, '-', blank, or the unit ("°C" / "°F", raised, as the page used to print it after the
    digits); half: drawn half a cell to the right (odd symbol counts)."""
    big, d = canvas(CELL_W, VALUE_H)
    shift = SLOT_W / 2 if half else 0
    baseline = VALUE_H / 2 + 31
    if c in UNITS:
        d.text((((GLYPH_W - SLOT_W) / 2 + 4 + shift) * SS, (baseline - 62) * SS), c, font=font(40 * SS),
               fill=WHITE + (255,), anchor="lt")
    elif c != " ":   # a minus sits up against the digit after it (its cell is as wide as a digit's)
        d.text(((GLYPH_W / 2 + (12 if c == "-" else 0) + shift) * SS, baseline * SS), c, font=font(86 * SS), fill=WHITE + (255,), anchor="ms")
    return done(big, CELL_W, VALUE_H)


def guide(text):
    w, h = GUIDE_BOX
    big, d = canvas(w, h)
    if text:
        d.text((w * SS, h / 2 * SS), text, font=font(25 * SS), fill=ORANGE + (255,), anchor="rm")
    return done(big, w, h)


def png(img):
    return small_png(img)   # tools/png_small.py: small enough for the head unit


def build_images():
    images = {58150: background("C"), 58151: background("F"),
              58152: background(names=NAMES[:2] + ("DIFFERENTIAL",))}
    for step in range(21):
        images[58100 + step] = arc(step)
    for g, c in enumerate(list(GLYPHS) + list(UNITS)):
        images[58700 + g] = glyph(c)
        images[58720 + g] = glyph(c, half=True)
    for t in range(30, 125, 5):
        images[LABEL_C + (t - 30) // 5] = target_label(t)
        images[LABEL_F + (t - 30) // 5] = target_label(fahrenheit(t))
    images[58160] = guide("")
    images[58161] = guide("WARM-UP GUIDE  2500 RPM")
    images[58162] = guide("WARM-UP GUIDE  3500 RPM")
    return images


def write_zip(images):
    tmp = ZIP.with_suffix(".tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as out:
        for key in sorted(images):
            out.writestr(f"{key}.png", png(images[key]))
    tmp.replace(ZIP)
    check_size(ZIP)


def props(indent, x, y, w, h, image=True):
    lines = [f'{indent}  <properties>',
             f'{indent}    <property id="20" value="{x}" />', f'{indent}    <property id="21" value="{y}" />',
             f'{indent}    <property id="9" value="{w}" />', f'{indent}    <property id="10" value="{h}" />']
    if image:
        lines += [f'{indent}    <property id="2" value="false" />', f'{indent}    <property id="3" value="true" />']
    return "\n".join(lines + [f'{indent}  </properties>'])


def layout():
    raw = XML.read_bytes()
    crlf = b"\r\n" in raw
    t = raw.decode("utf-8").replace("\r\n", "\n")
    m = re.search(r"\n( *)<models>.*?</models>", t, re.S)
    i = m.group(1)
    models = [f'{i}  <imageIdModel id="65" imageId="58150" />']
    # The reading's cells, default "--°C" (3 symbols: the half-cell set, cells 0-2; cell 3 blank).
    models += [f'{i}  <imageIdModel id="{70 + k}" imageId="{58732 if k % 3 == 2 else 58730}" />' for k in range(9)]
    models += [f'{i}  <raDataModel id="53" modelType="Richtext" />', f'{i}  <imageIdModel id="54" imageId="58160" />']
    models += [f'{i}  <imageIdModel id="{60 + k}" imageId="58100" />' for k in range(3)]
    models += [f'{i}  <imageIdModel id="{79 + 3 * k}" imageId="58731" />' for k in range(3)]   # each 4th cell
    models += [f'{i}  <raDataModel id="55" modelType="Richtext" />']                       # units page label
    models += [f'{i}  <imageIdModel id="{88 + k}" imageId="{LABEL_C + (t - 30) // 5}" />' for k, t in enumerate(TARGETS)]
    models += [f'{i}  <raDataModel id="56" modelType="Richtext" />']                       # targets pages label
    t = t[:m.start()] + f"\n{i}<models>\n" + "\n".join(models) + f"\n{i}</models>" + t[m.end():]

    m = re.search(r'(<hmiState id="100"[^>]*>\n(?: *<optionComponents>.*?</optionComponents>\n)?( *)<components>)'
                  r'(.*?)(\n *</components>)', t, re.S)
    i = m.group(2) + "  "
    parts = [f'{i}<image id="200" model="65">\n{props(i, 0, 0, W, H)}\n{i}</image>']
    for k, cx in enumerate(DIAL_X):
        parts.append(f'{i}<image id="{240 + k}" model="{60 + k}">\n'
                     f'{props(i, cx - ARC // 2, DIAL_Y - ARC // 2, ARC, ARC)}\n{i}</image>')
    for k, cx in enumerate(DIAL_X):
        for cell in range(CELLS):   # four cells centred on the dial (src/mtemps.cpp centres the symbols in them)
            x = cx - CELLS * SLOT_W // 2 + cell * SLOT_W - (GLYPH_W - SLOT_W) // 2
            model = 70 + 3 * k + cell if cell < 3 else 79 + 3 * k
            parts.append(f'{i}<image id="{(230 + 3 * k + cell) if cell < 3 else (250 + k)}" model="{model}">\n'
                         f'{props(i, x, VALUE_TOP, CELL_W, VALUE_H)}\n{i}</image>')
    parts.append(f'{i}<label id="260" model="53">\n{props(i, *STATUS_BOX, image=False)}\n{i}</label>')
    parts.append(f'{i}<image id="261" model="54">\n{props(i, *GUIDE_AT, *GUIDE_BOX)}\n{i}</image>')
    for k in range(3):
        parts.append(f'{i}<image id="{262 + k}" model="{88 + k}">\n{props(i, *label_at(k), LABEL_W, LABEL_H)}\n{i}</image>')
    t = t[:m.end(1)] + "\n" + "\n".join(parts) + t[m.start(4):]
    t = units_page(t)
    if crlf:
        t = t.replace("\n", "\r\n")
    XML.write_bytes(t.encode("utf-8"))


def units_page(t):
    """OPTIONS > "Temperature units" (page 101: label model 55, buttons °C action 41 / °F action 42)."""
    m = re.search(r"\n( *)<actions>.*?\n\1</actions>", t, re.S)   # the page's own list, not a combinedAction's
    i = m.group(1)
    acts = [f'{i}  <hmiAction id="10" target="100" />', f'{i}  <hmiAction id="40" target="101" />',
            f'{i}  <raAction id="41" />', f'{i}  <raAction id="42" />', f'{i}  <hmiAction id="43" target="102" />']
    acts += [f'{i}  <hmiAction id="{44 + k}" target="{103 + k}" />' for k in range(3)]
    acts += [f'{i}  <raAction id="47" />']
    for (lo, hi), a0 in zip(TARGET_RANGES, TARGET_ACTION0):
        # Each value button is a combinedAction (as MBoost's, car-proven): the raAction the plugin handles, then
        # back to page 102. Combined ids 400 + (raAction - 200), their hmiActions 500 + the same.
        for v in range(lo, hi + 5, 5):
            a = a0 + (v - lo) // 5
            acts += [f'{i}  <combinedAction id="{400 + a - 200}">', f'{i}    <actions>',
                     f'{i}      <raAction id="{a}" />', f'{i}      <hmiAction id="{500 + a - 200}" target="102" />',
                     f'{i}    </actions>', f'{i}  </combinedAction>']
    t = t[:m.start()] + f'\n{i}<actions>\n' + "\n".join(acts) + f'\n{i}</actions>' + t[m.end():]
    t = re.sub(r'\n *<optionComponents>.*?</optionComponents>', '', t, flags=re.S)
    m = re.search(r'\n( *)<hmiState id="100"[^>]*>', t)
    i = m.group(1)
    t = (t[:m.end()] + f'\n{i}  <optionComponents>\n{i}    <button id="30" action="40" text="Temperature units" />\n'
         f'{i}    <button id="31" action="43" text="Target temperatures" />\n'
         f'{i}  </optionComponents>' + t[m.end():])
    t = re.sub(r'\n *<hmiState id="10[1-5]".*?</hmiState>', '', t, flags=re.S)
    m = re.search(r'\n( *)<hmiState id="100".*?</hmiState>', t, re.S)
    i = m.group(1)
    page = (f'\n{i}<hmiState id="101" parentId="100" text="Temperature units">\n{i}  <components>\n'
            f'{i}    <label id="300" model="55" />\n{i}    <button id="301" action="41" text="Celsius" />\n'
            f'{i}    <button id="302" action="42" text="Fahrenheit" />\n{i}  </components>\n{i}</hmiState>')
    names = ("Engine oil", "Coolant", "Gearbox")
    page += (f'\n{i}<hmiState id="102" parentId="100" text="Target temperatures">\n{i}  <components>\n'
             f'{i}    <label id="310" model="56" />\n' +
             "".join(f'{i}    <button id="{311 + k}" action="{44 + k}" text="{n}" />\n' for k, n in enumerate(names)) +
             f'{i}    <button id="314" action="47" text="All back to default (85 / 75 / 40)" />\n'
             f'{i}  </components>\n{i}</hmiState>')
    cid = 320
    for k, (n, (lo, hi), a0) in enumerate(zip(names, TARGET_RANGES, TARGET_ACTION0)):
        rows = [f'{i}    <label id="{cid}" model="56" />']
        cid += 1
        for v in range(lo, hi + 5, 5):
            note = "  (default)" if v == TARGETS[k] else ""
            rows.append(f'{i}    <button id="{cid}" action="{400 + a0 + (v - lo) // 5 - 200}" text="{v} C  /  {fahrenheit(v)} F{note}" />')
            cid += 1
        page += (f'\n{i}<hmiState id="{103 + k}" parentId="102" text="{n} target">\n{i}  <components>\n' +
                 "\n".join(rows) + f'\n{i}  </components>\n{i}</hmiState>')
    return t[:m.end()] + page + t[m.end():]


if __name__ == "__main__":
    imgs = build_images()
    write_zip(imgs)
    layout()
    print(f"MTemps art: {len(imgs)} images, page 100 laid out")
