"""Full-screen MHDLive (2026-11-27, owner approved FULLSCREEN_MHD_DESIGN_2026-11-26.md; previews drawn by
tools/preview_fs_mhd.py). Writes:

  plugin/MHDLive.xml               page 100 becomes the plain page: one picture (tools/plain_page.py: background +
                                   MHD Tuning logo) and nine see-through buttons exactly where the full-screen tiles
                                   are, in knob order (Map 1-4, Exhaust OEM / Force Open / Force Closed, Max Cooling
                                   On / Off), each with its old action (the press) and selectAction = action + 400
                                   (the knob moved onto it). OPTION's Maps and Cooling pages are untouched. The full
                                   page as it was is kept in tools/layouts/MHDLive.xml (never installed).
  plugin/MHDLive_ALL_Images.zip    + the plain picture (55998)
  plugin/MHDLive_screen.pak        the full-screen pictures for src/mhd_screen.c, in src/screen_pack.h's format, with
                                   the numbers of src/mhd_view.h: header, captions, per tile the knob ring (under) and
                                   the tile (none / Active), and the status line's glyphs (58200 + character; each
                                   advance is the default of model 128 + character - 32).

Usage: python tools/make_mhd_fullscreen.py"""
import io
import re
import struct
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import make_screen_pack  # noqa: E402
import plain_page  # noqa: E402
from png_small import check_size, small_png  # noqa: E402
import preview_fs_mhd as design  # noqa: E402
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)

NATIVE = Path(__file__).resolve().parents[1]
APP = "MHDLive"
BACKGROUND = 0x08090B
# src/mhd_view.h
RING_MODEL, TILE_MODEL, ADVANCE_MODEL = 10, 20, 128
TILE_NONE, TILE_ACTIVE, RING, GLYPH = 58100, 58120, 58140, 58200
CAPTIONS, CAPTION_MODEL = 58150, 125
TEXT_TOP, TEXT_CENTRE = 438, 640
RING_MARGIN = 24                  # the glow's blur reaches this far outside the tile
TEXT_SIZE = 22                    # as the preview's status line
# Knob order of the nine tiles: (action, label) - the press actions the app always had.
ACTIONS = (21, 22, 23, 24, 31, 32, 33, 34, 35)
BUTTON_ID = 181                   # 181-189: not used by any other page of MHDLive


def tiles():
    """[(x, y, none picture, active picture)] in knob order, exactly as the approved preview."""
    out = []
    placed, _ = design.layout()
    for (label, none_id, first_id, slot), x, y in placed:
        out.append((x, y, design.tile(none_id, slot), design.tile(first_id + slot, slot)))
    return out


def ring_picture():
    """The knob ring as the preview draws it (glow, then the 4 px outline), in a box RING_MARGIN around the tile."""
    t, m = design.TILE, RING_MARGIN
    size = t + 2 * m
    glow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(glow).rounded_rectangle((m - 9, m - 9, m + t + 8, m + t + 8), 16, outline=design.RING + (200,), width=8)
    glow = glow.filter(ImageFilter.GaussianBlur(6))
    ImageDraw.Draw(glow).rounded_rectangle((m - 6, m - 6, m + t + 5, m + t + 5), 14, outline=design.RING + (255,), width=4)
    return glow


def captions_picture():
    img = Image.new("RGBA", (design.W, design.H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    small = ImageFont.truetype(design.FONT, 15)
    _, caps = design.layout()
    for text, x, y in caps:
        d.text((x + 2, y), text, font=small, fill=design.DIM + (255,))
    return img


def text_font():
    return ImageFont.truetype(design.FONT, TEXT_SIZE)


def glyphs():
    """{character code: (advance, picture)}: each picture is a cell whose top is the status line's top, with the
    baseline where the preview's centred line ("mm" at y 452) puts it."""
    font = text_font()
    ascent, descent = font.getmetrics()
    baseline = 452 - TEXT_TOP + (ascent - descent) / 2 + 1   # + 1: measured against the preview (PIL's "mm")
    out = {}
    for c in range(32, 127):
        ch = chr(c)
        advance = round(font.getlength(ch))
        cell = Image.new("RGBA", (advance + 8, 32), (0, 0, 0, 0))
        ImageDraw.Draw(cell).text((0, baseline), ch, font=font, fill=design.TEXT + (255,), anchor="ls")
        out[c] = (advance, cell)
    return out


def text_reference(img, text):
    """Draws the status line the way the program does (glyph by glyph, centred), for tests and previews."""
    g = glyphs()
    width = sum(g[ord(c) if 32 <= ord(c) <= 126 else 63][0] for c in text)
    x = max(0, TEXT_CENTRE - width // 2)
    for c in text:
        code = ord(c) if 32 <= ord(c) <= 126 else 63
        img.alpha_composite(g[code][1], (x, TEXT_TOP)) if x + g[code][1].width <= img.width else None
        x += g[code][0]
    return img


def build_pack():
    comps, defaults, images = [], {}, {}
    comps.append((127, 0, 0, fs_header.W, fs_header.BAND))
    defaults[127] = fs_header.IMAGE_ID
    images[fs_header.IMAGE_ID] = fs_header.header_for(APP, None)
    comps.append((CAPTION_MODEL, 0, 0, design.W, design.H))
    defaults[CAPTION_MODEL] = CAPTIONS
    images[CAPTIONS] = captions_picture()
    images[RING] = ring_picture()
    for k, (x, y, none, active) in enumerate(tiles()):
        comps.append((RING_MODEL + k, x - RING_MARGIN, y - RING_MARGIN, design.TILE + 2 * RING_MARGIN,
                      design.TILE + 2 * RING_MARGIN))
        defaults[RING_MODEL + k] = 0
        comps.append((TILE_MODEL + k, x, y, design.TILE, design.TILE))
        defaults[TILE_MODEL + k] = TILE_NONE + k
        images[TILE_NONE + k] = none
        images[TILE_ACTIVE + k] = active
    for c, (advance, cell) in glyphs().items():
        defaults[ADVANCE_MODEL + c - 32] = advance
        images[GLYPH + c] = cell
    assert max(defaults) < 256
    out = [make_screen_pack.MAGIC, 1, 0xFF000000 | BACKGROUND, len(comps), len(defaults), len(images)]
    for model, x, y, w, h in comps:
        out += [model, x & 0xFFFFFFFF, y & 0xFFFFFFFF, w, h]
    for m in sorted(defaults):
        out += [m, defaults[m]]
    for image_id in sorted(images):
        ox, oy, cw, ch, words = make_screen_pack.runs(images[image_id])
        out += [image_id, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch] + words
    # With MHD Tuning's logo (native/private/, not published) the pack goes to native/private/plugin/ and
    # tools/stage_payload.py takes it from there; the public pack in the repo has the plain header (ID6_PUBLIC=1).
    path = (NATIVE / "private" / "plugin" if fs_header.has_logo(APP) else NATIVE / "plugin") / f"{APP}_screen.pak"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))
    return path, len(images), len(comps)


def plain_xml_text(text):
    """Page 100 as the plain picture plus the nine knob buttons where the full-screen tiles are."""
    text = plain_page.plain_text(text)
    start = text.index('<hmiState id="100"')
    end = text.index("</hmiState>", start)
    page = text[start:end]
    m = re.search(r'\n( *)</components>', page)
    ind = m.group(1) + "  "
    buttons = ""
    placed, _ = design.layout()
    for k, (_, x, y) in enumerate(placed):
        a = ACTIONS[k]
        buttons += (f"\n{ind}<button id=\"{BUTTON_ID + k}\" action=\"{a}\" selectAction=\"{a + 400}\" imageModel=\"62\">"
                    f"\n{ind}  <properties>\n{ind}    <property id=\"20\" value=\"{x}\" />"
                    f"\n{ind}    <property id=\"21\" value=\"{y}\" />\n{ind}    <property id=\"9\" value=\"{design.TILE}\" />"
                    f"\n{ind}    <property id=\"10\" value=\"{design.TILE}\" />\n{ind}  </properties>\n{ind}</button>")
    page = page[:m.start()] + buttons + page[m.start():]
    return text[:start] + page + text[end:]


def write_plugin_xml():
    raw = plain_page.design_xml(APP).read_bytes()      # the full page as it was (kept in tools/layouts)
    crlf = b"\r\n" in raw
    text = plain_xml_text(raw.decode("utf-8").replace("\r\n", "\n"))
    if crlf:
        text = text.replace("\n", "\r\n")
    (NATIVE / "plugin" / f"{APP}.xml").write_bytes(text.encode("utf-8"))


EXHAUST_STRIPS = ("56007.png", "56008.png", "56009.png", "56010.png")


def add_plain_picture():
    path = NATIVE / "plugin" / f"{APP}_ALL_Images.zip"
    name = f"{plain_page.IMAGE_ID}.png"
    buf = io.BytesIO()
    plain_page.picture(APP, None, BACKGROUND).convert("RGB").save(buf, "PNG", optimize=True)
    with zipfile.ZipFile(design.ZIP.filename) as old:
        entries = [(i, old.read(i.filename)) for i in old.infolist() if i.filename != name]
    # No iDrive page shows the exhaust strips any more: smaller, so the zip still fits after an accent colour.
    entries = [(i, small_png(Image.open(io.BytesIO(d))) if i.filename in EXHAUST_STRIPS else d) for i, d in entries]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, data)
        new.writestr(zipfile.ZipInfo(name), buf.getvalue(), zipfile.ZIP_DEFLATED)
    check_size(path)


if __name__ == "__main__":
    pack, count, ncomp = build_pack()
    design.ZIP.close()            # the tiles are read; the zip is rewritten next
    write_plugin_xml()
    add_plain_picture()
    print(f"{pack.name}: {count} pictures, {ncomp} components, {pack.stat().st_size // 1024} KB")
