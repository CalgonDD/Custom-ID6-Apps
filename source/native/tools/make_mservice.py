"""MService (service history app, owner-approved design v2 2026-12-08: design/mservice/MSERVICE_DESIGN_v2_2026-12-08.md and
previews_v2). Writes everything the app needs, the MCodes way (tools/make_mcodes_fullscreen.py):

  plugin/MService_screen.pak   the full-screen pack for src/dash_screen.c: eight page backgrounds, 55 tile places with
                               their knob rings, and the text models the plugin fills in
  src/dash_models_MService.h   models, picture ids and places for src/mservice.cpp
  plugin/MService.xml          the iDrive pages: the plain picture plus the real buttons at the tiles' places (each with
                               selectAction 640 + place, the knob); no OPTION menu (design v2, freeze safety)
  plugin/MService.manifest, plugin/MService_ALL_Images.zip, plugin/MService_ALL_Texts.zip

Pages: 100 history, 101 new entry, 102 date/km/service no., 103 check and write, 105/106 delete (pick, check), 107/108
restore (pick, check), 196 the list preview. Usage (from native/): python tools/make_mservice.py"""
import io
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import add_still_previews  # noqa: E402
import fs_pack  # noqa: E402
import fs_tiles  # noqa: E402
import make_texts  # noqa: E402
import plain_page  # noqa: E402
import preview  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
APP = "MService"
CONNECTOR = 250          # free: no app here or in the Doom fork uses it
WEIGHT = 214             # tools/set_list_order.py keeps every app's weight in alphabetical order
BG = 0x08090B
W, H = 1280, 480
TEXT, DIM = fs_tiles.TEXT, fs_tiles.DIM
PAGES = (100, 101, 102, 103, 105, 106, 107, 108, 109, 110)
PARENT = {101: 100, 102: 101, 103: 101, 105: 100, 106: 105, 107: 100, 108: 107, 109: 100, 110: 109}
TITLE = {100: "MService", 101: "New entry", 102: "Date, mileage, service no.", 103: "Check and write",
         105: "Delete an entry", 106: "Delete an entry", 107: "Restore a copy", 108: "Restore a copy",
         109: "Service status", 110: "Check and reset"}
CORNER = {100: "SERVICE HISTORY", 101: "NEW ENTRY", 102: "DATE, MILEAGE, SERVICE NO.", 103: "CHECK AND WRITE",
          105: "DELETE AN ENTRY", 106: "DELETE AN ENTRY", 107: "RESTORE A COPY", 108: "RESTORE A COPY",
          109: "SERVICE STATUS", 110: "CHECK AND RESET"}
BG_MODEL0, TILE_MODEL0, RING_MODEL0 = 700, 710, 770
BG_IMAGE0, BLANK, TILE_IMAGE0, BADGE_IMAGE0, RING_IMAGE0 = 56900, 56899, 56910, 56970, 56980
DATE_US_IMAGE = 56975   # after the four badges, before the rings
UNITS_MI_IMAGE, READ_MI_IMAGE = 56976, 56977   # the units tile and Read current in miles
SELECT0 = 640
# Places 55 and up (service status, 2026-12-12) use a second id block, so every car-tested id of places 0-54 stays.
FIRST_BLOCK = 55
TILE_MODEL1, RING_MODEL1, SELECT1, TILE_IMAGE1 = 830, 850, 600, 57020
BUTTON_IMAGE, BUTTON_MODEL = 57002, 81
GOTO = {100: 10, 101: 11, 105: 12, 107: 13, 102: 14, 103: 15, 106: 16, 108: 17, 109: 27, 110: 28}   # page -> forward hmiAction id
BACK = {100: 18, 101: 19, 109: 29}   # page -> the "back to" hmiAction id (MTools: a second action to a page already open)

# Codes 1, 4, 11, 16 (car-tested), then 2, 6, 3 (brakes, 2026-12-14). Same order as kItemCode in src/mservice.cpp.
ITEMS = ["Engine oil", "Microfilter", "Air cleaner element", "Spark plugs", "Front brake pads", "Rear brake pads",
         "Brake fluid"]
BADGE_IMAGE1 = 57040    # the "Added" pictures of items 4-6, after the second tile block (asserted below)
ROW_Y = [104 + 44 * i for i in range(6)]


def row_places(page):
    return [((40, y, W - 80, 40), page, ("goto", {105: 106, 107: 108, 109: 110}[page]), "") for y in ROW_Y]


def bottom(texts, page, actions, y=380, h=68):
    bw, gap = (270, 24) if len(texts) < 5 else (226, 16) if len(texts) == 5 else (196, 12)
    x0 = (W - len(texts) * bw - (len(texts) - 1) * gap) // 2
    return [((x0 + i * (bw + gap), y, bw, h), page, a, t) for i, (t, a) in enumerate(zip(texts, actions))]


# (x, y, w, h), page, action ("ra", id) or ("goto", page), title
# Page 100's bottom row has six tiles since 2026-12-12: places 0-4 keep their numbers, "Service status" is place 55.
ROW100 = bottom(["Add entry...", "Delete entry...", "Restore...", "Previous page", "Next page", "Service status"], 100,
                [("goto", 101), ("goto", 105), ("goto", 107), ("ra", 21), ("ra", 22), ("goto", 109)])
PLACES = (
    ROW100[:5] +                                                                                               # 0-4
    [((64 + i * 294, 100, 270, 80), 101, ("ra", 31 + i), ITEMS[i]) for i in range(4)] +                      # 5-8
    [((220, 330, 400, 90), 101, ("goto", 102), "Date, km, service no..."),                                    # 9
     ((660, 330, 400, 90), 101, ("goto", 103), "Check and write...")] +                                       # 10
    [((330 + i * 128, 110, 118, 60), 102, ("ra", 40 + i), t)                                                   # 11-17
     for i, t in enumerate(["Today", "Day -", "Day +", "Month -", "Month +", "Year -", "Year +"])] +
    [((330 + i * 92, 198, 82, 60), 102, ("ra", 50 + i), "") for i in range(6)] +                             # 18-23
    [((896, 198, 310, 60), 102, ("ra", 56), "Read current")] +                                               # 24
    [((330 + i * 92, 286, 82, 60), 102, ("ra", 60 + i), "") for i in range(5)] +                             # 25-29
    [((60, 380, 336, 68), 102, ("ra", 48), "Units: km")] +                                                   # 30
    [((440, 380, 400, 68), 102, ("back", 101), "Use these values")] +                                        # 31
    [((880, 380, 336, 68), 102, ("ra", 47), "Date: UK")] +                                                   # 32
    [((330, 372, 300, 68), 103, ("ra", 70), "Write entry"), ((650, 372, 300, 68), 103, ("back", 100), "Back to the list")] +   # 33-34
    row_places(105) + bottom(["Previous page", "Next page"], 105, [("ra", 23), ("ra", 24)]) +              # 35-42
    [((330, 372, 300, 68), 106, ("ra", 71), "Delete entry"), ((650, 372, 300, 68), 106, ("back", 100), "Back to the list")] +  # 43-44
    row_places(107) + bottom(["Previous page", "Next page"], 107, [("ra", 25), ("ra", 26)]) +              # 45-52
    [((330, 372, 300, 68), 108, ("ra", 72), "Restore copy"), ((650, 372, 300, 68), 108, ("back", 100), "Back to the list")] +  # 53-54
    ROW100[5:] +                                                                                               # 55
    row_places(109) + bottom(["Previous page", "Next page", "Read again", "Back to the list"], 109,           # 56-65
                             [("ra", 73), ("ra", 74), ("ra", 75), ("back", 100)]) +
    [((330, 372, 300, 68), 110, ("ra", 76), "Reset"), ((650, 372, 300, 68), 110, ("back", 109), "Back to the list")] +  # 66-67
    [((211 + i * 294, 192, 270, 80), 101, ("ra", 35 + i), ITEMS[4 + i]) for i in range(3)])                  # 68-70
# Item j's place (page 101): places 5-8 are the car-tested first four, the brake items came later (68-70).
ITEM_PLACES = [5, 6, 7, 8, 68, 69, 70]
assert [PLACES[k][3] for k in ITEM_PLACES] == ITEMS
# The date-format tile (owner-approved 2026-12-09, previews in Previews/MService_date_format_2026-12-09): one push
# switches every date MService shows between UK (day.month.year) and US (month/day/year). Its UK picture is the usual
# tile picture; the US one is DATE_US_IMAGE.
DATE_PLACE = 32
DATE_SUB = {"Date: UK": "day.month.year", "Date: US": "month/day/year"}
assert PLACES[DATE_PLACE][3] == "Date: UK" and TILE_IMAGE0 + FIRST_BLOCK <= BADGE_IMAGE0
# The units tile (owner-approved 2026-12-09, previews in Previews/MService_units_2026-12-09): one push switches the
# mileage MService shows and takes between km and miles. The car is always written km. Its km picture is the usual
# tile picture; the miles one is UNITS_MI_IMAGE (and Read current's is READ_MI_IMAGE).
UNITS_PLACE, READ_PLACE = 30, 24
UNITS_SUB = {"Units: km": "kilometres", "Units: miles": "miles"}
assert PLACES[UNITS_PLACE][3] == "Units: km" and PLACES[READ_PLACE][3] == "Read current"
STATUS_PLACE, RESET_PLACE = 55, 66
assert PLACES[STATUS_PLACE][3] == "Service status" and PLACES[RESET_PLACE][3] == "Reset"


def tile_model(k):
    return TILE_MODEL0 + k if k < FIRST_BLOCK else TILE_MODEL1 + k - FIRST_BLOCK


def ring_model(k):
    return RING_MODEL0 + k if k < FIRST_BLOCK else RING_MODEL1 + k - FIRST_BLOCK


def select(k):
    return SELECT0 + k if k < FIRST_BLOCK else SELECT1 + k - FIRST_BLOCK


def tile_image(k):
    return TILE_IMAGE0 + k if k < FIRST_BLOCK else TILE_IMAGE1 + k - FIRST_BLOCK


_models = [BG_MODEL0 + i for i in range(len(PAGES))] + [f(k) for k in range(len(PLACES)) for f in (tile_model, ring_model)]
assert len(set(_models)) == len(_models), "two screen items share a model"
_actions = [select(k) for k in range(len(PLACES))] + sorted({p[2][1] for p in PLACES if p[2][0] == "ra"}) + \
    list(GOTO.values()) + list(BACK.values())
assert len(set(_actions)) == len(_actions) and max(_actions) < BG_MODEL0, "an action id is used twice"
_images = [tile_image(k) for k in range(len(PLACES))]
assert len(set(_images)) == len(_images) and TILE_IMAGE1 > BUTTON_IMAGE and max(_images) < BADGE_IMAGE1


def badge_image(j):
    return BADGE_IMAGE0 + j if j < 4 else BADGE_IMAGE1 + j - 4
FIRST_PLACE = {page: min(k for k, p in enumerate(PLACES) if p[1] == page) for page in PAGES}

# Text models (ids) and where they are drawn.
T_BAR, T_BAR_R, T_ROW0, T_SUB = 60, 61, 62, 80
T_DATE, T_KM, T_NO, T_KM_D0, T_NO_D0 = 81, 82, 83, 84, 90
T_TITLE, T_KEY0, T_VAL0, T_BYTES0, T_STATUS, T_LINE0, T_CENTER = 95, 96, 102, 108, 111, 112, 118
T_KM_LABEL = 119   # "MILEAGE (KM)" / "MILEAGE (MILES)" on page 102
STYLE_TEXT, STYLE_BOLD, STYLE_DIM, STYLE_BIG, STYLE_TITLE, STYLE_DIGIT, STYLE_SMALL, STYLE_SUB = (
    (19, False, TEXT, "lm"), (20, True, TEXT, "lm"), (17, False, DIM, "lm"), (36, True, TEXT, "lm"),
    (28, True, TEXT, "lm"), (30, True, TEXT, "lm"), (14, False, DIM, "lm"), (16, False, DIM, "lm"))


def text_layout(styles):
    s = styles
    t = [(T_BAR, 56, 74, 820, s[STYLE_TEXT], 0), (T_BAR_R, 880, 74, 344, s[STYLE_DIM], 2)]
    for i, y in enumerate(ROW_Y):
        t += [(T_ROW0 + 3 * i, 60, y + 20, 150, s[STYLE_BOLD], 0), (T_ROW0 + 3 * i + 1, 216, y + 20, 290, s[STYLE_TEXT], 0),
              (T_ROW0 + 3 * i + 2, 516, y + 20, 700, s[STYLE_TEXT], 0)]
    t += [(T_SUB, 220, 392, 400, s[STYLE_SUB], 1),
          (T_DATE, 60, 140, 260, s[STYLE_BIG], 0), (T_KM, 60, 228, 260, s[STYLE_BIG], 0), (T_NO, 60, 316, 260, s[STYLE_BIG], 0)]
    t += [(T_KM_D0 + i, 330 + i * 92, 228, 82, s[STYLE_DIGIT], 1) for i in range(6)]
    t += [(T_NO_D0 + i, 330 + i * 92, 316, 82, s[STYLE_DIGIT], 1) for i in range(5)]
    t += [(T_TITLE, 0, 70, W, s[STYLE_TITLE], 1)]
    t += [(T_KEY0 + i, 300, 112 + 28 * i, 136, s[STYLE_DIM], 0) for i in range(6)]
    t += [(T_VAL0 + i, 440, 112 + 28 * i, 800, s[STYLE_TEXT], 0) for i in range(6)]
    t += [(T_BYTES0 + i, 0, 290 + 17 * i, W, s[STYLE_SMALL], 1) for i in range(3)]
    t += [(T_STATUS, 0, 348, W, s[STYLE_TEXT], 1)]
    t += [(T_LINE0 + i, 300, 112 + 28 * i, 940, s[STYLE_TEXT], 0) for i in range(6)]   # explanations, step lists
    t += [(T_CENTER, 0, 112, W, s[STYLE_TEXT], 1)]
    t += [(T_KM_LABEL, 60, 203, 260, s[STYLE_SUB], 0)]
    return t


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), CORNER[page], font=fs_tiles.font(18), fill=DIM, anchor="rm")
    if page in (100, 101, 102, 105, 107, 109):
        d.rounded_rectangle([40, 56, W - 40, 92], 8, fill=(26, 30, 38))
    if page in (100, 109):
        for i, y in enumerate(ROW_Y):
            d.rounded_rectangle([40, y, W - 40, y + 40], 6, fill=(20, 23, 29) if i % 2 == 0 else (16, 18, 23))
    elif page == 101:
        d.text((W // 2, 300), "Push an item to add it, push again to take it off.  Every entry is saved as done on time.",
               font=fs_tiles.font(17), fill=DIM, anchor="mm")
    elif page == 102:
        for y, name in ((106, "DATE"), (282, "SERVICE NO.")):   # the mileage label is the text model T_KM_LABEL
            d.text((60, y), name, font=fs_tiles.font(16), fill=DIM)
        d.text((x_after_digits(5) + 14, 316), "shows on iDrive as the number, then BMW", font=fs_tiles.font(16),
               fill=DIM, anchor="lm")
    elif page in (103, 106, 108, 110):
        d.text((W - 40, 455), "BACK returns without changing anything", font=fs_tiles.font(16), fill=DIM, anchor="rb")
    return im


def x_after_digits(n):
    return 330 + n * 92 - 10


def tile_picture(k):
    (x, y, w, h), page, action, title = PLACES[k]
    if page == 102 and title in ("Today",):
        return fs_tiles.tile(w, h, title, "iDrive clock", None, 19)
    if title == "Read current":
        return fs_tiles.tile(w, h, title, "km from the car", None, 20)
    if title in UNITS_SUB:
        return fs_tiles.tile(w, h, title, UNITS_SUB[title], None, 21)
    if title in DATE_SUB:
        return fs_tiles.tile(w, h, title, DATE_SUB[title], None, 21)
    if title == "Date, km, service no...":
        return fs_tiles.tile(w, h, title, " ", None, 21)   # the sub line is the text model T_SUB
    size = 22 if page == 101 else 19 if page == 102 else 21
    return fs_tiles.tile(w, h, title, None, None, size)


def pack():
    fs_pack.set_header(APP, "Service")
    comps, defaults, images = [], {}, {BLANK: None}
    for i, page in enumerate(PAGES):
        comps.append((BG_MODEL0 + i, 0, 0, W, H))
        defaults[BG_MODEL0 + i] = BLANK
        images[BG_IMAGE0 + i] = background(page)
    rings = {}
    for k, ((x, y, w, h), _, _, _) in enumerate(PLACES):
        comps.append((tile_model(k), x, y, w, h))
        defaults[tile_model(k)] = BLANK
        images[tile_image(k)] = tile_picture(k)
    for j, name in enumerate(ITEMS):   # an item tile with the orange "Added" badge
        (_, _, w, h), _, _, _ = PLACES[ITEM_PLACES[j]]
        images[badge_image(j)] = fs_tiles.tile(w, h, name, None, "Added", 22)
    (_, _, w, h), _, _, _ = PLACES[DATE_PLACE]
    images[DATE_US_IMAGE] = fs_tiles.tile(w, h, "Date: US", DATE_SUB["Date: US"], None, 21)
    (_, _, w, h), _, _, _ = PLACES[UNITS_PLACE]
    images[UNITS_MI_IMAGE] = fs_tiles.tile(w, h, "Units: miles", UNITS_SUB["Units: miles"], None, 21)
    (_, _, w, h), _, _, _ = PLACES[READ_PLACE]
    images[READ_MI_IMAGE] = fs_tiles.tile(w, h, "Read current", "miles from the car", None, 20)
    for k, ((x, y, w, h), _, _, _) in enumerate(PLACES):
        p = fs_tiles.RING_PAD
        comps.append((ring_model(k), x - p, y - p, w + 2 * p, h + 2 * p))
        defaults[ring_model(k)] = BLANK
        rings.setdefault((w, h), RING_IMAGE0 + len(rings))
    assert RING_IMAGE0 + len(rings) <= BUTTON_IMAGE, "the ring pictures run into the button picture"
    for (w, h), image_id in rings.items():
        images[image_id] = fs_tiles.ring(w, h)
    styles = {s: i + 1 for i, s in enumerate((STYLE_TEXT, STYLE_BOLD, STYLE_DIM, STYLE_BIG, STYLE_TITLE, STYLE_DIGIT,
                                               STYLE_SMALL, STYLE_SUB))}
    assert len(styles) == 8, "two styles are identical; the pack keys them by value"
    texts = text_layout(styles)
    assert len(texts) <= 64   # DV_MAX_TEXTS (src/dash_view.h)
    models = [c[0] for c in comps] + [t[0] for t in texts]
    assert len(models) < 256
    path = NATIVE / "plugin" / f"{APP}_screen.pak"
    kept = fs_pack.write_pack(path, BG, comps, defaults, images, models, texts, styles)
    ring_of = [rings[(w, h)] for (_, _, w, h), _, _, _ in PLACES]
    page_index = {p: i for i, p in enumerate(PAGES)}
    (NATIVE / "src" / f"dash_models_{APP}.h").write_text(
        "/* Generated by tools/make_mservice.py: what the full-screen MService program (src/dash_screen.c,\n"
        " * plugin/MService_screen.pak) draws and the plugin switches. */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n"
        f"static const unsigned kFsPages = {len(PAGES)}u;\n"
        f"static const unsigned kFsPage[{len(PAGES)}] = {{{', '.join(str(p) for p in PAGES)}}};\n"
        f"static const unsigned kFsBgModel0 = {BG_MODEL0}u, kFsTileModel0 = {TILE_MODEL0}u, kFsRingModel0 = {RING_MODEL0}u;\n"
        f"static const unsigned kFsBgImage0 = {BG_IMAGE0}u, kFsBlank = {BLANK}u, kFsTileImage0 = {TILE_IMAGE0}u, "
        f"kFsBadgeImage0 = {BADGE_IMAGE0}u;\n"
        f"static const unsigned kFsDatePlace = {DATE_PLACE}u, kFsDateUsImage = {DATE_US_IMAGE}u;\n"
        f"static const unsigned kFsUnitsPlace = {UNITS_PLACE}u, kFsUnitsMilesImage = {UNITS_MI_IMAGE}u, "
        f"kFsReadPlace = {READ_PLACE}u, kFsReadMilesImage = {READ_MI_IMAGE}u;\n"
        f"static const unsigned kFsPlaces = {len(PLACES)}u, kFsSelect0 = {SELECT0}u;\n"
        f"static const unsigned kFsPlacePage[{len(PLACES)}] = {{{', '.join(str(p[1]) for p in PLACES)}}};\n"
        f"static const unsigned kFsPlacePageIndex[{len(PLACES)}] = {{{', '.join(str(page_index[p[1]]) for p in PLACES)}}};\n"
        f"static const unsigned kFsTileModel[{len(PLACES)}] = {{{', '.join(str(tile_model(k)) for k in range(len(PLACES)))}}};\n"
        f"static const unsigned kFsRingModel[{len(PLACES)}] = {{{', '.join(str(ring_model(k)) for k in range(len(PLACES)))}}};\n"
        f"static const unsigned kFsSelect[{len(PLACES)}] = {{{', '.join(str(select(k)) for k in range(len(PLACES)))}}};\n"
        f"static const unsigned kFsTileImage[{len(PLACES)}] = {{{', '.join(str(tile_image(k)) for k in range(len(PLACES)))}}};\n"
        f"static const unsigned kFsItems = {len(ITEMS)}u;\n"
        f"static const unsigned kFsItemPlace[{len(ITEMS)}] = {{{', '.join(str(k) for k in ITEM_PLACES)}}};\n"
        f"static const unsigned kFsItemBadge[{len(ITEMS)}] = {{{', '.join(str(badge_image(j)) for j in range(len(ITEMS)))}}};\n"
        f"static const unsigned kFsStatusPlace = {STATUS_PLACE}u, kFsResetPlace = {RESET_PLACE}u;\n"
        f"static const unsigned kFsRingImage[{len(PLACES)}] = {{{', '.join(str(r) for r in ring_of)}}};\n"
        f"static const unsigned kFsFirstPlace[{len(PAGES)}] = {{{', '.join(str(FIRST_PLACE[p]) for p in PAGES)}}};\n"
        "/* text models */\n"
        f"enum {{ kTBar = {T_BAR}u, kTBarRight = {T_BAR_R}u, kTRow0 = {T_ROW0}u, kTSub = {T_SUB}u, kTDate = {T_DATE}u, "
        f"kTKm = {T_KM}u, kTNo = {T_NO}u,\n       kTKmDigit0 = {T_KM_D0}u, kTNoDigit0 = {T_NO_D0}u, kTTitle = {T_TITLE}u, "
        f"kTKey0 = {T_KEY0}u, kTValue0 = {T_VAL0}u, kTBytes0 = {T_BYTES0}u, kTStatus = {T_STATUS}u,\n"
        f"       kTLine0 = {T_LINE0}u, kTCenter = {T_CENTER}u, kTKmLabel = {T_KM_LABEL}u }};\n"
        f"static const unsigned kTextModels[] = {{{', '.join(str(t[0]) for t in texts)}}};\n"
        f"static const unsigned kTextModelCount = {len(texts)}u;\n", encoding="utf-8")
    return path, kept


def button(ind, k):
    (x, y, w, h), page, (kind, value), title = PLACES[k]
    action = value if kind == "ra" else GOTO[value] if kind == "goto" else BACK[value]
    return (f'{ind}<button id="{500 + k}" action="{action}" selectAction="{select(k)}" imageModel="{BUTTON_MODEL}">\n'
            f'{ind}  <properties>\n{ind}    <property id="20" value="{x}" />\n{ind}    <property id="21" value="{y}" />\n'
            f'{ind}    <property id="9" value="{w}" />\n{ind}    <property id="10" value="{h}" />\n'
            f'{ind}  </properties>\n{ind}</button>\n')


def xml():
    ra = sorted({p[2][1] for p in PLACES if p[2][0] == "ra"})
    out = ["<?xml version='1.0' encoding='utf-8'?>\n<pluginApps>\n",
           f'  <pluginApp applicationType="VehicleInformation" applicationWeight="{WEIGHT}" text="{APP}">\n',
           f'    <entryButton id="1" action="10" previewModel="{add_still_previews.PREVIEW_MODEL}">\n'
           '      <properties>\n        <property id="23" value="2" />\n      </properties>\n    </entryButton>\n',
           "    <actions>\n"]
    for page, action in sorted(list(GOTO.items()) + list(BACK.items()), key=lambda kv: kv[1]):
        out.append(f'      <hmiAction id="{action}" target="{page}" />\n')
    out += [f'      <raAction id="{a}" />\n' for a in ra]
    out += [f'      <raAction id="{select(k)}" />\n' for k in range(len(PLACES))]
    out.append("    </actions>\n    <models>\n")
    out.append(f'      <imageIdModel id="{BUTTON_MODEL}" imageId="{BUTTON_IMAGE}" />\n')
    out.append(f'      <imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}" />\n')
    out.append(f'      <raPreviewModel id="{add_still_previews.PREVIEW_MODEL}" modelType="StatePreview" '
               f'previewState="{add_still_previews.PREVIEW_STATE}" />\n')
    out.append(f'      <imageIdModel id="{add_still_previews.PICTURE_MODEL}" imageId="{add_still_previews.IMAGE_ID}" />\n')
    out.append("    </models>\n    <hmiStates>\n")
    ind = "          "
    for i, page in enumerate(PAGES):
        parent = f' parentId="{PARENT[page]}"' if page in PARENT else ""
        out.append(f'      <hmiState id="{page}"{parent} text="{TITLE[page]}">\n        <components>\n')
        out.append(f'{ind}<image id="{299 - i}" model="{plain_page.MODEL}">\n{ind}  <properties>\n'
                   f'{ind}    <property id="20" value="0" />\n{ind}    <property id="21" value="0" />\n'
                   f'{ind}    <property id="9" value="{W}" />\n{ind}    <property id="10" value="{H}" />\n'
                   f'{ind}    <property id="2" value="false" />\n{ind}    <property id="3" value="true" />\n'
                   f'{ind}  </properties>\n{ind}</image>\n')
        # iDrive turns the knob through the buttons in this order: top to bottom, then left to right
        here = sorted((k for k in range(len(PLACES)) if PLACES[k][1] == page), key=lambda k: (PLACES[k][0][1], PLACES[k][0][0]))
        out += [button(ind, k) for k in here]
        out.append("        </components>\n      </hmiState>\n")
    out.append(f'      <hmiState id="{add_still_previews.PREVIEW_STATE}" text="{APP}">\n        <components>\n'
               f'{ind}<image id="{add_still_previews.COMPONENT}" model="{add_still_previews.PICTURE_MODEL}">\n'
               f'{ind}  <properties>\n{ind}    <property id="3" value="true" />\n'
               f'{ind}    <property id="9" value="{preview.WIDTH}" />\n{ind}    <property id="10" value="{preview.HEIGHT}" />\n'
               f'{ind}    <property id="20" value="0" />\n{ind}    <property id="21" value="0" />\n'
               f'{ind}  </properties>\n{ind}</image>\n        </components>\n      </hmiState>\n')
    out.append("    </hmiStates>\n  </pluginApp>\n</pluginApps>\n")
    (NATIVE / "plugin" / f"{APP}.xml").write_text("".join(out), encoding="utf-8", newline="\n")


def manifest():
    (NATIVE / "plugin" / f"{APP}.manifest").write_text(
        "<?xml version='1.0' encoding='utf-8'?>\n<plugin>\n"
        f"  <name>{APP}</name>\n  <type>App</type>\n  <file>{{pluginDir}}/{APP}</file>\n  <config>\n"
        "    <autoStart>yes</autoStart>\n    <dependencies>\n      <pluginAppConnector>\n        <type>Etch</type>\n"
        f"        <id>{CONNECTOR}</id>\n        <asyncCallbacks>yes</asyncCallbacks>\n      </pluginAppConnector>\n"
        "    </dependencies>\n    <parameters>\n"
        f"      <DescFile>{{pluginDir}}/{APP}.xml</DescFile>\n"
        f"      <ImageDBFile>{{pluginDir}}/{APP}_ALL_Images.zip</ImageDBFile>\n"
        f"      <TextDBFile>{{pluginDir}}/{APP}_ALL_Texts.zip</TextDBFile>\n"
        "    </parameters>\n  </config>\n</plugin>", encoding="utf-8", newline="\n")


def png(im, rgb=False):
    buf = io.BytesIO()
    (im.convert("RGB") if rgb else im).save(buf, "PNG", optimize=True)
    return buf.getvalue()


def image_zip():
    still = add_still_previews.artwork("SERVICE")
    (NATIVE / "art" / "previews" / f"{APP}.png").parent.mkdir(parents=True, exist_ok=True)
    still.save(NATIVE / "art" / "previews" / f"{APP}.png")
    pictures = {
        f"{BUTTON_IMAGE}.png": png(Image.new("RGBA", (1, 1), (0, 0, 0, 0))),
        f"{plain_page.IMAGE_ID}.png": png(plain_page.picture(APP, "Service", BG), rgb=True),
        f"{add_still_previews.IMAGE_ID}.png": preview.png(preview.picture(APP, lambda: None).convert("RGB")),
    }
    with zipfile.ZipFile(NATIVE / "plugin" / f"{APP}_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in pictures.items():
            z.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED)


def preview_pages(out_dir):
    """Every page as the program would draw it with example values (for checking against the approved previews)."""
    out_dir.mkdir(parents=True, exist_ok=True)
    for i, page in enumerate(PAGES):
        im = Image.new("RGBA", (W, H), (8, 9, 11, 255))
        im.alpha_composite(plain_page.picture(APP, "Service", BG))
        im.alpha_composite(background(page))
        for k, ((x, y, w, h), p, _, _) in enumerate(PLACES):
            if p == page:
                im.alpha_composite(tile_picture(k), (x, y))
        im.convert("RGB").save(out_dir / f"page_{page}.png")


if __name__ == "__main__":
    path, kept = pack()
    xml()
    manifest()
    image_zip()
    make_texts.build(APP)
    if len(sys.argv) > 1:
        preview_pages(Path(sys.argv[1]))
    print(f"{path.name}: {kept} pictures, {path.stat().st_size // 1024} KB; {len(PLACES)} knob places")
