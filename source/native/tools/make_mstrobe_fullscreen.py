"""Full-screen MStrobe (2026-11-27, owner-approved Previews/Fullscreen_four_2026-11-27/MStrobe_fullscreen.png, border
fix approved the same day). Writes:

  plugin/MStrobe_screen.pak   version-2 pack for src/dash_screen.c (format: src/dash_view.h):
                                - the car picture (model 50) and its 16 lamp layers (70-85), scaled 1.05 and centred
                                  under the header; the car picture's grey panel (two slightly different greys, the
                                  rear car's own patch) becomes exactly the page black, its lines shifted by the same
                                  amount, so no border shows;
                                - the hint picture (66) and the status line (51) centred under the cars;
                                - five tiles FRONT / REAR / UK COVERT / CUSTOM / STOP (pseudo models 230-234, fixed
                                  pictures) and over each a knob-ring layer (240-244): blank, or the blue ring where
                                  the knob is (the plugin switches them, tools/fs_tiles.py draws them);
                                - the full-screen header "Strobe".
  plugin/MStrobe.xml          page 100 = the plain picture + the five real buttons (same actions 20-24, plus
                              selectAction 420-424 so the plugin knows where the knob is) at the tiles' places;
                              the full design stays in tools/layouts/MStrobe.xml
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

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import fs_tiles  # noqa: E402
import make_dash_pack  # noqa: E402
import make_screen_pack  # noqa: E402
import plain_page  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
APP = "MStrobe"
BG = 0x08090B
BG_RGB = (8, 9, 11)
PANEL = (23, 27, 30)
CAR_MODEL, LAYERS, STATUS_MODEL, HINT_MODEL = 50, range(70, 86), 51, 66
CAR_PAGE = (52, 12, 1056, 252)                 # the car picture and the lamp layers on the iDrive page
SCALE = 1.05
CAR_W, CAR_H = round(CAR_PAGE[2] * SCALE), round(CAR_PAGE[3] * SCALE)
CAR_X, CAR_Y = (1280 - CAR_W) // 2, 48
STATUS_BOX = (0, CAR_Y + CAR_H + 4, 1280, 26)  # centred under the cars
TILES = ["FRONT", "REAR", "UK COVERT", "CUSTOM", "STOP"]
ACTIONS = [20, 21, 22, 23, 24]
TILE_W, TILE_H, TILE_GAP, TILE_Y = 210, 88, 20, 360
TILE_X0 = (1280 - len(TILES) * TILE_W - (len(TILES) - 1) * TILE_GAP) // 2
TILE_MODELS, RING_MODELS = range(230, 235), range(240, 245)
TILE_IMAGES = range(55980, 55985)
RING_IMAGE, BLANK_IMAGE = 55978, 55979
STATUS_STYLE = (19, False, (140, 151, 166), "lm")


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


def build(images_zip=None, pack=None, header=True):
    """images_zip / pack: another car's pictures (tools/make_mstrobe_cars.py); header=False leaves
    src/dash_models_MStrobe.h alone (it is the same for every car)."""
    root = make_dash_pack.ET.parse(plain_page.design_xml(APP)).getroot().find("pluginApp")
    defaults = {int(m.get("id")): int(m.get("imageId")) for m in root.find("models") if m.tag == "imageIdModel"}
    archive = zipfile.ZipFile(images_zip or NATIVE / "plugin" / f"{APP}_ALL_Images.zip")
    pic = lambda i: Image.open(io.BytesIO(archive.read(f"{i}.png"))).convert("RGBA")

    # components in drawing order: (model, x, y, w, h)
    comps = [(CAR_MODEL, CAR_X, CAR_Y, CAR_W, CAR_H)] + [(m, CAR_X, CAR_Y, CAR_W, CAR_H) for m in LAYERS]
    comps.append((HINT_MODEL, (1280 - 320) // 2, STATUS_BOX[1] + 1, 320, 24))
    for i in range(len(TILES)):
        comps.append((TILE_MODELS[i], tile_x(i), TILE_Y, TILE_W, TILE_H))
    for i in range(len(TILES)):
        comps.append((RING_MODELS[i], tile_x(i) - fs_tiles.RING_PAD, TILE_Y - fs_tiles.RING_PAD,
                      TILE_W + 2 * fs_tiles.RING_PAD, TILE_H + 2 * fs_tiles.RING_PAD))
    slots = {}
    for c in comps:
        slots.setdefault(c[0], len(slots))
    slots.setdefault(STATUS_MODEL, len(slots))

    images = {}
    names = [n for n in archive.namelist() if n.split(".")[0].isdigit()]
    for n in names:   # the car, the lamp layers and the hint, at their full-screen sizes
        i = int(n.split(".")[0])
        p = pic(i)
        if i == defaults[CAR_MODEL]:
            images[i] = no_border(p).resize((CAR_W, CAR_H), Image.LANCZOS)
        elif p.size == (CAR_PAGE[2], CAR_PAGE[3]):
            images[i] = p.resize((CAR_W, CAR_H), Image.LANCZOS)
        elif p.size == (320, 24):
            images[i] = p
        elif p.size == (1, 1):
            images[i] = None
    for i, name in enumerate(TILES):
        images[TILE_IMAGES[i]] = fs_tiles.tile(TILE_W, TILE_H, name, title_size=24)
    images[RING_IMAGE] = fs_tiles.ring(TILE_W, TILE_H)
    images[BLANK_IMAGE] = None
    images[fs_header.IMAGE_ID] = fs_header.header_for(APP, "Strobe")

    image_defaults = {slots[m]: defaults[m] for m in (CAR_MODEL, HINT_MODEL, *LAYERS)}
    for i in range(len(TILES)):
        image_defaults[slots[TILE_MODELS[i]]] = TILE_IMAGES[i]
        image_defaults[slots[RING_MODELS[i]]] = BLANK_IMAGE
    image_defaults[make_dash_pack.HEADER_SLOT] = fs_header.IMAGE_ID
    out_comps = [(slots[m], x, y, w, h) for m, x, y, w, h in comps]
    out_comps.append((make_dash_pack.HEADER_SLOT, 0, 0, fs_header.W, fs_header.BAND))

    styles = {STATUS_STYLE: 1}
    x, y, w, h = STATUS_BOX
    texts = [(slots[STATUS_MODEL], x, round(y + h / 2), w, 1, 1, 1, 0, 0)]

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
    pack.write_bytes(struct.pack(f"<{len(out)}I", *out))
    if not header:
        return pack, kept

    models = sorted(slots)
    (NATIVE / "src" / f"dash_models_{APP}.h").write_text(
        f"/* Generated by tools/make_mstrobe_fullscreen.py: the models the plugin sends to the full-screen program\n"
        f" * (src/dash_screen.c) instead of writing them to the iDrive page; 230-234 are the tiles (never sent), 240-244\n"
        f" * the knob-ring layers. */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n", encoding="utf-8")
    return pack, kept


def plain_xml():
    """Page 100 -> the plain picture + the five real buttons with their knob-select actions at the tiles' places."""
    raw = plain_page.design_xml(APP).read_bytes()
    crlf = b"\r\n" in raw
    t = plain_page.plain_text(raw.decode("utf-8").replace("\r\n", "\n"))
    start = t.index('<hmiState id="100"')
    end = t.index("</components>", start)
    ind = re.search(r'\n( *)<image id="299"', t[start:end]).group(1)
    buttons = ""
    for i, action in enumerate(ACTIONS):
        buttons += (f'{ind}<button id="{210 + i}" action="{action}" selectAction="{400 + action}" imageModel="65">\n'
                    f'{ind}  <properties>\n'
                    f'{ind}    <property id="20" value="{tile_x(i)}" />\n{ind}    <property id="21" value="{TILE_Y}" />\n'
                    f'{ind}    <property id="9" value="{TILE_W}" />\n{ind}    <property id="10" value="{TILE_H}" />\n'
                    f'{ind}  </properties>\n{ind}</button>\n')
    line = t.rfind("\n", 0, end) + 1   # before the line holding </components>
    t = t[:line] + buttons + t[line:]
    # the select actions must be declared like the button actions
    m = re.search(r'\n( *)<raAction id="24" />', t)
    decl = "".join(f'\n{m.group(1)}<raAction id="{400 + a}" />' for a in ACTIONS)
    t = t[:m.end()] + decl + t[m.end():]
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
