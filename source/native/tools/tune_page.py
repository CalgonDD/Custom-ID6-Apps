"""The look of the two tune apps, BM3 and MGFlasher (owner-approved previews, 2026-12-09:
Previews/BM3_MGFlasher_2026-12-09/v3): each in the colours of the tune maker's own phone app, with OUR title
"Live Control" leading top left and the tune maker's logo apart, top right, as "works with" (bootmod3's brand rules;
owner: "whatever won't legally get us in trouble"). The logos are used as they are, only scaled.

  bootmod3: its published brand kit's white wordmark (art/brand/), public.
  MG Flasher: the owner's copy of its logo (native/private/art/mgflasher_logo.png), never published; without it, or
              with ID6_PUBLIC=1, the header says "works with MG Flasher" in text.

    THEME[kind]             colours ("bm3" or "mg")
    header(app)             the W x BAND header picture
    tile(kind, w, h, title, sub=None, on=False, grey=False, size=22)
    ring(kind, w, h)        the knob ring (RING_PAD bigger on every side, as tools/fs_tiles.py)
    card(draw, kind, box, name)   a card on a page background
"""
import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

import fs_tiles

NATIVE = Path(__file__).resolve().parents[1]
W, BAND = 1280, 44
RING_PAD = fs_tiles.RING_PAD
BM3_MARK = NATIVE / "art" / "brand" / "bootmod3-wordmark-white.png"
MG_LOGO = NATIVE / "private" / "art" / "mgflasher_logo.png"
APP_KIND = {"BM3": "bm3", "MGFlasher": "mg", "MHybrid": "hybrid", "MDrive": "hybrid", "MTyres": "hybrid", "MxDrive": "hybrid", "MDPF": "hybrid", "SaveDiag": "hybrid"}
TITLE = "Live Control"

THEME = {
    "mg": dict(bg=0x121213, card=(38, 38, 40), tile=(52, 52, 55), on=(214, 32, 38), on_text=(255, 255, 255),
               text=(240, 240, 240), dim=(150, 150, 155), ring=(255, 255, 255), off_text=(225, 225, 228),
               grey_text=(95, 95, 100)),
    "bm3": dict(bg=0x0B0B0B, card=(24, 24, 26), tile=(38, 38, 42), on=(253, 151, 0), on_text=(11, 11, 11),
                text=(245, 245, 247), dim=(150, 150, 156), ring=(253, 151, 0), off_text=(235, 235, 238),
                grey_text=(95, 95, 100)),
    # MHybrid (2026-12-10, owner-approved Previews/MHybrid_2026-12-10): MTemps' dark tiles, green on, blue ring.
    "hybrid": dict(bg=0x0B0E13, card=(28, 33, 41), tile=(40, 46, 56), on=(70, 200, 110), on_text=(11, 14, 19),
                   text=(236, 240, 244), dim=(150, 158, 170), ring=fs_tiles.RING, off_text=(236, 240, 244),
                   grey_text=(95, 95, 100), warn=(240, 170, 40), blue=(90, 160, 230),
                   off=(55, 62, 72), line=(45, 52, 62)),
}
# Text styles some kinds add to tools/tune_app.py's four: (size, bold, colour, anchor).
EXTRA_STYLES = {"hybrid": {"value": (40, True, THEME["hybrid"]["text"], "lm"),
                           "detail": (32, True, THEME["hybrid"]["text"], "lm"),
                           "green": (32, True, THEME["hybrid"]["on"], "lm"),
                           "unit": (20, False, THEME["hybrid"]["dim"], "lm"),
                           "warn": (18, False, THEME["hybrid"]["warn"], "lm"),
                           "button": (20, True, THEME["hybrid"]["text"], "lm")}}


def rgb(kind):
    v = THEME[kind]["bg"]
    return ((v >> 16) & 255, (v >> 8) & 255, v & 255)


def page(kind):
    """An empty page: the background colour."""
    return Image.new("RGBA", (W, 480), rgb(kind) + (255,))


def box(im, x, y, w, h):
    """A value's box on a page background (MHybrid)."""
    ImageDraw.Draw(im).rounded_rectangle([x, y, x + w - 1, y + h - 1], 10, fill=THEME["hybrid"]["card"], outline=(70, 78, 90))


def mg_logo_available():
    return MG_LOGO.is_file() and os.environ.get("ID6_PUBLIC") != "1"


def logo(path, height):
    im = Image.open(path).convert("RGBA")
    return im.resize((round(im.width * height / im.height), height), Image.LANCZOS)


def header(app):
    kind = APP_KIND[app]
    t = THEME[kind]
    im = Image.new("RGBA", (W, BAND), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if kind == "hybrid":   # no tune maker: just the app's name
        d.text((24, BAND // 2 + 4), {"SaveDiag": "Save Diagnostics"}.get(app, app), font=fs_tiles.font(30, True), fill=t["text"], anchor="lm")
        return im
    d.text((24, BAND // 2 + 4), TITLE, font=fs_tiles.font(30, True), fill=t["text"], anchor="lm")
    cy = BAND // 2 + 4
    if kind == "bm3":
        lg = logo(BM3_MARK, 20)
    elif mg_logo_available():
        lg = logo(MG_LOGO, 30)
    else:
        lg = None
    if lg is not None:
        x = W - 24 - lg.width
        im.alpha_composite(lg, (x, cy - lg.height // 2))
        d.text((x - 14, cy), "works with", font=fs_tiles.font(16), fill=t["dim"], anchor="rm")
    else:
        d.text((W - 24, cy), "works with MG Flasher", font=fs_tiles.font(18), fill=t["dim"], anchor="rm")
    return im


def tile(kind, w, h, title, sub=None, on=False, grey=False, size=22):
    t = THEME[kind]
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    lit = on and not grey
    d.rounded_rectangle([0, 0, w - 1, h - 1], 10, fill=t["on"] if lit else t["tile"])
    colour = t["on_text"] if lit else t["grey_text"] if grey else t["off_text"]
    cy = h / 2 - (9 if sub else 0)
    d.text((w / 2, cy), title, font=fs_tiles.font(size, True), fill=colour, anchor="mm")
    if sub:
        d.text((w / 2, cy + size / 2 + 10), sub, font=fs_tiles.font(14), fill=colour if lit or grey else t["dim"],
               anchor="mm")
    return im


def ring(kind, w, h):
    colour = THEME[kind]["ring"]
    WW, HH, p = w + 2 * RING_PAD, h + 2 * RING_PAD, RING_PAD
    glow = Image.new("RGBA", (WW, HH), (0, 0, 0, 0))
    ImageDraw.Draw(glow).rounded_rectangle([p - 4, p - 4, p + w + 3, p + h + 3], 13, outline=colour + (150,), width=6)
    out = glow.filter(ImageFilter.GaussianBlur(3))
    ImageDraw.Draw(out).rounded_rectangle([p - 4, p - 4, p + w + 3, p + h + 3], 13, outline=colour + (255,), width=3)
    return out


def card(d, kind, box, name):
    t = THEME[kind]
    d.rounded_rectangle(box, 14, fill=t["card"])
    d.text((box[0] + 18, box[1] + 20), name, font=fs_tiles.font(20, True), fill=t["text"], anchor="lm")
    return d.textlength(name, font=fs_tiles.font(20, True))   # the card's note (a text model) goes after the name


def footer(d, kind, maker):
    d.text((W // 2, 466), f"Unofficial iDrive app, not made or supported by {maker}.  Untested on a car: please "
           "send Diagnostics.", font=fs_tiles.font(14), fill=THEME[kind]["dim"], anchor="mm")
