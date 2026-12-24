"""MxDrive: rear-wheel drive on request for one F-series xDrive combination (design
docs/superpowers/specs/2026-12-15-mxdrive-design.md). Built with tools/tune_app.py the MGFlasher way: every page is the
plain picture plus real buttons; src/dash_screen.c draws it all.

Pages: 100 the drive mode and the two buttons, 101 the warning that must be accepted first.
Usage (from native/): python tools/make_mxdrive.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME = "MxDrive", "hybrid", 208, "XDRIVE", "xDrive"
T = tune_page.THEME[KIND]
BG = T["bg"]
W, H = 1280, 480
PAGES = (100, 101)
PARENT = {101: 100}
TITLE = {100: "MxDrive", 101: "Warning"}
GOTO = {100: 10, 101: 11}

# raAction ids (src/mxdrive.cpp)
REAR, XDRIVE, READ, ACCEPT, DECLINE = 20, 21, 22, 23, 24
PLACES = [((24, 196, 610, 100), 100, ("ra", REAR), "Rear-wheel drive", "press twice"),          # 0
          ((646, 196, 610, 100), 100, ("ra", XDRIVE), "xDrive", "all wheels, the normal mode"),  # 1
          ((24, 310, 610, 60), 100, ("ra", READ), "Read again", None),                          # 2
          ((646, 310, 610, 60), 100, ("goto", 101), "Warning...", None),                        # 3
          ((330, 372, 300, 60), 101, ("ra", ACCEPT), "I understand", None),                     # 4
          ((650, 372, 300, 60), 101, ("ra", DECLINE), "Not now", None)]                         # 5
LIT = {0, 1}
GREYABLE = {0, 1}
TILE_SIZE = {0: 28, 1: 28}

T_MODE, T_CAR, T_READY, T_MSG, T_ANSWER = 60, 61, 62, 63, 64   # text models (src/mxdrive.cpp)
TEXTS = [(T_MODE, 48, 124, 760, "value", 0), (T_CAR, 48, 162, 760, "note", 0), (T_READY, 800, 124, 432, "unit", 2),
         (T_MSG, 24, 392, 1232, "warn", 1), (T_ANSWER, 0, 448, W, "text", 1)]
EXAMPLE = {(100, T_MODE): "xDrive", (100, T_CAR): "Brake module 0F1860, transfer case 0F1480",
           (100, T_READY): "Ready to switch",
           (100, T_MSG): "Press Rear-wheel drive again within 6 seconds to switch.",
           (101, T_ANSWER): "Not accepted yet - the rear-wheel drive button stays off."}
WARNING = ["This changes how the car drives. Wheelspin and slides come more easily, worst in the wet, snow or a corner.",
           "How ABS and stability control behave in this mode has not been proven. Use it only on a dry, closed area.",
           "The car may store a fault or show a drivetrain warning. Wear and warranty effects are unknown.",
           "It only switches in Park, standing still, with the engine running. Nothing is coded into the car:",
           "switching the ignition off and on brings xDrive back."]


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if page == 100:
        tune_page.card(d, KIND, (24, 60, 1256, 184), "Drive mode now")
        d.text((W // 2, 426), "Only in Park, standing still, engine running.  Switching the ignition off and on "
               "brings xDrive back.", font=fs_tiles.font(18), fill=T["text"], anchor="mm")
        tune_page.footer(d, KIND, "BMW")
    else:
        tune_page.card(d, KIND, (24, 60, 1256, 352), "Read this before using rear-wheel drive")
        size = 21  # a translation may be longer than the English line: smaller letters, never past the card
        while max(d.textlength(line, font=fs_tiles.font(size)) for line in WARNING) >= 1190 and size > 10:
            size -= 1
        for i, line in enumerate(WARNING):
            d.text((48, 130 + 44 * i), line, font=fs_tiles.font(size), fill=T["text"], anchor="lm")
    return im


if __name__ == "__main__":
    tune_app.build(sys.modules[__name__], set_list_order.weights()[APP], sys.argv[1] if len(sys.argv) > 1 else None,
                   state=lambda k: "on" if k == 1 else None)
