"""Design previews (2026-12-07, not built): MTools accent colour pages in the approved MTools full-screen style
(tools/preview_fs_four.py helpers). Design: MTOOLS_ACCENT_COLOUR_DESIGN_2026-12-07.md 0.10-0.12.

  MTools_accent_1_main.png     main page with the new "Accent colour" tile
  MTools_accent_2_colours.png  Factory orange + 22 named colours + Custom (one press sets it and restarts iDrive)
  MTools_accent_3_custom.png   36 hues x 5 strengths, a preview, and "Set this colour"
  MTools_accent_4_working.png  what shows while it is being set, just before the automatic restart

Usage: python tools/preview_mtools_accent.py <out dir>"""
import colorsys
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import preview_fs_four as P  # noqa: E402  (its OUT is argv[1])

W, H, DIM, TEXT = P.W, P.H, P.DIM, P.TEXT

NAMED = [("Factory\norange", "FF5500"), ("Red", "FF0000"), ("Scarlet", "FF2000"), ("Amber", "FFBF00"),
         ("Gold", "FFD700"), ("Yellow", "FFFF00"), ("Lime", "80FF00"), ("Green", "00C000"),
         ("Emerald", "00C878"), ("Teal", "00B4B4"), ("Cyan", "00FFFF"), ("Sky blue", "0099FF"),
         ("Blue", "0066FF"), ("Royal blue", "0040FF"), ("Indigo", "4000FF"), ("Purple", "8000FF"),
         ("Violet", "A000FF"), ("Magenta", "FF00FF"), ("Pink", "FF80FF"), ("Rose", "FF3070"),
         ("White", "FFFFFF"), ("Silver", "C0C8D0"), ("Ice white", "E0F0FF"), ("Custom...", None)]
CLOSE = {"00C878", "FF3070"}   # outline is a close match (design 0.11)


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def accent_bar(im, box, colour):
    """A small iDrive-style highlight bar in that colour: dark-to-bright fill, bright left edge, thin outline."""
    x0, y0, x1, y1 = box
    hh, s, v = colorsys.rgb_to_hsv(*(c / 255 for c in colour))
    bar = Image.new("RGBA", (x1 - x0, y1 - y0))
    d = ImageDraw.Draw(bar)
    for y in range(y1 - y0):
        k = 1 - abs(y / max(1, y1 - y0 - 1) - 0.45) * 1.3
        c = colorsys.hsv_to_rgb(hh, s, v * (0.35 + 0.45 * max(0, k)))
        d.line([(0, y), (x1 - x0, y)], fill=tuple(int(a * 255) for a in c) + (255,))
    im.alpha_composite(bar, (x0, y0))
    dd = ImageDraw.Draw(im)
    dd.rectangle([x0, y0, x1 - 1, y1 - 1], outline=colour, width=1)
    dd.rectangle([x0, y0, x0 + 3, y1 - 1], fill=tuple(min(255, int(c * 1.0 + 60)) for c in colour))


def swatch_tile(im, box, name, colour, active=False, ring=False):
    x0, y0, x1, y1 = box
    P.tile(im, box, "", ring=ring)
    d = ImageDraw.Draw(im)
    if colour:
        accent_bar(im, (x0 + 10, y0 + 10, x1 - 10, y0 + 40), colour)
    else:   # Custom: a hue strip
        for i in range(x1 - x0 - 20):
            c = colorsys.hsv_to_rgb(i / (x1 - x0 - 20), 1, 1)
            d.line([(x0 + 10 + i, y0 + 10), (x0 + 10 + i, y0 + 39)], fill=tuple(int(a * 255) for a in c))
    lines = name.split("\n")
    ty = y0 + 66 if len(lines) == 1 else y0 + 58
    for i, line in enumerate(lines):
        d.text(((x0 + x1) / 2, ty + i * 19), line, font=P.font(17, True), fill=TEXT, anchor="mm")
    if active:
        d.rounded_rectangle(box, 12, outline=colour or P.ORANGE, width=2)
        d.ellipse([x1 - 28, y1 - 28, x1 - 8, y1 - 8], fill=colour or P.ORANGE)
        ink = (0, 0, 0) if sum(colour or (0, 0, 0)) > 500 else (255, 255, 255)
        d.line([(x1 - 23, y1 - 18), (x1 - 19, y1 - 13), (x1 - 12, y1 - 23)], fill=ink, width=3)


def main_page():
    im = P.page("Tools")
    P.section(im, 70, 62, "Screen effects")
    w, gap = 270, 24
    for i, t in enumerate(["Snow", "Rain", "Meteor\nshower"]):
        P.tile(im, (70 + i * (w + gap), 90, 70 + i * (w + gap) + w, 250), t, "Off", title_size=30)
    P.section(im, 70, 282, "Car")
    for i, (t, s) in enumerate([("Car picture", "install from USB / restore"), ("Restart iDrive", "asks first"),
                                ("Accent colour", "")]):
        P.tile(im, (70 + i * (w + gap), 310, 70 + i * (w + gap) + w, 430), "" if i == 2 else t, s or None, ring=i == 2,
               title_size=26)
    # the current colour shown on the Accent colour tile
    x0 = 70 + 2 * (w + gap)
    P.label(im, (x0 + 135, 345), "Accent colour", 26, TEXT, True, "mm")
    accent_bar(im, (x0 + 70, 372, x0 + 200, 392), rgb("0066FF"))
    P.label(im, (x0 + 135, 408), "Blue", 17, DIM, anchor="mm")
    P.label(im, (970, 370), "One effect at a time:\nchoosing one switches\nthe other off.", 18, DIM)
    P.save(im, "MTools_accent_1_main.png")


def colours_page():
    im = P.page("Tools")
    P.label(im, (W - 24, 22), "ACCENT COLOUR", 18, DIM, anchor="rm")
    tw, th, gap = 134, 92, 14
    x0 = (W - (8 * tw + 7 * gap)) // 2
    for k, (name, hexc) in enumerate(NAMED):
        r, c = divmod(k, 8)
        box = (x0 + c * (tw + gap), 74 + r * (th + gap), x0 + c * (tw + gap) + tw, 74 + r * (th + gap) + th)
        swatch_tile(im, box, name, rgb(hexc) if hexc else None, active=hexc == "0066FF", ring=hexc == "0099FF")
        if hexc in CLOSE:
            P.label(im, ((box[0] + box[2]) / 2, box[3] - 12), "outline close", 12, DIM, anchor="mm")
    P.label(im, (x0, 412), "Press the knob on a colour: MTools sets it and restarts iDrive by itself.", 19, TEXT)
    P.label(im, (x0, 440), "Navigation, phone and music stop until iDrive is back. Our own apps change with it.", 18, DIM)
    P.save(im, "MTools_accent_2_colours.png")


def custom_page():
    im = P.page("Tools")
    P.label(im, (W - 24, 22), "CUSTOM COLOUR", 18, DIM, anchor="rm")
    P.section(im, 64, 62, "Colour")
    sel_hue, sel_str = 20, 3
    sw, gap = 30, 2
    for i in range(36):
        x = 64 + i * (sw + gap)
        c = tuple(int(a * 255) for a in colorsys.hsv_to_rgb(i / 36, 1, 1))
        ImageDraw.Draw(im).rounded_rectangle([x, 88, x + sw, 148], 5, fill=c)
        if i == sel_hue:
            ImageDraw.Draw(im).rounded_rectangle([x - 3, 85, x + sw + 3, 151], 7, outline=TEXT, width=3)
    P.section(im, 64, 172, "Strength")
    strengths = [("Pastel", 0.2), ("Light", 0.4), ("Soft", 0.6), ("Strong", 0.8), ("Full", 1.0)]
    for i, (n, s) in enumerate(strengths):
        box = (64 + i * 160, 198, 64 + i * 160 + 148, 258)
        P.tile(im, box, n, title_size=20, ring=i == sel_str)
        c = tuple(int(a * 255) for a in colorsys.hsv_to_rgb(sel_hue / 36, s, 1))
        ImageDraw.Draw(im).rounded_rectangle([box[0] + 10, box[3] - 12, box[2] - 10, box[3] - 6], 3, fill=c)
    chosen = tuple(int(a * 255) for a in colorsys.hsv_to_rgb(sel_hue / 36, strengths[sel_str][1], 1))
    P.section(im, 64, 282, "Preview")
    accent_bar(im, (64, 308, 520, 352), chosen)
    P.label(im, (84, 330), "ConnectedDrive Store", 24, TEXT, anchor="lm")
    P.label(im, (540, 330), "#%02X%02X%02X  - outline exact" % chosen, 18, DIM, anchor="lm")
    P.tile(im, (900, 290, 1216, 370), "Set this colour", "iDrive restarts", title_size=24)
    P.label(im, (64, 412), "Turn the knob along the colours and strengths, then choose Set this colour.", 19, TEXT)
    P.label(im, (64, 440), "Pinks/roses and green-to-cyan shades get a close-match outline; the fill and arrows are exact.", 18, DIM)
    P.save(im, "MTools_accent_3_custom.png")


def working_page():
    im = P.page("Tools")
    P.label(im, (W - 24, 22), "ACCENT COLOUR", 18, DIM, anchor="rm")
    accent_bar(im, (440, 150, 840, 200), rgb("0066FF"))
    P.label(im, (W // 2, 250), "Setting Blue...", 34, TEXT, True, "mm")
    P.label(im, (W // 2, 300), "iDrive restarts by itself in a few seconds.", 22, DIM, anchor="mm")
    P.label(im, (W // 2, 334), "If anything goes wrong, the factory colour is put back and iDrive is not restarted.", 18, DIM, anchor="mm")
    P.save(im, "MTools_accent_4_working.png")


if __name__ == "__main__":
    main_page()
    colours_page()
    custom_page()
    working_page()
