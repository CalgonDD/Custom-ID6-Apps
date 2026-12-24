"""MDPF: the diesel particulate filter (design docs/superpowers/specs/2026-12-16-mdpf-design.md). Built with
tools/tune_app.py the MxDrive way: the plain picture plus real buttons; src/dash_screen.c draws it all.

Pages: 100 the filter and Start regeneration, 101 New filter fitted.
Usage (from native/): python tools/make_mdpf.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME = "MDPF", "hybrid", 209, "DPF", "DPF"
T = tune_page.THEME[KIND]
BG = T["bg"]
W, H = 1280, 480
PAGES = (100, 101)
PARENT = {101: 100}
TITLE = {100: "MDPF", 101: "New filter fitted"}
GOTO = {100: 10, 101: 11}

# raAction ids (src/mdpf.cpp)
START, READ, CONFIRM, RESET, CANCEL = 20, 21, 22, 23, 24
CARD_X = [24 + 312 * i for i in range(4)]
PLACES = [((CARD_X[0], 278, 296, 78), 100, ("ra", START), "Start regeneration", "press twice, then drive"),   # 0
          ((CARD_X[1], 278, 296, 78), 100, ("ra", CANCEL), "Cancel request", "only before it starts"),         # 1
          ((CARD_X[2], 278, 296, 78), 100, ("ra", READ), "Read again", None),                                  # 2
          ((CARD_X[3], 278, 296, 78), 100, ("goto", 101), "New filter fitted...", None),                       # 3
          ((24, 356, 610, 70), 101, ("ra", CONFIRM), "1.  Yes, a new filter is fitted", None),         # 4
          ((646, 356, 610, 70), 101, ("ra", RESET), "2.  Reset the filter values", None)]              # 5
LIT = {4}
GREYABLE = {0, 1, 5}
TILE_SIZE = {0: 24, 1: 24}

T_STATE, T_SOOT, T_ASH, T_TEMP, T_DIST, T_MILES, T_MSG, T_CAR, T_ANSWER = range(60, 69)   # text models (src/mdpf.cpp)
CARDS = ["Soot", "Ash", "Filter temperature", "Since the last one"]
TEXTS = [(T_STATE, 48, 116, 1180, "value", 0)] + \
        [(m, x + 18, 226, 170 if m == T_DIST else 260, "detail", 0) for m, x in zip((T_SOOT, T_ASH, T_TEMP, T_DIST), CARD_X)] + \
        [(T_MILES, CARD_X[3] + 160, 228, 118, "unit", 2), (T_MSG, 24, 382, 1232, "warn", 1), (T_CAR, 800, 78, 432, "note", 2),
         (T_ANSWER, 0, 450, W, "warn", 1)]
EXAMPLE = {(100, T_STATE): "Regenerating, keep driving", (100, T_SOOT): "18.3 g", (100, T_ASH): "30.5 g",
           (100, T_TEMP): "612 \u00b0C", (100, T_DIST): "612 km", (100, T_MILES): "380 miles",
           (100, T_MSG): "It is already regenerating. Keep driving.", (100, T_CAR): "Engine computer 0F2670 (DDE 8)",
           (101, T_ANSWER): "Press button 2 within 15 seconds."}
WARNING = ["Only after the particulate filter was really replaced. It tells the car the filter is empty.",
           "With the old filter still fitted the car would let it fill up too far: it can overheat, crack or block.",
           "Cleaning the filter, a warning light or a fault code is no reason to press this.",
           "Car parked, engine off, ignition on. Not for cars that take AdBlue: there it refuses.",
           "The old values are saved on the car first. This app cannot put them back."]


NOTES = ("It runs while you drive: about 30 minutes at a steady 90 km/h (55 mph). "
         "You can only cancel it here before it starts.",
         "To stop it once it runs: park, then switch off. The car tries again later. "
         "Very hot exhaust: no dry grass. Not with exhaust or filter faults.")


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if page == 100:
        tune_page.card(d, KIND, (24, 56, 1256, 152), "Regeneration")
        for x, name in zip(CARD_X, CARDS):
            tune_page.card(d, KIND, (x, 164, x + 296, 266), name)
        size = 18   # a look's wide letters (menu_look.py) ran these two lines off both edges: the size they both fit at
        while max(d.textlength(line, font=fs_tiles.font(size)) for line in NOTES) > 1232 and size > 10:
            size -= 1
        for i, line in enumerate(NOTES):
            d.text((W // 2, 416 + 26 * i), line, font=fs_tiles.font(size), fill=T["text"], anchor="mm")
        tune_page.footer(d, KIND, "BMW")
    else:
        tune_page.card(d, KIND, (24, 60, 1256, 340), "Read this first")
        size = 21  # a translation may be longer than the English line: smaller letters, never past the card
        while max(d.textlength(line, font=fs_tiles.font(size)) for line in WARNING) >= 1190 and size > 10:
            size -= 1
        for i, line in enumerate(WARNING):
            d.text((48, 126 + 43 * i), line, font=fs_tiles.font(size), fill=T["text"], anchor="lm")
    return im


if __name__ == "__main__":
    tune_app.build(sys.modules[__name__], set_list_order.weights()[APP], sys.argv[1] if len(sys.argv) > 1 else None,
                   state=lambda k: "grey" if k in (0, 1) else "on" if k == 4 else None)
