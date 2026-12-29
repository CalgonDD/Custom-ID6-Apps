"""The MTools iDrive theme pages (2026-12-16), for tools/make_mtools_fullscreen.py.

  place 77       the main page's "iDrive theme" tile (the theme in use under the title)
  places 78, 79  the theme page: BMW, BMW M
  places 98-102  the theme page: our five themes (2026-12-26); after the
                 effects' places, so none of theirs moves. A theme whose pack is not on the car is covered by a dim tile.
  place 103      "Sport displays" (2026-12-27): opens their page (mtools_sport_page.py)
The working view's bar, title and message are the accent pages' own (mtools_accent_pages.py)."""
from PIL import Image, ImageDraw

import fs_tiles
import mtools_accent_pages as accent

W, H, TEXT, DIM = accent.W, accent.H, accent.TEXT, accent.DIM
MAIN_TILE = (952, 310, 270, 120)
THEME_TILES = [(70, 90, 560, 96), (650, 90, 560, 96)]
PLACES = [MAIN_TILE] + THEME_TILES          # places 77-79
OUR_TILES = [(70 + i * 232, 206, 212, 96) for i in range(5)]   # places 98-102
OURS = [("Vice", "FF2E9A"), ("Stripe", "1E90FF"), ("Green Hell", "39FF6A"), ("Tokyo", "00C8FF"), ("Christmas", "E63946")]
OUR_FILES = ["vice", "stripe", "greenhell", "tokyo", "christmas"]   # <name>.pack on the car's hard disk
GAUGE_TILE = (932, 312, 278, 58)            # place 103
ACCENT_BAR = (210, 326, 130, 20, 5)         # the main tile's bar pictures again

BG_MODELS = (820, 821)                      # theme, working
TILE_MODEL, RING_MODEL = 822, 823
TICK0, RING0 = 824, 826
OUR_DIM0, OUR_TICK0, OUR_RING0 = 880, 885, 890
BAR_MODELS = (828, 829)
GAUGE_RING, GAUGE_RING_IMAGE = 896, 63088
TEXT_NAME, TEXT_COLOUR, TEXT_LINE0 = 830, 831, 832      # 832-834: the three lines under the tiles
BG_IMAGES = (63020, 63021)
TILE_IMAGE, TICK_IMAGE, RING_IMAGE = 63022, 63023, 63024
OUR_TICK_IMAGE, OUR_RING_IMAGE, OUR_DIM_IMAGE0 = 63080, 63081, 63082


def our_tile(i, missing=False):
    _, _, w, h = OUR_TILES[i]
    t = fs_tiles.tile(w, h, OURS[i][0], "not on this car" if missing else None, None, 24)
    ImageDraw.Draw(t).rounded_rectangle((16, h - 14, w - 16, h - 9), 2, fill=accent.rgb(OURS[i][1]))
    if missing:   # opaque, over the lit tile in the background
        bg = Image.new("RGBA", t.size, ((fs_tiles.BG >> 16) & 255, (fs_tiles.BG >> 8) & 255, fs_tiles.BG & 255, 255))
        t = Image.blend(bg, Image.alpha_composite(bg, t), 0.45)
    return t


def backgrounds():
    out = []
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "IDRIVE THEME", font=accent.font(18), fill=DIM, anchor="rm")
    d.text((70, 62), "CHOOSE A THEME", font=accent.font(17), fill=DIM)
    for (x, y, w, h), (name, sub) in zip(THEME_TILES, (("BMW", "the normal iDrive look"), ("BMW M", "the look M cars have"))):
        im.alpha_composite(fs_tiles.tile(w, h, name, sub, None, 30), (x, y))
    for i, (x, y, w, h) in enumerate(OUR_TILES):
        im.alpha_composite(our_tile(i), (x, y))
    x, y, w, h = GAUGE_TILE
    im.alpha_composite(fs_tiles.tile(w, h, "Sport displays", "colour, Dyno figures", None, 20), (x, y))
    d.text((70, 336), "Accent colour", font=accent.font(20), fill=TEXT, anchor="lm")
    out.append(im)
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "IDRIVE THEME", font=accent.font(18), fill=DIM, anchor="rm")
    d.text((W // 2, 334), "If a file can't be written, the theme stays as it was and iDrive is not restarted.",
           font=accent.font(18), fill=DIM, anchor="mm")
    out.append(im)
    return out


def add(comps, defaults, images, blank, line_style):
    """Adds the theme pages' components, defaults and pictures. Returns (models, texts) to add."""
    p = fs_tiles.RING_PAD
    for m, i, im in zip(BG_MODELS, BG_IMAGES, backgrounds()):
        comps.append((m, 0, 0, W, H))
        images[i] = im
    x, y, w, h = MAIN_TILE
    comps.append((TILE_MODEL, x, y, w, h))
    comps.append((RING_MODEL, x - p, y - p, w + 2 * p, h + 2 * p))
    tile = fs_tiles.tile(w, h, "")
    ImageDraw.Draw(tile).text((w / 2, 46), "iDrive theme", font=accent.font(26, True), fill=TEXT, anchor="mm")
    images[TILE_IMAGE] = tile
    for k, (x, y, w, h) in enumerate(THEME_TILES):
        comps.append((TICK0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
        comps.append((RING0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
    images[TICK_IMAGE] = accent.overlay(w, h, active=TEXT)
    images[RING_IMAGE] = accent.overlay(w, h, ring=True)
    for k, (x, y, w, h) in enumerate(OUR_TILES):
        comps.append((OUR_DIM0 + k, x, y, w, h))
        images[OUR_DIM_IMAGE0 + k] = our_tile(k, True)
    for k, (x, y, w, h) in enumerate(OUR_TILES):
        comps.append((OUR_TICK0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
        comps.append((OUR_RING0 + k, x - p, y - p, w + 2 * p, h + 2 * p))
    images[OUR_TICK_IMAGE] = accent.overlay(w, h, active=TEXT)
    images[OUR_RING_IMAGE] = accent.overlay(w, h, ring=True)
    x, y, w, h = GAUGE_TILE
    comps.append((GAUGE_RING, x - p, y - p, w + 2 * p, h + 2 * p))
    images[GAUGE_RING_IMAGE] = accent.overlay(w, h, ring=True)
    comps.extend(accent.bar_comps(BAR_MODELS, ACCENT_BAR))
    models = list(BG_MODELS) + [TILE_MODEL, RING_MODEL, TICK0, TICK0 + 1, RING0, RING0 + 1] + list(BAR_MODELS) + \
        list(range(OUR_DIM0, OUR_DIM0 + 15)) + [GAUGE_RING]
    for m in models:
        defaults[m] = blank
    x, y, w, h = MAIN_TILE
    texts = [(TEXT_NAME, x, 385, w, 5, 1), (TEXT_COLOUR, 356, 336, 560, 5, 0)] + \
            [(TEXT_LINE0 + k, 70, 388 + 28 * k, 1140, 5 if k else line_style, 0) for k in range(3)]   # 5 = HEX_STYLE
    return models + [t[0] for t in texts], texts


def header_lines():
    return (
        "/* The iDrive theme pages (tools/mtools_theme_pages.py): knob places 77 (main tile), 78 BMW, 79 BMW M, 98-102 ours, 103 Sport displays. */\n"
        f"static const unsigned kGaugeRing = {GAUGE_RING}u, kGaugeRingImage = {GAUGE_RING_IMAGE}u;\n"
        f"static const unsigned kThemeOurDim0 = {OUR_DIM0}u, kThemeOurTick0 = {OUR_TICK0}u, kThemeOurRing0 = {OUR_RING0}u;\n"
        f"static const unsigned kThemeOurTickImage = {OUR_TICK_IMAGE}u, kThemeOurRingImage = {OUR_RING_IMAGE}u, kThemeOurDimImage0 = {OUR_DIM_IMAGE0}u;\n"
        f"static const char* const kThemeOurName[{len(OURS)}] = {{{', '.join(chr(34) + n + chr(34) for n, _ in OURS)}}};\n"
        f"static const char* const kThemeOurFile[{len(OURS)}] = {{{', '.join(chr(34) + n + chr(34) for n in OUR_FILES)}}};\n"
        f"static const unsigned kThemeBgModel0 = {BG_MODELS[0]}u, kThemeBgImage0 = {BG_IMAGES[0]}u;\n"
        f"static const unsigned kThemeTileModel = {TILE_MODEL}u, kThemeTileRing = {RING_MODEL}u, kThemeTileImage = {TILE_IMAGE}u;\n"
        f"static const unsigned kThemeTick0 = {TICK0}u, kThemeRing0 = {RING0}u, kThemeTickImage = {TICK_IMAGE}u, kThemeRingImage = {RING_IMAGE}u;\n"
        f"static const unsigned kThemeBar[2] = {{{BAR_MODELS[0]}u, {BAR_MODELS[1]}u}};\n"
        f"static const unsigned kThemeTextName = {TEXT_NAME}u, kThemeTextColour = {TEXT_COLOUR}u, kThemeTextLine0 = {TEXT_LINE0}u;\n")
