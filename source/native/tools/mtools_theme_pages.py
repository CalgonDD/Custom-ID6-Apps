"""The MTools iDrive theme pages (owner-approved 2026-12-16: Previews/MTools_Theme_2026-12-16), for tools/make_mtools_fullscreen.py.

  place 77       the main page's "iDrive theme" tile (the theme in use under the title)
  places 78, 79  the theme page: BMW, BMW M
The working view's bar, title and message are the accent pages' own (mtools_accent_pages.py)."""
from PIL import Image, ImageDraw

import fs_tiles
import mtools_accent_pages as accent

W, H, TEXT, DIM = accent.W, accent.H, accent.TEXT, accent.DIM
MAIN_TILE = (952, 310, 270, 120)
THEME_TILES = [(70, 90, 550, 200), (660, 90, 550, 200)]
PLACES = [MAIN_TILE] + THEME_TILES          # places 77-79
ACCENT_BAR = (210, 326, 130, 20, 5)         # the main tile's bar pictures again

BG_MODELS = (820, 821)                      # theme, working
TILE_MODEL, RING_MODEL = 822, 823
TICK0, RING0 = 824, 826
BAR_MODELS = (828, 829)
TEXT_NAME, TEXT_COLOUR, TEXT_LINE0 = 830, 831, 832      # 832-834: the three lines under the tiles
BG_IMAGES = (63020, 63021)
TILE_IMAGE, TICK_IMAGE, RING_IMAGE = 63022, 63023, 63024


def backgrounds():
    out = []
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "IDRIVE THEME", font=accent.font(18), fill=DIM, anchor="rm")
    d.text((70, 62), "CHOOSE A THEME", font=accent.font(17), fill=DIM)
    for (x, y, w, h), (name, sub) in zip(THEME_TILES, (("BMW", "the normal iDrive look"), ("BMW M", "the look M cars have"))):
        im.alpha_composite(fs_tiles.tile(w, h, name, sub, None, 34), (x, y))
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
    comps.extend(accent.bar_comps(BAR_MODELS, ACCENT_BAR))
    models = list(BG_MODELS) + [TILE_MODEL, RING_MODEL, TICK0, TICK0 + 1, RING0, RING0 + 1] + list(BAR_MODELS)
    for m in models:
        defaults[m] = blank
    x, y, w, h = MAIN_TILE
    texts = [(TEXT_NAME, x, 385, w, 5, 1), (TEXT_COLOUR, 356, 336, 600, 5, 0)] + \
            [(TEXT_LINE0 + k, 70, 388 + 28 * k, 1140, 5 if k else line_style, 0) for k in range(3)]   # 5 = HEX_STYLE
    return models + [t[0] for t in texts], texts


def header_lines():
    return (
        "/* The iDrive theme pages (tools/mtools_theme_pages.py): knob places 77 (main tile), 78 BMW, 79 BMW M. */\n"
        f"static const unsigned kThemeBgModel0 = {BG_MODELS[0]}u, kThemeBgImage0 = {BG_IMAGES[0]}u;\n"
        f"static const unsigned kThemeTileModel = {TILE_MODEL}u, kThemeTileRing = {RING_MODEL}u, kThemeTileImage = {TILE_IMAGE}u;\n"
        f"static const unsigned kThemeTick0 = {TICK0}u, kThemeRing0 = {RING0}u, kThemeTickImage = {TICK_IMAGE}u, kThemeRingImage = {RING_IMAGE}u;\n"
        f"static const unsigned kThemeBar[2] = {{{BAR_MODELS[0]}u, {BAR_MODELS[1]}u}};\n"
        f"static const unsigned kThemeTextName = {TEXT_NAME}u, kThemeTextColour = {TEXT_COLOUR}u, kThemeTextLine0 = {TEXT_LINE0}u;\n")
