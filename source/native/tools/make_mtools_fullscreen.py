"""Full-screen MTools (2026-11-27),
the same design as the rest of the apps. Writes:

  native/plugin/MTools_screen.pak    one version-2 pack (tools/fs_pack.py) for src/dash_screen.c holding all three views;
                                     the plugin shows one by switching models:
                                       650-652  the page backgrounds (section titles, note, status box, question)
                                       660-669  the ten tile places (main 0-4, car picture 5-7, restart 8-9)
                                       670-679  the knob ring over each tile place (blank, or the ring)
                                       8 / 6    the car-picture status line / the restart page's line (texts)
                                     (the App themes pages, 2026-12-27: tools/mtools_look_pages.py)
  native/mtools/package/MTools.xml   positioned pages: each the plain picture (model 126 -> 55998) plus the real
                                     buttons at the tiles' places, each with a selectAction (500-509) so the plugin
                                     knows where the knob is; Back buttons (hmiActions 35 -> 100, 36 -> 200) on the
                                     restart pages, listed first so the knob starts on Back (as approved); the still
                                     hover preview (model 950 -> state 196, image 59000) like the other apps.
                                     The list version stays in native/mtools/package/MTools_list_pages.xml.
  native/mtools/package/images/      55998.png (plain picture) and 59000.png (hover preview), zipped by build_mtools.sh
  native/mtools/src/dash_models_MTools.h   the models and picture ids for the plugin

Usage (from native/): python tools/make_mtools_fullscreen.py"""
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import add_still_previews  # noqa: E402
import fs_pack  # noqa: E402
import fs_tiles  # noqa: E402
import mtools_accent_pages as accent  # noqa: E402
import mtools_effects_page as effects  # noqa: E402
import mtools_look_pages as looks  # noqa: E402
import mtools_sport_page as sport  # noqa: E402
import mtools_theme_pages as theme  # noqa: E402
import plain_page  # noqa: E402
import preview  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
PACKAGE = NATIVE / "mtools" / "package"
BG = fs_tiles.BG
W, H = 1280, 480
DIM, TEXT = fs_tiles.DIM, fs_tiles.TEXT
BG_MODELS = (650, 651, 652)                    # main, car picture, restart
TILE_MODEL0, RING_MODEL0 = 660, 670
BG_IMAGES = (55960, 55961, 55962)
BLANK = 55929
# The ten tile places: (x, y, w, h) - from tools/preview_fs_four.py mtools()
# Place 0 is the Effects tile, three columns of the top row (2026-12-18; 1 and 2 were Rain and Meteor); place 1 is the
# App themes tile in the fourth column (2026-12-27); 2 is unused and has no models.
PLACES = [(70, 90, 858, 160), looks.MAIN_TILE, (658, 90, 270, 160)] + [(70 + i * 294, 310, 270, 120) for i in range(2)] + \
         [(100 + i * 370, 200, 340, 180) for i in range(3)] + [(330, 260, 290, 100), (660, 260, 290, 100)]
# Tile pictures (id: (title, sub, badge, title size, place)): what each place can show
TILES = {
    55940: ("Effects", None, None, 30, 0),   # drawn by pack(): the title high, the plugin's line (effects.MAIN_LINE) under it
    55946: ("Car picture", "install from USB / restore", None, 26, 3),
    55947: ("Restart iDrive", "asks first", None, 26, 4),
    55948: ("Install picture\nfrom USB", None, None, 26, 5), 55949: ("Restore factory\npicture", None, None, 26, 6),
    55950: ("Restart iDrive", "shows the new picture", None, 26, 7),
    # Restart pages (2026-11-30): Back on the left, Yes on the right, so the knob (which starts on Back, the
    # first button) moves the way it turns. Before, Back was drawn on the right and turning right jumped left.
    55951: ("Back", None, None, 24, 8), 55952: ("Yes, restart now", None, None, 24, 9),
}
RINGS = {(858, 160): 55934, (270, 160): 55930, (270, 120): 55931, (340, 180): 55932, (290, 100): 55933}
COPY_TEXT = 917   # the main page's small line beside the title (2026-12-26): free in every look (tiles start at y 56)
STATUS_BOX = (70, 70, W - 140, 80)
STATUS_STYLE = (19, False, TEXT, "lm")
RESTART_STYLE = (21, False, DIM, "lm")


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if page == 0:
        d.text((70, 62), "SCREEN EFFECTS", font=fs_tiles.font(17), fill=DIM)
        d.text((looks.MAIN_TILE[0], 62), "APPS", font=fs_tiles.font(17), fill=DIM)
        d.text((70, 282), "CAR", font=fs_tiles.font(17), fill=DIM)
    elif page == 1:
        d.text((W - 24, 22), "CAR PICTURE", font=fs_tiles.font(18), fill=DIM, anchor="rm")
        x, y, w, h = STATUS_BOX
        fs_tiles.panel(im, [x, y, x + w, y + h], "status")
    else:
        d.text((W - 24, 22), "RESTART IDRIVE", font=fs_tiles.font(18), fill=DIM, anchor="rm")
        d.text((W // 2, 150), "Restart iDrive now?", font=fs_tiles.font(34, True), fill=TEXT, anchor="mm")
    return im


def pack():
    fs_pack.set_header("MTools", "Tools")
    comps, defaults = [], {}
    images = {BLANK: None}
    for m, i in zip(BG_MODELS, BG_IMAGES):
        comps.append((m, 0, 0, W, H))
        defaults[m] = BLANK
        images[i] = background(BG_MODELS.index(m))
    used = [(k, place) for k, place in enumerate(PLACES) if k != 2]
    for k, (x, y, w, h) in used:
        comps.append((TILE_MODEL0 + k, x, y, w, h))
        defaults[TILE_MODEL0 + k] = BLANK
    for k, (x, y, w, h) in used:
        p = fs_tiles.RING_PAD
        comps.append((RING_MODEL0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
        defaults[RING_MODEL0 + k] = BLANK
    for image_id, (title, sub, badge, size, place) in TILES.items():
        _, _, w, h = PLACES[place]
        images[image_id] = fs_tiles.tile(w, h, title, sub, badge, size)
    x, y, w, h = PLACES[0]
    images[55940] = fs_tiles.tile(w, h, "")
    ImageDraw.Draw(images[55940]).text((w / 2, 58), "Effects", font=fs_tiles.font(30, True), fill=TEXT, anchor="mm")
    for (w, h), image_id in RINGS.items():
        images[image_id] = fs_tiles.ring(w, h)
    acc_models, acc_texts, acc_styles = accent.add(comps, defaults, images, BLANK)
    theme_models, theme_texts = theme.add(comps, defaults, images, BLANK, 1)   # 1 = STATUS_STYLE
    assert not set(theme_models) & (set(acc_models) | {c[0] for c in comps if c[0] not in theme_models})
    fx_models, fx_texts = effects.add(comps, defaults, images, BLANK, PLACES[0])
    assert not set(fx_models) & set(acc_models + theme_models)
    assert COPY_TEXT not in acc_models + theme_models + fx_models + [c[0] for c in comps]
    look_models, look_texts, look_styles = looks.add(images)
    assert not set(look_models) & set(acc_models + theme_models + fx_models + [COPY_TEXT] + [c[0] for c in comps])
    sport_models, sport_texts = sport.add(comps, defaults, images, BLANK)
    assert not set(sport_models) & set(acc_models + theme_models + fx_models + [COPY_TEXT] + look_models)
    acc_models += theme_models + fx_models + [COPY_TEXT] + look_models + sport_models
    acc_texts += theme_texts + fx_texts + [(COPY_TEXT, 0, 29, W, 3, 1)] + look_texts + sport_texts   # 3 = the accent pages' NAME_STYLE
    models = list(dict.fromkeys([c[0] for c in comps if c[0] not in acc_models] + [8, 6] + acc_models))
    styles = {STATUS_STYLE: 1, RESTART_STYLE: 2, **acc_styles, **look_styles}
    x, y, w, h = STATUS_BOX
    texts = [(8, x + 30, y + h // 2, w - 60, 1, 0), (6, 0, 200, W, 2, 1)] + acc_texts
    path = NATIVE / "plugin" / "MTools_screen.pak"
    kept = fs_pack.write_pack(path, BG, comps, defaults, images, models, texts, styles)
    ring_of = [RINGS[(w, h)] for _, _, w, h in PLACES]
    (NATIVE / "mtools" / "src" / "dash_models_MTools.h").write_text(
        "/* Generated by tools/make_mtools_fullscreen.py: what the full-screen MTools program (src/dash_screen.c,\n"
        " * plugin/MTools_screen.pak) draws and the plugin switches. */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n"
        f"static const unsigned kFsBgModel0 = {BG_MODELS[0]}u, kFsTileModel0 = {TILE_MODEL0}u, kFsRingModel0 = {RING_MODEL0}u;\n"
        f"static const unsigned kFsBgImage0 = {BG_IMAGES[0]}u, kFsBlank = {BLANK}u;\n"
        "/* tile pictures: Effects (place 0), App themes (place 1: kLookMainTile), then for place k >= 3 kFsTileImage0 + 3 + k: car picture, restart (main),\n"
        " * install, restore, restart (car picture page), back, yes restart */\n"
        f"static const unsigned kFsTileImage0 = {min(TILES)}u;\n"
        f"static const unsigned kFsRingImage[10] = {{{', '.join(str(r) for r in ring_of)}}};\n" + accent.header_lines() + theme.header_lines() + effects.header_lines() + looks.header_lines() + sport.header_lines()
        + f"static const unsigned kCopyText = {COPY_TEXT}u;   /* the main page's line beside the title */\n", encoding="utf-8")
    return path, kept


def button(ind, bid, action, select, place):
    x, y, w, h = PLACES[place] if place < accent.PLACE0 else (accent.PLACES + theme.PLACES + effects.PLACES + theme.OUR_TILES + [theme.GAUGE_TILE] + sport.TILES)[place - accent.PLACE0]
    return (f'{ind}<button id="{bid}" action="{action}" selectAction="{select}" imageModel="17">\n'
            f'{ind}  <properties>\n{ind}    <property id="20" value="{x}" />\n{ind}    <property id="21" value="{y}" />\n'
            f'{ind}    <property id="9" value="{w}" />\n{ind}    <property id="10" value="{h}" />\n'
            f'{ind}  </properties>\n{ind}</button>\n')


def plain(ind, cid):
    return (f'{ind}<image id="{cid}" model="{plain_page.MODEL}">\n{ind}  <properties>\n'
            f'{ind}    <property id="20" value="0" />\n{ind}    <property id="21" value="0" />\n'
            f'{ind}    <property id="9" value="{W}" />\n{ind}    <property id="10" value="{H}" />\n'
            f'{ind}    <property id="2" value="false" />\n{ind}    <property id="3" value="true" />\n'
            f'{ind}  </properties>\n{ind}</image>\n')


def xml():
    old = (PACKAGE / "MTools.xml").read_text(encoding="utf-8")
    keep = PACKAGE / "MTools_list_pages.xml"
    if 'selectAction="500"' not in old and not keep.exists():
        keep.write_text(old, encoding="utf-8")   # the list version, for reference (never installed)
    weight = re.search(r'applicationWeight="(\d+)"', old).group(1)
    i = " " * 10
    pages = {
        100: ("1", None, [(101, 54, 500, 0), (108, 55, 501, 1), (102, 21, 503, 3), (103, 31, 504, 4),
                          (106, 51, 510, 10), (107, 53, 577, 77)]),
        200: ("4", "100", [(202, 22, 505, 5), (203, 23, 506, 6), (204, 24, 507, 7)]),
        300: ("5", "100", [(303, 35, 508, 8), (302, 32, 509, 9)]),
        310: ("5", "200", [(313, 36, 508, 8), (312, 32, 509, 9)]),
        # accent colour: 400 the colours (place 34 Custom... opens 410), 410 the custom colour
        400: ("1", "100", [(1100 + k, 600 + k if k != 34 else 52, 500 + k, k) for k in range(11, 35)]),
        410: ("1", "400", [(1100 + k, 600 + k, 500 + k, k) for k in range(35, 77)]),
        420: ("1", "100", [(1178, 678, 578, 78), (1179, 679, 579, 79)] + [(1100 + k, 600 + k, 500 + k, k) for k in range(98, 103)] + [(1203, 57, 603, 103)]),   # iDrive theme
        430: ("1", "100", [(1100 + k, 600 + k, 500 + k, k) for k in range(80, 98)]),   # Effects
        # App themes: 440 the apps (each opens 450: the plugin takes the app from the knob place), 450 that app's themes
        440: ("1", "100", [(1300 + k, 56, 500 + k, k) for k in range(80, 95)]),
        450: ("1", "440", [(1400 + 80 + c, 680 + c, 580 + c, 80 + c) for c in looks.LOOK_CELLS + [looks.CELL_NEXT, looks.CELL_PREV]]),
        460: ("1", "420", [(1500 + k, 600 + k, 500 + k, k) for k in list(range(11, 35)) + [104, 105, 106]]),   # Sport displays
    }
    states = ""
    for sid, (text_model, parent, buttons) in pages.items():
        attrs = f'id="{sid}" textModel="{text_model}"' + (f' parentId="{parent}"' if parent else "")
        comps = plain(i, 280 + list(pages).index(sid)) + "".join(button(i, *b) for b in buttons)
        states += f'      <hmiState {attrs}>\n        <components>\n{comps}        </components>\n      </hmiState>\n'
    states += ('      <hmiState id="196" text="MTools">\n        <components>\n'
               f'          <image id="960" model="951">\n            <properties>\n'
               f'              <property id="3" value="true" />\n              <property id="9" value="{preview.WIDTH}" />\n'
               f'              <property id="10" value="{preview.HEIGHT}" />\n              <property id="20" value="0" />\n'
               '              <property id="21" value="0" />\n            </properties>\n          </image>\n'
               '        </components>\n      </hmiState>\n')
    selects = "".join(f'      <raAction id="{a}"/>\n' for a in range(500, 607))
    presses = "".join(f'      <raAction id="{a}"/>\n' for a in range(611, 707) if a not in (677, 703))
    text = f'''<?xml version="1.0" encoding="UTF-8"?>
<!-- MTools pages, full-screen (2026-11-27, tools/make_mtools_fullscreen.py; the list version: MTools_list_pages.xml).
     Every page is the plain picture plus real buttons at the places of the tiles src/dash_screen.c draws over it;
     each button's selectAction (500-509) tells the plugin where the knob is.
     100 main: Effects (-> 430), App themes (-> 440), Car picture, Restart iDrive, Accent colour, iDrive theme
     200 car picture: Install from USB, Restore factory picture, Restart iDrive
     300 / 310 restart confirmation (Back first, so the knob starts there; 310 goes back to the picture page)
     400 accent colour: Factory colour + 22 colours (raActions 611-633; one press sets it and restarts iDrive) and
         Custom... (-> 410); 410 custom colour: 36 hues (635-670), 5 strengths (671-675), Set this colour (676).
         Knob places 10-76 report selectActions 510-576 (tools/mtools_accent_pages.py)
     420 iDrive theme: BMW (678), BMW M (679), our five themes (698-702), Sport displays (-> 460); knob places 77-79, 98-103
         (tools/mtools_theme_pages.py)
     430 effects: Off + 14 effects (680-694), Light / Medium / Heavy (695-697); knob places 80-97
         (tools/mtools_effects_page.py)
     440 app themes: the apps (-> 450); 450 one app's themes, 8 a page, Next page, Previous page. Both use the Effects
         page's knob places (80-94) and its presses (680-689 on 450): the plugin goes by the page on screen
         (tools/mtools_look_pages.py)
     460 Sport displays: BMW's own, Same as accent, 22 colours (page 400's knob places 11-34, raActions 611-634) and
         Dyno figures, Top hp and Top torque (704-706, knob places 104-106) (tools/mtools_sport_page.py) -->
<pluginApps>
  <pluginApp applicationType="VehicleInformation" applicationWeight="{weight}" text="MTools" textModel="1">
    <entryButton id="10" action="11" model="1" previewModel="950"/>
    <actions>
      <hmiAction id="11" target="100"/>
      <hmiAction id="21" target="200"/>
      <hmiAction id="31" target="300"/>
      <hmiAction id="24" target="310"/>
      <hmiAction id="35" target="100"/>
      <hmiAction id="36" target="200"/>
      <hmiAction id="51" target="400"/>
      <hmiAction id="52" target="410"/>
      <hmiAction id="53" target="420"/>
      <hmiAction id="54" target="430"/>
      <hmiAction id="55" target="440"/>
      <hmiAction id="56" target="450"/>
      <hmiAction id="57" target="460"/>
      <raAction id="22"/>
      <raAction id="23"/>
      <raAction id="32"/>
{selects}{presses}    </actions>
    <models>
      <textIdModel id="1" textId="1"/>
      <textIdModel id="4" textId="3"/>
      <textIdModel id="5" textId="4"/>
      <imageIdModel id="17" imageId="57750"/>
      <imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}"/>
      <raPreviewModel id="950" modelType="StatePreview" previewState="196" />
      <imageIdModel id="951" imageId="59000" />
    </models>
    <hmiStates>
{states}    </hmiStates>
  </pluginApp>
</pluginApps>
'''
    (PACKAGE / "MTools.xml").write_bytes(text.replace("\n", "\r\n").encode("utf-8"))


def pictures():
    out = PACKAGE / "images"
    out.mkdir(exist_ok=True)
    plain_page.picture("MTools", "Tools", BG).convert("RGB").save(out / f"{plain_page.IMAGE_ID}.png", optimize=True)
    add_still_previews.artwork("TOOLS").save(add_still_previews.ART / "MTools.png")
    (out / "59000.png").write_bytes(preview.png(preview.picture("MTools", lambda: None).convert("RGB")))


if __name__ == "__main__":
    path, kept = pack()
    xml()
    pictures()
    print(f"{path.name}: {kept} pictures, {path.stat().st_size // 1024} KB")
