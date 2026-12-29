"""MGFlasher: changes MG Flasher Custom Code 7.3 - 7.3.4 live settings.

Not made or supported by MG Flasher. Writes the files listed in tools/tune_app.py.

Pages: 100 Live Control, 101 More (antilag, ethanol override, radiator flap), 102 the tune question
("Does this car run MG Flasher Custom Code 7.3?"), 103 the DME generation.
Usage (from native/): python tools/make_mgflasher.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD = "MGFlasher", "mg", 252, "MG FLASHER"
BG = tune_page.THEME[KIND]["bg"]
W, H = 1280, 480
PAGES = (100, 101, 102, 103)
PARENT = {101: 100, 102: 100, 103: 102}
TITLE = {100: "MGFlasher", 101: "More", 102: "Tune question", 103: "DME generation"}
GOTO = {100: 10, 101: 11, 102: 12, 103: 13}

# raAction ids (src/mgflasher.cpp)
MAP0, BURBLE0, EXHAUST0, COOL_ON, COOL_OFF, VALET_ON, VALET_OFF = 20, 25, 31, 34, 35, 36, 37
AL_MINUS, AL_PLUS, AL_SET, ET_MINUS, ET_PLUS, ET_SET, ET_ON, ET_OFF, RAD0 = 40, 41, 42, 43, 44, 45, 46, 47, 48
YES, NO, GEN1, GEN2, GEN_OFF = 60, 61, 62, 63, 64
BOTTOM = [("Antilag RPM", ("goto", 101)), ("Ethanol Override", ("goto", 101)), ("Radiator Flap", ("goto", 101)),
          ("Setup...", ("goto", 102))]
PLACES = (
    # the map buttons are drawn empty: their names are live text (T_NAME: "Slot 0" or the user's own name, 2026-12-27)
    [((42 + i * 117, 98, 107, 60), 100, ("ra", MAP0 + i), "", None) for i in range(5)] +                        # 0-4
    [((674 + i * 96, 98, 86, 60), 100, ("ra", BURBLE0 + i), t, None)                                         # 5-10
     for i, t in enumerate(["OEM", "App", "Lvl 1", "Lvl 2", "Lvl 3", "Off"])] +
    [((42 + i * 193, 232, 183, 60), 100, ("ra", EXHAUST0 + i), t, None)                                       # 11-13
     for i, t in enumerate(["OEM", "Closed", "Open"])] +
    [((674, 232, 128, 60), 100, ("ra", COOL_ON), "On", None), ((812, 232, 128, 60), 100, ("ra", COOL_OFF), "Off", None),
     ((980, 232, 128, 60), 100, ("ra", VALET_ON), "On", None), ((1118, 232, 128, 60), 100, ("ra", VALET_OFF), "Off", None)] +
    [((24 + i * 310, 330, 300, 70), 100, a, t, " ") for i, (t, a) in enumerate(BOTTOM[:3])] +                 # 18-20
    [((956, 330, 300, 70), 100, BOTTOM[3][1], BOTTOM[3][0], " ")] +                                          # 21
    [((42, 98, 90, 56), 101, ("ra", AL_MINUS), "-", None), ((392, 98, 90, 56), 101, ("ra", AL_PLUS), "+", None),   # 22-23
     ((492, 98, 160, 56), 101, ("ra", AL_SET), "Set", None),                                                 # 24
     ((42, 220, 90, 56), 101, ("ra", ET_MINUS), "-", None), ((392, 220, 90, 56), 101, ("ra", ET_PLUS), "+", None),  # 25-26
     ((492, 220, 160, 56), 101, ("ra", ET_SET), "Set", None),                                                # 27
     ((702, 220, 140, 56), 101, ("ra", ET_ON), "On", None), ((852, 220, 140, 56), 101, ("ra", ET_OFF), "Off", None)] +  # 28-29
    [((42 + i * 193, 342, 183, 60), 101, ("ra", RAD0 + i), t, None) for i, t in enumerate(["OEM", "Closed", "Open"])] +  # 30-32
    [((270, 330, 240, 64), 102, ("ra", YES), "Yes", None), ((520, 330, 240, 64), 102, ("ra", NO), "No", None),     # 33-34
     ((770, 330, 240, 64), 102, ("goto", 103), "Generation...", None)] +                                     # 35
    [((175 + i * 315, 220, 300, 90), 103, ("ra", GEN1 + i), t, s)                                            # 36-38
     for i, (t, s) in enumerate([("Gen 1", "R0 / R1"), ("Gen 2", "R4 / F4"), ("Off", "send nothing")])])
LIT = set(range(18)) | {28, 29, 30, 31, 32, 36, 37, 38}
GREYABLE = set(range(18)) | set(range(18, 21)) | set(range(22, 33)) | {35}
TILE_SIZE = {k: 19 for k in range(5, 11)}
TILE_SIZE.update({k: 20 for k in range(18, 22)})
TILE_SIZE.update({22: 26, 23: 26, 25: 26, 26: 26, 36: 26, 37: 26, 38: 26})

CARDS = {100: [((24, 56, 640, 176), "Switchable Maps"), ((656, 56, 1256, 176), "Burbles"),
               ((24, 190, 640, 310), "Exhaust Flap"), ((656, 190, 950, 310), "Max Cooling"),
               ((962, 190, 1256, 310), "Valet Mode")],
         101: [((24, 56, 1256, 166), "Antilag RPM"), ((24, 178, 1256, 288), "Ethanol Override"),
               ((24, 300, 640, 420), "Radiator Flap")]}
VALUE_BOXES = [(142, 98, 240, 56), (142, 220, 240, 56)]
# Text models
T_HEAD, T_MSG = 60, 61
T_NOTE0 = 62          # 62-66 page 100 card notes, 67-69 page 101 card notes
T_SUB0 = 70           # 70-73 page 100 bottom tile subs
T_AL_VALUE, T_ET_VALUE, T_ANSWER, T_GEN = 74, 75, 76, 77
T_NAME, T_NAME_ON, T_NAME_GREY = 78, 83, 88   # a map button's name, 5 each: plain, lit, greyed (src/mgflasher.cpp fills one)
_T = tune_page.THEME[KIND]
STYLES = {"name": (20, True, _T["off_text"], "lm"), "name_on": (20, True, _T["on_text"], "lm"),
          "name_grey": (20, True, _T["grey_text"], "lm")}   # 20, as BM3's: eight letters ("Race Gas") fit the 107 px button


# A card's note ends at the card's right edge: the name before it is longer in other languages (2026-12-23).
TEXTS = ([(T_HEAD, 330, 26, 620, "note", 1), (T_MSG, 0, 444, W, "bar", 1)] +
         [(T_NOTE0 + i, box[2] - 18 - 260, box[1] + 21, 260, "note", 2) for i, (box, _name) in enumerate(CARDS[100])] +
         [(T_NOTE0 + 5 + i, box[2] - 18 - 400, box[1] + 21, 400, "note", 2) for i, (box, _name) in enumerate(CARDS[101])] +
         [(T_SUB0 + i, x, y + 50, w, "note", 1) for i, ((x, y, w, h), *_r) in enumerate(PLACES[18:22])] +
         [(T_AL_VALUE, 142, 126, 240, "big", 1), (T_ET_VALUE, 142, 248, 240, "big", 1),
          (T_ANSWER, 0, 420, W, "text", 1), (T_GEN, 0, 350, W, "text", 1)] +
         [(first + i, 44 + i * 117, 128, 103, style, 1) for first, style in   # 2 px inside the 107 px button
          ((T_NAME, "name"), (T_NAME_ON, "name_on"), (T_NAME_GREY, "name_grey")) for i in range(5)])
EXAMPLE = {(100, T_HEAD): "Custom Code 7.3  -  Gen 2 (R4/F4)  -  Ethanol 32 %", (100, T_NOTE0): "Slot 2",
           (100, T_NOTE0 + 1): "OEM", (100, T_NOTE0 + 2): "OEM", (100, T_NOTE0 + 3): "Off", (100, T_NOTE0 + 4): "Off",
           (100, T_SUB0): "2500 RPM", (100, T_SUB0 + 1): "Off, 80 %", (100, T_SUB0 + 2): "OEM",
           (100, T_SUB0 + 3): "Gen 2 (R4/F4)", (101, T_NOTE0 + 5): "now 2500 RPM", (101, T_NOTE0 + 6): "now Off, 80 %",
           (101, T_NOTE0 + 7): "OEM  (Gen 2 only)", (101, T_AL_VALUE): "3000 RPM", (101, T_ET_VALUE): "85 %",
           (101, T_HEAD): "- and + choose, Set sends.  Set is the only tile that changes the car.",
           (100, T_NAME): "Slot 0", (100, T_NAME + 1): "Slot 1", (100, T_NAME_ON + 2): "Slot 2", (100, T_NAME + 3): "Slot 3",
           (100, T_NAME + 4): "Slot 4"}
QUESTION = ["MGFlasher changes your MG Flasher tune's live settings: maps, burbles, cooling, antilag and more.",
            "Answer Yes only for Custom Code 7.3 to 7.3.4. Never on MHD, bootmod3 or a stock car.",
            "The app can't check this itself: your answer is the only protection. Nothing is sent until Yes."]


def background(page):
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    t = tune_page.THEME[KIND]
    for box, name in CARDS.get(page, []):
        tune_page.card(d, KIND, box, name)
    if page == 101:
        for x, y, w, h in VALUE_BOXES:
            d.rounded_rectangle([x, y, x + w - 1, y + h - 1], 10, fill=t["tile"])
    if page in (102, 103):
        if page == 102:
            if tune_page.mg_logo_available():
                lg = tune_page.logo(tune_page.MG_LOGO, 70)
                im.alpha_composite(lg, (W // 2 - lg.width // 2, 100 - lg.height // 2))
            else:
                d.text((W // 2, 100), "MG Flasher", font=fs_tiles.font(34, True), fill=t["text"], anchor="mm")
            d.text((W // 2, 168), "Does this car run MG Flasher Custom Code 7.3?", font=fs_tiles.font(30, True),
                   fill=t["text"], anchor="mm")
            for i, line in enumerate(QUESTION):
                d.text((W // 2, 214 + 28 * i), line, font=fs_tiles.font(18), fill=t["dim"], anchor="mm")
        else:
            d.text((W // 2, 120), "Choose your DME generation", font=fs_tiles.font(30, True), fill=t["text"],
                   anchor="mm")
            d.text((W // 2, 160), "Custom Code 7.3 - 7.3.4.  The first two characters of your A2L / software name.",
                   font=fs_tiles.font(18), fill=t["dim"], anchor="mm")
    tune_page.footer(d, KIND, "MG Flasher")
    return im


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None,
                   state=lambda k: "on" if k in (2, 5, 11, 15, 17, 29, 30, 37) else None)
