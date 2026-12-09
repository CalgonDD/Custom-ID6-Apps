"""BM3: changes a bootmod3 CustomROM's map, exhaust flap, Active Sound and burbles (design
docs/superpowers/specs/2026-12-09-bm3-mgflasher-design.md; owner-approved look Previews/BM3_MGFlasher_2026-12-09/v3).
Not made or supported by bootmod3. Writes the files listed in tools/tune_app.py.

Pages: 100 Live Control, 101 the tune question ("Does this car run bootmod3?").
Usage (from native/): python tools/make_bm3.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD = "BM3", "bm3", 251, "BM3"
BG = tune_page.THEME[KIND]["bg"]
W, H = 1280, 480
PAGES = (100, 101)
PARENT = {101: 100}
TITLE = {100: "BM3", 101: "Tune question"}
GOTO = {100: 10, 101: 11}

# raAction ids (src/bm3.cpp)
MAP0, BURBLE0, FLAP0, SOUND_ON, SOUND_OFF, READ, YES, NO = 20, 24, 28, 31, 32, 33, 34, 35
PLACES = (
    [((42 + i * 146, 130, 136, 64), 100, ("ra", MAP0 + i), f"Map {i + 1}", None) for i in range(4)] +           # 0-3
    [((674 + i * 142, 130, 132, 64), 100, ("ra", BURBLE0 + i), t, None)                                        # 4-7
     for i, t in enumerate(["Off", "4", "8", "12"])] +
    [((42 + i * 193, 274, 183, 64), 100, ("ra", FLAP0 + i), t, None)                                           # 8-10
     for i, t in enumerate(["Auto", "Open", "Closed"])] +
    [((674, 274, 280, 64), 100, ("ra", SOUND_ON), "On", None),                                                 # 11
     ((964, 274, 280, 64), 100, ("ra", SOUND_OFF), "Off", None),                                               # 12
     ((24, 380, 300, 60), 100, ("ra", READ), "Read again", "ROM and current map"),                             # 13
     ((340, 380, 300, 60), 100, ("goto", 101), "Tune question...", "bootmod3: Yes / No"),                     # 14
     ((395, 330, 240, 64), 101, ("ra", YES), "Yes", None),                                                     # 15
     ((645, 330, 240, 64), 101, ("ra", NO), "No", None)])                                                      # 16
LIT = set(range(13)) | {15, 16}
GREYABLE = set(range(14))
TILE_SIZE = {13: 20, 14: 20}

T_BAR, T_MAP, T_BURBLES, T_FLAP, T_SOUND, T_ANSWER = 60, 61, 62, 63, 64, 65
CARDS = {100: [((24, 84, 640, 214), "Map switching", T_MAP), ((656, 84, 1256, 214), "Burbles", T_BURBLES),
               ((24, 228, 640, 358), "Exhaust flap", T_FLAP), ((656, 228, 1256, 358), "Active Sound", T_SOUND)]}


def note_x(box, name):
    return box[0] + 28 + round(ImageDraw.Draw(Image.new("L", (1, 1))).textlength(name, font=fs_tiles.font(20, True)))


TEXTS = ([(T_BAR, 24, 66, 1232, "bar", 0)] +
         [(model, note_x(box, name), 105, 300, "note", 0) for box, name, model in CARDS[100]][:2] +
         [(model, note_x(box, name), 249, 300, "note", 0) for box, name, model in CARDS[100]][2:] +
         [(T_ANSWER, 0, 420, W, "text", 1)])
EXAMPLE = {(100, T_BAR): "CustomROM R4C9H5V02  -  supported", (100, T_MAP): "Map 2", (100, T_BURBLES): "Off",
           (100, T_FLAP): "Auto", (100, T_SOUND): "On"}
QUESTION = ["BM3 changes your bootmod3 CustomROM's map, exhaust flap, Active Sound and burbles.",
            "Answer Yes only if this car is flashed with bootmod3. Never on MHD, MG Flasher or a stock car.",
            "Nothing is sent to the car until you answer Yes. You can change this here at any time."]


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    t = tune_page.THEME[KIND]
    if page == 100:
        for box, name, _model in CARDS[100]:
            tune_page.card(d, KIND, box, name)
    else:
        lg = tune_page.logo(tune_page.BM3_MARK, 34)
        im.alpha_composite(lg, (W // 2 - lg.width // 2, 96 - lg.height // 2))
        d.text((W // 2, 168), "Does this car run bootmod3?", font=fs_tiles.font(30, True), fill=t["text"], anchor="mm")
        for i, line in enumerate(QUESTION):
            d.text((W // 2, 214 + 28 * i), line, font=fs_tiles.font(18), fill=t["dim"], anchor="mm")
    tune_page.footer(d, KIND, "bootmod3")
    return im


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None,
                   state=lambda k: "on" if k in (1, 4, 8, 11) else None)
