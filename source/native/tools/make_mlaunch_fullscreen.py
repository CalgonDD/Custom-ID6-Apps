"""Full-screen MLaunch, "Split Stealth" (owner-approved 2026-11-30: native/build/mlaunch_mockup/
MLaunch_split_stealth_mockups.png, "I like your mockup I approve"). Writes:

  plugin/MLaunch_screen.pak   one version-2 pack (tools/fs_pack.py) for src/dash_screen.c:
                                pictures: the page (760), the 3 px state bar (761), the 4-bulb start tree (762),
                                the 31-step progress bar (763), the MPH / KM/H badge (764), the mode label (765),
                                the state word (766), the grey "0.00" after an abort (767), the four mode tiles
                                (770-773) and their knob rings (780-783)
                                texts: the time white / gold (790 / 791), live speed (792), best / last / previous /
                                third (793-796), the result line: 0-30 split, peak speed, gap green / red (797-800)
  plugin/MLaunch.xml          page 100: the plain picture plus the four mode tiles as real buttons (raActions 51-54,
                              selectActions 560-563 for the knob ring); OPTION: Units mph / km/h (raActions 45 / 46)
  plugin/MLaunch_ALL_Images.zip  + the plain picture (55998)
  src/dash_models_MLaunch.h   the models and picture ids for the plugin (src/mlaunch.cpp)

The program draws text only in plain ASCII (tools/make_dash_pack.py CODES) and at most 8 font styles (src/dash_view.h),
so the time after an abort, the mode label and the state word are pictures; texts use "-" for a dash.

Usage (from native/): python tools/make_mlaunch_fullscreen.py"""
import io
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_pack  # noqa: E402
import fs_tiles  # noqa: E402
import plain_page  # noqa: E402
from fs_tiles import font, TEXT, DIM, ORANGE  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
APP = "MLaunch"
BG = 0x08090B
W, H, BAND = 1280, 480, 44
GOLD, GREEN, RED, AMBER, WHITE, GREY = (255, 196, 64), (64, 200, 96), (236, 64, 64), (255, 160, 32), (236, 240, 244), (110, 118, 130)
OFF, RULE = (34, 38, 46), (30, 34, 40)

# Models
M_PAGE, M_STATE_BAR, M_TREE, M_BAR, M_UNIT, M_MODE, M_WORD, M_ABORT_TIME = 760, 761, 762, 763, 764, 765, 766, 767
M_TILE0, M_RING0 = 770, 780
T_TIME, T_TIME_GOLD, T_SPEED, T_BEST, T_LAST, T_PREV, T_THIRD, T_SPLIT, T_PEAK, T_GAP_GOOD, T_GAP_BAD = range(790, 801)
# Pictures
P_PAGE, P_BLANK = 58700, 58701
P_STATE_BAR0 = 58702                  # + colour: white, amber, green, gold, red
P_TREE0 = 58710                       # + tree: off, waiting, ready, go, abort
P_UNIT_MPH, P_UNIT_KMH = 58720, 58721
P_MODE0 = 58730                       # + lt_mode (0-7)
P_WORD0 = 58740                       # + word
P_ABORT_TIME = 58750
P_TILE0 = 58760                       # + 8 * set + 2 * place + chosen
P_RING = 58780
P_BAR0 = 58800                        # + 32 * colour + steps (colour: white, green, gold, red; steps 0-31)
STATE_COLOURS = [WHITE, AMBER, GREEN, GOLD, RED]
BAR_COLOURS = [WHITE, GREEN, GOLD, RED]
BAR_STEPS = 31
TREE = ["off", "waiting", "ready", "go", "abort"]
WORDS = [("WAITING", AMBER), ("READY", WHITE), ("RUNNING", GREEN), ("DONE", WHITE), ("NEW BEST", GOLD),
         ("ABORTED", RED), ("NO DATA", DIM)]
# launch_timer.h lt_mode order: 0-60 mph, 60-130 mph, 0-100 km/h, 100-200 km/h, 0-100 mph, 100-200 mph, 0-60 km/h, 0-200 km/h
MODE_NAMES = ["0–60 MPH", "60–130 MPH", "0–100 KM/H", "100–200 KM/H", "0–100 MPH", "100–200 MPH", "0–60 KM/H", "0–200 KM/H"]
SETS = [[0, 4, 1, 5], [6, 2, 7, 3]]   # the tiles, left to right: MPH set, KM/H set (lt_mode per place)

# Places
TREE_BOX = (40, 70, 210, 302)
TIME_BOX = (290, 90, 560, 200)        # the time is right-aligned to x 850, the "s" after it
BAR_BOX = (290, 290, 620, 14)
MODE_BOX, WORD_BOX = (290, 66, 300, 30), (610, 66, 300, 30)
UNIT_BOX = (1162, 118, 78, 28)
TILES = [(40 + i * 304, 396, 287, 68) for i in range(4)]
RECORD_Y = [214 + i * 42 for i in range(4)]
SELECT0 = 560
TILE_ACTION0 = 51

STYLE_TIME, STYLE_TIME_GOLD = (176, True, WHITE, "lm"), (176, True, GOLD, "lm")
STYLE_SPEED = (96, True, TEXT, "lm")
STYLE_RECORD, STYLE_RECORD_GOLD = (28, True, TEXT, "lm"), (28, True, GOLD, "lm")
STYLE_RESULT, STYLE_GOOD, STYLE_BAD = (26, True, TEXT, "lm"), (26, True, GREEN, "lm"), (26, True, RED, "lm")


def page_picture():
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.line([(250, 70), (250, 372)], fill=RULE, width=2)
    d.line([(950, 70), (950, 372)], fill=RULE, width=2)
    d.text((862, 252), "s", font=font(34, True), fill=DIM, anchor="ls")
    for name, y in zip(("BEST", "LAST", "PREV", "3RD"), RECORD_Y):
        d.text((976, y), name, font=font(20, True), fill=DIM, anchor="lm")
    return im


def tree_picture(lit):
    x0, y0, w, h = TREE_BOX
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    bulbs = [("waiting", AMBER, "WAIT"), ("ready", WHITE, "READY"), ("go", GREEN, "GO"), ("abort", RED, "ABORT")]
    for i, (key, col, label) in enumerate(bulbs):
        cx, cy = 96 - x0, 104 + i * 72 - y0
        on = key == lit
        if on:
            glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
            ImageDraw.Draw(glow).ellipse([cx - 40, cy - 40, cx + 40, cy + 40], fill=col + (70,))
            im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(10)))
        d = ImageDraw.Draw(im)
        d.ellipse([cx - 26, cy - 26, cx + 26, cy + 26], fill=col if on else OFF, outline=(60, 66, 76), width=2)
        d.text((140 - x0, cy), label, font=font(18, True), fill=TEXT if on else DIM, anchor="lm")
    return im


def bar_picture(colour, steps):
    w, h = BAR_BOX[2], BAR_BOX[3]
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for k in range(BAR_STEPS):
        x = k * 20
        d.rounded_rectangle([x, 0, x + 17, h - 1], 3, fill=colour if k < steps else OFF)
    return im


def label_picture(box, text, colour, anchor):
    w, h = box[2], box[3]
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(im).text((0 if anchor[0] == "l" else w, h // 2), text, font=font(22, True), fill=colour, anchor=anchor)
    return im


def unit_picture(text):
    w, h = UNIT_BOX[2], UNIT_BOX[3]
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 8, outline=DIM, width=2)
    d.text((w // 2, h // 2), text, font=font(16, True), fill=DIM, anchor="mm")
    return im


def abort_time_picture():
    x0, y0, w, h = TIME_BOX
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(im).text((850 - x0, 190 - y0), "0.00", font=font(176, True), fill=GREY, anchor="rm")
    return im


def tile_picture(title, chosen):
    tw, th = TILES[0][2], TILES[0][3]
    im = fs_tiles.tile(tw, th, title, title_size=24)
    if chosen:
        ImageDraw.Draw(im).rounded_rectangle([0, 0, tw - 1, th - 1], 12, outline=ORANGE, width=2)
    return im


def pack():
    fs_pack.set_header(APP, "Launch")
    images = {P_BLANK: None, P_PAGE: page_picture(), P_ABORT_TIME: abort_time_picture(), P_RING: fs_tiles.ring(*TILES[0][2:]),
              P_UNIT_MPH: unit_picture("MPH"), P_UNIT_KMH: unit_picture("KM/H")}
    for i, c in enumerate(STATE_COLOURS):
        images[P_STATE_BAR0 + i] = Image.new("RGBA", (W, 3), c + (255,))
    for i, lit in enumerate(TREE):
        images[P_TREE0 + i] = tree_picture(lit)
    for i, name in enumerate(MODE_NAMES):
        images[P_MODE0 + i] = label_picture(MODE_BOX, name, DIM, "lm")
    for i, (word, colour) in enumerate(WORDS):
        images[P_WORD0 + i] = label_picture(WORD_BOX, word, colour, "rm")
    for s, modes in enumerate(SETS):
        for k, mode in enumerate(modes):
            for chosen in (0, 1):
                images[P_TILE0 + 8 * s + 2 * k + chosen] = tile_picture(MODE_NAMES[mode], chosen)
    for c, colour in enumerate(BAR_COLOURS):
        for steps in range(BAR_STEPS + 1):
            images[P_BAR0 + 32 * c + steps] = bar_picture(colour, steps)

    comps = [(M_PAGE, 0, 0, W, H), (M_STATE_BAR, 0, BAND, W, 3), (M_TREE,) + TREE_BOX, (M_BAR,) + BAR_BOX,
             (M_UNIT,) + UNIT_BOX, (M_MODE,) + MODE_BOX, (M_WORD,) + WORD_BOX, (M_ABORT_TIME,) + TIME_BOX]
    defaults = {M_PAGE: P_PAGE, M_STATE_BAR: P_BLANK, M_TREE: P_TREE0, M_BAR: P_BAR0, M_UNIT: P_UNIT_MPH,
                M_MODE: P_MODE0, M_WORD: P_WORD0 + 6, M_ABORT_TIME: P_BLANK}
    p = fs_tiles.RING_PAD
    for k, (x, y, w, h) in enumerate(TILES):
        comps.append((M_TILE0 + k, x, y, w, h))
        defaults[M_TILE0 + k] = P_TILE0 + 2 * k
    for k, (x, y, w, h) in enumerate(TILES):
        comps.append((M_RING0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
        defaults[M_RING0 + k] = P_BLANK

    order = [STYLE_TIME, STYLE_TIME_GOLD, STYLE_SPEED, STYLE_RECORD, STYLE_RECORD_GOLD, STYLE_RESULT, STYLE_GOOD, STYLE_BAD]
    styles = {s: i + 1 for i, s in enumerate(order)}
    texts = [(T_TIME, 290, 190, 560, styles[STYLE_TIME], 2), (T_TIME_GOLD, 290, 190, 560, styles[STYLE_TIME_GOLD], 2),
             (T_SPEED, 960, 132, 190, styles[STYLE_SPEED], 2),
             (T_BEST, 1040, RECORD_Y[0], 200, styles[STYLE_RECORD_GOLD], 2)]
    texts += [(m, 1040, y, 200, styles[STYLE_RECORD], 2) for m, y in zip((T_LAST, T_PREV, T_THIRD), RECORD_Y[1:])]
    texts += [(T_SPLIT, 290, 345, 220, styles[STYLE_RESULT], 1), (T_PEAK, 490, 345, 220, styles[STYLE_RESULT], 1),
              (T_GAP_GOOD, 690, 345, 220, styles[STYLE_GOOD], 1), (T_GAP_BAD, 690, 345, 220, styles[STYLE_BAD], 1)]
    models = [c[0] for c in comps] + [t[0] for t in texts]
    path = NATIVE / "plugin" / f"{APP}_screen.pak"
    kept = fs_pack.write_pack(path, BG, comps, defaults, images, models, texts, styles)
    (NATIVE / "src" / f"dash_models_{APP}.h").write_text(
        "/* Generated by tools/make_mlaunch_fullscreen.py (Split Stealth, owner-approved 2026-11-30): what the full-screen\n"
        " * MLaunch program (src/dash_screen.c, plugin/MLaunch_screen.pak) draws and the plugin sets. */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n"
        f"static const unsigned kMStateBar = {M_STATE_BAR}u, kMTree = {M_TREE}u, kMBar = {M_BAR}u, kMUnit = {M_UNIT}u, kMMode = {M_MODE}u,\n"
        f"       kMWord = {M_WORD}u, kMAbortTime = {M_ABORT_TIME}u, kMTile0 = {M_TILE0}u, kMRing0 = {M_RING0}u;\n"
        f"static const unsigned kTTime = {T_TIME}u, kTTimeGold = {T_TIME_GOLD}u, kTSpeed = {T_SPEED}u, kTBest = {T_BEST}u, kTLast = {T_LAST}u,\n"
        f"       kTPrev = {T_PREV}u, kTThird = {T_THIRD}u, kTSplit = {T_SPLIT}u, kTPeak = {T_PEAK}u, kTGapGood = {T_GAP_GOOD}u,\n"
        f"       kTGapBad = {T_GAP_BAD}u;\n"
        f"static const unsigned kPBlank = {P_BLANK}u, kPStateBar0 = {P_STATE_BAR0}u, kPTree0 = {P_TREE0}u, kPUnitMph = {P_UNIT_MPH}u,\n"
        f"       kPUnitKmh = {P_UNIT_KMH}u, kPMode0 = {P_MODE0}u, kPWord0 = {P_WORD0}u, kPAbortTime = {P_ABORT_TIME}u,\n"
        f"       kPTile0 = {P_TILE0}u, kPRing = {P_RING}u, kPBar0 = {P_BAR0}u, kBarSteps = {BAR_STEPS}u;\n"
        "/* state bar colours: 0 white, 1 amber, 2 green, 3 gold, 4 red; tree: 0 off, 1 waiting, 2 ready, 3 go, 4 abort;\n"
        " * words: 0 WAITING, 1 READY, 2 RUNNING, 3 DONE, 4 NEW BEST, 5 ABORTED, 6 NO DATA; bar colours: 0 white, 1 green,\n"
        " * 2 gold, 3 red; tiles: kPTile0 + 8 * set + 2 * place + chosen (set 0 MPH, 1 KM/H). */\n"
        f"static const unsigned kTileModes[2][4] = {{{{{', '.join(map(str, SETS[0]))}}}, {{{', '.join(map(str, SETS[1]))}}}}};\n"
        f"static const unsigned kTileSelect0 = {SELECT0}u, kTileAction0 = {TILE_ACTION0}u, kActionUnitsMph = 45u, kActionUnitsKmh = 46u;\n",
        encoding="utf-8")
    return path, kept


def xml():
    old = (NATIVE / "plugin" / f"{APP}.xml").read_text(encoding="utf-8")
    weight = old.split('applicationWeight="')[1].split('"')[0]
    i = " " * 10
    buttons = ""
    for k, (x, y, w, h) in enumerate(TILES):
        buttons += (f'{i}<button id="{310 + k}" action="{TILE_ACTION0 + k}" selectAction="{SELECT0 + k}" imageModel="17">\n'
                    f'{i}  <properties>\n{i}    <property id="20" value="{x}" />\n{i}    <property id="21" value="{y}" />\n'
                    f'{i}    <property id="9" value="{w}" />\n{i}    <property id="10" value="{h}" />\n{i}  </properties>\n'
                    f'{i}</button>\n')
    actions = "".join(f'      <raAction id="{a}" />\n' for a in [45, 46] + [TILE_ACTION0 + k for k in range(4)] +
                      [SELECT0 + k for k in range(4)])
    text = f'''<?xml version='1.0' encoding='utf-8'?>
<!-- MLaunch, full-screen "Split Stealth" (owner-approved 2026-11-30; tools/make_mlaunch_fullscreen.py writes this file).
     Page 100 is the plain picture plus the four mode tiles as real buttons, each with a selectAction (560-563) so the
     plugin knows where the knob is; src/dash_screen.c draws everything over it. OPTION switches the tiles between the
     MPH and KM/H mode sets. -->
<pluginApps>
  <pluginApp applicationType="VehicleInformation" applicationWeight="{weight}" text="MLaunch">
    <entryButton id="1" action="10" previewModel="950">
      <properties>
        <property id="23" value="2" />
      </properties>
    </entryButton>
    <actions>
      <hmiAction id="10" target="100" />
{actions}    </actions>
    <models>
      <imageIdModel id="17" imageId="58261" />
      <imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}" />
      <raPreviewModel id="950" modelType="StatePreview" previewState="196" />
      <imageIdModel id="951" imageId="59000" />
    </models>
    <hmiStates>
      <hmiState id="100" text="MLaunch">
        <optionComponents>
          <button id="30" action="45" text="Units: mph" />
          <button id="31" action="46" text="Units: km/h" />
        </optionComponents>
        <components>
{i}<image id="299" model="{plain_page.MODEL}">
{i}  <properties>
{i}    <property id="20" value="0" />
{i}    <property id="21" value="0" />
{i}    <property id="9" value="{W}" />
{i}    <property id="10" value="{H}" />
{i}    <property id="2" value="false" />
{i}    <property id="3" value="true" />
{i}  </properties>
{i}</image>
{buttons}        </components>
      </hmiState>
      <hmiState id="196" text="Preview">
        <components>
          <image id="960" model="951">
            <properties>
              <property id="3" value="true" />
              <property id="9" value="549" />
              <property id="10" value="484" />
              <property id="20" value="0" />
              <property id="21" value="0" />
            </properties>
          </image>
        </components>
      </hmiState>
    </hmiStates>
  </pluginApp>
</pluginApps>'''
    (NATIVE / "plugin" / f"{APP}.xml").write_bytes(text.encode("utf-8"))


def plain_picture():
    path = NATIVE / "plugin" / f"{APP}_ALL_Images.zip"
    name = f"{plain_page.IMAGE_ID}.png"
    buf = io.BytesIO()
    plain_page.picture(APP, "Launch", BG).convert("RGB").save(buf, "PNG", optimize=True)
    with zipfile.ZipFile(path) as old:
        entries = [(i, old.read(i.filename)) for i in old.infolist() if i.filename != name]
        old_plain = old.read(name) if name in old.namelist() else None
    if old_plain == buf.getvalue():
        return   # unchanged: keep the zip's bytes
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, data)
        new.writestr(zipfile.ZipInfo(name), buf.getvalue(), zipfile.ZIP_DEFLATED)


if __name__ == "__main__":
    path, kept = pack()
    xml()
    plain_picture()
    print(f"{path.name}: {kept} pictures, {path.stat().st_size // 1024} KB")
