"""The MTools accent colour pages (2026-12-07) drawn by the real full-screen program (src/dash_screen.c, host build
with the Screen stand-ins) from plugin/MTools_screen.pak, with the values the plugin sends for each view
(src/mtools_plugin.cpp dashValues). Each frame is compared with the owner-approved mockup, drawn fresh into a
temporary folder by tools/preview_mtools_accent.py, and saved next to it as *_built.png.

Usage: python -E -s tests/test_mtools_accent_pages.py   (needs build/dash-screen and plugin/MTools_screen.pak)"""
import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

from PIL import Image

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
sys.path.insert(0, str(NATIVE / "tests"))
import mtools_accent_pages as A  # noqa: E402
import test_dash_screen as T  # noqa: E402

PREVIEWS = Path(tempfile.mkdtemp(prefix="mtools_accent_"))
subprocess.run([sys.executable, "-B", str(NATIVE / "tools" / "preview_mtools_accent.py"), str(PREVIEWS)], check=True,
               stdout=subprocess.DEVNULL)
T.PORTS["MTools"] = (42891, 42892, 1309)
BLANK = 55929
COLOURS = A.colours()
BLUE = 12


def all_blank():
    models = {m: BLANK for m in (650, 651, 652) + tuple(range(660, 680))}
    models.update({m: BLANK for m in A.BG_MODELS + (A.TILE_MODEL, A.RING_MODEL) + A.MAIN_BAR_MODELS +
                   A.PREVIEW_BAR_MODELS + A.WORKING_BAR_MODELS + (A.SET_RING,)})
    models.update({A.COLOUR_OVERLAY0 + k: BLANK for k in range(24)})
    models.update({A.COLOUR_RING0 + k: BLANK for k in range(24)})
    models.update({A.HUE_OVERLAY0 + k: BLANK for k in range(A.HUES)})
    models.update({A.STRENGTH_BAR0 + k: BLANK for k in range(5)})
    models.update({A.STRENGTH_OVERLAY0 + k: BLANK for k in range(5)})
    texts = {8: "", 6: "", A.TEXT_NAME: "", A.TEXT_PREVIEW_LABEL: "", A.TEXT_HEX: "", A.TEXT_WORK_TITLE: "",
             A.TEXT_WORK_MSG: ""}
    return models, texts


def bar(models, pair, edge0, body0, idx):
    models[pair[0]], models[pair[1]] = edge0 + idx, body0 + idx


def main_view(current, knob):
    m, t = all_blank()
    m[650] = 55960
    for k in range(3):
        m[660 + k] = 55940 + 2 * k
    m[663], m[664] = 55946, 55947
    if knob < 5:
        m[670 + knob] = [55930, 55930, 55930, 55931, 55931][knob]
    m[A.TILE_MODEL] = A.TILE_IMAGE
    m[A.RING_MODEL] = A.RING_270x120 if knob == 10 else BLANK
    bar(m, A.MAIN_BAR_MODELS, A.MAIN_EDGE0, A.MAIN_BODY0, current)
    t[A.TEXT_NAME] = COLOURS[current][0]
    return m, t


def colours_view(current, knob):
    m, t = all_blank()
    m[A.BG_MODELS[0]] = A.BG_IMAGES[0]
    active = current if current < A.CUSTOM0 else 23
    for k in range(24):
        m[A.COLOUR_OVERLAY0 + k] = A.ACTIVE0 + k if k == active else BLANK
        m[A.COLOUR_RING0 + k] = A.COLOUR_RING if knob == 11 + k else BLANK
    return m, t


def custom_view(hue, strength, knob):
    m, t = all_blank()
    m[A.BG_MODELS[1]] = A.BG_IMAGES[1]
    for k in range(A.HUES):
        ring, sel = knob == 35 + k, k == hue
        m[A.HUE_OVERLAY0 + k] = A.HUE_BOTH if ring and sel else A.HUE_RING if ring else A.HUE_SEL if sel else BLANK
    for s in range(5):
        ring, sel = knob == 71 + s, s == strength
        m[A.STRENGTH_BAR0 + s] = A.STRENGTH_BAR_IMAGE0 + hue * 5 + s
        m[A.STRENGTH_OVERLAY0 + s] = A.STR_BOTH if ring and sel else A.STR_RING if ring else A.STR_SEL if sel else BLANK
    m[A.SET_RING] = A.SET_RING_IMAGE if knob == 76 else BLANK
    idx = A.CUSTOM0 + hue * 5 + strength
    bar(m, A.PREVIEW_BAR_MODELS, A.PREVIEW_EDGE0, A.PREVIEW_BODY0, idx)
    hexc = COLOURS[idx][1]
    t[A.TEXT_PREVIEW_LABEL] = "ConnectedDrive Store"
    t[A.TEXT_HEX] = "#%s  - outline %s" % (hexc, "exact" if A.outline_exact(hexc) else "close match")
    return m, t


def working_view(idx):
    m, t = all_blank()
    m[A.BG_MODELS[2]] = A.BG_IMAGES[2]
    bar(m, A.WORKING_BAR_MODELS, A.PREVIEW_EDGE0, A.PREVIEW_BODY0, idx)
    t[A.TEXT_WORK_TITLE] = "Setting %s..." % COLOURS[idx][0]
    t[A.TEXT_WORK_MSG] = "iDrive restarts by itself in a few seconds."
    return m, t


class AccentPages(T.DashScreenTest):
    def render(self, name, models, texts, seq, box=None):
        self.show(0.6, seq, models, texts)
        got = self.frame()
        got.save(PREVIEWS / name.replace(".png", "_built.png"))
        want = Image.open(PREVIEWS / name).convert("RGB")
        if box:
            got, want = got.crop(box), want.crop(box)
        worst, mean = T.differences(got, want)
        print(f"{name}: worst {worst}, mean {mean:.2f}")
        return mean

    def test_pages(self):
        self.start("MTools")
        # main page: only the CAR row with the accent tile. Its SCREEN EFFECTS row became one Effects button
        # (owner-approved 2026-12-18, tools/mtools_effects_page.py); the mockup still has the three old tiles.
        means = [self.render("MTools_accent_1_main.png", *main_view(BLUE, 10), 1, (0, 280, 940, 440)),
                 self.render("MTools_accent_2_colours.png", *colours_view(BLUE, 22), 2),
                 self.render("MTools_accent_3_custom.png", *custom_view(20, 3, 74), 3),
                 self.render("MTools_accent_4_working.png", *working_view(BLUE), 4)]
        for mean in means:
            self.assertLess(mean, 3.0)


if __name__ == "__main__":
    unittest.main()
