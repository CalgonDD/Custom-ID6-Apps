"""The MTools accent colour pages (owner-approved 2026-12-07: Previews/MTools_Accent_2026-12-07, tools/preview_mtools_accent.py;
design MTOOLS_ACCENT_COLOUR_DESIGN_2026-12-07.md 0.10-0.12), for tools/make_mtools_fullscreen.py.

  place 10       the main page's "Accent colour" tile (current colour bar and name under the title)
  places 11-34   the colours page: Factory colour, 22 named colours, Custom...
  places 35-70   the custom page's 36 hues; 71-75 its 5 strengths; 76 "Set this colour"

The colour list (index): 0 Factory colour (= --restore), 1-22 the named colours, 23 + hue * 5 + strength the custom
ones (HSV(hue / 36, strength, 1)). Every colour's bars are pictures in the pack; a bar is cut into equal pieces that
share one model, so a colour costs a few small pictures instead of a whole bar (src/screen_pack.h draws every
component with its model's picture)."""
import colorsys
import math

from PIL import Image, ImageDraw

import fs_tiles

W, H = 1280, 480
TEXT, DIM = fs_tiles.TEXT, fs_tiles.DIM

NAMED = [("Factory colour", "FF5500"), ("Red", "FF0000"), ("Scarlet", "FF2000"), ("Amber", "FFBF00"),
         ("Gold", "FFD700"), ("Yellow", "FFFF00"), ("Lime", "80FF00"), ("Green", "00C000"),
         ("Emerald", "00C878"), ("Teal", "00B4B4"), ("Cyan", "00FFFF"), ("Sky blue", "0099FF"),
         ("Blue", "0066FF"), ("Royal blue", "0040FF"), ("Indigo", "4000FF"), ("Purple", "8000FF"),
         ("Violet", "A000FF"), ("Magenta", "FF00FF"), ("Pink", "FF80FF"), ("Rose", "FF3070"),
         ("White", "FFFFFF"), ("Silver", "C0C8D0"), ("Ice white", "E0F0FF")]
STRENGTHS = [("Pastel", 0.2), ("Light", 0.4), ("Soft", 0.6), ("Strong", 0.8), ("Full", 1.0)]
HUES = 36
CUSTOM0 = len(NAMED)                     # 23
NCOLOURS = CUSTOM0 + HUES * len(STRENGTHS)   # 203


def custom_hex(hue, strength):
    r, g, b = colorsys.hsv_to_rgb(hue / HUES, STRENGTHS[strength][1], 1.0)
    return "%02X%02X%02X" % tuple(int(round(c * 255)) for c in (r, g, b))


def colours():
    """[(name, hex)] for every index."""
    out = list(NAMED)
    for h in range(HUES):
        for s in range(len(STRENGTHS)):
            x = custom_hex(h, s)
            out.append(("Custom #" + x, x))
    return out


def outline_exact(hexc):
    """src/accent_core.h acc_parse_target / acc_outline_exact (test G outline_plan): the outline matches the colour."""
    rgb = [int(hexc[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    mx = max(rgb) or 1.0
    r, g, b = (c / mx for c in rgb)
    rnd = lambda x: 1.0 if x >= 0.5 else 0.0  # noqa: E731
    free_g = abs(g - rnd(g)) >= abs(r - rnd(r))
    out = (rnd(r), g, rnd(b)) if free_g else (r, rnd(g), rnd(b))
    return max(abs(o - c) for o, c in zip(out, (r, g, b))) <= 0.06


def rgb(hexc):
    return tuple(int(hexc[i:i + 2], 16) for i in (0, 2, 4))


def bar(w, h, colour):
    """An iDrive-style highlight bar in that colour: dark-to-bright fill, bright left edge, thin top/bottom/left line
    (the right end has none, so the middle pieces are all the same)."""
    hh, s, v = colorsys.rgb_to_hsv(*(c / 255 for c in colour))
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        k = 1 - abs(y / max(1, h - 1) - 0.45) * 1.3
        c = colorsys.hsv_to_rgb(hh, s, v * (0.35 + 0.45 * max(0, k)))
        d.line([(0, y), (w, y)], fill=tuple(int(a * 255) for a in c) + (255,))
    d.line([(0, 0), (w, 0)], fill=colour + (255,))
    d.line([(0, h - 1), (w, h - 1)], fill=colour + (255,))
    d.rectangle([0, 0, 3, h - 1], fill=tuple(min(255, c + 60) for c in colour) + (255,))
    return im


def pieces(w, h, n, colour):
    """(first piece, middle piece) of a w x h bar cut into n equal pieces."""
    pw = w // n
    b = bar(pw * 2, h, colour)
    return b.crop((0, 0, pw, h)), b.crop((pw, 0, 2 * pw, h))


# ---- places ----
MAIN_TILE = (658, 310, 270, 120)                     # place 10
MAIN_BAR = (728, 372, 130, 20, 5)                    # x, y, w, h, pieces
TW, TH, TGAP = 134, 92, 14
TX0 = (W - (8 * TW + 7 * TGAP)) // 2
COLOUR_TILES = [(TX0 + (k % 8) * (TW + TGAP), 74 + (k // 8) * (TH + 14), TW, TH) for k in range(24)]   # 11-34
HUE_W, HUE_H = 31, 61
HUE_TILES = [(64 + i * 32, 88, HUE_W, HUE_H) for i in range(HUES)]                             # 35-70
STRENGTH_TILES = [(64 + i * 160, 198, 148, 60) for i in range(5)]                             # 71-75
SET_TILE = (900, 290, 316, 80)                                                                 # 76
PREVIEW_BAR = (64, 308, 456, 44, 12)
WORKING_BAR = (412, 150, 456, 44, 12)
PLACES = [MAIN_TILE] + COLOUR_TILES + HUE_TILES + STRENGTH_TILES + [SET_TILE]   # places 10..76
PLACE0 = 10

# ---- models ----
BG_MODELS = (653, 654, 655)          # colours, custom, working
TILE_MODEL, RING_MODEL = 680, 681    # place 10
MAIN_BAR_MODELS = (682, 683)
PREVIEW_BAR_MODELS = (684, 685)
WORKING_BAR_MODELS = (686, 687)
COLOUR_OVERLAY0 = 690                # 690-713 the active colour's frame and tick
COLOUR_RING0 = 780                   # 780-803 the knob ring (its own layer: the ring follows the accent colour)
HUE_OVERLAY0 = 720                   # 720-755
STRENGTH_BAR0, STRENGTH_OVERLAY0 = 760, 765
SET_RING = 770
TEXT_NAME, TEXT_PREVIEW_LABEL, TEXT_HEX, TEXT_WORK_TITLE, TEXT_WORK_MSG = 771, 772, 773, 774, 775

# ---- pictures ----
BG_IMAGES = (63010, 63011, 63012)
TILE_IMAGE = 63000
COLOUR_RING, HUE_SEL, HUE_RING, HUE_BOTH, STR_SEL, STR_RING, STR_BOTH, SET_RING_IMAGE = range(63002, 63010)
ACTIVE0 = 63100
MAIN_EDGE0, MAIN_BODY0, PREVIEW_EDGE0, PREVIEW_BODY0, STRENGTH_BAR_IMAGE0 = 64000, 64300, 64600, 64900, 65200
RING_270x120 = 55931                 # the main page's existing ring picture

NAME_STYLE = (17, False, DIM, "lm")
LABEL_STYLE = (24, False, TEXT, "lm")
HEX_STYLE = (18, False, DIM, "lm")
WORK_TITLE_STYLE = (34, True, TEXT, "lm")
WORK_MSG_STYLE = (22, False, DIM, "lm")


def font(size, bold=False):
    return fs_tiles.font(size, bold)


def colour_tile(w, h, name, colour):
    t = fs_tiles.tile(w, h, "")
    d = ImageDraw.Draw(t)
    if colour:
        t.alpha_composite(bar(w - 20, 30, colour), (10, 10))
    else:   # Custom...: a hue strip
        for i in range(w - 20):
            c = colorsys.hsv_to_rgb(i / (w - 20), 1, 1)
            d.line([(10 + i, 10), (10 + i, 39)], fill=tuple(int(a * 255) for a in c) + (255,))
    lines = name.split("\n")
    ty = 66 if len(lines) == 1 else 58
    for i, line in enumerate(lines):
        d.text((w / 2, ty + i * 19), line, font=font(17, True), fill=TEXT, anchor="mm")
    return t


def overlay(w, h, ring=False, active=None, selected=False):
    """What goes over a tile (drawn RING_PAD up and left of it): the knob ring, the active colour's frame and tick,
    and/or the white 'selected' frame."""
    p = fs_tiles.RING_PAD
    im = fs_tiles.ring(w, h) if ring else Image.new("RGBA", (w + 2 * p, h + 2 * p), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if active:
        d.rounded_rectangle([p, p, p + w - 1, p + h - 1], 12, outline=active, width=2)
        x1, y1 = p + w - 1, p + h - 1
        d.ellipse([x1 - 28, y1 - 28, x1 - 8, y1 - 8], fill=active)
        ink = (0, 0, 0) if sum(active) > 500 else (255, 255, 255)
        d.line([(x1 - 23, y1 - 18), (x1 - 19, y1 - 13), (x1 - 12, y1 - 23)], fill=ink, width=3)
    if selected:
        d.rounded_rectangle([p - 3, p - 3, p + w + 2, p + h + 2], 7, outline=TEXT, width=3)
    return im


def backgrounds():
    """The colours, custom and working pages' backgrounds (transparent; the pack's background colour shows through)."""
    out = []
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "ACCENT COLOUR", font=font(18), fill=DIM, anchor="rm")
    for k, (x, y, w, h) in enumerate(COLOUR_TILES):
        if k < len(NAMED):
            name, hexc = NAMED[k]
            im.alpha_composite(colour_tile(w, h, name.replace("Factory colour", "Factory\ncolour"), rgb(hexc)), (x, y))
            if not k:   # BMW's own colour: orange, and red in the BMW M theme (issue 111)
                im.alpha_composite(bar(w - 20, 30, rgb(NAMED[1][1])).crop(((w - 20) // 2, 0, w - 20, 30)), (x + w // 2, y + 10))
            if not outline_exact(hexc) and k:
                d.text((x + w / 2, y + h - 12), "outline close", font=font(12), fill=DIM, anchor="mm")
        else:
            im.alpha_composite(colour_tile(w, h, "Custom...", None), (x, y))
    d.text((TX0, 412), "Press the knob on a colour: it is set and iDrive restarts by itself.", font=font(19), fill=TEXT)
    d.text((TX0, 440), "Navigation, phone and music stop until iDrive is back. Our own apps change with it.",
           font=font(18), fill=DIM)
    out.append(im)

    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "CUSTOM COLOUR", font=font(18), fill=DIM, anchor="rm")
    d.text((64, 62), "COLOUR", font=font(17), fill=DIM)
    for i, (x, y, w, h) in enumerate(HUE_TILES):
        c = tuple(int(a * 255) for a in colorsys.hsv_to_rgb(i / HUES, 1, 1))
        d.rounded_rectangle([x, y, x + w - 1, y + h - 1], 5, fill=c)
    d.text((64, 172), "STRENGTH", font=font(17), fill=DIM)
    for (x, y, w, h), (name, _) in zip(STRENGTH_TILES, STRENGTHS):
        im.alpha_composite(fs_tiles.tile(w, h, name, None, None, 20), (x, y))
    d.text((64, 282), "PREVIEW", font=font(17), fill=DIM)
    x, y, w, h = SET_TILE
    im.alpha_composite(fs_tiles.tile(w, h, "Set this colour", "iDrive restarts", None, 24), (x, y))
    d.text((64, 412), "Turn the knob along the colours and strengths, then choose Set this colour.", font=font(19),
           fill=TEXT)
    d.text((64, 440), "Pinks/roses and green-to-cyan shades get a close-match outline; the fill and arrows are exact.",
           font=font(18), fill=DIM)
    out.append(im)

    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "ACCENT COLOUR", font=font(18), fill=DIM, anchor="rm")
    d.text((W // 2, 334), "If anything goes wrong, the factory colour is put back and iDrive is not restarted.",
           font=font(18), fill=DIM, anchor="mm")
    out.append(im)
    return out


def bar_comps(models, box):
    x, y, w, h, n = box
    pw = w // n
    return [(models[0] if i == 0 else models[1], x + i * pw, y, pw, h) for i in range(n)]


def add(comps, defaults, images, blank):
    """Adds the accent pages' components, defaults and pictures. Returns (models, texts, styles) to add."""
    for m in BG_MODELS:
        comps.append((m, 0, 0, W, H))
        defaults[m] = blank
    for m, im in zip(BG_IMAGES, backgrounds()):
        images[m] = im
    p = fs_tiles.RING_PAD
    x, y, w, h = MAIN_TILE
    comps.append((TILE_MODEL, x, y, w, h))
    comps.append((RING_MODEL, x - p, y - p, w + 2 * p, h + 2 * p))
    tile = fs_tiles.tile(w, h, "")
    ImageDraw.Draw(tile).text((w / 2, 35), "Accent colour", font=font(26, True), fill=TEXT, anchor="mm")
    images[TILE_IMAGE] = tile
    for box, models in ((MAIN_BAR, MAIN_BAR_MODELS), (PREVIEW_BAR, PREVIEW_BAR_MODELS),
                        (WORKING_BAR, WORKING_BAR_MODELS)):
        comps.extend(bar_comps(models, box))
    for k, (x, y, w, h) in enumerate(COLOUR_TILES):
        comps.append((COLOUR_OVERLAY0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
        comps.append((COLOUR_RING0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
    for k, (x, y, w, h) in enumerate(HUE_TILES):
        comps.append((HUE_OVERLAY0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
    for k, (x, y, w, h) in enumerate(STRENGTH_TILES):
        comps.append((STRENGTH_BAR0 + k, x + 10, y + h - 12, w - 20, 6))
        comps.append((STRENGTH_OVERLAY0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
    x, y, w, h = SET_TILE
    comps.append((SET_RING, x - p, y - p, w + 2 * p, h + 2 * p))
    image_models = [TILE_MODEL, RING_MODEL] + list(MAIN_BAR_MODELS + PREVIEW_BAR_MODELS + WORKING_BAR_MODELS) + \
        [COLOUR_OVERLAY0 + k for k in range(24)] + [COLOUR_RING0 + k for k in range(24)] + [HUE_OVERLAY0 + k for k in range(HUES)] + \
        [STRENGTH_BAR0 + k for k in range(5)] + [STRENGTH_OVERLAY0 + k for k in range(5)] + [SET_RING]
    for m in image_models:
        defaults[m] = blank

    images[COLOUR_RING] = overlay(TW, TH, ring=True)
    images[HUE_SEL] = overlay(HUE_W, HUE_H, selected=True)
    images[HUE_RING] = overlay(HUE_W, HUE_H, ring=True)
    images[HUE_BOTH] = overlay(HUE_W, HUE_H, ring=True, selected=True)
    images[STR_SEL] = overlay(148, 60, selected=True)
    images[STR_RING] = overlay(148, 60, ring=True)
    images[STR_BOTH] = overlay(148, 60, ring=True, selected=True)
    images[SET_RING_IMAGE] = overlay(SET_TILE[2], SET_TILE[3], ring=True)
    for k in range(24):
        active = rgb(NAMED[k][1]) if k < len(NAMED) else TEXT
        images[ACTIVE0 + k] = overlay(TW, TH, active=active)
    for idx, (_, hexc) in enumerate(colours()):
        c = rgb(hexc)
        images[MAIN_EDGE0 + idx], images[MAIN_BODY0 + idx] = pieces(*MAIN_BAR[2:4], MAIN_BAR[4], c)
        images[PREVIEW_EDGE0 + idx], images[PREVIEW_BODY0 + idx] = pieces(*PREVIEW_BAR[2:4], PREVIEW_BAR[4], c)
        if idx >= CUSTOM0:
            sw = STRENGTH_TILES[0][2] - 20
            b = Image.new("RGBA", (sw, 6), (0, 0, 0, 0))
            ImageDraw.Draw(b).rounded_rectangle([0, 0, sw - 1, 5], 3, fill=c)
            images[STRENGTH_BAR_IMAGE0 + idx - CUSTOM0] = b

    styles = {NAME_STYLE: 3, LABEL_STYLE: 4, HEX_STYLE: 5, WORK_TITLE_STYLE: 6, WORK_MSG_STYLE: 7}
    x, y, w, h = MAIN_TILE
    texts = [(TEXT_NAME, x, 408, w, 3, 1),
             (TEXT_PREVIEW_LABEL, PREVIEW_BAR[0] + 20, PREVIEW_BAR[1] + PREVIEW_BAR[3] // 2, 300, 4, 0),
             (TEXT_HEX, 540, PREVIEW_BAR[1] + PREVIEW_BAR[3] // 2, 340, 5, 0),
             (TEXT_WORK_TITLE, 0, 250, W, 6, 1),
             (TEXT_WORK_MSG, 0, 300, W, 7, 1)]
    models = list(BG_MODELS) + image_models + [t[0] for t in texts]
    return models, texts, styles


def header_lines():
    """C for dash_models_MTools.h: the colour table and the accent pages' models and pictures."""
    cs = colours()
    # the named colours are marked for tools/make_lang.py; the custom ones are one text in the plugin (accName)
    names = ", ".join(('N_("%s")' if i < CUSTOM0 else '"%s"') % n for i, (n, _) in enumerate(cs))
    hexes = ", ".join('"%s"' % (h if i else "") for i, (_, h) in enumerate(cs))
    exact = ", ".join("1" if outline_exact(h) else "0" for _, h in cs)
    return (
        "/* The accent colour pages (tools/mtools_accent_pages.py). Colour index: 0 Factory colour (--restore), 1-22 the\n"
        " * named colours, 23 + hue * 5 + strength the custom ones. Knob places 10 (main tile), 11-34 (colours page),\n"
        " * 35-70 hues, 71-75 strengths, 76 Set this colour. */\n"
        f"static const unsigned kAccColours = {len(cs)}u, kAccCustom0 = {CUSTOM0}u, kAccHues = {HUES}u, kAccStrengths = {len(STRENGTHS)}u;\n"
        f"static const char* const kAccName[{len(cs)}] = {{{names}}};\n"
        f"static const char* const kAccHex[{len(cs)}] = {{{hexes}}};\n"
        f"static const unsigned char kAccExact[{len(cs)}] = {{{exact}}};\n"
        f"static const unsigned kAccBgModel0 = {BG_MODELS[0]}u, kAccBgImage0 = {BG_IMAGES[0]}u;\n"
        f"static const unsigned kAccTileModel = {TILE_MODEL}u, kAccRingModel = {RING_MODEL}u, kAccTileImage = {TILE_IMAGE}u, kAccTileRing = {RING_270x120}u;\n"
        f"static const unsigned kAccMainBar[2] = {{{MAIN_BAR_MODELS[0]}u, {MAIN_BAR_MODELS[1]}u}}, kAccPreviewBar[2] = {{{PREVIEW_BAR_MODELS[0]}u, {PREVIEW_BAR_MODELS[1]}u}}, kAccWorkingBar[2] = {{{WORKING_BAR_MODELS[0]}u, {WORKING_BAR_MODELS[1]}u}};\n"
        f"static const unsigned kAccColourOverlay0 = {COLOUR_OVERLAY0}u, kAccColourRing0 = {COLOUR_RING0}u, kAccHueOverlay0 = {HUE_OVERLAY0}u, kAccStrengthBar0 = {STRENGTH_BAR0}u, kAccStrengthOverlay0 = {STRENGTH_OVERLAY0}u, kAccSetRing = {SET_RING}u;\n"
        f"static const unsigned kAccTextName = {TEXT_NAME}u, kAccTextPreviewLabel = {TEXT_PREVIEW_LABEL}u, kAccTextHex = {TEXT_HEX}u, kAccTextWorkTitle = {TEXT_WORK_TITLE}u, kAccTextWorkMsg = {TEXT_WORK_MSG}u;\n"
        f"static const unsigned kAccColourRing = {COLOUR_RING}u, kAccHueSel = {HUE_SEL}u, kAccHueRing = {HUE_RING}u, kAccHueBoth = {HUE_BOTH}u;\n"
        f"static const unsigned kAccStrSel = {STR_SEL}u, kAccStrRing = {STR_RING}u, kAccStrBoth = {STR_BOTH}u, kAccSetRingImage = {SET_RING_IMAGE}u;\n"
        f"static const unsigned kAccActive0 = {ACTIVE0}u;\n"
        f"static const unsigned kAccMainEdge0 = {MAIN_EDGE0}u, kAccMainBody0 = {MAIN_BODY0}u, kAccPreviewEdge0 = {PREVIEW_EDGE0}u, kAccPreviewBody0 = {PREVIEW_BODY0}u, kAccStrengthBarImage0 = {STRENGTH_BAR_IMAGE0}u;\n")
