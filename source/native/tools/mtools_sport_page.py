"""The MTools "Sport displays" page (2026-12-27): the switch is in MTools, with options such as Sport
gauge follows accent colour, or choose different colours; for tools/make_mtools_fullscreen.py: state 460, opened by
the iDrive theme page's "Sport displays" tile (place 103).

  places 11-34   the accent colours page's grid, frames and rings: 11 BMW's own, 12 Same as accent, then the 22 named
                 colours in that page's order. The plugin tells the two pages apart by the page on screen.
  place 104      "Dyno figures", on or off: BMW's needles show Drive's Dyno (src/sport_gauge.h)
  places 105-106 "Top hp" and "Top torque" of those dials: each press is the next step (2026-12-27)
Title, working view: the App themes pages' title, the accent pages' bar, title and message."""
from PIL import Image

import fs_tiles
import mtools_accent_pages as accent
from mtools_look_pages import dim

W, H, TEXT = accent.W, accent.H, accent.TEXT
OWN = "BMW's\nown"      # two lines: the tick covers the end of a long one
FOLLOW = "Same as\naccent"
TILES = [(x, 396, 183, 64) for x in (647, 844, 1042)]      # places 104-106, under the last four columns
x0, y0 = accent.COLOUR_TILES[1][:2]
FOLLOW_BAR = (x0 + 15, y0 + 15, 104, 20, 4)      # on its tile: the main page's bar pieces in the accent colour
BG_MODEL, BAR_MODELS, TILES_MODEL, RING_MODEL, LINE0, TOP_TEXT0 = 900, (901, 902), 903, 904, 905, 907      # texts: 905, 906 two lines; 907 hp, 908 torque
# The three tiles are one picture and so is their ring: a pack holds 254 models (make_dash_pack.HEADER_SLOT), MTools has 253.
BG_IMAGE, TILES_IMAGE0, RING_IMAGE0 = 63090, 63091, 63094      # TILES_IMAGE0 + 0 Dyno figures off, 1 on, 2 Drive is not on the car; RING_IMAGE0 + tile
NO_DRIVE = "not on this car"


def background():
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    names = [(OWN, accent.NAMED[0][1]), (FOLLOW, None)] + accent.NAMED[1:]
    for (name, hexc), (x, y, w, h) in zip(names, accent.COLOUR_TILES, strict=True):
        if hexc:
            im.alpha_composite(accent.colour_tile(w, h, name, accent.rgb(hexc)), (x, y))
        else:   # its bar is drawn over it
            t = accent.colour_tile(w, h, name, (0, 0, 0))
            t.paste(fs_tiles.tile(w, h, "").crop((10, 10, w - 10, 40)), (10, 10))
            im.alpha_composite(t, (x, y))
    x, y, w, _ = accent.COLOUR_TILES[0]      # BMW's own: orange, and red in the BMW M theme (as Factory colour's tile)
    im.alpha_composite(accent.bar(w - 20, 30, accent.rgb(accent.NAMED[1][1])).crop(((w - 20) // 2, 0, w - 20, 30)), (x + w // 2, y + 10))
    return im


def add(comps, defaults, images, blank):
    """Adds the page's components, defaults and pictures. Returns (models, texts) to add."""
    p, (left, y, w, h) = fs_tiles.RING_PAD, TILES[0]
    span = TILES[-1][0] + w - left
    models = [BG_MODEL, *BAR_MODELS, TILES_MODEL, RING_MODEL]
    assert not set(range(BG_IMAGE, RING_IMAGE0 + 3)) & set(images) and not set(range(BG_MODEL, TOP_TEXT0 + 2)) & {c[0] for c in comps}
    comps.insert(0, (BG_MODEL, 0, 0, W, H))      # under the accent pages' frames and rings, which are already in the list
    comps.extend(accent.bar_comps(BAR_MODELS, FOLLOW_BAR))
    comps.append((TILES_MODEL, left, y, span, h))
    comps.append((RING_MODEL, left - p, y - p, span + 2 * p, h + 2 * p))
    images[BG_IMAGE] = background()
    for state, sub in enumerate(("off", "on", NO_DRIVE)):
        images[TILES_IMAGE0 + state] = row = Image.new("RGBA", (span, h), (0, 0, 0, 0))
        for (x, *_), name in zip(TILES, ("Dyno figures", "Top hp", "Top torque"), strict=True):      # a top's value is a text
            t = fs_tiles.tile(w, h, name, sub if state == 2 or name == "Dyno figures" else " ", None, 20)
            if state == 1 and name == "Dyno figures":
                t.alpha_composite(accent.overlay(w, h, active=TEXT), (0, 0), (p, p, p + w, p + h))
            row.paste(dim(t) if state == 2 else t, (x - left, 0))
    for i, (x, *_) in enumerate(TILES):
        images[RING_IMAGE0 + i] = Image.new("RGBA", (span + 2 * p, h + 2 * p), (0, 0, 0, 0))
        images[RING_IMAGE0 + i].paste(fs_tiles.ring(w, h), (x - left, 0))
    for m in models:
        defaults[m] = blank
    room = left - 20 - accent.TX0
    texts = [(LINE0, accent.TX0, 412, room, 1, 0), (LINE0 + 1, accent.TX0, 442, room, 5, 0)]      # the theme page's styles
    texts += [(TOP_TEXT0 + i, x, y + 44, w, 3, 1) for i, (x, *_) in enumerate(TILES[1:])]
    return models + [t[0] for t in texts], texts


def header_lines():
    return (
        "/* The Sport displays page (tools/mtools_sport_page.py): knob places 11-34 (11 BMW's own, 12 Same as accent, 13 + i\n"
        " * colour 1 + i), 104 Dyno figures, 105 Top hp, 106 Top torque: one picture, kSportTiles0 + 0 Dyno figures off, 1 on,\n"
        " * 2 Drive is not on the car; their ring is kSportRing0 + k; a top's value is a text. */\n"
        f"static const unsigned kSportBgModel = {BG_MODEL}u, kSportBgImage = {BG_IMAGE}u, kSportLine0 = {LINE0}u;\n"
        f"static const unsigned kSportBar[2] = {{{BAR_MODELS[0]}u, {BAR_MODELS[1]}u}};\n"
        f"static const unsigned kSportTilesModel = {TILES_MODEL}u, kSportTiles0 = {TILES_IMAGE0}u, kSportTopText0 = {TOP_TEXT0}u;\n"
        f"static const unsigned kSportRingModel = {RING_MODEL}u, kSportRing0 = {RING_IMAGE0}u;\n")
