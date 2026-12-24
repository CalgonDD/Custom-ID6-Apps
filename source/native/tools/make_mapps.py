"""M Apps (2026-12-07, owner-approved MAPPS_DESIGN_2026-12-07.md, mockups Previews/M_Apps_2026-12-07): MShift,
MBoost, MTemps, MLaunch and MStrobe in one iDrive app, a strip of five labelled buttons on the left.

Everything is made from the five apps' own outputs in plugin/, so each app looks exactly as it does on its own:

  plugin/MApps.xml               the five apps' iDrive pages in one file. Every id of app a (states, actions,
                                 models, components) moves up by OFFSET[a]; property ids do not. Each app's main
                                 page gets the strip: five real buttons (hmiActions to the other apps' main pages,
                                 selectActions so the plugin knows where the knob is) before the app's own buttons.
                                 The entry opens MShift (owner: "Always MShift"); MShift's preview is kept, the
                                 others' preview pages are left out.
  plugin/MApps_ALL_Images.zip    only the pictures the merged pages use, renumbered from 50001 (the zip must stay
                                 well under ~1 MiB): each app's plain picture redrawn with the strip,
                                 the transparent button pictures and MShift's preview
  plugin/MApps_ALL_Texts.zip     MShift's
  plugin/MApps.manifest          connector 206
  plugin/MApps_<App>_screen.pak  each app's own full-screen pack, its page under the title band scaled evenly (or only
                                 moved) to fit right of the strip, then the strip picture (this app's button lit) and
                                 five knob-ring layers. Ring models: 250-254 in MShift's version-1 pack (models are
                                 slots; src/mshift_screen.c), plugin models 7990-7994 in the version-2 packs (src/dash_ctl.h).
  src/mapps_ids.h                the offsets, state ids, strip actions and per-app tables for src/mapps.cpp

Run from native/ after the five apps' own tools.  Usage: python tools/make_mapps.py"""
import io
import struct
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
import make_screen_pack  # noqa: E402
from system_fonts import FONTS  # noqa: E402  Arial installed on this computer (not shipped)
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)

PLUGIN = NATIVE / "plugin"
W, H, BAND = 1280, 480, 44
APPS = ["MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"]
OFFSET = {"MShift": 6000, "MBoost": 0, "MTemps": 7000, "MLaunch": 8000, "MStrobe": 9000}
CONNECTOR = "206"
# Host ids (5400-5999 are used by none of the five apps).
# Single page (2026-12-08, owner: "it should all be one app"; the car trace showed iDrive previewing and keeping in its
# BACK history every page a strip button opened): ONE iDrive page for all five apps. The strip buttons only tell the
# plugin which app to draw (plain raActions, no page change), so iDrive has nothing to preview and no M Apps history.
MAPPS_STATE = 5450        # the one M Apps page
ENTRY_ACTION = 5500       # the entry: hmiAction to MAPPS_STATE
STRIP_PRESS0 = 5510       # + button: raAction, strip button pressed (the plugin switches the app)
STRIP_COMPONENT0 = 5600   # + button
PLAIN_COMPONENT = 5610    # the plain picture (shown while the full-screen picture is down): one image whose model
PLAIN_MODEL = 5991        # the plugin points at the active app's picture
STRIP_SELECT0 = 5900      # raAction selectAction: + button (the knob is on that strip button)
STRIP_IMAGE_MODEL = 5990  # the strip buttons' own picture: transparent (the strip is drawn by the program)
OPT_COMBINED0 = 5560      # the OPTION menu, + entry: a settings entry = combinedAction (OPT_RA0 + entry, which tells
OPT_RA0 = 5580            # the plugin the page is left for settings, then OPT_HMI0 + entry to the settings page); an
OPT_HMI0 = 5650           # act-at-once entry = raAction OPT_RA0 + entry (the plugin switches to that app and runs the
                          # entry's own action, src/mapps.cpp).
# Strip geometry (the mockups): 92 px wide under the band, five buttons with 4 px gaps.
RAIL_W, GAP, PAD = 92, 4, 6
BUTTON_H = (H - BAND - GAP * 6) // 5
BLUE = (96, 170, 236)
# Ring layers
RING_MODEL0_V1, RING_MODEL0_V2, STRIP_MODEL_V1, STRIP_MODEL_V2 = 250, 7990, 249, 7989
RING_OFF, RING_ON, STRIP_IMAGE = 60000, 60001, 60002
# What each app draws under the band today (measured from the real programs' frames, tools/mockup_mapps.py):
# x0, y0, x1, y1. The transform keeps the page's centre where it can and scales only what does not fit.
CONTENT = {"MShift": (68, 44, 1218, 434), "MBoost": (91, 44, 1188, 478), "MTemps": (0, 46, 1280, 435),
           "MLaunch": (0, 44, 1280, 470), "MStrobe": (75, 50, 1205, 448)}


def strip_box(k):
    y = BAND + GAP + k * (BUTTON_H + GAP)
    return GAP, y, RAIL_W - GAP, y + BUTTON_H


# Owner 2026-12-07: MStrobe's FRONT tile touched the strip - its page moves this much further right (still fits).
# Owner 2026-12-21: MShift and MBoost in the middle of the room beside the strip (as much black left as right).
SHIFT_X = {"MStrobe": 18, "MShift": 16, "MBoost": 45}


class Transform:
    def __init__(self, app, box=None):
        x0, y0, x1, y1 = box or CONTENT[app]
        room_x0, room_w, room_h = RAIL_W + PAD, W - RAIL_W - 2 * PAD, H - BAND - PAD
        self.s = min(1.0, room_w / float(x1 - x0), room_h / float(y1 - y0))
        pw, ph = (x1 - x0) * self.s, (y1 - y0) * self.s
        cx = min(max((x0 + x1) / 2.0, room_x0 + pw / 2), room_x0 + room_w - pw / 2)
        cy = min(max((y0 + y1) / 2.0, BAND + ph / 2), H - PAD / 2.0 - ph / 2)
        cx = min(cx + SHIFT_X.get(app, 0), room_x0 + room_w - pw / 2)
        self.cx0, self.cy0, self.cx, self.cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0, cx, cy

    def x(self, v):
        return int(round(self.cx + (v - self.cx0) * self.s))

    def y(self, v):
        return int(round(self.cy + (v - self.cy0) * self.s))

    def size(self, v):
        return int(round(v * self.s))


def font(size, bold=False):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


# The strip's colours and letters; another look gives its own (tools/make_mapps_looks.py).
STYLE = dict(bg=(14, 15, 17), line=(46, 48, 53), off=(27, 29, 32), on=(30, 52, 78), bar=BLUE, ring=BLUE,
             text_on=(240, 242, 246), text_off=(160, 166, 176), font=None)


def strip_picture(active, names=APPS, style=None):
    """The strip as drawn over the page (92 x 436 at (0, 44)): this app's button lit (names: without M branding). The lit button follows the
    MTools accent (make_accent_maps.py, ring rule: bluish pixels), so every other colour here is a neutral grey."""
    c = style or STYLE
    im = Image.new("RGBA", (RAIL_W + 1, H - BAND), c["bg"] + (255,))
    d = ImageDraw.Draw(im)
    d.line((RAIL_W, GAP, RAIL_W, H - BAND - GAP), fill=c["line"] + (255,), width=1)
    letters = ImageFont.truetype(str(c["font"]), 16) if c["font"] else font(16, True)
    for k, name in enumerate(names):
        x0, y0, x1, y1 = strip_box(k)
        box = (x0, y0 - BAND, x1, y1 - BAND)
        if k == active:
            d.rounded_rectangle(box, radius=6, fill=c["on"] + (255,))
            d.rectangle((x0, box[1] + 8, x0 + 3, box[3] - 8), fill=c["bar"] + (255,))
        else:
            d.rounded_rectangle(box, radius=6, fill=c["off"] + (255,))
        while letters.getlength(name) > box[2] - box[0] - 10:   # a wide look font: smaller until the name fits
            letters = letters.font_variant(size=letters.size - 1)
        d.text(((box[0] + box[2]) / 2, (box[1] + box[3]) / 2), name, font=letters, anchor="mm",
               fill=(c["text_on"] if k == active else c["text_off"]) + (255,))
    return im


def ring_picture(style=None):
    x0, y0, x1, y1 = strip_box(0)
    im = Image.new("RGBA", (x1 - x0 + 1, y1 - y0 + 1), (0, 0, 0, 0))
    ImageDraw.Draw(im).rounded_rectangle((0, 0, x1 - x0, y1 - y0), radius=6, outline=(style or STYLE)["ring"] + (255,), width=3)
    return im


# ---- packs -----------------------------------------------------------------------------------------------------

def read_words(path):
    return pack_index.plain(path.read_bytes())   # the pack without its index, every picture uncompressed


def read_picture(w, at):
    """A version-1 picture at w[at] -> (ox, oy, premultiplied RGBa Image or None, next)."""
    ox, oy, cw, ch = struct.unpack("<iiii", struct.pack("<4I", *w[at:at + 4]))
    at += 4
    if cw == 0 or ch == 0:
        for _ in range(ch):
            spans = w[at]
            at += 1
            for _ in range(spans):
                at += 2 + w[at + 1]
        return ox, oy, None, at
    data = bytearray(cw * ch * 4)
    for r in range(ch):
        spans = w[at]
        at += 1
        x = 0
        for _ in range(spans):
            skip, count = w[at], w[at + 1]
            x += skip
            o = (r * cw + x) * 4
            data[o:o + 4 * count] = struct.pack(f"<{count}I", *w[at + 2:at + 2 + count])
            x += count
            at += 2 + count
    return ox, oy, Image.frombytes("RGBa", (cw, ch), bytes(data), "raw", "BGRa"), at


def picture_words(ox, oy, pic):
    """Encodes a premultiplied RGBa picture placed at (ox, oy) as in make_screen_pack.runs."""
    if pic is None:
        return [0, 0, 0, 0]
    bx, by, cw, ch, words = make_screen_pack.runs(pic.convert("RGBA"))
    if cw == 0:
        return [0, 0, 0, 0]
    return [(ox + bx) & 0xFFFFFFFF, (oy + by) & 0xFFFFFFFF, cw, ch] + words


def scaled(ox, oy, pic, t):
    if pic is None or t.s == 1.0:
        return ox, oy, pic
    w, h = max(1, t.size(pic.width)), max(1, t.size(pic.height))
    return t.size(ox), t.size(oy), pic.resize((w, h), Image.LANCZOS)


def read_pack(path):
    w = read_words(path)
    magic, version, background, ncomp, nmodel, nimage = w[:6]
    assert magic == make_screen_pack.MAGIC and version in (1, 2), path
    at = 6
    comps = []
    for _ in range(ncomp):
        m, x, y, cw, ch = w[at:at + 5]
        comps.append([m, struct.unpack("<i", struct.pack("<I", x))[0], struct.unpack("<i", struct.pack("<I", y))[0], cw, ch])
        at += 5
    defaults = {}
    for _ in range(nmodel):
        defaults[w[at]] = w[at + 1]
        at += 2
    images = {}
    for _ in range(nimage):
        image_id = w[at]
        ox, oy, pic, at = read_picture(w, at + 1)
        images[image_id] = (ox, oy, pic)
    pack = dict(version=version, background=background, comps=comps, defaults=defaults, images=images)
    if version == 2:
        nmap = w[at]
        at += 1
        pack["map"] = [tuple(w[at + 2 * i:at + 2 * i + 2]) for i in range(nmap)]
        at += 2 * nmap
        ntexts = w[at]
        at += 1
        pack["texts"] = [list(w[at + 9 * i:at + 9 * i + 9]) for i in range(ntexts)]
        at += 9 * ntexts
        nfonts = w[at]
        at += 1
        fonts = []
        for _ in range(nfonts):
            font_id, n = w[at], w[at + 1]
            at += 2
            glyphs = []
            for _ in range(n):
                code, advance = w[at], struct.unpack("<i", struct.pack("<I", w[at + 1]))[0]
                ox, oy, pic, at = read_picture(w, at + 2)
                glyphs.append((code, advance, ox, oy, pic))
            fonts.append((font_id, glyphs))
        pack["fonts"] = fonts
        pack["graphs"] = []   # optional section (src/dash_view.h): slot, kind, first, count, steps, x, y, w, h, line, fill
        if at < len(w):
            pack["graphs"] = [list(w[at + 1 + 11 * i:at + 12 + 11 * i]) for i in range(w[at])]
            at += 1 + 11 * w[at]
        assert at == len(w), path
    else:
        assert at == len(w), path
    return pack


def header_slots(pack):
    """The full-screen title band: the component showing the header picture (fs_header.IMAGE_ID = 55997)."""
    return {c[0] for c in pack["comps"] if pack["defaults"].get(c[0]) == 55997}


def mapps_pack(app, source=None, target=None, box=None, style=None, names=APPS):
    """source / target: another version of the app's pack (MStrobe per car, tools/make_mstrobe_cars.py). box: what
    is fitted beside the strip when that is not the app's own CONTENT (another look, tools/make_mapps_looks.py,
    whose pack may have no title band of ours; its title is then fitted with the page). style, names: the strip's
    (strip_picture)."""
    k = APPS.index(app)
    pack = read_pack(source or PLUGIN / f"{app}_screen.pak")
    t = Transform(app, box)
    head = set() if box else header_slots(pack)
    assert head or box, app
    comps = []
    for m, x, y, cw, ch in pack["comps"]:
        if m in head:
            comps.append((m, x, y, cw, ch))
        else:
            comps.append((m, t.x(x), t.y(y), t.size(cw), t.size(ch)))
    header_images = {pack["defaults"][m] for m in head}
    images = {}
    for image_id, (ox, oy, pic) in pack["images"].items():
        images[image_id] = (ox, oy, pic) if image_id in header_images else scaled(ox, oy, pic, t)
    defaults = dict(pack["defaults"])
    used = {c[0] for c in comps}
    if pack["version"] == 1:
        strip_slot, ring0 = STRIP_MODEL_V1, RING_MODEL0_V1
        assert not used & set(range(strip_slot, ring0 + 5)), app
    else:
        free = sorted(set(range(250)) - used - {s for _, s in pack["map"]})
        strip_slot, ring0 = free[-6], free[-5]
        assert free[-5:] == list(range(ring0, ring0 + 5)) and free[-6] == ring0 - 1, app
    comps.append((strip_slot, 0, BAND, RAIL_W + 1, H - BAND))
    defaults[strip_slot] = STRIP_IMAGE
    images[STRIP_IMAGE] = (0, 0, strip_picture(k, names, style).convert("RGBa"))
    for i in range(5):
        x0, y0, x1, y1 = strip_box(i)
        comps.append((ring0 + i, x0, y0, x1 - x0 + 1, y1 - y0 + 1))
        defaults[ring0 + i] = RING_OFF
    images[RING_OFF] = (0, 0, None)
    images[RING_ON] = (0, 0, ring_picture(style).convert("RGBa"))
    out = [make_screen_pack.MAGIC, pack["version"], pack["background"], len(comps), len(defaults), len(images)]
    for m, x, y, cw, ch in comps:
        out += [m, x & 0xFFFFFFFF, y & 0xFFFFFFFF, cw, ch]
    for m in sorted(defaults):
        out += [m, defaults[m]]
    for image_id in sorted(images):
        ox, oy, pic = images[image_id]
        out += [image_id] + picture_words(ox, oy, pic)
    if pack["version"] == 2:
        mapping = list(pack["map"]) + [(STRIP_MODEL_V2, strip_slot)] + \
            [(RING_MODEL0_V2 + i, ring0 + i) for i in range(5)]
        out += [len(mapping)]
        for model, slot in mapping:
            out += [model, slot]
        out += [len(pack["texts"])]
        for slot, x, top, w, f, af, align, aslot, aimage in pack["texts"]:
            out += [slot, t.x(x) & 0xFFFFFFFF, t.y(top) & 0xFFFFFFFF, t.size(w), f, af, align, aslot, aimage]
        out += [len(pack["fonts"])]
        for font_id, glyphs in pack["fonts"]:
            out += [font_id, len(glyphs)]
            for code, advance, ox, oy, pic in glyphs:
                gx, gy, gpic = scaled(ox, oy, pic, t)
                out += [code, t.size(advance) & 0xFFFFFFFF] + picture_words(gx, gy, gpic)
        if pack["graphs"]:
            out += [len(pack["graphs"])]
            for *what, x, y, w, h, line, fill in pack["graphs"]:
                out += what + [t.x(x), t.y(y), max(8, t.size(w)), max(8, t.size(h)), line, fill]   # 8: the car's least
    data = pack_index.with_index(struct.pack(f"<{len(out)}I", *out))
    (target or PLUGIN / f"MApps_{app}_screen.pak").write_bytes(data)
    return t, len(data)


# ---- iDrive pages ----------------------------------------------------------------------------------------------

REMAP_ATTRS = ("action", "selectAction", "model", "textModel", "imageModel", "target", "parentId", "previewModel",
               "previewState")


def plain_picture(app, k, original):
    """What iDrive shows on the main page while the full-screen picture is down: the app's own plain picture with
    the same transform, and the strip."""
    t = Transform(app)
    src = original.convert("RGBA")
    bg = src.getpixel((W - 2, H - 2))
    out = Image.new("RGBA", (W, H), bg)
    out.paste(src.crop((0, 0, W, BAND)), (0, 0))
    body = src.crop((0, BAND, W, H))
    if t.s != 1.0:
        body = body.resize((t.size(W), t.size(H - BAND)), Image.LANCZOS)
    out.paste(body, (t.x(0), t.y(BAND)))
    out.paste(Image.new("RGBA", (RAIL_W + 1, H - BAND), (14, 15, 17, 255)), (0, BAND))
    out.alpha_composite(strip_picture(k), (0, BAND))
    out.paste(src.crop((0, 0, W, BAND)), (0, 0))
    return out


def png(im):
    b = io.BytesIO()
    im.save(b, "PNG", optimize=True)
    return b.getvalue()


def build_xml():
    root = ET.Element("pluginApps")
    # MBoost's list weight: M Apps is never installed next to MBoost, and "M Apps" sorts just above it
    # (tools/set_list_order.py).
    weight = ET.parse(PLUGIN / "MBoost.xml").getroot().find("pluginApp").get("applicationWeight")
    host = ET.SubElement(root, "pluginApp", applicationType="VehicleInformation", applicationWeight=weight,
                         text="M Apps")
    shift = ET.parse(PLUGIN / "MShift.xml").getroot().find("pluginApp")
    entry = ET.SubElement(host, "entryButton", id="1", action=str(ENTRY_ACTION),
                          previewModel=str(int(shift.find("entryButton").get("previewModel")) + OFFSET["MShift"]))
    ET.SubElement(ET.SubElement(entry, "properties"), "property", id="23", value="2")
    actions = ET.SubElement(host, "actions")
    models = ET.SubElement(host, "models")
    states = ET.SubElement(host, "hmiStates")
    ET.SubElement(actions, "hmiAction", id=str(ENTRY_ACTION), target=str(MAPPS_STATE))
    for k in range(5):
        ET.SubElement(actions, "raAction", id=str(STRIP_PRESS0 + k))
        ET.SubElement(actions, "raAction", id=str(STRIP_SELECT0 + k))
    images, new_image = {}, [50000]

    def image_id(data):
        new_image[0] += 1
        images[new_image[0]] = data
        return new_image[0]

    ET.SubElement(models, "imageIdModel", id=str(STRIP_IMAGE_MODEL),
                  imageId=str(image_id(png(Image.new("RGBA", (1, 1), (0, 0, 0, 0))))))
    plain_model = ET.SubElement(models, "imageIdModel", id=str(PLAIN_MODEL))
    page = ET.Element("hmiState", id=str(MAPPS_STATE), text="M Apps")
    comps = ET.Element("components")
    content = []      # the apps' own main-page buttons, after the strip (MLaunch's tiles, MStrobe's buttons)
    tables = {}
    old_targets = {}  # the apps' settings hmiActions: old id -> target
    page_runs = {}    # an entry that opens a page and tells its app first: its id -> the app's own action
    for k, app in enumerate(APPS):
        off = OFFSET[app]
        main_id = str(100 + off)
        pa = ET.parse(PLUGIN / f"{app}.xml").getroot().find("pluginApp")
        z = zipfile.ZipFile(PLUGIN / f"{app}_ALL_Images.zip")
        keep_preview = app == "MShift"
        preview_model = pa.find("entryButton").get("previewModel")
        preview_state = next((m.get("previewState") for m in pa.find("models") if m.get("id") == preview_model), None)
        kept_states = [s for s in pa.find("hmiStates") if keep_preview or s.get("id") != preview_state]
        main = next(s for s in pa.find("hmiStates") if s.get("id") == "100")
        plain_old = next(c for c in main.find("components") if c.tag == "image").get("model")
        referenced = set()
        for s in kept_states:
            for c in s.iter():
                if c.tag == "image" and c.get("model") == plain_old:
                    continue   # the app's own plain picture: the one page's PLAIN_MODEL shows it instead
                for a in ("model", "textModel", "imageModel"):
                    if c.get(a):
                        referenced.add(c.get(a))
        if keep_preview:
            referenced.add(preview_model)
        plain = next(m for m in pa.find("models") if m.get("id") == plain_old and m.tag == "imageIdModel")
        plain_new = image_id(png(plain_picture(app, k, Image.open(io.BytesIO(z.read(f"{plain.get('imageId')}.png"))))))
        if k == 0:
            plain_model.set("imageId", str(plain_new))   # M Apps opens on MShift
        image_map = {}
        kept_models = []
        for m in pa.find("models"):
            if m.get("id") not in referenced and m.tag in ("imageIdModel", "raPreviewModel"):
                continue
            m = ET.fromstring(ET.tostring(m))
            if m.tag == "imageIdModel":
                old = int(m.get("imageId"))
                if old not in image_map:
                    image_map[old] = image_id(z.read(f"{old}.png"))
                m.set("imageId", str(image_map[old]))
            remap(m, off)
            models.append(m)
            kept_models.append(int(m.get("id")))
        menu = {str(int(b.get("action")) + off) for b in main.iterfind("optionComponents/button")}
        for a in pa.find("actions"):
            a = ET.fromstring(ET.tostring(a))
            if a.tag == "hmiAction" and a.get("target") == preview_state and not keep_preview:
                continue
            for e in a.iter():
                remap(e, off)
                if e.get("target") == main_id:
                    e.set("target", str(MAPPS_STATE))   # back to "the app's main page" = the one page
            if a.tag == "hmiAction":
                old_targets[int(a.get("id"))] = a.get("target")
            elif a.tag == "combinedAction" and a.get("id") in menu:   # MStrobe's "Button N": only M Apps' own OPTION entries need it (below)
                old_targets[int(a.get("id"))] = a.find("actions/hmiAction").get("target")
                page_runs[int(a.get("id"))] = int(a.find("actions/raAction").get("id"))
                continue
            actions.append(a)
        t = Transform(app)
        selects, buttons, presses, shown = [], [], [], []
        for s in kept_states:
            s = ET.fromstring(ET.tostring(s))
            for e in s.iter():
                remap(e, off)
            if s.get("id") == main_id:
                for c in s.find("components"):
                    if c.tag != "button":
                        continue
                    props = {p.get("id"): p for p in c.iter("property")}
                    x, y, w, h = (int(props[i].get("value")) for i in ("20", "21", "9", "10"))
                    props["20"].set("value", str(t.x(x)))
                    props["21"].set("value", str(t.y(y)))
                    props["9"].set("value", str(t.size(w)))
                    props["10"].set("value", str(t.size(h)))
                    # Hidden and not selectable until this app is the one shown (the plugin's setProperty). A button
                    # the app's own page starts hidden (MStrobe's patterns view) stays the app's own to show.
                    pe = c.find("properties")
                    shown.append(0 if "3" in props and props["3"].get("value") == "false" else 1)
                    for pid in ("2", "3"):
                        if pid in props:
                            props[pid].set("value", "false")
                        else:
                            ET.SubElement(pe, "property", id=pid, value="false")
                    if c.get("selectAction"):
                        selects.append(int(c.get("selectAction")))
                    buttons.append(int(c.get("id")))
                    # a combinedAction (MStrobe's PATTERNS: its action + page 101): the app's own action inside it
                    combined = {x.get("id"): x for x in actions if x.tag == "combinedAction"}.get(c.get("action"))
                    presses.append(int(combined.find("actions/raAction").get("id")) if combined is not None
                                   else int(c.get("action")))
                    content.append(c)
                continue   # the app's own main page is gone: the one page replaces it
            if any(c.tag == "image" and c.get("model") == str(int(plain_old) + off) for c in s.iter()):
                for c in s.iter("button"):   # another page M Apps' pack draws (MStrobe's patterns): as on the main page
                    for p in c.iter("property"):
                        move = {"20": t.x, "21": t.y, "9": t.size, "10": t.size}.get(p.get("id"))
                        if move:
                            p.set("value", str(move(int(p.get("value")))))
                for c in s.iter("image"):
                    c.set("model", str(PLAIN_MODEL))
            if s.get("id") == str(int(preview_state) + off):
                s.set("text", "M Apps")   # the title over the picture in the iDrive list
            if s.get("parentId") == main_id:
                s.set("parentId", str(MAPPS_STATE))
            states.append(s)
        tables[app] = dict(models=kept_models, images={o: n for o, n in image_map.items()}, selects=selects,
                           plain=plain_new, buttons=buttons, presses=presses, shown=shown)
    # The one page: the plain picture, the strip, then the apps' own buttons (only the active app's are shown).
    img = ET.SubElement(comps, "image", id=str(PLAIN_COMPONENT), model=str(PLAIN_MODEL))
    props = ET.SubElement(img, "properties")
    for pid, v in (("20", 0), ("21", 0), ("9", W), ("10", H), ("2", "false"), ("3", "true")):
        ET.SubElement(props, "property", id=pid, value=str(v))
    for k2, name in enumerate(APPS):
        x0, y0, x1, y1 = strip_box(k2)
        b = ET.SubElement(comps, "button", id=str(STRIP_COMPONENT0 + k2), action=str(STRIP_PRESS0 + k2),
                          selectAction=str(STRIP_SELECT0 + k2), imageModel=str(STRIP_IMAGE_MODEL))
        props = ET.SubElement(b, "properties")
        for pid, v in (("20", x0), ("21", y0), ("9", x1 - x0), ("10", y1 - y0)):
            ET.SubElement(props, "property", id=pid, value=str(v))
    for c in content:
        comps.append(c)
    options = option_entries()
    oc = ET.SubElement(page, "optionComponents")
    for i, (k, text, act, kind, comp) in enumerate(options):
        if kind == "hmi":
            c = ET.SubElement(actions, "combinedAction", id=str(OPT_COMBINED0 + i))
            ca = ET.SubElement(c, "actions")
            ET.SubElement(ca, "raAction", id=str(OPT_RA0 + i))
            ET.SubElement(ca, "hmiAction", id=str(OPT_HMI0 + i), target=old_targets[act])
            action = OPT_COMBINED0 + i
        else:
            ET.SubElement(actions, "raAction", id=str(OPT_RA0 + i))
            action = OPT_RA0 + i
        ET.SubElement(oc, "button", id=str(comp), action=str(action), text=text)
    page.append(comps)
    states.insert(0, page)
    check_ids(root)
    tables["options"] = [(OPT_RA0 + i, act, k) for i, (k, text, act, kind, comp) in enumerate(options) if kind == "ra"]
    tables["settings"] = [OPT_RA0 + i for i, (k, text, act, kind, comp) in enumerate(options)
                          if kind == "hmi" and act not in page_runs]
    tables["pages"] = [(OPT_RA0 + i, page_runs[act], k) for i, (k, text, act, kind, comp) in enumerate(options)
                       if act in page_runs]
    ET.indent(root, space="  ")
    (PLUGIN / "MApps.xml").write_bytes(b"<?xml version='1.0' encoding='utf-8'?>\n" + ET.tostring(root) + b"\n")
    with zipfile.ZipFile(PLUGIN / "MApps_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as out:
        for i in sorted(images):
            out.writestr(f"{i}.png", images[i])
    with zipfile.ZipFile(PLUGIN / "MShift_ALL_Texts.zip") as src, \
            zipfile.ZipFile(PLUGIN / "MApps_ALL_Texts.zip", "w", zipfile.ZIP_DEFLATED) as out:
        for info in src.infolist():
            out.writestr(info.filename, src.read(info))
    (PLUGIN / "MApps.manifest").write_text(
        (PLUGIN / "MShift.manifest").read_text().replace("MShift", "MApps").replace(">226<", f">{CONNECTOR}<"),   # MShift's connector (226 since 2026-12-09)
        newline="\n")
    return tables


# The OPTION menu's texts in M Apps (owner 2026-12-09, a user could not find the unit switches): every entry starts
# with its app's name, and a unit entry says which units. The apps' own menus keep their own texts.
OPTION_LABEL = {
    ("MShift", "Shift light setting"): "MShift: Shift light setting",
    ("MShift", "Speed units"): "MShift: Speed units (mph / km/h)",
    ("MBoost", "MBoost settings"): "MBoost: Settings and units (bar/psi, C/F, mph/km/h)",
    ("MTemps", "Temperature units"): "MTemps: Temperature units (C / F)",
    ("MTemps", "Target temperatures"): "MTemps: Target temperatures",
    ("MTemps", "Third dial: gearbox or M differential"): "MTemps: Third dial (gearbox / M differential)",
    ("MLaunch", "Units: mph"): "MLaunch: Units mph",
    ("MLaunch", "Units: km/h"): "MLaunch: Units km/h",
    ("MStrobe", "Button 1: choose pattern"): "MStrobe: Button 1, choose its pattern",
    ("MStrobe", "Button 2: choose pattern"): "MStrobe: Button 2, choose its pattern",
    ("MStrobe", "Button 3: choose pattern"): "MStrobe: Button 3, choose its pattern",
    ("MStrobe", "Button 4: choose pattern"): "MStrobe: Button 4, choose its pattern",
}


def option_label(app, text):
    """An entry's text in M Apps: OPTION_LABEL's, else "<app>: <text>" (MStrobe: "MStrobe pattern: ...")."""
    if (app, text) in OPTION_LABEL:
        return OPTION_LABEL[(app, text)]
    if text.startswith("Pattern: "):
        return f"{app} pattern: {text[len('Pattern: '):]}"
    return f"{app}: {text}"


def option_entries():
    """Every app's OPTION entries on its main page, in strip order: (app index, text, action id in M Apps, kind,
    component id in M Apps). kind "hmi": the entry opens a page (settings); "ra": it acts at once."""
    out = []
    for k, app in enumerate(APPS):
        pa = ET.parse(PLUGIN / f"{app}.xml").getroot().find("pluginApp")
        kinds = {a.get("id"): ("ra" if a.tag == "raAction" else "hmi") for a in pa.find("actions")}
        main = next(s for s in pa.find("hmiStates") if s.get("id") == "100")
        oc = main.find("optionComponents")
        for b in (oc if oc is not None else []):
            out.append((k, option_label(app, b.get("text")), int(b.get("action")) + OFFSET[app], kinds[b.get("action")],
                        int(b.get("id")) + OFFSET[app]))
    return out


def check_ids(root):
    """The host's ids (5400-5999) are given once each and used by none of the five apps' own elements."""
    seen = {}
    for e in root.iter():
        if e.tag in ("property", "pluginApp", "pluginApps") or e.get("id") is None:
            continue
        i = int(e.get("id"))
        if 5400 <= i < 6000:
            if i in seen and seen[i] is not e:
                raise SystemExit(f"make_mapps: host id {i} used twice ({seen[i].tag}, {e.tag})")
            seen[i] = e


def remap(e, off):
    if e.tag != "property" and e.get("id") is not None:
        e.set("id", str(int(e.get("id")) + off))
    for a in REMAP_ATTRS:
        if e.get(a) is not None:
            e.set(a, str(int(e.get(a)) + off))


def write_header(tables):
    lines = ["// Generated by tools/make_mapps.py - do not edit. M Apps (src/mapps.cpp): ids of the merged pages.",
             "#ifndef MAPPS_IDS_H", "#define MAPPS_IDS_H", "",
             "enum { kMAppsCount = 5 };",
             f"static const unsigned kMAppsOffset[kMAppsCount] = {{{', '.join(str(OFFSET[a]) for a in APPS)}}};"
             "   // MShift, MBoost, MTemps, MLaunch, MStrobe",
             f"static const unsigned kMAppsState = {MAPPS_STATE}u;   // the one M Apps page (single page, 2026-12-08)",
             f"static const unsigned kMAppsStripSelect0 = {STRIP_SELECT0}u, kMAppsStripPress0 = {STRIP_PRESS0}u;"
             "   // + button",
             f"static const unsigned kMAppsPlainModel = {PLAIN_MODEL}u;   // the page's picture: the active app's",
             "static const unsigned kMAppsPlainImage[kMAppsCount] = {" +
             ", ".join(str(tables[a]["plain"]) for a in APPS) + "};",
             "// The OPTION menu's act-at-once entries: {raAction, the entry's own action, app}",
             "static const unsigned kMAppsOptionAlias[][3] = {" +
             ", ".join("{%d, %d, %d}" % row for row in tables["options"]) + "};",
             "// Its entries that open an app's own page and tell the app first: {raAction, the app's action, app}",
             "static const unsigned kMAppsPageAlias[][3] = {" + ", ".join("{%d, %d, %d}" % row for row in tables["pages"]) + "};",
             "// Its settings entries' raActions (run just before iDrive opens the settings page)",
             "static const unsigned kMAppsSettingsAlias[] = {" + ", ".join(str(i) for i in tables["settings"]) + "};",
             f"#define MAPPS_RING_MODEL0 {RING_MODEL0_V2}u   // version-2 packs (src/dash_ctl.h); MShift's pack: 250",
             "#define MAPPS_STRIP_N 5u",
             f"#define MAPPS_RING_ON {RING_ON}u",
             f"#define MAPPS_RING_OFF {RING_OFF}u", ""]
    for k, app in enumerate(APPS):
        t = tables[app]
        models = sorted(t["models"])
        lines.append(f"// {app}: the models the merged pages have (writes to any other are dropped), its picture ids"
                     " (old -> new) and the selectActions of its own main-page buttons (the strip ring goes off).")
        lines.append(f"static const unsigned kMApps{app}Models[] = {{{', '.join(str(m) for m in models)}}};")
        pairs = sorted(t["images"].items())
        lines.append(f"static const unsigned kMApps{app}Images[][2] = {{{', '.join('{%d, %d}' % p for p in pairs) or '{0, 0}'}}};")
        lines.append(f"static const unsigned kMApps{app}Selects[] = {{{', '.join(str(s) for s in t['selects']) or '0'}}};")
        lines.append(f"static const unsigned kMApps{app}Buttons[] = {{{', '.join(str(b) for b in t['buttons']) or '0'}}};"
                     "   // its own buttons on the page (shown only while it is active; 0 = none)")
        lines.append(f"static const unsigned kMApps{app}Presses[] = {{{', '.join(str(b) for b in t['presses']) or '0'}}};"
                     "   // their actions")
        lines.append(f"static const unsigned char kMApps{app}ButtonShown[] = {{{', '.join(str(b) for b in t['shown']) or '0'}}};"
                     "   // 1: shown when the app is; 0: the app shows it itself")
    lines += ["", "#endif", ""]
    (NATIVE / "src" / "mapps_ids.h").write_text("\n".join(lines), newline="\n")


def main():
    for app in APPS:
        t, size = mapps_pack(app)
        print(f"MApps_{app}_screen.pak: scale {t.s:.3f}, {size // 1024} KB")
    tables = build_xml()
    write_header(tables)
    z = PLUGIN / "MApps_ALL_Images.zip"
    print(f"MApps.xml, {z.name} {z.stat().st_size} bytes, src/mapps_ids.h")


if __name__ == "__main__":
    main()
