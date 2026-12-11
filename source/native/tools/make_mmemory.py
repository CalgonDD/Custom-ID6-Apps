"""M Memory (preview): records what the head unit reports about M Drive, for F-series M car testers (design
docs/superpowers/specs/2026-12-11-mmemory-design.md, Phase 1: read-only). Built with tools/tune_app.py, the MHybrid
way: page 100 is the plain picture plus one real button (Record/Stop); src/dash_screen.c draws everything.
Usage (from native/): python tools/make_mmemory.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME, LIST_NAME = "MMemory", "hybrid", 245, "M MEMORY", "M Memory", "M Memory"
T = tune_page.THEME[KIND]
BG = T["bg"]
W, H = 1280, 480
PAGES = (100,)
PARENT = {}
TITLE = {100: "M Memory"}
GOTO = {100: 10}

RECORD = 50   # raAction (src/mmemory.cpp)
BUTTON = (1010, 6, 246, 46)
PLACES = [(BUTTON, 100, ("ra", RECORD), "", None)]
LIT, GREYABLE = set(), set()

# Text models (src/mmemory.cpp)
T_STATUS, T_BUTTON, T_FN0, T_M1, T_M2 = 60, 61, 62, 69, 70
FN_CARD, M_CARD = (24, 104, 820, 258), (860, 104, 396, 258)
TEXTS = ([(T_STATUS, 24, 80, 960, "big", 0), (T_BUTTON, BUTTON[0], BUTTON[1] + BUTTON[3] // 2, BUTTON[2], "button", 1)] +
         [(T_FN0 + i, FN_CARD[0] + 18, FN_CARD[1] + 52 + i * 29, FN_CARD[2] - 30, "text", 0) for i in range(7)] +
         [(T_M1, M_CARD[0] + 18, M_CARD[1] + 70, M_CARD[2] - 30, "text", 0),
          (T_M2, M_CARD[0] + 18, M_CARD[1] + 120, M_CARD[2] - 30, "text", 0)])
GUIDE = ["For testers with an F-series M car. Read-only: changes nothing on the car.",
         "1. Press Record.  2. Press each console button (engine, EDC, steering) through its settings.",
         "3. Press M1 and M2.  4. Change one row in the iDrive M Drive menu.",
         "5. Press Stop (or wait 5 minutes), then use Pull diagnostics in the installer and send it."]
EXAMPLE = {(100, T_STATUS): "Recording: 4:12 left", (100, T_BUTTON): "Stop",
           (100, T_FN0): "C72 M_DriveTwo: 00 00 03 01 02 03 02 01 01 00 02",
           (100, T_FN0 + 1): "CF3 M_DriveTwo2: 02 02 01 03 02 03 01 00 02 03 FF FF",
           (100, T_FN0 + 2): "C73 VehicleDynamic: no answer", (100, T_FN0 + 3): "C74 VehicleDynamicConfig: no answer",
           (100, T_FN0 + 4): "C79 VehicleDynamicConfigExt: no answer", (100, T_FN0 + 5): "CF2 MSystems: no answer",
           (100, T_FN0 + 6): "D05 StateMDriveButtonMiko: no answer",
           (100, T_M1): "M1: engine 3, chassis 2, steering 1", (100, T_M2): "M2: engine 3, chassis 2, steering 3"}


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    tune_page.card(d, KIND, [FN_CARD[0], FN_CARD[1], FN_CARD[0] + FN_CARD[2], FN_CARD[1] + FN_CARD[3]],
                   "What the head unit reports")
    tune_page.card(d, KIND, [M_CARD[0], M_CARD[1], M_CARD[0] + M_CARD[2], M_CARD[1] + M_CARD[3]], "M1 / M2 setups")
    d.text((M_CARD[0] + 18, M_CARD[1] + 170), "Numbers as the car sends them:", font=fs_tiles.font(15), fill=T["dim"],
           anchor="lm")
    d.text((M_CARD[0] + 18, M_CARD[1] + 192), "their meanings are not confirmed yet.", font=fs_tiles.font(15),
           fill=T["dim"], anchor="lm")
    for i, line in enumerate(GUIDE):
        d.text((24, 384 + i * 22), line, font=fs_tiles.font(15, i == 0), fill=T["text"] if i == 0 else T["dim"],
               anchor="lm")
    return im


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None)
