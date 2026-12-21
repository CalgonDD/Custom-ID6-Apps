"""MHybrid: a plug-in hybrid's high-voltage battery, live (design docs/superpowers/specs/2026-12-10-mhybrid-design.md;
owner-approved look D:/BMW APP DEV/Previews/MHybrid_2026-12-10). Built with tools/tune_app.py, the MGFlasher way: every
page is the plain picture plus real buttons at the tile places; src/dash_screen.c draws everything.

Pages: 100 the battery (8 tiles chosen in OPTION, the power dial), 103 Battery detail (drawn by the plugin as page 100;
a page of its own so that iDrive's Back returns to the battery, 2026-12-21), 101 Choose tiles (OPTION), 102 Temperature units (OPTION). OPTION also has "All back to default".
Usage (from native/): python tools/make_mhybrid.py [preview dir]"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME = "MHybrid", "hybrid", 244, "HYBRID", "Hybrid"
T = tune_page.THEME[KIND]
BG = T["bg"]
W, H = 1280, 480
PAGES = (100, 101, 102)
PARENT = {101: 100, 102: 100}
TITLE = {100: "MHybrid", 101: "Choose tiles", 102: "Temperature units"}
GOTO = {100: 10, 101: 11, 102: 12, 103: 13}
BACK = 14   # the detail page's Back button: a second action to page 100, as MService and MTools do
OPTIONS = [("Choose tiles", ("goto", 101)), ("Temperature units", ("goto", 102)), ("All back to default", ("ra", 47))]

# raAction ids (src/mhybrid.cpp)
DEFAULTS, CELSIUS, FAHRENHEIT, SELECT_TILE0, PICK_READING0 = 47, 41, 42, 60, 70
READINGS = ["Charge", "Real charge", "Health", "Pack voltage", "Pack current", "Battery coolant", "Engine coolant",
            "12 V", "Cell temp lowest", "Cell temp highest", "Cell temp average", "Contactors", "HV interlock",
            "Insulation", "Charge limit", "Discharge limit"]   # enum hyb_reading 0-15
BUTTON = (1010, 6, 246, 46)
PLACES = ([(BUTTON, 100, ("goto", 103), "", None)] +                                                          # 0
          [((24 + i * 154, 96, 144, 60), 101, ("ra", SELECT_TILE0 + i), f"Tile {i + 1}", None) for i in range(8)] +  # 1-8
          [((24 + (r % 4) * 310, 186 + (r // 4) * 68, 300, 58), 101, ("ra", PICK_READING0 + r), name, None)       # 9-24
           for r, name in enumerate(READINGS)] +
          [((340, 220, 280, 90), 102, ("ra", CELSIUS), "Celsius", None),                                      # 25
           ((660, 220, 280, 90), 102, ("ra", FAHRENHEIT), "Fahrenheit", None)])                               # 26
LIT = set(range(1, 27))
GREYABLE = set()
TILE_SIZE = {k: 19 for k in range(9, 25)}

# The main view: 4 + 4 tiles and the dial; the detail view: 4 + 4 + 2 tiles (owner-approved previews 1 and 3).
TILE_W, TILE_H = 228, 168
MAIN = [(24 + (i % 4) * 242, 66 + (i // 4) * 180) for i in range(8)]
DIAL_BOX = (992, 66, 264, 348)
DETAIL_W, DETAIL_H = 296, 104
DETAIL = [(24 + (i % 4) * 308, 66 + (i // 4) * 116) for i in range(10)]
DETAIL_LABELS = ["REAL CHARGE", "CELL TEMP LOWEST", "CELL TEMP HIGHEST", "CELL TEMP AVERAGE", "CONTACTORS",
                 "HV INTERLOCK", "INSULATION", "BATTERY UNIT", "CHARGE LIMIT", "DISCHARGE LIMIT"]

# Image models over the backgrounds (tools/tune_app.py EXTRA) and their pictures.
M_DETAIL_BG, M_BAR0, M_DIAL = 760, 740, 750   # 760: 735 was the Celsius tile (issue 13)
I_DETAIL_BG, I_BAR_GREEN0, I_BAR_BLUE0, I_DIAL0, I_DIAL_EMPTY = 57300, 57310, 57330, 57350, 57391
BAR_STEPS, BAR_W, BAR_H = 16, TILE_W - 40, 12
DIAL_STEPS, DIAL_MIN, DIAL_STEP = 41, -20.0, 1.5   # segment i stands for DIAL_MIN + i * DIAL_STEP kW
GREEN, BLUE, AMBER, OFF = T["on"], T["blue"], T["warn"], T["off"]

# Text models (src/mhybrid.cpp)
T_STATUS, T_WARN, T_MOST, T_BUTTON = 60, 61, 62, 63
T_VALUE0, T_UNIT0, T_LABEL0, T_DIAL = 64, 72, 80, 88
T_DETAIL0, T_DETAIL_OK0, T_CHOOSE = 89, 99, 101
TEXTS = ([(T_STATUS, 30, 446, 900, "text", 0), (T_WARN, 30, 446, 900, "warn", 0), (T_MOST, 1100, 446, 156, "warn", 2),
          (T_BUTTON, BUTTON[0], BUTTON[1] + BUTTON[3] // 2, BUTTON[2], "button", 1)] +
         [(T_VALUE0 + i, x + 20, y + 84, 150, "value", 0) for i, (x, y) in enumerate(MAIN)] +
         [(T_UNIT0 + i, x + TILE_W - 80, y + 90, 60, "unit", 2) for i, (x, y) in enumerate(MAIN)] +
         [(T_LABEL0 + i, x + 20, y + TILE_H - 26, TILE_W - 30, "unit", 0) for i, (x, y) in enumerate(MAIN)] +
         [(T_DIAL, DIAL_BOX[0], DIAL_BOX[1] + 150, DIAL_BOX[2], "value", 1)] +
         [(T_DETAIL0 + i, x + 18, y + 36, DETAIL_W - 30, "detail", 0) for i, (x, y) in enumerate(DETAIL)] +
         [(T_DETAIL_OK0 + j, DETAIL[i][0] + 18, DETAIL[i][1] + 36, DETAIL_W - 30, "green", 0)
          for j, i in enumerate((4, 5))] +
         [(T_CHOOSE, 24, 70, 1232, "text", 0)])
EXAMPLE = {(100, T_STATUS): "OK - hybrid battery answering", (100, T_BUTTON): "Battery detail",
           (100, T_DIAL): "+4.3", (101, T_CHOOSE): "Tile 8 shows Cell temp highest.  Pick a tile, then a reading."}
for _i, (_v, _u, _l) in enumerate([("78", "%", "CHARGE"), ("96", "%", "BATTERY HEALTH"), ("352.4", "V", "PACK VOLTAGE"),
                                   ("-12.3", "A", "PACK CURRENT"), ("24.1", "\u00b0C", "BATTERY COOLANT"),
                                   ("88", "\u00b0C", "ENGINE COOLANT"), ("14.1", "V", "12 V BATTERY"),
                                   ("24.9", "\u00b0C", "CELL TEMP HIGHEST")]):
    EXAMPLE[(100, T_VALUE0 + _i)], EXAMPLE[(100, T_UNIT0 + _i)], EXAMPLE[(100, T_LABEL0 + _i)] = _v, _u, _l


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if page == 100:
        for x, y in MAIN:
            tune_page.box(im, x, y, TILE_W, TILE_H)
        x, y, w, h = DIAL_BOX
        tune_page.box(im, x, y, w, h)
        d.text((x + w // 2, y + 190), "kW", font=fs_tiles.font(22), fill=T["dim"], anchor="mm")
        d.text((x + 20, y + h - 62), "charging  /  using", font=fs_tiles.font(15), fill=T["dim"], anchor="lm")
        d.text((x + 20, y + h - 30), "POWER", font=fs_tiles.font(19), fill=T["dim"], anchor="lm")
    elif page == 101:
        d.text((24, 170), "Readings", font=fs_tiles.font(16), fill=T["dim"], anchor="lm")
    else:
        d.text((W // 2, 160), "Temperatures in", font=fs_tiles.font(26, True), fill=T["text"], anchor="mm")
    if page == 100:
        d.line([(0, 418), (W, 418)], fill=T["line"])
    return im


def detail_background():
    im = tune_page.page(KIND)
    d = ImageDraw.Draw(im)
    for (x, y), label in zip(DETAIL, DETAIL_LABELS):
        tune_page.box(im, x, y, DETAIL_W, DETAIL_H)
        d.text((x + 18, y + DETAIL_H - 24), label, font=fs_tiles.font(18), fill=T["dim"], anchor="lm")
    d.line([(0, 418), (W, 418)], fill=T["line"])
    return im


def bar(step, colour):
    im = Image.new("RGBA", (BAR_W, BAR_H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    bw = BAR_W / BAR_STEPS
    for i in range(BAR_STEPS):
        d.rectangle([i * bw, 0, i * bw + bw - 3, BAR_H - 1], fill=colour if i < step else OFF)
    return im


def dial(lit_to):
    """The power dial with the segments from 0 kW to segment lit_to lit (None: all off)."""
    x0, y0, w, _h = DIAL_BOX
    im = Image.new("RGBA", (w, DIAL_BOX[3]), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    cx, cy, r = w / 2, 150, 96
    for i in range(DIAL_STEPS):
        a = math.radians(210 - i * 6)
        v = DIAL_MIN + i * DIAL_STEP
        top = DIAL_MIN + lit_to * DIAL_STEP if lit_to is not None else None
        on = top is not None and ((0 <= v <= top) or (top <= v <= 0))
        c = (GREEN if v < 0 else AMBER) if on else OFF
        d.line([(cx + (r - 18) * math.cos(a), cy - (r - 18) * math.sin(a)), (cx + r * math.cos(a), cy - r * math.sin(a))],
               fill=c, width=5)
    return im


bars = {I_BAR_GREEN0 + s: bar(s, GREEN) for s in range(BAR_STEPS + 1)}
bars.update({I_BAR_BLUE0 + s: bar(s, BLUE) for s in range(BAR_STEPS + 1)})
dials = {I_DIAL0 + i: dial(i) for i in range(DIAL_STEPS)}
dials[I_DIAL_EMPTY] = dial(None)
EXTRA = ([(M_DETAIL_BG, 0, 0, W, H, {I_DETAIL_BG: detail_background()})] +
         [(M_BAR0 + i, x + 20, y + 16, BAR_W, BAR_H, bars) for i, (x, y) in enumerate(MAIN)] +
         [(M_DIAL, *DIAL_BOX, dials)])
HEADER_FILE = Path(__file__).resolve().parents[1] / "src" / "dash_models_MHybrid.h"


def extra_header():
    """The ids src/mhybrid.cpp needs beyond tools/tune_app.py's (appended to dash_models_MHybrid.h)."""
    with open(HEADER_FILE, "a", encoding="utf-8", newline="\n") as f:
        f.write(f"static const unsigned kDetailBgModel = {M_DETAIL_BG}u, kDetailBgImage = {I_DETAIL_BG}u;\n"
                f"static const unsigned kBarModel0 = {M_BAR0}u, kBarGreen0 = {I_BAR_GREEN0}u, kBarBlue0 = {I_BAR_BLUE0}u,"
                f" kBarSteps = {BAR_STEPS}u;\n"
                f"static const unsigned kDialModel = {M_DIAL}u, kDial0 = {I_DIAL0}u, kDialEmpty = {I_DIAL_EMPTY}u, "
                f"kDialSteps = {DIAL_STEPS}u;\n"
                f"static const double kDialMin = {DIAL_MIN}, kDialStep = {DIAL_STEP};\n")


def detail_page():
    """Adds page 103 to MHybrid.xml: page 100's picture and button place, the button going back."""
    path = Path(__file__).resolve().parents[1] / "plugin" / f"{APP}.xml"
    text = path.read_text(encoding="utf-8")
    head, rest = text.split('      <hmiState id="100" text="MHybrid">\n', 1)
    body = rest[rest.index("        <components>\n"):rest.index("      </hmiState>\n")]
    for old, new in (('<image id="299"', '<image id="296"'), (f'<button id="500" action="{GOTO[103]}"', f'<button id="527" action="{BACK}"')):
        assert body.count(old) == 1, old
        body = body.replace(old, new)
    forward = f'      <hmiAction id="{GOTO[103]}" target="103" />\n'
    head = head.replace(forward, forward + f'      <hmiAction id="{BACK}" target="100" />\n')
    page = f'      <hmiState id="103" parentId="100" text="Battery detail">\n{body}      </hmiState>\n'
    preview = '      <hmiState id="196"'
    path.write_text(head + '      <hmiState id="100" text="MHybrid">\n' + rest.replace(preview, page + preview), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None,
                   state=lambda k: "on" if k in (8, 9 + 9, 25) else None)
    extra_header()
    detail_page()
