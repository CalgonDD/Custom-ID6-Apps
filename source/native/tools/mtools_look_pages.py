"""The MTools "App themes" pages (2026-12-27),
for tools/make_mtools_fullscreen.py.

  place 1        the main page's "App themes" tile (dim when the car has no stored themes)
  places 80-94   the apps page (state 440): 5 x 3, one installed app with stored themes per place, its theme under it
  places 80-89   the themes page (state 450): 8 themes in cells 0-3 and 5-8, cell 4 Next page, cell 9 Previous page
Both pages use the Effects page's own tile and ring parts (the same places, other pictures): the plugin tells the
pages apart by the page on screen. An empty place is a dim tile. The only new parts are texts. The hint and result
lines are the iDrive theme page's three lines; the working view is the accent pages' bar, title and message."""
from PIL import Image

import fs_tiles
import mtools_accent_pages as accent
import mtools_effects_page as effects

W, TEXT = accent.W, accent.TEXT
GRID, TW, TH = effects.EFFECT_TILES, effects.TW, effects.TH
MAIN_TILE = (952, 90, 270, 160)                # place 1
LOOK_CELLS = [0, 1, 2, 3, 5, 6, 7, 8]
CELL_NEXT, CELL_PREV, CELL_NOTE = 4, 9, 14
NAME0, SUB0, TITLE, NOTE, LOOK0 = 920, 940, 960, 961, 970   # texts: 15 app names, 15 small lines, title, page note, 8 themes
NAME_STYLE = (22, True, TEXT, "lm")            # style 8; the small line is the accent pages' style 3, the title their 5
T_LIT, T_TICK, T_DIM, T_NEXT, T_NEXT_DIM, T_PREV, T_PREV_DIM = range(63200, 63207)
MAIN_TILE_IMAGE, MAIN_TILE_DIM = 55941, 55942


def dim(t):
    bg = Image.new("RGBA", t.size, ((fs_tiles.BG >> 16) & 255, (fs_tiles.BG >> 8) & 255, fs_tiles.BG & 255, 255))
    return Image.blend(bg, Image.alpha_composite(bg, t), 0.45)


def add(images):
    """Adds the pictures. Returns (models, texts, styles) to add."""
    new = {T_LIT: fs_tiles.tile(TW, TH, ""), T_NEXT: fs_tiles.tile(TW, TH, "Next page", None, None, 22),
           T_PREV: fs_tiles.tile(TW, TH, "Previous page", None, None, 22)}
    p = fs_tiles.RING_PAD
    tick = new[T_LIT].copy()   # the theme in use: the iDrive theme page's white frame and tick, inside the tile
    tick.alpha_composite(accent.overlay(TW, TH, active=TEXT), (0, 0), (p, p, p + TW, p + TH))
    new.update({T_TICK: tick, T_DIM: dim(new[T_LIT]), T_NEXT_DIM: dim(new[T_NEXT]), T_PREV_DIM: dim(new[T_PREV])})
    w, h = MAIN_TILE[2:]
    new[MAIN_TILE_IMAGE] = fs_tiles.tile(w, h, "App themes", "the look of each app", None, 30)
    new[MAIN_TILE_DIM] = dim(fs_tiles.tile(w, h, "App themes", "no themes on this car", None, 30))
    assert not set(new) & set(images)
    images.update(new)
    texts = [(NAME0 + i, x, y + 25, w, 8, 1) for i, (x, y, w, h) in enumerate(GRID)] + \
            [(SUB0 + i, x, y + 51, w, 3, 1) for i, (x, y, w, h) in enumerate(GRID)] + \
            [(LOOK0 + k, GRID[c][0], GRID[c][1] + TH // 2, TW, 8, 1) for k, c in enumerate(LOOK_CELLS)] + \
            [(TITLE, 0, 22, W - 24, 5, 2), (NOTE, GRID[CELL_NOTE][0], GRID[CELL_NOTE][1] + 18, TW, 5, 1)]
    return [t[0] for t in texts], texts, {NAME_STYLE: 8}


def header_lines():
    return (
        "/* The App themes pages (tools/mtools_look_pages.py): knob place 1 (main tile); the apps page's places 80-94 and\n"
        " * the themes page's 80-89 are the Effects page's (its tile and ring parts, other pictures). */\n"
        f"static const unsigned kLookName0 = {NAME0}u, kLookSub0 = {SUB0}u, kLookTitle = {TITLE}u, kLookNote = {NOTE}u, kLookText0 = {LOOK0}u;\n"
        f"static const unsigned kLookTileLit = {T_LIT}u, kLookTileTick = {T_TICK}u, kLookTileDim = {T_DIM}u;\n"
        f"static const unsigned kLookNext = {T_NEXT}u, kLookNextDim = {T_NEXT_DIM}u, kLookPrev = {T_PREV}u, kLookPrevDim = {T_PREV_DIM}u;\n"
        f"static const unsigned kLookMainTile = {MAIN_TILE_IMAGE}u, kLookMainTileDim = {MAIN_TILE_DIM}u;\n"
        f"static const unsigned kLookCells = {len(GRID)}u, kLookPerPage = {len(LOOK_CELLS)}u, kLookCellNext = {CELL_NEXT}u, kLookCellPrev = {CELL_PREV}u;\n"
        f"static const unsigned char kLookCell[{len(LOOK_CELLS)}] = {{{', '.join(str(c) for c in LOOK_CELLS)}}};\n")
