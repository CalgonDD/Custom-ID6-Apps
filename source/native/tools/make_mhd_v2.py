"""MHDLive's V2 look (2026-12-11).
The installer swaps these two files in for Classic's
when the user picks "V2" (install.go mhdliveLookFiles):

  plugin/mhdlive-v2/MHDLive.xml           page 100: Classic's plain page with the nine see-through knob buttons where
                                          the V2 buttons are, in on-screen order (Max Cooling OFF above ON)
  plugin/mhdlive-v2/MHDLive_screen.pak    the V2 pictures for src/mhd_screen.c, with src/mhd_view.h's numbers: one
                                          still picture (cards, illustrations, titles, top bar), per button k (knob
                                          order) its own ring 58140 + k and the button none / Active, the glyphs,
                                          and where the two text lines go (models 100-103). Version 2 (no sections
                                          after the images): how the plugin tells V2 from Classic.

With MHD Tuning's logo (native/private/, never published) the pack goes to native/private/plugin/mhdlive-v2/ with
"works with" + the logo top left and the BMW roundel unblurred; ID6_PUBLIC=1 writes the public one: "MHD LIVE".
Usage: python tools/make_mhd_v2.py   (run twice, with and without ID6_PUBLIC=1, as make_mhd_fullscreen.py)"""
import re
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import fs_tiles  # noqa: E402
import make_mhd_fullscreen as classic  # noqa: E402
import make_screen_pack  # noqa: E402
import plain_page  # noqa: E402
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)

NATIVE = Path(__file__).resolve().parents[1]
APP = "MHDLive"
W, H = 1280, 480
BG, CARD, EDGE, TEXT, DIM = (8, 9, 11), (23, 26, 31), (56, 63, 73), (236, 240, 244), (150, 158, 170)
ORANGE, TINT, BTN, LINE, RING = (242, 92, 25), (44, 25, 19), (30, 34, 40), (32, 36, 42), (96, 170, 236)
CW, CH, X0, Y0, GAP = 404, 412, 18, 62, 16
# src/mhd_view.h
RING_MODEL, TILE_MODEL, ADVANCE_MODEL, STILL_MODEL = 10, 20, 128, 125
TILE_NONE, TILE_ACTIVE, RING_ID, GLYPH, STILL = 58100, 58120, 58140, 58200, 58150
STATUS_TOP_MODEL, STATUS_CENTRE_MODEL, READ_TOP_MODEL, READ_RIGHT_MODEL = 100, 101, 102, 103
DEGREE = 127                      # the glyph slot "°" (0xB0) is drawn from
TEXT_TOP, TEXT_MID, STATUS_CENTRE, READ_RIGHT, TEXT_SIZE = 10, 26, 640, 1260, 18
RING_MARGIN = 24
# The user's map names (2026-12-27, src/mhd_view.h mv_names): 20 px bold letters, as the buttons' own words, drawn
# over a named map button from x NAME_X, the button's colour painted first from x 40 to NAME_RIGHT (the ACTIVE tag
# starts at 279). A letter's width is the "default" of name_advance_model(letter): models nothing else uses.
NAME_GLYPH, NAME_X, NAME_FILL, NAME_RIGHT, NAME_CELL, NAME_SIZE = 58400, 46, 40, 275, 32, 20
# (title, illustration, [(label, knob index k)]) - k as Classic: Map 1-4, OEM / Force Open / Force Closed, On, Off
COLUMNS = (("ENGINE MAPS", "engine", [("MAP 1", 0), ("MAP 2", 1), ("MAP 3", 2), ("MAP 4", 3)]),
           ("EXHAUST FLAP", "exhaust", [("OEM", 4), ("FORCE OPEN", 5), ("FORCE CLOSED", 6)]),
           ("MAX COOLING", "cooling", [("OFF", 8), ("ON", 7)]))


def private():
    return fs_header.has_logo(APP)


def font(size, bold=False):
    return fs_tiles.font(size, bold)


def buttons():
    """[(k, label, x, y, w, h)] in on-screen order (column by column, top to bottom)."""
    out = []
    for c, (_, _, opts) in enumerate(COLUMNS):
        x, y = X0 + c * (CW + GAP), Y0
        top, bottom, g = y + 206, y + CH - 14, 8
        bh = (bottom - top - g * (len(opts) - 1)) // len(opts)
        for i, (label, k) in enumerate(opts):
            out.append((k, label, x + 16, top + i * (bh + g), CW - 32, bh + 1))
    return out


def button(label, w, h, on):
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 10, fill=TINT if on else BTN, outline=ORANGE if on else EDGE,
                        width=2 if on else 1)
    cx, cy = 24, (h - 1) // 2
    d.ellipse([cx - 9, cy - 9, cx + 9, cy + 9], outline=ORANGE if on else DIM, width=2)
    if on:
        d.ellipse([cx - 5, cy - 5, cx + 5, cy + 5], fill=ORANGE)
        r = w - 15                                     # the "ACTIVE" tag (2026-12-11)
        d.rounded_rectangle([r - 78, cy - 13, r, cy + 13], 13, fill=ORANGE)
        d.text((r - 39, cy), "ACTIVE", font=font(14, True), fill=(255, 255, 255), anchor="mm")
    d.text((46, cy), label, font=font(20, True), fill=TEXT, anchor="lm")
    return img


def ring(w, h):
    """Classic's knob ring (glow + 4 px outline) around a w x h button, in a box RING_MARGIN bigger all round."""
    m = RING_MARGIN
    glow = Image.new("RGBA", (w + 2 * m, h + 2 * m), (0, 0, 0, 0))
    ImageDraw.Draw(glow).rounded_rectangle((m - 9, m - 9, m + w + 8, m + h + 8), 14, outline=RING + (200,), width=8)
    glow = glow.filter(ImageFilter.GaussianBlur(6))
    ImageDraw.Draw(glow).rounded_rectangle((m - 6, m - 6, m + w + 5, m + h + 5), 12, outline=RING + (255,), width=4)
    return glow


def logo():
    """MHD Tuning's logo, 34 px high, black made see-through (alpha = brightest channel, faint noise dropped)."""
    src = Image.open(fs_header.LOGOS[APP]).convert("RGB")
    src = src.resize((round(src.width * 34 / src.height), 34), Image.LANCZOS)
    px = []
    for r, g, b in src.getdata():
        a = max(r, g, b)
        px.append((0, 0, 0, 0) if a < 12 else (r * 255 // a, g * 255 // a, b * 255 // a, a))
    out = Image.new("RGBA", src.size)
    out.putdata(px)
    return out


def illustration(name):
    priv = NATIVE / "private" / "art" / "mhd_v2" / f"{name}.png"
    path = priv if private() and priv.is_file() else NATIVE / "art" / "mhd_v2" / f"{name}.png"
    return Image.open(path).convert("RGBA").resize((394, 164), Image.LANCZOS)


def still():
    """Everything that never changes: top bar, cards, titles, illustrations (on a see-through picture)."""
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.line([(0, 52), (W, 52)], fill=LINE)
    if private():
        d.text((20, 26), "works with", font=font(16), fill=DIM, anchor="lm")
        img.alpha_composite(logo(), (20 + int(d.textlength("works with", font=font(16))) + 12, 9))
    else:
        d.text((20, 26), "MHD LIVE", font=font(20, True), fill=TEXT, anchor="lm")
    for c, (title, pic, _) in enumerate(COLUMNS):
        x, y = X0 + c * (CW + GAP), Y0
        d.rounded_rectangle([x, y, x + CW - 1, y + CH - 1], 14, fill=CARD, outline=EDGE)
        d.text((x + 20, y + 24), title, font=font(20, True), fill=TEXT, anchor="lm")
        img.alpha_composite(illustration(pic), (x + 5, y + 38))
    return img


def glyphs():
    """{slot: (advance, cell)}: 32 px cells whose top is TEXT_TOP, text centred on y TEXT_MID; slot DEGREE is "°"."""
    f = font(TEXT_SIZE, True)
    ascent, descent = f.getmetrics()
    baseline = TEXT_MID - TEXT_TOP + (ascent - descent) / 2 + 1
    out = {}
    for c in list(range(32, 127)) + [DEGREE]:
        ch = "\u00b0" if c == DEGREE else chr(c)
        advance = round(f.getlength(ch))
        cell = Image.new("RGBA", (advance + 8, 32), (0, 0, 0, 0))
        ImageDraw.Draw(cell).text((0, baseline), ch, font=f, fill=TEXT + (255,), anchor="ls")
        out[c] = (advance, cell)
    return out


def name_advance_model(c):
    return 29 + c - 32 if c - 32 < 71 else 224 + c - 32 - 71   # 29-99 and 224-247


def name_glyphs():
    """{letter: (advance, cell)}: NAME_CELL px cells, the letters centred on the cell's middle as PIL's "lm"."""
    f = font(NAME_SIZE, True)
    ascent, descent = f.getmetrics()
    out = {}
    for c in range(32, 127):
        advance = round(f.getlength(chr(c)))
        cell = Image.new("RGBA", (advance + 8, NAME_CELL), (0, 0, 0, 0))
        ImageDraw.Draw(cell).text((0, NAME_CELL // 2 + (ascent - descent) / 2), chr(c), font=f, fill=TEXT + (255,), anchor="ls")
        out[c] = (advance, cell)
    return out


def name_reference(img, name, x, y, h):
    """A map button at (x, y) under the user's name, as the program draws it: its own colour over the old word, then
    the name letter by letter."""
    fill = img.getpixel((x + 38, y + h // 2))
    ImageDraw.Draw(img).rectangle([x + NAME_FILL, y + 3, x + NAME_RIGHT - 1, y + h - 4], fill=fill)
    g = name_glyphs()
    at = x + NAME_X
    for ch in name:
        advance, cell = g[ord(ch)]
        if at + advance > x + NAME_RIGHT:
            break
        img.alpha_composite(cell, (at, y + (h - 1) // 2 - NAME_CELL // 2))
        at += advance


def slot(ch):
    return DEGREE if ch == "\u00b0" else ord(ch) if 32 <= ord(ch) <= 126 else ord("?")


def text_reference(img, text, x, right=False):
    """Draws a line glyph by glyph as the program does: centred on x, or ending at x."""
    g = glyphs()
    width = sum(g[slot(c)][0] for c in text)
    x = max(0, x - width if right else x - width // 2)
    for c in text:
        cell = g[slot(c)]
        if x + cell[1].width <= img.width:
            img.alpha_composite(cell[1], (x, TEXT_TOP))
        x += cell[0]
    return img


def frame(focus, active, status, readings="", names=()):
    """The whole page as the program should draw it: focus = knob index or None, active = set of knob indexes,
    names = the user's names for Map 1-4 ("" = the button's own word)."""
    img = Image.new("RGBA", (W, H), BG + (255,))
    img.alpha_composite(still())
    for k, label, x, y, w, h in buttons():      # the ring under every button, as Classic
        if k == focus:
            img.alpha_composite(ring(w, h), (x - RING_MARGIN, y - RING_MARGIN))
    for k, label, x, y, w, h in buttons():
        img.alpha_composite(button(label, w, h, k in active), (x, y))
        if k < len(names) and names[k]:
            name_reference(img, names[k], x, y, h)
    text_reference(img, status, STATUS_CENTRE)
    text_reference(img, readings, READ_RIGHT, right=True)
    return img.convert("RGB")


def build_pack(path):
    comps, defaults, images = [], {}, {}
    comps.append((STILL_MODEL, 0, 0, W, H))
    defaults[STILL_MODEL] = STILL
    images[STILL] = still()
    for k, label, x, y, w, h in sorted(buttons()):   # every ring first: drawn under all the buttons
        comps.append((RING_MODEL + k, x - RING_MARGIN, y - RING_MARGIN, w + 2 * RING_MARGIN, h + 2 * RING_MARGIN))
        defaults[RING_MODEL + k] = 0
        images[RING_ID + k] = ring(w, h)
    for k, label, x, y, w, h in sorted(buttons()):
        comps.append((TILE_MODEL + k, x, y, w, h))
        defaults[TILE_MODEL + k] = TILE_NONE + k
        images[TILE_NONE + k] = button(label, w, h, False)
        images[TILE_ACTIVE + k] = button(label, w, h, True)
    for c, (advance, cell) in glyphs().items():
        defaults[ADVANCE_MODEL + c - 32] = advance
        images[GLYPH + c] = cell
    for c, (advance, cell) in name_glyphs().items():
        assert name_advance_model(c) not in defaults
        defaults[name_advance_model(c)] = advance
        images[NAME_GLYPH + c] = cell
    defaults.update({STATUS_TOP_MODEL: TEXT_TOP, STATUS_CENTRE_MODEL: STATUS_CENTRE, READ_TOP_MODEL: TEXT_TOP,
                     READ_RIGHT_MODEL: READ_RIGHT})
    assert max(defaults) < 256
    out = [make_screen_pack.MAGIC, 2, 0xFF000000 | (BG[0] << 16 | BG[1] << 8 | BG[2]), len(comps), len(defaults),
           len(images)]
    for model, x, y, w, h in comps:
        out += [model, x & 0xFFFFFFFF, y & 0xFFFFFFFF, w, h]
    for m in sorted(defaults):
        out += [m, defaults[m]]
    for image_id in sorted(images):
        ox, oy, cw, ch, words = make_screen_pack.runs(images[image_id])
        out += [image_id, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch] + words
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))
    return len(images), len(comps)


def xml_text(text):
    """Page 100 as Classic's plain page with the nine knob buttons where the V2 buttons are, in on-screen order."""
    text = plain_page.plain_text(text)
    start = text.index('<hmiState id="100"')
    end = text.index("</hmiState>", start)
    page = text[start:end]
    m = re.search(r'\n( *)</components>', page)
    ind = m.group(1) + "  "
    out = ""
    for k, _, x, y, w, h in buttons():
        a = classic.ACTIONS[k]
        out += (f"\n{ind}<button id=\"{classic.BUTTON_ID + k}\" action=\"{a}\" selectAction=\"{a + 400}\" imageModel=\"62\">"
                f"\n{ind}  <properties>\n{ind}    <property id=\"20\" value=\"{x}\" />"
                f"\n{ind}    <property id=\"21\" value=\"{y}\" />\n{ind}    <property id=\"9\" value=\"{w}\" />"
                f"\n{ind}    <property id=\"10\" value=\"{h}\" />\n{ind}  </properties>\n{ind}</button>")
    page = page[:m.start()] + out + page[m.start():]
    # No options menu: the nine controls are all on this page, and MHD Maps / Cooling from it left the page without
    # its V2 drawing (GitHub issue 19).
    page = re.sub(r"(<optionComponents>).*?(\n *</optionComponents>)", r"\1\2", page, flags=re.S)
    return text[:start] + page + text[end:]


def write_xml(path):
    raw = plain_page.design_xml(APP).read_bytes()
    crlf = b"\r\n" in raw
    text = xml_text(raw.decode("utf-8").replace("\r\n", "\n"))
    if crlf:
        text = text.replace("\n", "\r\n")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode("utf-8"))


def pack_path():
    return (NATIVE / "private" / "plugin" if private() else NATIVE / "plugin") / "mhdlive-v2" / f"{APP}_screen.pak"


if __name__ == "__main__":
    pack = pack_path()
    count, ncomp = build_pack(pack)
    write_xml(NATIVE / "plugin" / "mhdlive-v2" / f"{APP}.xml")
    print(f"{pack}: {count} pictures, {ncomp} components, {pack.stat().st_size // 1024} KB")
