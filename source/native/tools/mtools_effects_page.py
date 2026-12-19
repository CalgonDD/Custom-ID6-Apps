"""The MTools Effects page (owner-approved 2026-12-18, docs/superpowers/specs/2026-12-18-mtools-effects-design.md),
for tools/make_mtools_fullscreen.py.

  places 80-94   Off + the 14 effects, 3 rows of 5 (MStrobe-dense)
  places 95-97   Light, Medium, Heavy
  text 878       the main page's Effects tile line ("Snow - Medium" / "Off")
The effect order is weather.h's wx_mode_name (read from it, so the plugin's --mode always matches the worker)."""
import re
from pathlib import Path

from PIL import Image, ImageDraw

import fs_tiles

W, H, TEXT, DIM, ORANGE = 1280, 480, fs_tiles.TEXT, fs_tiles.DIM, fs_tiles.ORANGE
WEATHER_H = Path(__file__).resolve().parents[1] / "mtools" / "src" / "weather.h"
MODES = re.findall(r'"(\w+)"', re.search(r"wx_mode_name\[WX_MODES\]\s*=\s*\{([^}]*)\}",
                                         WEATHER_H.read_text(encoding="utf-8")).group(1))
LABEL = {"snow": "Snow", "rain": "Rain", "meteor": "Meteors", "leaves": "Leaves", "blossom": "Blossom",
         "fireflies": "Fireflies", "warp": "Warp speed", "aurora": "Aurora", "fog": "Fog", "fireworks": "Fireworks",
         "bubbles": "Bubbles", "confetti": "Confetti", "lights": "Fairy lights", "bats": "Bats"}
NAMES = ["Off"] + [LABEL[m] for m in MODES]
LEVELS = ["Light", "Medium", "Heavy"]

TW, TH, GAP = 212, 72, 20
EFFECT_TILES = [(70 + (i % 5) * (TW + GAP), 90 + (i // 5) * (TH + 14), TW, TH) for i in range(15)]
LEVEL_TILES = [(70 + (i + 1) * (TW + GAP), 372, TW, TH) for i in range(3)]
PLACES = EFFECT_TILES + LEVEL_TILES          # places 80-97

BG_MODEL, TILE_MODEL0, RING_MODEL0, MAIN_LINE = 840, 841, 860, 878
BG_IMAGE, RING_IMAGE, TILE_IMAGE0 = 63030, 63031, 63040   # tile picture of place 80 + i: TILE_IMAGE0 + 2 i + lit


def background():
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((W - 24, 22), "EFFECTS", font=fs_tiles.font(18), fill=DIM, anchor="rm")
    d.text((70, 62), "ONE EFFECT AT A TIME", font=fs_tiles.font(17), fill=DIM)
    d.text((70, 408), "INTENSITY", font=fs_tiles.font(17), fill=DIM, anchor="lm")
    d.text((998, 408), "for every effect", font=fs_tiles.font(17), fill=DIM, anchor="lm")
    return im


def tile(name, lit):
    t = fs_tiles.tile(TW, TH, name, None, None, 22)
    if lit:   # chosen: a solid bar along the bottom (car 2026-12-19: a frame looked like the knob ring)
        ImageDraw.Draw(t).rounded_rectangle([16, TH - 13, TW - 17, TH - 7], 3, fill=ORANGE)
    return t


def add(comps, defaults, images, blank, main_tile):
    """Adds the Effects page's components, defaults and pictures. main_tile: the main page's Effects tile (x, y, w, h).
    Returns (models, texts) to add."""
    p = fs_tiles.RING_PAD
    ours = [BG_IMAGE, RING_IMAGE] + list(range(TILE_IMAGE0, TILE_IMAGE0 + 2 * len(PLACES)))
    assert not set(ours) & set(images) and not {BG_MODEL, MAIN_LINE} & {c[0] for c in comps}
    comps.append((BG_MODEL, 0, 0, W, H))
    images[BG_IMAGE] = background()
    for i, (x, y, w, h) in enumerate(PLACES):
        comps.append((TILE_MODEL0 + i, x, y, w, h))
        for lit in (0, 1):
            images[TILE_IMAGE0 + 2 * i + lit] = tile((NAMES + LEVELS)[i], lit)
    for i, (x, y, w, h) in enumerate(PLACES):
        comps.append((RING_MODEL0 + i, x - p, y - p, w + 2 * p, h + 2 * p))
    images[RING_IMAGE] = fs_tiles.ring(TW, TH)
    models = [BG_MODEL] + [TILE_MODEL0 + i for i in range(len(PLACES))] + [RING_MODEL0 + i for i in range(len(PLACES))]
    for m in models:
        defaults[m] = blank
    x, y, w, h = main_tile
    texts = [(MAIN_LINE, x, y + 108, w, 4, 1)]   # 4 = the accent pages' LABEL_STYLE
    return models + [MAIN_LINE], texts


def header_lines():
    q = lambda xs: ", ".join(f'"{s}"' for s in xs)   # noqa: E731
    return (
        "/* The Effects page (tools/mtools_effects_page.py): knob places 80 + i, i 0 Off, 1-14 the effects (worker\n"
        " * --mode kFxMode[i]), 15-17 Light / Medium / Heavy; tile picture kFxTileImage0 + 2 i + (chosen ? 1 : 0). */\n"
        f"static const int kFxCount = {len(NAMES)};\n"
        f"static const char* const kFxMode[{len(NAMES)}] = {{\"\", {q(MODES)}}};\n"
        f"static const char* const kFxName[{len(NAMES)}] = {{{q(NAMES)}}};\n"
        'static const char* const kFxLevel[3] = {"light", "medium", "heavy"};\n'
        f"static const char* const kFxLevelName[3] = {{{q(LEVELS)}}};\n"
        f"static const unsigned kFxBgModel = {BG_MODEL}u, kFxBgImage = {BG_IMAGE}u, kFxTileModel0 = {TILE_MODEL0}u;\n"
        f"static const unsigned kFxRingModel0 = {RING_MODEL0}u, kFxRingImage = {RING_IMAGE}u, kFxTileImage0 = {TILE_IMAGE0}u;\n"
        f"static const unsigned kFxMainLine = {MAIN_LINE}u;\n")
