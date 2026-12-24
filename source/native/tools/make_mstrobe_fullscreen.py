"""Full-screen MStrobe (2026-11-27, owner-approved Previews/Fullscreen_four_2026-11-27/MStrobe_fullscreen.png, border
fix approved the same day). Writes:

  plugin/MStrobe_screen.pak   version-2 pack for src/dash_screen.c (format: src/dash_view.h):
                                - the car picture (model 50) and its 16 lamp layers (70-85), scaled 1.05 and centred
                                  under the header; the car picture's grey panel (two slightly different greys, the
                                  rear car's own patch) becomes exactly the page black, its lines shifted by the same
                                  amount, so no border shows;
                                - the hint picture (66) and the status line (51) centred under the cars;
                                - six tiles (pseudo models 230-235): the owner's Button 1-4 (2026-12-12: each plays the
                                  pattern chosen for it in OPTION, today's FRONT / REAR / UK COVERT / CUSTOM until
                                  then; a picture per pattern), PATTERNS and STOP, and over each a knob-ring layer
                                  (240-245): blank, or the blue ring where the knob is (tools/fs_tiles.py draws them);
                                - the patterns view (plan 2026-12-12-mstrobe-patterns Task 6): 6 tabs, a 3x3 grid, Back
                                  and STOP (tile models 250-266, rings 270-286) and its title (text model 52), all
                                  blank until the plugin shows the view; each tile is a shared background plus a
                                  transparent title picture (labels 300-305, 310-326), so 80 pattern titles stay small;
                                - the full-screen header "Strobe".
  plugin/MStrobe.xml          page 100 = the plain picture + both views' real buttons at the tiles' places, each with a
                              selectAction so the plugin knows where the knob is; the patterns view's start hidden and
                              the plugin shows one view at a time (setProperty, as M Apps' one page does). OPTION gets
                              "Button 1-4: choose pattern", each opening page 101: the same tabs and grid as a page
                              of its own, because iDrive only closes the OPTION menu for an entry that opens another
                              page (issue 58). The full design stays in tools/layouts/MStrobe.xml
  plugin/MStrobe_ALL_Images.zip  + the plain picture (55998)
  src/dash_models_MStrobe.h   the models the plugin sends to the program

Run from native/, then python tools/add_still_previews.py MStrobe (this rewrites the XML and zip).
Usage: python tools/make_mstrobe_fullscreen.py"""
import io
import re
import struct
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import fs_tiles  # noqa: E402
import make_dash_pack  # noqa: E402
import make_screen_pack  # noqa: E402
import plain_page  # noqa: E402
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)

NATIVE = Path(__file__).resolve().parents[1]
APP = "MStrobe"
BG = fs_tiles.BG
BG_RGB = (8, 9, 11)
PANEL = (23, 27, 30)
CAR_MODEL, LAYERS, STATUS_MODEL, HINT_MODEL = 50, range(70, 86), 51, 66
CAR_PAGE = (52, 12, 1056, 252)                 # the car picture and the lamp layers on the iDrive page
SCALE = 1.05
CAR_W, CAR_H = round(CAR_PAGE[2] * SCALE), round(CAR_PAGE[3] * SCALE)
CAR_X, CAR_Y = (1280 - CAR_W) // 2, 48
STATUS_BOX = (0, CAR_Y + CAR_H + 4, 1280, 26)  # centred under the cars
# The main view: Button 1-4 (the owner's, default patterns 0 1 7 9), PATTERNS, STOP. 1130 px wide like the five tiles
# before, so M Apps' page box (tools/make_mapps.py CONTENT) still fits.
MAIN_ACTIONS = [20, 21, 22, 23, 33, 24]
DEFAULT_BUTTONS = [0, 1, 7, 9]
TILE_W, TILE_H, TILE_GAP, TILE_Y = 175, 88, 16, 360
TILE_X0 = (1280 - len(MAIN_ACTIONS) * TILE_W - (len(MAIN_ACTIONS) - 1) * TILE_GAP) // 2
TILE_MODELS, RING_MODELS = range(230, 236), range(240, 246)
MAIN_BUTTONS, MAIN_SELECT0 = range(210, 216), 420
MAIN_PATTERN_IMAGE0, PATTERNS_IMAGE, STOP_IMAGE = 56000, 56040, 56041
RING_IMAGE, BLANK_IMAGE = 55978, 55979
STATUS_STYLE = (19, False, (140, 151, 166), "lm")
TITLE_STYLE = (22, True, (240, 242, 246), "lm")
# The patterns view (approved preview Previews/MStrobe_patterns_2026-12-12, moved to fit inside M Apps' page box
# x 75-1205): places 0-5 the tabs, 6-14 the grid, 15 Back, 16 STOP.
TABS = ["CLASSIC", "EMERGENCY", "QUICK", "MOVING", "CALM", "PLAY"]
TAB_X, TAB_Y0, TAB_W, TAB_H, TAB_STEP = 80, 92, 200, 54, 62
GRID_X, GRID_Y, CELL_W, CELL_H, GAP_X, GAP_Y = 296, 92, 294, 74, 12, 16
SMALL_Y, SMALL_H = 380, 68
PV_TAB0, PV_GRID0, PV_BACK, PV_STOP, PV_PLACES = 0, 6, 15, 16, 17
# Action numbers must not be model numbers too (GitHub #20, 2026-12-13: 50, 51 and 60-63 were both, and on Josh's
# car none of them ever reached the plugin); main() checks this.
PV_ACTIONS = [94, 95, 52, 53, 54, 55] + list(range(40, 49)) + [56, 57]
PV_TILE_MODEL0, PV_RING_MODEL0, PV_SELECT0, PV_BUTTON0 = 250, 270, 440, 266
MAIN_LABEL_MODEL0, PV_LABEL_MODEL0 = 300, 310           # the titles over the tiles (tile models: the backgrounds)
MAIN_BG, GRID_BG, TAB_BG_OFF, TAB_BG_ON, SMALL_BG = 56050, 56051, 56052, 56053, 56054
# OPTION > "Button N: choose pattern": the plugin's action, then the pattern page (a combinedAction holding both)
PICK_ACTIONS, PICK_BUTTON0, PICK_COMBINED0, PICK_HMI0 = [90, 91, 92, 93], 290, 110, 114
PICK_PAGE, PICK_IMAGE, PICK_PAGE_BUTTON0 = 101, 300, 301   # its buttons: places 0-14 (no Back, no STOP)
# PATTERNS opens page 101 too (emulator v17: on page 100 iDrive took knob-left / BACK as leaving the app)
PATTERNS_COMBINED, PATTERNS_HMI = 118, 119
TITLE_MODEL, TITLE_Y = 52, 66
GRID_IMAGE0, TAB_OFF0, BACK_IMAGE, SMALL_STOP_IMAGE = 56100, 56200, 56220, 56221   # titles
GRID_RING, TAB_RING, SMALL_RING = 56230, 56231, 56232


def pattern_names():
    """The 40 names, from the worker's own table (src/mstrobe_patterns.h)."""
    text = (NATIVE / "src" / "mstrobe_patterns.h").read_text(encoding="utf-8")
    body = re.search(r"names\[PATTERN_COUNT\] = \{(.*?)\};", text, re.S).group(1)
    names = re.findall(r'"([^"]*)"', body)
    assert len(names) == 40
    return names


def pattern_tab(i):   # as pattern_tab() in src/mstrobe_patterns.h (test-mstrobe-patterns checks they agree)
    return 0 if i <= 3 or i == 9 else 1 if i <= 8 else 2 if i <= 17 else 3 if i <= 24 else 4 if i <= 32 else 5


def pv_box(k):
    if k < PV_GRID0:
        return TAB_X, TAB_Y0 + k * TAB_STEP, TAB_W, TAB_H
    if k < PV_BACK:
        j = k - PV_GRID0
        return GRID_X + (j % 3) * (CELL_W + GAP_X), GRID_Y + (j // 3) * (CELL_H + GAP_Y), CELL_W, CELL_H
    return GRID_X + (0 if k == PV_BACK else 2) * (CELL_W + GAP_X), SMALL_Y, CELL_W, SMALL_H


def fit_label(w, h, name, size):
    """A tile's title alone, on a transparent w x h picture (drawn over the shared tile background: a picture per
    pattern with its own gradient would be ~70 KB, this one a few): one line if it fits, else two (split at the middle
    space), shrinking as needed. Placed as fs_tiles.tile() places it."""
    for s in range(size, 13, -1):
        f = fs_tiles.font(s, True)
        lines = [name]
        if f.getlength(name) > w - 22:
            if " " not in name or 2 * s + 4 > h - 12:
                continue
            words = name.split(" ")
            cut = min(range(1, len(words)), key=lambda i: abs(len(" ".join(words[:i])) - len(" ".join(words[i:]))))
            lines = [" ".join(words[:cut]), " ".join(words[cut:])]
            if max(f.getlength(t) for t in lines) > w - 22:
                continue
        t = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        d = ImageDraw.Draw(t)
        for i, line in enumerate(lines):
            d.text((w / 2, h / 2 + (i - (len(lines) - 1) / 2) * (s + 4)), line, font=f, fill=fs_tiles.TEXT, anchor="mm")
        return t
    raise AssertionError(f"{name!r} does not fit {w}x{h}")


def tile_bg(w, h, outline=False):
    t = fs_tiles.tile(w, h, "")
    if outline:   # the chosen tab
        ImageDraw.Draw(t).rounded_rectangle([0, 0, w - 1, h - 1], 12, outline=fs_tiles.ORANGE, width=3)
    return t


def tile_x(i):
    return TILE_X0 + i * (TILE_W + TILE_GAP)


def no_border(pic):
    """The car picture's panel greys -> exactly the page black; everything else shifted by the same amount."""
    off = tuple(b - a for a, b in zip(PANEL, BG_RGB))
    px = pic.load()
    for y in range(pic.size[1]):
        for x in range(pic.size[0]):
            r, g, b, a = px[x, y]
            if 19 <= r <= 27 and 23 <= g <= 31 and 25 <= b <= 34 and max(r, g, b) - min(r, g, b) <= 9:
                px[x, y] = BG_RGB + (a,)
            else:
                px[x, y] = (max(0, r + off[0]), max(0, g + off[1]), max(0, b + off[2]), a)
    return pic


def lamp(pic):   # tools/menu_look.py has the looks' own lamp glow and hint
    return pic


hint = lamp


def build(images_zip=None, pack=None, header=True, behind=None):
    """images_zip / pack: another car's pictures (tools/make_mstrobe_cars.py); header=False leaves
    src/dash_models_MStrobe.h alone (it is the same for every car); behind: (model, picture number, picture) drawn
    under everything (tools/menu_look.py)."""
    root = make_dash_pack.ET.parse(plain_page.design_xml(APP)).getroot().find("pluginApp")
    defaults = {int(m.get("id")): int(m.get("imageId")) for m in root.find("models") if m.tag == "imageIdModel"}
    archive = zipfile.ZipFile(images_zip or NATIVE / "plugin" / f"{APP}_ALL_Images.zip")
    pic = lambda i: Image.open(io.BytesIO(archive.read(f"{i}.png"))).convert("RGBA")

    # components in drawing order: (model, x, y, w, h)
    comps = [(CAR_MODEL, CAR_X, CAR_Y, CAR_W, CAR_H)] + [(m, CAR_X, CAR_Y, CAR_W, CAR_H) for m in LAYERS]
    comps.append((HINT_MODEL, (1280 - 320) // 2, STATUS_BOX[1] + 1, 320, 24))
    for i in range(len(MAIN_ACTIONS)):
        comps.append((TILE_MODELS[i], tile_x(i), TILE_Y, TILE_W, TILE_H))
    for i in range(len(MAIN_ACTIONS)):
        comps.append((RING_MODELS[i], tile_x(i) - fs_tiles.RING_PAD, TILE_Y - fs_tiles.RING_PAD,
                      TILE_W + 2 * fs_tiles.RING_PAD, TILE_H + 2 * fs_tiles.RING_PAD))
    for i in range(len(MAIN_ACTIONS)):
        comps.append((MAIN_LABEL_MODEL0 + i, tile_x(i), TILE_Y, TILE_W, TILE_H))
    for k in range(PV_PLACES):
        comps.append((PV_TILE_MODEL0 + k, *pv_box(k)))
        comps.append((PV_LABEL_MODEL0 + k, *pv_box(k)))
    for k in range(PV_PLACES):
        x, y, w, h = pv_box(k)
        p = fs_tiles.RING_PAD
        comps.append((PV_RING_MODEL0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
    if behind:
        comps.insert(0, (behind[0], 0, 0, 1280, 480))
    slots = {}
    for c in comps:
        slots.setdefault(c[0], len(slots))
    slots.setdefault(STATUS_MODEL, len(slots))
    slots.setdefault(TITLE_MODEL, len(slots))

    images = {}
    names = [n for n in archive.namelist() if n.split(".")[0].isdigit()]
    for n in names:   # the car, the lamp layers and the hint, at their full-screen sizes
        i = int(n.split(".")[0])
        p = pic(i)
        if i == defaults[CAR_MODEL]:
            images[i] = no_border(p).resize((CAR_W, CAR_H), Image.LANCZOS)
        elif p.size == (CAR_PAGE[2], CAR_PAGE[3]):
            images[i] = lamp(p).resize((CAR_W, CAR_H), Image.LANCZOS)
        elif p.size == (320, 24):
            images[i] = hint(p)
        elif p.size == (1, 1):
            images[i] = None
    names = pattern_names()
    for i, name in enumerate(names):
        images[MAIN_PATTERN_IMAGE0 + i] = fit_label(TILE_W, TILE_H, name.upper(), 24)
        images[GRID_IMAGE0 + i] = fit_label(CELL_W, CELL_H, name, 22)
    images[PATTERNS_IMAGE] = fit_label(TILE_W, TILE_H, "PATTERNS", 24)
    images[STOP_IMAGE] = fit_label(TILE_W, TILE_H, "STOP", 24)
    for t, name in enumerate(TABS):
        images[TAB_OFF0 + t] = fit_label(TAB_W, TAB_H, name, 19)
    images[BACK_IMAGE] = fit_label(CELL_W, SMALL_H, "Back", 22)
    images[SMALL_STOP_IMAGE] = fit_label(CELL_W, SMALL_H, "STOP", 22)
    images[MAIN_BG], images[GRID_BG], images[SMALL_BG] = tile_bg(TILE_W, TILE_H), tile_bg(CELL_W, CELL_H), tile_bg(CELL_W, SMALL_H)
    images[TAB_BG_OFF], images[TAB_BG_ON] = tile_bg(TAB_W, TAB_H), tile_bg(TAB_W, TAB_H, True)
    images[RING_IMAGE] = fs_tiles.ring(TILE_W, TILE_H)
    images[GRID_RING] = fs_tiles.ring(CELL_W, CELL_H)
    images[TAB_RING] = fs_tiles.ring(TAB_W, TAB_H)
    images[SMALL_RING] = fs_tiles.ring(CELL_W, SMALL_H)
    images[BLANK_IMAGE] = None
    images[fs_header.IMAGE_ID] = fs_header.header_for(APP, "Strobe")

    image_defaults = {slots[m]: defaults[m] for m in (CAR_MODEL, HINT_MODEL, *LAYERS)}
    if behind:
        images[behind[1]] = behind[2]
        image_defaults[slots[behind[0]]] = behind[1]
    main_images = [MAIN_PATTERN_IMAGE0 + b for b in DEFAULT_BUTTONS] + [PATTERNS_IMAGE, STOP_IMAGE]
    for i in range(len(MAIN_ACTIONS)):
        image_defaults[slots[TILE_MODELS[i]]] = MAIN_BG
        image_defaults[slots[MAIN_LABEL_MODEL0 + i]] = main_images[i]
        image_defaults[slots[RING_MODELS[i]]] = BLANK_IMAGE
    for k in range(PV_PLACES):
        image_defaults[slots[PV_TILE_MODEL0 + k]] = BLANK_IMAGE
        image_defaults[slots[PV_LABEL_MODEL0 + k]] = BLANK_IMAGE
        image_defaults[slots[PV_RING_MODEL0 + k]] = BLANK_IMAGE
    image_defaults[make_dash_pack.HEADER_SLOT] = fs_header.IMAGE_ID
    out_comps = [(slots[m], x, y, w, h) for m, x, y, w, h in comps]
    out_comps.append((make_dash_pack.HEADER_SLOT, 0, 0, fs_header.W, fs_header.BAND))

    styles = {STATUS_STYLE: 1, TITLE_STYLE: 2}
    x, y, w, h = STATUS_BOX
    texts = [(slots[STATUS_MODEL], x, round(y + h / 2), w, 1, 1, 1, 0, 0),
             (slots[TITLE_MODEL], 0, TITLE_Y, 1280, 2, 2, 1, 0, 0)]

    out = [make_dash_pack.MAGIC, 2, 0xFF000000 | BG, len(out_comps), len(image_defaults), 0]
    for slot, x, y, w, h in out_comps:
        out += [slot, x & 0xFFFFFFFF, y & 0xFFFFFFFF, w, h]
    for slot in sorted(image_defaults):
        out += [slot, image_defaults[slot]]
    kept = 0
    for image_id in sorted(images):
        ox, oy, cw, ch, words = make_screen_pack.runs(images[image_id]) if images[image_id] is not None else (0, 0, 0, 0, [])
        out += [image_id, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch] + words
        kept += 1
    out[5] = kept
    out += [len(slots)]
    for model, slot in slots.items():
        out += [model, slot]
    out += [len(texts)]
    for row in texts:
        out += [v & 0xFFFFFFFF for v in row]
    out += [len(styles)]
    for (size, bold, colour, anchor), font_id in styles.items():
        glyphs = make_dash_pack.font_glyphs(size, bold, colour, anchor)
        out += [font_id, len(glyphs)]
        for code, advance, cell, px, py in glyphs:
            ox, oy, cw, ch, words = make_screen_pack.runs(cell)
            out += [code, advance, (ox - px) & 0xFFFFFFFF, (oy - py) & 0xFFFFFFFF, cw, ch] + words
    pack = pack or NATIVE / "plugin" / f"{APP}_screen.pak"
    pack.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))
    if not header:
        return pack, kept

    models = sorted(slots)
    arr = lambda name, vals, kind="unsigned": f"static const {kind} {name}[{len(vals)}] = {{{', '.join(str(v) for v in vals)}}};\n"
    zip_ids = {int(n.split(".")[0]) for n in archive.namelist() if n.split(".")[0].isdigit()}
    assert not (set(images) - zip_ids - {fs_header.IMAGE_ID}) & (zip_ids | {plain_page.IMAGE_ID}), "a picture id collides"
    (NATIVE / "src" / f"dash_models_{APP}.h").write_text(
        f"/* Generated by tools/make_mstrobe_fullscreen.py: the models the plugin sends to the full-screen program\n"
        f" * (src/dash_screen.c) instead of writing them to the iDrive page, and both views' places, buttons and actions\n"
        f" * (src/mstrobe.cpp). The pattern names and tabs are src/mstrobe_patterns.h's (test-mstrobe-patterns). */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n"
        f"enum {{ kPatternCount = 40u, kTabCount = {len(TABS)}u, kMainTiles = {len(MAIN_ACTIONS)}u, kPvPlaces = {PV_PLACES}u,\n"
        f"       kPvTab0 = {PV_TAB0}u, kPvGrid0 = {PV_GRID0}u, kPvBack = {PV_BACK}u, kPvStop = {PV_STOP}u }};\n"
        + "#ifndef N_   /* src/lang.h's marker (tests include this header without it) */\n#define N_(english) english\n#endif\n"
        + arr("kPatternName", ['N_("%s")' % n for n in names], "char* const")
        + arr("kPatternTab", [pattern_tab(i) for i in range(40)])
        + arr("kDefaultButtons", DEFAULT_BUTTONS)
        + arr("kMainAction", MAIN_ACTIONS) + arr("kMainButton", list(MAIN_BUTTONS))
        + arr("kMainSelect", [MAIN_SELECT0 + i for i in range(len(MAIN_ACTIONS))])
        + arr("kMainTileX", [tile_x(i) for i in range(len(MAIN_ACTIONS))])
        + arr("kPvAction", PV_ACTIONS) + arr("kPvButton", [PV_BUTTON0 + k for k in range(PV_PLACES)])
        + arr("kPvSelect", [PV_SELECT0 + k for k in range(PV_PLACES)])
        + arr("kPickAction", PICK_ACTIONS)
        + arr("kPickGridButton", [PICK_PAGE_BUTTON0 + k for k in range(PV_GRID0, PV_BACK)])
        + f"static const unsigned kPickPage = {PICK_PAGE}u;\n"
        + f"static const unsigned kMainTileModel0 = {TILE_MODELS[0]}u, kMainLabelModel0 = {MAIN_LABEL_MODEL0}u, "
          f"kMainRingModel0 = {RING_MODELS[0]}u, kPvTileModel0 = {PV_TILE_MODEL0}u, kPvLabelModel0 = {PV_LABEL_MODEL0}u, "
          f"kPvRingModel0 = {PV_RING_MODEL0}u, kTitleModel = {TITLE_MODEL}u;\n"
        + f"static const unsigned kMainBgImage = {MAIN_BG}u, kGridBgImage = {GRID_BG}u, kTabBgImage = {TAB_BG_OFF}u, "
          f"kTabOnBgImage = {TAB_BG_ON}u, kSmallBgImage = {SMALL_BG}u;\n"
        + f"static const unsigned kCarModel = {CAR_MODEL}u, kCarImage = {defaults[CAR_MODEL]}u, kBlankImage = {BLANK_IMAGE}u;\n"
        + f"static const unsigned kMainPatternImage0 = {MAIN_PATTERN_IMAGE0}u, kPatternsTileImage = {PATTERNS_IMAGE}u, "
          f"kStopTileImage = {STOP_IMAGE}u, kMainRingImage = {RING_IMAGE}u;\n"
        + f"static const unsigned kGridImage0 = {GRID_IMAGE0}u, kTabImage0 = {TAB_OFF0}u, "
          f"kBackImage = {BACK_IMAGE}u, kSmallStopImage = {SMALL_STOP_IMAGE}u;\n"
        + f"static const unsigned kGridRingImage = {GRID_RING}u, kTabRingImage = {TAB_RING}u, kSmallRingImage = {SMALL_RING}u;\n",
        encoding="utf-8")
    return pack, kept


def plain_xml():
    """Page 100 -> the plain picture + the five real buttons with their knob-select actions at the tiles' places."""
    raw = plain_page.design_xml(APP).read_bytes()
    crlf = b"\r\n" in raw
    t = plain_page.plain_text(raw.decode("utf-8").replace("\r\n", "\n"))
    start = t.index('<hmiState id="100"')
    end = t.index("</components>", start)
    ind = re.search(r'\n( *)<image id="299"', t[start:end]).group(1)
    def button(cid, action, select, box, shown):
        x, y, w, h = box
        hide = "" if shown else (f'{ind}    <property id="2" value="false" />\n{ind}    <property id="3" value="false" />\n')
        return (f'{ind}<button id="{cid}" action="{action}" selectAction="{select}" imageModel="65">\n'
                f'{ind}  <properties>\n'
                f'{ind}    <property id="20" value="{x}" />\n{ind}    <property id="21" value="{y}" />\n'
                f'{ind}    <property id="9" value="{w}" />\n{ind}    <property id="10" value="{h}" />\n{hide}'
                f'{ind}  </properties>\n{ind}</button>\n')
    first = t.index(f'{ind}<image id="299"') if f'{ind}<image id="299"' in t else t.index('<image id="299"')
    plain = t[first:t.index("</image>", first) + len("</image>\n")]
    used = {int(i) for i in re.findall(r'<(?:image|button|label) id="(\d+)"', t)}
    new = list(MAIN_BUTTONS) + [PV_BUTTON0 + k for k in range(PV_PLACES)] + [PICK_BUTTON0 + n for n in range(4)]
    new += [PICK_IMAGE] + [PICK_PAGE_BUTTON0 + k for k in range(PV_BACK)]
    assert not used & set(new) - set(MAIN_BUTTONS), "a new component id collides"
    buttons = "".join(button(MAIN_BUTTONS[i], PATTERNS_COMBINED if i == 4 else a, MAIN_SELECT0 + i,
                             (tile_x(i), TILE_Y, TILE_W, TILE_H), True) for i, a in enumerate(MAIN_ACTIONS))
    buttons += "".join(button(PV_BUTTON0 + k, PV_ACTIONS[k], PV_SELECT0 + k, pv_box(k), False) for k in range(PV_PLACES))
    line = t.rfind("\n", 0, end) + 1   # before the line holding </components>
    t = t[:line] + buttons + t[line:]
    state = t.index("</hmiState>\n", line) + len("</hmiState>\n")
    tag = re.search(r'\n( *)<hmiState id="100"', t).group(1)
    page = (f'{tag}<hmiState id="{PICK_PAGE}" parentId="100" text="MStrobe">\n{tag}  <components>\n'
            + plain.replace('id="299"', f'id="{PICK_IMAGE}"')
            + "".join(button(PICK_PAGE_BUTTON0 + k, PV_ACTIONS[k], PV_SELECT0 + k, pv_box(k), True) for k in range(PV_BACK))
            + f'{tag}  </components>\n{tag}</hmiState>\n')
    t = t[:state] + page + t[state:]
    # OPTION > "Button N: choose pattern" first (the owner's, 2026-12-12)
    m = re.search(r'\n( *)<optionComponents>', t)
    opts = "".join(f'\n{m.group(1)}  <button id="{PICK_BUTTON0 + n}" action="{PICK_COMBINED0 + n}" text="Button {n + 1}: choose pattern" />'
                   for n in range(len(PICK_ACTIONS)))
    t = t[:m.end()] + opts + t[m.end():]
    # the new actions and the select actions must be declared like the button actions
    m = re.search(r'\n( *)<raAction id="24" />', t)
    declared = {int(i) for i in re.findall(r'Action id="(\d+)"', t)}
    wanted = (MAIN_ACTIONS + PV_ACTIONS + [MAIN_SELECT0 + i for i in range(len(MAIN_ACTIONS))]
              + [PV_SELECT0 + k for k in range(PV_PLACES)])
    decl = "".join(f'\n{m.group(1)}<raAction id="{a}" />' for a in sorted(set(wanted) - declared))
    decl += "".join(f'\n{i}<combinedAction id="{PICK_COMBINED0 + n}">\n{i}  <actions>\n{i}    <raAction id="{a}" />'
                    f'\n{i}    <hmiAction id="{PICK_HMI0 + n}" target="{PICK_PAGE}" />\n{i}  </actions>\n{i}</combinedAction>'
                    for i in [m.group(1)] for n, a in enumerate(PICK_ACTIONS))
    decl += (f'\n{m.group(1)}<combinedAction id="{PATTERNS_COMBINED}">\n{m.group(1)}  <actions>'
             f'\n{m.group(1)}    <raAction id="{MAIN_ACTIONS[4]}" />\n{m.group(1)}    <hmiAction id="{PATTERNS_HMI}" target="{PICK_PAGE}" />'
             f'\n{m.group(1)}  </actions>\n{m.group(1)}</combinedAction>')
    t = t[:m.end()] + decl + t[m.end():]
    # PATTERNS' raAction lives only in its combinedAction: declared twice, iDrive never sends it (emulator v18)
    t = t.replace(f'\n{m.group(1)}<raAction id="{MAIN_ACTIONS[4]}" />', "", 1)
    for a in (50, 51, 60, 61, 62, 63):   # the old shared numbers: no button uses them now
        if f'action="{a}"' not in t:
            t = re.sub(rf'\n *<raAction id="{a}" />', "", t)
    actions = {int(i) for i in re.findall(r'Action id="(\d+)"', t)}
    models = {int(i) for i in re.findall(r'<\w*Model id="(\d+)"', t)}
    assert not actions & models, f"action numbers also used by models: {sorted(actions & models)}"
    if crlf:
        t = t.replace("\n", "\r\n")
    (NATIVE / "plugin" / f"{APP}.xml").write_bytes(t.encode("utf-8"))


def plain_picture():
    path = NATIVE / "plugin" / f"{APP}_ALL_Images.zip"
    name = f"{plain_page.IMAGE_ID}.png"
    buf = io.BytesIO()
    plain_page.picture(APP, "Strobe", BG).convert("RGB").save(buf, "PNG", optimize=True)
    with zipfile.ZipFile(path) as old:
        entries = [(i, old.read(i.filename)) for i in old.infolist() if i.filename != name]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, data)
        new.writestr(zipfile.ZipInfo(name), buf.getvalue(), zipfile.ZIP_DEFLATED)


if __name__ == "__main__":
    pack, kept = build()
    plain_xml()
    plain_picture()
    print(f"{pack.name}: {kept} pictures, {pack.stat().st_size // 1024} KB")
