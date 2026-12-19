"""Full-screen MCodes (2026-11-27, owner-approved Previews/Fullscreen_four_2026-11-27/MCodes_1_menu.png ... _4_exhaust_flap
with the 2D exhaust-valve tiles of tools/exhaust_art.py; "Approved, Keep in MCodes"). Writes:

  plugin/MCodes_screen.pak   one version-2 pack (tools/fs_pack.py) for src/dash_screen.c with the five views; the
                             plugin shows one by switching models:
                               700-704  page backgrounds (100 menu, 101 fault codes, 102 clear?, 103 battery, 104 flap)
                               710-723  the tile places, 730-743 their knob rings (blank, or the ring)
                               texts: 50 header and 84-89 / 90-95 the fault lines (as the app wraps them today: code and
                               status left, the official description right), 74 / 75 / 70 the clear page, 77 / 78 the
                               flap page (79 the wheel button), 600-602 the menu tiles' lines, 610 / 611 the battery figure and its line
  plugin/MCodes.xml          pages 100-104: the plain picture plus the real buttons at the tiles' places, each with a
                             selectAction 640-653 (the knob); OPTION entries, actions and the preview page unchanged.
                             The design stays in tools/layouts/MCodes.xml (tools/make_drive_apps.py's page).
  plugin/MCodes_ALL_Images.zip  + the plain picture (55998)
  src/dash_models_MCodes.h   the models and picture ids for the plugin

Usage (from native/): python tools/make_mcodes_fullscreen.py"""
import io
import re
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import exhaust_art  # noqa: E402
import fs_pack  # noqa: E402
import fs_tiles  # noqa: E402
import plain_page  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
APP = "MCodes"
BG = 0x08090B
W, H = 1280, 480
DIM, TEXT = fs_tiles.DIM, fs_tiles.TEXT
PAGES = (100, 101, 102, 103, 104)
BG_MODEL0, TILE_MODEL0, RING_MODEL0 = 700, 710, 730
BG_IMAGE0, BLANK = 56900, 56899
SELECT0 = 640
# The tile places (x, y, w, h), with their page, action and picture(s)
PLACES = (
    [(115 + i * 360, 120, 330, 220) for i in range(3)] +                       # 0-2 menu
    [(64 + i * 294, 380, 270, 68) for i in range(4)] +                         # 3-6 fault codes buttons
    [(470, 330, 340, 90)] +                                                    # 7 confirm clear
    [(490, 370, 300, 70)] +                                                    # 8 read again
    [(120 + i * 270, 60, 230, 230) for i in range(4)] +                        # 9-11 exhaust flap, 12 with the revs
    [(390, 362, 500, 96)])                                                     # 13 the steering-wheel button
PLACE_PAGE = [100] * 3 + [101] * 4 + [102] + [103] + [104] * 5
PLACE_ACTION = [30, 32, 33, 21, 31, 24, 23, 22, 25, 26, 27, 28, 35, 34]
TILE_IMAGE0 = 56910   # place k -> 56910 + k (exhaust places 9-11: + 3 when Active)
REVS_PLACE, REVS_IMAGE = 12, 56926     # 56922-56924 are the Active exhaust tiles; 56927 this one's
WHEEL_PLACE, WHEEL_IMAGE = 13, 56925
TITLES = ["Engine\nFault Codes", "Battery &\nservice", "Exhaust\nflap", "Read fault codes", "Clear fault codes...",
          "Previous page", "Next page", "Confirm clear\nfault codes", "Read again"]
EXHAUST = [("auto", "Disabled\n(car decides)"), ("open", "Force Open"), ("closed", "Force Closed")]
ROWS_Y = [104 + i * 44 for i in range(6)]
STYLE_TEXT, STYLE_BOLD, STYLE_DIM, STYLE_BIG, STYLE_TITLE = ((19, False, TEXT, "lm"), (19, True, TEXT, "lm"),
                                                           (18, False, DIM, "lm"), (96, True, TEXT, "lm"),
                                                           (21, False, TEXT, "lm"))


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    corner = {101: "FAULT CODES", 102: "CLEAR FAULT CODES", 103: "BATTERY & SERVICE", 104: "EXHAUST FLAP"}
    if page in corner:
        d.text((W - 24, 22), corner[page], font=fs_tiles.font(18), fill=DIM, anchor="rm")
    if page == 100:
        d.text((W // 2, 420), "Turn the knob to choose, push to open", font=fs_tiles.font(18), fill=DIM, anchor="mm")
    elif page == 101:
        d.rounded_rectangle([40, 56, W - 40, 92], 8, fill=(26, 30, 38))
        for i, y in enumerate(ROWS_Y):
            d.rounded_rectangle([40, y, W - 40, y + 40], 6, fill=(20, 23, 29) if i % 2 == 0 else (16, 18, 23))
    elif page == 102:
        d.text((W // 2, 130), "Clear engine fault codes?", font=fs_tiles.font(34, True), fill=TEXT, anchor="mm")
    elif page == 103:
        im.alpha_composite(fs_tiles.tile(400, 250, ""), (240, 80))
        d.text((440, 120), "BATTERY VOLTAGE", font=fs_tiles.font(18), fill=DIM, anchor="mm")
        im.alpha_composite(fs_tiles.tile(360, 250, "Service intervals", "coming soon", None, 26), (680, 80))
    return im


def tiles():
    out = {}
    for k, title in enumerate(TITLES):
        _, _, w, h = PLACES[k]
        out[TILE_IMAGE0 + k] = fs_tiles.tile(w, h, title, " " if k < 3 else None, None, 30 if k < 3 else 21 if k < 7 else 24)
    for j, (state, title) in enumerate(EXHAUST):
        out[TILE_IMAGE0 + 9 + j] = exhaust_art.tile(state, title, False, 230, 230)
        out[TILE_IMAGE0 + 12 + j] = exhaust_art.tile(state, title, True, 230, 230)
    for active in (False, True):
        out[REVS_IMAGE + active] = exhaust_art.tile("revs", "Opens\nwith revs", active, 230, 230)
    out[WHEEL_IMAGE] = fs_tiles.tile(500, 96, "Wheel button", " ", None, 22)   # its state: text 79 under the name
    return out


def pack():
    fs_pack.set_header(APP, "Codes")
    comps, defaults, images = [], {}, {BLANK: None}
    for i, page in enumerate(PAGES):
        comps.append((BG_MODEL0 + i, 0, 0, W, H))
        defaults[BG_MODEL0 + i] = BLANK
        images[BG_IMAGE0 + i] = background(page)
    rings = {}
    for k, (x, y, w, h) in enumerate(PLACES):
        comps.append((TILE_MODEL0 + k, x, y, w, h))
        defaults[TILE_MODEL0 + k] = BLANK
    for k, (x, y, w, h) in enumerate(PLACES):
        p = fs_tiles.RING_PAD
        comps.append((RING_MODEL0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
        defaults[RING_MODEL0 + k] = BLANK
        rings.setdefault((w, h), 56940 + len(rings))
    for (w, h), image_id in rings.items():
        images[image_id] = fs_tiles.ring(w, h)
    images.update(tiles())
    styles = {s: i + 1 for i, s in enumerate((STYLE_TEXT, STYLE_BOLD, STYLE_DIM, STYLE_BIG, STYLE_TITLE))}
    texts = [(50, 56, 74, W - 112, styles[STYLE_TEXT], 0)]
    for i, y in enumerate(ROWS_Y):
        texts.append((84 + i, 60, y + 20, 180, styles[STYLE_BOLD], 0))
        texts.append((90 + i, 250, y + 20, W - 300, styles[STYLE_TEXT], 0))
    texts += [(74, 0, 190, W, styles[STYLE_DIM], 1), (75, 0, 222, W, styles[STYLE_DIM], 1),
              (70, 0, 270, W, styles[STYLE_TITLE], 1),
              (77, 0, 314, W, styles[STYLE_TITLE], 1), (78, 0, 341, W, styles[STYLE_DIM], 1),
              (79, 390, 362 + 96 // 2 + 18, 500, styles[STYLE_DIM], 1),
              (610, 240, 210, 400, styles[STYLE_BIG], 1), (611, 240, 290, 400, styles[STYLE_DIM], 1)]
    for k in range(3):   # the menu tiles' second line, under their two-line titles
        x, y, w, h = PLACES[k]
        texts.append((600 + k, x, y + h // 2 + 32, w, styles[STYLE_DIM], 1))
    models = [c[0] for c in comps] + [t[0] for t in texts]
    path = NATIVE / "plugin" / f"{APP}_screen.pak"
    kept = fs_pack.write_pack(path, BG, comps, defaults, images, models, texts, styles)
    ring_of = [rings[(w, h)] for _, _, w, h in PLACES]
    (NATIVE / "src" / f"dash_models_{APP}.h").write_text(
        "/* Generated by tools/make_mcodes_fullscreen.py: what the full-screen MCodes program (src/dash_screen.c,\n"
        " * plugin/MCodes_screen.pak) draws and the plugin switches. */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n"
        f"static const unsigned kFsBgModel0 = {BG_MODEL0}u, kFsTileModel0 = {TILE_MODEL0}u, kFsRingModel0 = {RING_MODEL0}u;\n"
        f"static const unsigned kFsBgImage0 = {BG_IMAGE0}u, kFsBlank = {BLANK}u, kFsTileImage0 = {TILE_IMAGE0}u;\n"
        f"static const unsigned kFsPlaces = {len(PLACES)}u, kFsSelect0 = {SELECT0}u;\n"
        f"static const unsigned kFsRevsPlace = {REVS_PLACE}u, kFsRevsImage = {REVS_IMAGE}u;\n"
        f"static const unsigned kFsWheelPlace = {WHEEL_PLACE}u, kFsWheelImage = {WHEEL_IMAGE}u;\n"
        f"static const unsigned kFsPlacePage[{len(PLACES)}] = {{{', '.join(str(p) for p in PLACE_PAGE)}}};\n"
        f"static const unsigned kFsRingImage[{len(PLACES)}] = {{{', '.join(str(r) for r in ring_of)}}};\n", encoding="utf-8")
    return path, kept


def button(ind, bid, k):
    x, y, w, h = PLACES[k]
    a = PLACE_ACTION[k]
    return (f'{ind}<button id="{bid}" action="{a}" selectAction="{SELECT0 + k}" imageModel="81">\n'
            f'{ind}  <properties>\n{ind}    <property id="20" value="{x}" />\n{ind}    <property id="21" value="{y}" />\n'
            f'{ind}    <property id="9" value="{w}" />\n{ind}    <property id="10" value="{h}" />\n'
            f'{ind}  </properties>\n{ind}</button>\n')


def xml():
    raw = plain_page.design_xml(APP).read_bytes()
    crlf = b"\r\n" in raw
    t = raw.decode("utf-8").replace("\r\n", "\n")
    for page in PAGES:
        start = t.index(f'<hmiState id="{page}"')
        end = t.index("</hmiState>", start)
        block = t[start:end]
        m = re.search(r'\n( *)<components>.*?\n\1</components>', block, re.S)
        ind = m.group(1) + "  "
        comps = (f'{ind}<image id="{299 - PAGES.index(page)}" model="{plain_page.MODEL}">\n{ind}  <properties>\n'
                 f'{ind}    <property id="20" value="0" />\n{ind}    <property id="21" value="0" />\n'
                 f'{ind}    <property id="9" value="{W}" />\n{ind}    <property id="10" value="{H}" />\n'
                 f'{ind}    <property id="2" value="false" />\n{ind}    <property id="3" value="true" />\n'
                 f'{ind}  </properties>\n{ind}</image>\n')
        comps += "".join(button(ind, 500 + k, k) for k in range(len(PLACES)) if PLACE_PAGE[k] == page)
        block = block[:m.start()] + f"\n{m.group(1)}<components>\n{comps}{m.group(1)}</components>" + block[m.end():]
        t = t[:start] + block + t[end:]
    if f'<imageIdModel id="{plain_page.MODEL}"' not in t:
        m = re.search(r'\n( *)</models>', t)
        t = t[:m.start()] + f'\n{m.group(1)}  <imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}" />' + t[m.start():]
    m = re.search(r'\n( *)<raAction id="28" />', t)
    t = t[:m.end()] + "".join(f'\n{m.group(1)}<raAction id="{SELECT0 + k}" />' for k in range(len(PLACES))) + t[m.end():]
    if crlf:
        t = t.replace("\n", "\r\n")
    (NATIVE / "plugin" / f"{APP}.xml").write_bytes(t.encode("utf-8"))


def plain_picture():
    path = NATIVE / "plugin" / f"{APP}_ALL_Images.zip"
    name = f"{plain_page.IMAGE_ID}.png"
    buf = io.BytesIO()
    plain_page.picture(APP, "Codes", BG).convert("RGB").save(buf, "PNG", optimize=True)
    with zipfile.ZipFile(path) as old:
        entries = [(i, old.read(i.filename)) for i in old.infolist() if i.filename != name]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, data)
        new.writestr(zipfile.ZipInfo(name), buf.getvalue(), zipfile.ZIP_DEFLATED)


if __name__ == "__main__":
    path, kept = pack()
    xml()
    plain_picture()
    print(f"{path.name}: {kept} pictures, {path.stat().st_size // 1024} KB")
