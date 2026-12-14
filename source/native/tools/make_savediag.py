"""Save Diagnostics: one button saves a diagnostics snapshot on the car; the installer's next diagnostics pull collects
it (design docs/superpowers/specs/2026-12-12-save-diagnostics-design.md). Built with tools/tune_app.py, the M Memory
way: page 100 is the plain picture plus one real button; src/dash_screen.c draws everything.
Usage (from native/): python tools/make_savediag.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME, LIST_NAME = ("SaveDiag", "hybrid", 246, "SAVE DIAGNOSTICS",
                                                             "Save Diagnostics", "Save Diagnostics")
T = tune_page.THEME[KIND]
BG = T["bg"]
W, H = 1280, 480
PAGES = (100,)
PARENT = {}
TITLE = {100: "Save Diagnostics"}
GOTO = {100: 10}

SAVE = 50   # raAction (src/savediag.cpp)
BUTTON = (1010, 6, 246, 46)
PLACES = [(BUTTON, 100, ("ra", SAVE), "", None)]
LIT, GREYABLE = set(), set()

# Text models (src/savediag.cpp)
T_STATUS, T_STEP, T_BUTTON, T_SNAP0 = 60, 61, 62, 63
LIST_CARD = (24, 196, 600, 190)
TEXTS = ([(T_STATUS, 24, 80, 960, "big", 0), (T_STEP, 24, 116, 960, "text", 0),
          (T_BUTTON, BUTTON[0], BUTTON[1] + BUTTON[3] // 2, BUTTON[2], "button", 1)] +
         [(T_SNAP0 + i, LIST_CARD[0] + 18, LIST_CARD[1] + 52 + i * 27, LIST_CARD[2] - 30, "text", 0) for i in range(5)])
GUIDE = ["Press Save diagnostics straight after a problem. It takes about 2 minutes.",
         "Next time you connect the laptop, Pull diagnostics in the installer collects the snapshots.",
         "Keeps the newest 5 (3 MB each at most). Saves only on the iDrive; nothing leaves the car."]
EXAMPLE = {(100, T_STATUS): "Saving... (about 2 minutes)", (100, T_STEP): "Now saving: system log",
           (100, T_BUTTON): "Saving...",
           (100, T_SNAP0): "14:32  12 Dec  1.2 MB", (100, T_SNAP0 + 1): "11:11  11 Dec  2.9 MB",
           (100, T_SNAP0 + 2): "10:10  11 Dec  0.4 MB"}


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((24, 156), "Engine must be running.", font=fs_tiles.font(22, True), fill=T["text"], anchor="lm")
    tune_page.card(d, KIND, [LIST_CARD[0], LIST_CARD[1], LIST_CARD[0] + LIST_CARD[2], LIST_CARD[1] + LIST_CARD[3]],
                   "Saved snapshots")
    for i, line in enumerate(GUIDE):
        d.text((24, 410 + i * 22), line, font=fs_tiles.font(15, i == 0), fill=T["text"] if i == 0 else T["dim"],
               anchor="lm")
    return im


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None)
