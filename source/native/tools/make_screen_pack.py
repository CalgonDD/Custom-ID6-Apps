"""Build an app's full-screen picture pack (src/screen_pack.h) from its iDrive page: plugin/<App>.xml page 100
(image components in drawing order, model defaults) and plugin/<App>_ALL_Images.zip (every picture). The full-screen
program then draws exactly the page the iDrive shows (2026-11-26, MShift first).

Pictures are premultiplied and stored as runs that skip fully transparent pixels, so the pack stays a few MB.
Every picture must be the size of the components that show it (or 1x1 = nothing); anything else stops the build.

Full-screen-only pictures (the header, tools/fs_header.py) come in through build(extras=...): each is one more
component drawn last, whose model shows its own picture by default. More full-screen-only pictures for those models
(or for page models: MShift's gear readout and SHIFT strip, 2026-11-29) come in through build(pictures=...): they
are only in the pack, never in the iDrive image zip.

Usage: python tools/make_screen_pack.py <App> <background RRGGBB>     e.g.  MShift 08090B"""
import io
import re
import struct
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image

import plain_page
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)

NATIVE = Path(__file__).resolve().parents[1]
MAGIC = 0x3150534D   # "MSP1"
SEEN = re.compile(b"[^\\0]+")   # a run of pixels that are not fully transparent, in the alpha bytes


def page_components(app):
    root = ET.parse(plain_page.layout_path(app)).getroot().find("pluginApp")   # the page as designed
    defaults = {int(m.get("id")): int(m.get("imageId")) for m in root.find("models") if m.tag == "imageIdModel"}
    page = next(s for s in root.find("hmiStates") if s.get("id") == "100")
    comps = []
    for c in page.find("components"):
        if c.tag != "image":
            continue
        p = {int(x.get("id")): int(x.get("value")) for x in c.iter("property") if x.get("value").lstrip("-").isdigit()}
        comps.append((int(c.get("model")), p.get(20, 0), p.get(21, 0), p.get(9, 0), p.get(10, 0)))
    return comps, defaults


def runs(img):
    """(ox, oy, cw, ch, words) for a premultiplied RGBA picture, cut to its non-transparent box."""
    img = img.convert("RGBA")
    box = img.getbbox()
    if not box:
        return 0, 0, 0, 0, []
    c = img.crop(box)
    w, h = c.size
    alpha = c.getchannel("A").tobytes()
    px = struct.unpack(f"<{w * h}I", c.convert("RGBa").tobytes("raw", "BGRa"))   # premultiplied, 0xAARRGGBB
    words = []
    for y in range(h):
        found = list(SEEN.finditer(alpha, y * w, (y + 1) * w))
        spans, x = [len(found)], y * w
        for m in found:
            spans += [m.start() - x, m.end() - m.start(), *px[m.start():m.end()]]
            x = m.end()
        words += spans
    return box[0], box[1], w, h, words


def build(app, background, extras=(), pictures=None, dx=0, replace=None, suffix=""):
    """replace: pictures drawn afresh in place of the zip's (same sizes); suffix: the pack's name ending, for a
    variant of the same page (MShift's rev ranges, tools/make_mshift_art.py)."""
    comps, defaults = page_components(app)
    comps = [(model, x + dx, y, w, h) for model, x, y, w, h in comps]   # the page moved sideways, extras stay
    for model, x, y, w, h, image_id, picture in extras:   # full-screen only: drawn last, always its own picture
        assert model not in defaults and image_id not in defaults.values(), (app, model, image_id)
        comps.append((model, x, y, w, h))
        defaults[model] = image_id
    sizes = {}
    for model, _, _, w, h in comps:
        sizes.setdefault(model, set()).add((w, h))
    archive = zipfile.ZipFile(NATIVE / "plugin" / f"{app}_ALL_Images.zip")
    images = {}
    box_of = {}
    for name in archive.namelist():
        image_id = int(name.split(".")[0])
        images[image_id] = Image.open(io.BytesIO(archive.read(name)))
    for image_id, picture in (replace or {}).items():
        assert images[image_id].size == picture.size, (app, image_id)
        images[image_id] = picture
    for _, _, _, _, _, image_id, picture in extras:
        assert image_id not in images, (app, image_id)
        images[image_id] = picture
    for image_id, picture in (pictures or {}).items():
        assert image_id not in images, (app, image_id)
        images[image_id] = picture
    # Which component size each picture is shown at: the defaults tell us directly; for the rest, every picture of
    # the zip must match the size of at least one component (1x1 pictures mean "nothing").
    all_sizes = {s for v in sizes.values() for s in v}
    for image_id, img in images.items():
        if img.size == (1, 1):
            box_of[image_id] = None
        elif img.size in all_sizes:
            box_of[image_id] = img.size
        else:
            box_of[image_id] = "unused"   # e.g. the iDrive list preview: not on page 100
    for model, image_id in defaults.items():
        if model in sizes and image_id in images and images[image_id].size != (1, 1):
            assert images[image_id].size in sizes[model], (app, model, image_id, images[image_id].size, sizes[model])
    out = [MAGIC, 1, 0xFF000000 | background, len(comps), 0, 0]
    for model, x, y, w, h in comps:
        out += [model, x & 0xFFFFFFFF, y & 0xFFFFFFFF, w, h]
    model_list = sorted(m for m in defaults if m < 256)
    out[4] = len(model_list)
    for m in model_list:
        out += [m, defaults[m]]
    kept = 0
    for image_id in sorted(images):
        if box_of[image_id] == "unused":
            continue
        ox, oy, cw, ch, words = runs(images[image_id]) if box_of[image_id] else (0, 0, 0, 0, [])
        out += [image_id, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch] + words
        kept += 1
    out[5] = kept
    path = NATIVE / "plugin" / f"{app}_screen{suffix}.pak"
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))
    return path, kept, len(comps)


if __name__ == "__main__":
    pack, count, ncomp = build(sys.argv[1], int(sys.argv[2], 16))
    print(f"{pack.name}: {count} pictures, {ncomp} components, {pack.stat().st_size // 1024} KB")
