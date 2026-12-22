"""Full-screen MTemps, MBoost and MLaunch (2026-11-27, step 2 of the owner-approved FULLSCREEN_DESIGN_2026-11-26.md,
headers approved in Previews/Fullscreen_header_M_logo_2026-11-26). For one app this writes:

  plugin/<App>_screen.pak    version-2 pack for src/dash_screen.c (format: src/dash_view.h): the main page as
                             designed (tools/layouts/<App>.xml), every image component by slot, the full-screen
                             header, and the labels with their fonts. MBoost and MLaunch start near the top edge, so,
                             as the approved header preview does (tools/preview_fs_header.py), their content is
                             scaled evenly into 1280 x 436 under the 44 px band.
  plugin/<App>.xml           page 100 becomes the plain page (tools/plain_page.py); the design stays in tools/layouts
  plugin/<App>_ALL_Images.zip  + the plain picture (55998)
  src/dash_models_<App>.h    the page's model ids, for the plugin (what it sends to the program instead of iDrive)

Labels are drawn the way the page renderers draw them (tools/render_mboost_page.py, render_mtemps_page.py).
Usage: python tools/make_dash_pack.py MTemps|MBoost   (MLaunch: tools/make_mlaunch_fullscreen.py since 2026-11-30)"""
import io
import struct
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import make_screen_pack  # noqa: E402
import plain_page  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
from system_fonts import FONTS  # Arial installed on this computer (not shipped)
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)
BAND = 44
MAGIC = 0x3150534D
CODES = list(range(32, 127)) + [0xB0]          # printable ASCII and the degree sign
HEADER_SLOT = 255

# Per app: background, header name, scaled under the band (preview_fs_header.py), and label styles:
#   model -> (size, bold, colour, anchor, align, alert colour or None)
# anchor "la": the text's top-left at (x, y + (h - size) / 2 - 2) (render_mboost_page.py);
# anchor "lm": left-middle at (x, y + h / 2) (render_mtemps_page.py).
MBOOST_LABELS = {**{300 + i: (38, True, (240, 244, 248), "la", 0, None) for i in range(9)},
                 119: (22, False, (176, 186, 198), "la", 1, (255, 236, 238)),
                 **{370 + i: (22, False, (150, 160, 172), "la", 0, None) for i in range(9)}}
APPS = {
    "MTemps": dict(background=0x08090B, name="Temps", room=False, labels={53: (24, False, (210, 214, 220), "lm", 0, None)}),
    "MBoost": dict(background=0x080A0C, name="Boost", room=True, dx=28, labels=MBOOST_LABELS,
                   alert=(68, 58399),          # MBoost's banner turns light red while model 68 shows the alert strip
                   more=range(400, 448)),      # "Last 20 seconds" (src/mboost.cpp): only looks that draw it have these
}


def page(app):
    root = ET.parse(plain_page.design_xml(app)).getroot().find("pluginApp")
    defaults = {int(m.get("id")): int(m.get("imageId")) for m in root.find("models") if m.tag == "imageIdModel"}
    state = next(s for s in root.find("hmiStates") if s.get("id") == "100")
    comps = []
    for c in state.find("components"):
        if c.tag not in ("image", "label") or c.get("model") is None:
            continue
        p = {int(x.get("id")): int(x.get("value")) for x in c.iter("property") if x.get("value").lstrip("-").isdigit()}
        comps.append((c.tag, int(c.get("model")), p.get(20, 0), p.get(21, 0), p.get(9, 0), p.get(10, 0)))
    return comps, defaults


class Transform:
    """Identity, or MBoost / MLaunch: the frame cropped to rows 13..479 and scaled evenly into 1280 x 436 under the
    band, centred (tools/preview_fs_header.py with_header); or fit=(x, y, w, h): that part of the page scaled evenly
    to the full width (or the height under the band, whichever is smaller), centred under the band. dx: moved this
    much to the right (MBoost's page has more room on its right; owner 2026-12-21: centre it)."""
    def __init__(self, room, fit=None, dx=0):
        if fit:
            fx, fy, fw, fh = fit
            self.s = min(1280.0 / fw, (480 - BAND) / float(fh))
            self.dx = (1280 - fw * self.s) / 2 - fx * self.s
            self.dy = BAND + ((480 - BAND) - fh * self.s) / 2 - fy * self.s
            return
        self.s = (480 - BAND) / 466.0 if room else 1.0
        self.dx = dx + ((1280 - round(1280 * self.s)) / 2 if room else 0.0)
        self.dy = BAND - 13 * self.s if room else 0.0

    def box(self, x, y, w, h):
        x0, y0 = self.dx + x * self.s, self.dy + y * self.s
        x1, y1 = self.dx + (x + w) * self.s, self.dy + (y + h) * self.s
        return round(x0), round(y0), max(1, round(x1) - round(x0)), max(1, round(y1) - round(y0))

    def y(self, y):
        return self.dy + y * self.s


def font_glyphs(size, bold, colour, anchor):
    """[(code, advance, picture, ox, oy)] for one style: each glyph cut relative to the pen (the anchor point)."""
    font = ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)
    out = []
    for code in CODES:
        ch = chr(code)
        advance = round(font.getlength(ch))
        cell = Image.new("RGBA", (advance + 2 * size, 4 * size), (0, 0, 0, 0))
        ImageDraw.Draw(cell).text((size, 2 * size), ch, font=font, fill=colour + (255,), anchor=anchor)
        out.append((code, advance, cell, size, 2 * size))
    return out


def build(app):
    cfg = APPS[app]
    comps, defaults = page(app)
    t = Transform(cfg["room"], cfg.get("fit"), cfg.get("dx", 0))
    archive = zipfile.ZipFile(NATIVE / "plugin" / f"{app}_ALL_Images.zip")
    pictures = {int(n.split(".")[0]): Image.open(io.BytesIO(archive.read(n))).convert("RGBA")
                for n in archive.namelist() if n.split(".")[0].isdigit()}
    background = cfg["background"]
    split = cfg.get("split")
    if split:   # one still picture under the model + each frame as only what differs from it
        frames = [pictures[i] for i in split["frames"]]
        still = Image.new("RGBA", frames[0].size)
        sp, fp = still.load(), [f.load() for f in frames]
        for y in range(still.size[1]):
            for x in range(still.size[0]):
                counts = {}
                for f in fp:
                    counts[f[x, y]] = counts.get(f[x, y], 0) + 1
                sp[x, y] = max(counts, key=counts.get)
        for i, f in zip(split["frames"], frames):
            # what differs, widened by 2 px: each picture is scaled on its own, so the frame's soft edge must
            # fall where the frame and the still agree (else the still's dashes show through as faint ghosts)
            changed = Image.new("L", f.size, 0)
            cp, fp1 = changed.load(), f.load()
            for y in range(f.size[1]):
                for x in range(f.size[0]):
                    if fp1[x, y] != sp[x, y]:
                        cp[x, y] = 255
            changed = changed.filter(ImageFilter.MaxFilter(5))
            diff = Image.new("RGBA", f.size, (0, 0, 0, 0))
            diff.paste(f, (0, 0), changed)
            pictures[i] = diff
        pictures[split["still_image"]] = still
        at = next(k for k, c in enumerate(comps) if c[1] == split["model"])
        comps.insert(at, ("image", split["still_model"]) + comps[at][2:])
        defaults[split["still_model"]] = split["still_image"]

    slots, out_comps, sizes = {}, [], {}
    for kind, model, x, y, w, h in comps:
        slot = slots.setdefault(model, len(slots))
        assert slot < HEADER_SLOT, (app, "too many models")
        if kind == "image":
            bx = t.box(x, y, w, h)
            out_comps.append((slot,) + bx)
            sizes.setdefault((w, h), bx[2:])
    # Every picture shown at one of the page's image sizes (1x1 = nothing), scaled like its component.
    images = {}
    for image_id, data in pictures.items():
        if image_id == plain_page.IMAGE_ID:   # the plain iDrive page itself: never in full-screen
            continue
        pic = data
        if pic.size == (1, 1):
            images[image_id] = None
        elif pic.size in sizes:
            target = sizes[pic.size]
            images[image_id] = pic if target == pic.size else pic.resize(target, Image.LANCZOS)
    header = fs_header.header_for(app, cfg["name"])
    out_comps.append((HEADER_SLOT, 0, 0, fs_header.W, fs_header.BAND))
    image_defaults = {slots[m]: defaults[m] for m in slots if m in defaults}
    image_defaults[HEADER_SLOT] = fs_header.IMAGE_ID
    images[fs_header.IMAGE_ID] = header

    # Labels and their fonts.
    styles, texts = {}, []
    alert = cfg.get("alert")
    for kind, model, x, y, w, h in comps:
        if kind != "label" or model not in cfg["labels"]:
            continue
        size, bold, colour, anchor, align, alert_colour = cfg["labels"][model]
        scaled = max(8, round(size * t.s))
        font = styles.setdefault((scaled, bold, colour, anchor), len(styles) + 1)
        alert_font = styles.setdefault((scaled, bold, alert_colour, anchor), len(styles) + 1) if alert_colour else font
        if model in cfg.get("label_box", {}):   # placed on the full screen directly (not from the page)
            bx = cfg["label_box"][model]
            ref = bx[1] + bx[3] / 2 if anchor == "lm" else bx[1] + (bx[3] - size) / 2 - 2
            scaled = size
            font = styles.setdefault((scaled, bold, colour, anchor), len(styles) + 1)
            alert_font = font
            texts.append((slots[model], bx[0], round(ref), bx[2], font, alert_font, align, 0, 0))
            continue
        ref_y = y + (h - size) / 2 - 2 if anchor == "la" else y + h / 2
        bx = t.box(x, y, w, h)
        texts.append((slots[model], bx[0], round(t.y(ref_y)), bx[2], font, alert_font, align,
                      slots[alert[0]] if alert_colour and alert else 0, alert[1] if alert_colour and alert else 0))

    out = [MAGIC, 2, 0xFF000000 | background, len(out_comps), len(image_defaults), 0]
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
        glyphs = font_glyphs(size, bold, colour, anchor)
        out += [font_id, len(glyphs)]
        for code, advance, cell, px, py in glyphs:
            ox, oy, cw, ch, words = make_screen_pack.runs(cell)
            out += [code, advance, (ox - px) & 0xFFFFFFFF, (oy - py) & 0xFFFFFFFF, cw, ch] + words
    path = NATIVE / "plugin" / f"{app}_screen.pak"
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))

    models = sorted({*slots, *cfg.get("more", ())})
    header_path = NATIVE / "src" / f"dash_models_{app}.h"
    header_path.write_text(
        f"/* Generated by tools/make_dash_pack.py {app}: the main page's models, which the plugin sends to the\n"
        f" * full-screen program (src/dash_screen.c) instead of writing them to the iDrive page. */\n"
        f"static const unsigned kDashModels[] = {{{', '.join(str(m) for m in models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n", encoding="utf-8")
    return path, kept, len(out_comps), len(texts), len(styles)


def plain(app):
    """Page 100 -> the plain page, and its picture into the images zip."""
    cfg = APPS[app]
    plain_page.write_plugin_xml(app)
    path = NATIVE / "plugin" / f"{app}_ALL_Images.zip"
    name = f"{plain_page.IMAGE_ID}.png"
    buf = io.BytesIO()
    bg = cfg["background"] if cfg["background"] is not None else 0x08090B
    plain_page.picture(app, cfg["name"], bg).convert("RGB").save(buf, "PNG", optimize=True)
    with zipfile.ZipFile(path) as old:
        entries = [(i, old.read(i.filename)) for i in old.infolist() if i.filename != name]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, data)
        new.writestr(zipfile.ZipInfo(name), buf.getvalue(), zipfile.ZIP_DEFLATED)


if __name__ == "__main__":
    app = sys.argv[1]
    result = build(app)
    plain(app)
    pack, count, ncomp, nlabels, nfonts = result
    print(f"{pack.name}: {count} pictures, {ncomp} components, {nlabels} labels, {nfonts} fonts, "
          f"{pack.stat().st_size // 1024} KB")
