"""MDrive: G-force and dyno in one app (issue #27). Trip
and Health were dropped 2026-12-18: MLaunch and MBoost already show those; Units went with them.
Engine Health (2026-12-19): a fourth
strip view, 103, filled from src/mdrive_health_worker.c's reads.
Tyres (2026-12-21, MTyres merged into MDrive): a fifth strip view, 104, MTyres' car and tyres
- its button opens Options (below), OPTION's raw view shows the raw words.
Built with tools/tune_app.py the MHybrid way: every page is the plain picture plus real buttons; src/dash_screen.c
draws it all.

Side strip (2026-12-18): ONE iDrive page (100)
with G-Force / Dyno / Record buttons on the left, like M Apps. A strip press only switches the view (VIEWS 100-102):
the plugin shows that view's picture (model M_VIEW), lights its strip button and fills its texts.
OPTION has "Show car's raw values" and "All back to default".
Tyres' side readings and Options (2026-12-24): three engine readings down each side of the car (MTyres' six
slots), and the Tyres button opens Options: view 105, not on the strip, twelve buttons that each step one setting.
Usage (from native/): python tools/make_mdrive.py [preview dir]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_tiles  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402
import tune_page  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME = "MDrive", "hybrid", 207, "DRIVE", "Drive"
T = tune_page.THEME[KIND]
BG = T["bg"]
W, H = 1280, 480
PAGES = (100,)
PARENT = {}
VIEWS = (100, 101, 102, 103, 104)
TITLE = {100: "MDrive"}
VIEW_TITLE = {100: "G-Force", 101: "Dyno", 102: "Record", 103: "Health", 104: "Tyres", 105: "Options", 106: "Recording",
              107: "Replay"}
GOTO = {100: 10}
# raAction ids (src/mdrive.cpp): strip 41-45; BUTTON 50 is Reset on G-Force / Dyno, Start / Stop on Record, Read
# again on Health, Options on Tyres and Back on Options.
DEFAULTS, STRIP0, BUTTON_PRESS, RAW = 47, 41, 50, 53
TYRE_TEMP, TYRE_COLD, TYRE_HOT = 52, 54, 55   # the user's own tyre limits (2026-12-23): each press is the next step
OPT0 = 56   # 56-67: Options' twelve buttons, each press is that setting's next step
OPTIONS_VIEW = 105
OPTION_NAMES = ["Temperature", "Pressure", "Tyre cold below", "Tyre hot above", "Tyre pressure low below",
                "Tyre pressure high above", "Left 1", "Left 2", "Left 3", "Right 1", "Right 2", "Right 3"]
OPT_TILE = [(116 + (i % 4) * 288, 70 + (i // 4) * 132, 274, 118) for i in range(len(OPTION_NAMES))]
OPT_DIR = 68   # Options' "Change: up / down" beside Back: which way the twelve step (2026-12-25)
# A recording's summary (2026-12-26): view 106, not on the strip, Record stays lit.
# No new button, text or picture place: it uses Options' grid. The first place is a button on Record ("View
# recordings") and on Recording (which one; a press is the next older); the other eleven are plain boxes whose
# values are Options' texts.
SUMMARY_VIEW = 106
SUMMARY_NAMES = ["Length", "Top speed", "Peak power", "Peak torque", "Peak left", "Peak right", "Peak accel", "Peak brake",
                 "Engine speed", "Boost", "Oil temp"]
# Replay (2026-12-26): Recording's second place is a button too, "Replay"; the recording's length, which had
# that box, is the value on it. It opens view 107 (not on the strip, Record stays lit): the Dyno's picture, graph
# and texts under the name "Replay", filled from the recording's rows. No new button, text or picture place.
REPLAY_VIEW = 107
OPTIONS = [("Show car's raw values", ("ra", RAW)), ("Tyres: change C / F", ("ra", TYRE_TEMP)), ("Tyres: change cold limit", ("ra", TYRE_COLD)),
           ("Tyres: change hot limit", ("ra", TYRE_HOT)), ("All back to default", ("ra", DEFAULTS))]

# M Apps' strip (tools/make_mapps.py): 92 px rail under the header, buttons with 4 px gaps.
BAND, RAIL_W, GAP = 44, 92, 4
STRIP_H = (H - BAND - GAP * (len(VIEWS) + 1)) // len(VIEWS)
STRIP = [(GAP, BAND + GAP + k * (STRIP_H + GAP), RAIL_W - 2 * GAP, STRIP_H) for k in range(len(VIEWS))]
BUTTON = (1010, 6, 246, 46)   # top right (MHybrid's place)
DIR_BUTTON = (BUTTON[0] - BUTTON[2] - 10,) + BUTTON[1:]
PLACES = ([(STRIP[k], 100, ("ra", STRIP0 + k), VIEW_TITLE[v], None) for k, v in enumerate(VIEWS)] +   # 0-4
          [(BUTTON, 100, ("ra", BUTTON_PRESS), "", None)] +                                         # 5
          [(box, 100, ("ra", OPT0 + i), "", None) for i, box in enumerate(OPT_TILE)] +              # 6-17: drawn on Options only
          [(DIR_BUTTON, 100, ("ra", OPT_DIR), "", None)])                                           # 18: Options only too
TILE_SIZE = {k: 17 for k in range(len(VIEWS))}
LIT = set(range(len(VIEWS)))
GREYABLE = set()

# The pages' style (2026-12-22): values in corner brackets with
# a small unit beside them and a thin line under them, faint rings behind, an icon on each strip button, the status
# under the view's name. Units are drawn (or, where they change, are their own text / picture), so the plugin's
# texts are the numbers alone.
STYLES = {"huge": (50, True, T["text"], "lm"), "line": (19, False, T["dim"], "lm")}   # line: the Dyno summary, readable from the seat
GREEN, BLUE, AMBER, OFF, DIM, TEXT, LINE = T["on"], T["blue"], T["warn"], T["off"], T["dim"], T["text"], T["line"]
# G-Force: a circle (+-1.5 g) with a dot on a 25 x 25 grid of 0.125 g steps (2026-12-23: 0.25 g steps hardly moved
# in normal driving), small dots where it was before (the trail) and a mark on each axis at that side's peak.
CIRCLE = (150, 98, 340, 340)
G_STEPS, G_MAX = 25, 1.5
DOT_R = 13
GHOSTS, GHOST_R, MARK_W = 6, 5, 18
G_LIVE = [(560, 66, 330, 104), (916, 66, 330, 104)]
G_PEAK = [(560 + (i % 3) * 232, 196 + (i // 3) * 104, 218, 90) for i in range(5)]
# Dyno (2026-12-23: a live power graph, one smooth filled outline, not steps): the
# power of the last 12 seconds, newest on the right, 60 columns. A column's top slopes from the height before it to
# its own, so the columns join into one line: (COL_STEPS + 1)^2 pictures. Full height = the highest power seen.
GX, GY, COL_W, GH, COLS, COL_STEPS = 716, 84, 9, 290, 60, 20
SAND, SAND_EDGE = (226, 196, 132), (255, 238, 190)   # the graph's own warm colour, never recoloured by an accent
D_POWER, D_TORQUE, D_RPM, D_PEAKS = (116, 66, 250, 104), (382, 66, 250, 104), (116, 186, 516, 96), [(116 + i * 176, 298, 164, 104) for i in range(3)]
# Record: the state, and the kept recordings' sizes (oldest first). The state's box starts right of "View
# recordings" (Options' first place and its knob ring); the rest stays centred where it was (REC_MID).
REC_BOX, REC_SLOTS, REC_MID = (410, 96, 582, 150), [(380 + i * 126, 284, 108, 62) for i in range(5)], 686

# Image models over the backgrounds (tools/tune_app.py EXTRA): 700 page, 710-713 tiles, 770-773 rings.
# M_VIEW: the shown view's picture (I_VIEW0 + view - 100), under the dot, the bars and the tiles.
M_VIEW, M_GHOST0, M_DOT, M_MARK0, M_COL0 = 810, 811, 820, 821, 830
I_VIEW0, I_COL0, I_MARK0, I_DOT0, I_GHOST0 = 57280, 61000, 57800, 58000, 58700
# Options' first place as a button of Record (+0, its words are a text) and of Recording (+1); its second place
# as Recording's Replay button (+2)
I_REC_TILE0 = 57290
# Health: one bar per band (M_HBAR0 + n) and a box for each cylinder's misfires (M_MIS0 + c; its picture carries the
# cylinder's number: I_MIS0 + c, with misfires I_MISBAD0 + c).
M_HBAR0, M_MIS0, M_MISN0 = 900, 920, 930
I_HBAR0, I_HBARBAD0, I_MIS0, I_MISBAD0, I_MISN0, I_MISNBAD0 = 57600, 57630, 57660, 57666, 57672, 57684

# Text models (src/mdrive.cpp); 81 is the button model, so it is skipped.
(T_STATUS, T_BUTTON, T_RAW, T_GLAT, T_GLON, T_GPEAK0, T_KW, T_NM, T_RPM, T_PEAK_KW, T_PEAK_NM, T_RUNS,
 T_REC_STATE, T_REC_FILES) = (60, 61, 62, 64, 65, 66, 71, 72, 73, 74, 75, 76, 77, 78)
# Health: engine light km, misfires per cylinder (82-87, skipping the button model 81), one text per band (88-101).
T_MIL, T_MIS0, T_BAND0 = 79, 82, 88
BAND_NAMES = [("Coolant", ["below 98", "98-112", "113-120", "121-125", "above 125"]),
              ("Oil", ["below 80", "80-110", "110-135", "135-150"]),
              ("Gearbox", ["below 80", "80-109", "110-124", "125-129", "above 129"])]
BAND_ROW_Y, BAND_ROW_GAP, BAND_X0, BAND_CELL = 204, 86, 270, 196
HBAR_W, HBAR_H, HBAR_STEPS = 170, 6, 20
MIS_X0, MIS_Y, MIS_CELL, MIS_W, MIS_H = 116, 92, 128, 112, 62
# More than 6 cylinders (V8 / V12, 2026-12-19): a narrower row of 12 boxes, texts 102-113.
T_MISN0, MISN_CELL, MISN_W = 102, 95, 85
BAND_CELLS = [(g, i) for g, (_, names) in enumerate(BAND_NAMES) for i in range(len(names))]
# Tyres: the car in the middle, a tyre's pressure and temperature in a box beside each wheel with a line to it, a red
# frame (M_CORNER0 + w) when the car flags that wheel. Texts 114-117 pressures, 118-121 temperatures; the pressure's
# unit is a picture (M_TUNIT: bar or psi beside all four at once, one model; a look needs the room, tools/fs_pack.py).
CAR_FILE = Path(__file__).resolve().parents[1] / "art" / "mdrive" / "tyres_car.png"   # the car picture, no badges
CAR = (593, 62, 194, 400)
WHEEL_AT = [(31, 121), (211, 121), (31, 373), (211, 373)]   # FL FR RL RR centres in the 242 px wide picture
TYRE_BOX = [(372, 100, 160, 96), (848, 100, 160, 96), (372, 302, 160, 96), (848, 302, 160, 96)]
CORNER_BOX = [(x - 6, y - 6, w + 12, h + 12) for x, y, w, h in TYRE_BOX]
M_CORNER0, I_CORNER_RED, M_TUNIT, I_UNIT_BAR, I_UNIT_PSI = 960, 57700, 970, 57701, 57702
# The line under a tyre's values takes the colour of its temperature (2026-12-23): no value, cold, good, hot.
M_TBAND0, I_TBAND0 = 980, 57710
TBAND = (14, -10, -28, 5)   # in the box: x, y from the bottom, width against the box, height
TUNIT = (110, 28, 46, 28)   # in the box: x, y, w, h
UNIT_AT = [(x + TUNIT[0], y + TUNIT[1]) for x, y, _w, _h in TYRE_BOX]
UNITS = (*UNIT_AT[0], UNIT_AT[3][0] - UNIT_AT[0][0] + TUNIT[2], UNIT_AT[3][1] - UNIT_AT[0][1] + TUNIT[3])   # around all four
T_PRESS0, T_TEMP0, T_SLOT0 = 114, 118, 122
# A second line, under the pressure, takes its colour from the user's pressure limits: none, good, low, high.
M_PBAND0, I_PBAND0, RED = 990, 57720, (230, 40, 40)
PBAND = (14, 57, -28, 3)   # in the box: x, y, width against the box, height
# Three readings down each side of the car (2026-12-24): name, value and unit are texts, they follow the
# reading chosen in Options. Options' twelve values are texts on its buttons.
SIDE_BOX = [(118, 72 + 114 * i, 232, 96) for i in range(3)] + [(1028, 72 + 114 * i, 222, 96) for i in range(3)]
T_SNAME0, T_SVALUE0, T_SUNIT0, T_OPT0, T_OPT_DIR = 127, 133, 139, 145, 157
G_PEAKS = ["Left", "Right", "Accel", "Brake", "Combined"]
RIGHT = 2
TEXTS = ([(T_STATUS, 204, 37, 790, "note", 0), (T_RAW, 110, 468, 1150, "line", 0),
          (T_BUTTON, BUTTON[0], BUTTON[1] + BUTTON[3] // 2, BUTTON[2], "button", 1)] +
         [(m, x + 14, y + 62, 150, "huge", RIGHT) for m, (x, y, _w, _h) in zip((T_GLAT, T_GLON), G_LIVE)] +
         [(T_GPEAK0 + i, x + 14, y + 56, 90, "detail", RIGHT) for i, (x, y, _w, _h) in enumerate(G_PEAK)] +
         [(T_KW, D_POWER[0] + 14, D_POWER[1] + 62, 110, "huge", RIGHT), (T_NM, D_TORQUE[0] + 14, D_TORQUE[1] + 62, 110, "huge", RIGHT),
          (T_RPM, D_RPM[0] + 14, D_RPM[1] + 58, 130, "value", RIGHT),
          *[(t, x + 6, y + 62, 92, "huge", RIGHT) for t, (x, y, _w, _h) in zip((T_PEAK_KW, T_PEAK_NM, T_RUNS), D_PEAKS)]] +
         [(T_REC_STATE, REC_BOX[0] + 120, REC_BOX[1] + 75, 440, "value", 0), (T_REC_FILES, 150, 262, 1072, "text", 1)] +
         [(T_SLOT0 + i, x + 4, y + 43, w - 8, "button", 1) for i, (x, y, w, _h) in enumerate(REC_SLOTS)] +
         [(T_MIL, 746, 76, 500, "text", RIGHT)] +
         [(T_MIS0 + c, MIS_X0 + c * MIS_CELL + 40, MIS_Y + 31, MIS_W - 54, "detail", RIGHT) for c in range(6)] +
         [(T_MISN0 + c, MIS_X0 + c * MISN_CELL + 26, MIS_Y + 31, MISN_W - 36, "big", RIGHT) for c in range(12)] +
         [(T_BAND0 + n, BAND_X0 + i * BAND_CELL + 90, BAND_ROW_Y + g * BAND_ROW_GAP + 22, 80, "text", RIGHT)
          for n, (g, i) in enumerate(BAND_CELLS)] +
         [(T_PRESS0 + i, x + 10, y + 34, 94, "huge", RIGHT) for i, (x, y, _w, _h) in enumerate(TYRE_BOX)] +
         [(T_TEMP0 + i, x + 34, y + 70, 112, "unit", 0) for i, (x, y, _w, _h) in enumerate(TYRE_BOX)] +
         [(T_SNAME0 + i, x + 14, y + 18, w - 28, "note", 0) for i, (x, y, w, _h) in enumerate(SIDE_BOX)] +
         [(T_SVALUE0 + i, x + 14, y + 54, 120, "value", RIGHT) for i, (x, y, _w, _h) in enumerate(SIDE_BOX)] +
         [(T_SUNIT0 + i, x + 142, y + 60, 70, "unit", 0) for i, (x, y, _w, _h) in enumerate(SIDE_BOX)] +
         [(T_OPT_DIR, DIR_BUTTON[0], DIR_BUTTON[1] + DIR_BUTTON[3] // 2, DIR_BUTTON[2], "button", 1)] +
         [(T_OPT0 + i, x + 6, y + 74, w - 12, "button", 1) for i, (x, y, w, _h) in enumerate(OPT_TILE)])   # 20 px: a long translated reading name fits
EXAMPLE = {(100, T_BUTTON): "Reset peaks", (100, T_GLAT): "0.42", (100, T_GLON): "-0.18",
           (100, T_STATUS): "G-force from the car - not confirmed yet",
           (101, T_BUTTON): "Reset", (101, T_KW): "214", (101, T_RUNS): "287", (101, T_NM): "350",
           (101, T_RPM): "4,200", (101, T_PEAK_KW): "302",
           (101, T_PEAK_NM): "410", (101, T_RAW): "Peak 302 hp (225 kW) at 5,800 rpm   Peak 410 Nm at 2,900 rpm   Last run 287 hp, best run 302 hp", (101, T_STATUS): "Estimate from the car's torque value",
           (102, T_BUTTON): "Stop recording", (102, T_REC_STATE): "Recording  2:14", (102, T_REC_FILES):
           "drive-3.csv, 0.4 MB.  Saved recordings come with Get diagnostics.",
           (103, T_BUTTON): "Read again", (103, T_MIL): "Engine light on for 0 km",
           (103, T_STATUS): "Read 14:32.  Since the last engine software update.",
           (104, T_STATUS): "Waiting for the car"}
for _i, _v in enumerate(["1.8 MB", "2.0 MB", "0.4 MB", "empty", "empty"]):
    EXAMPLE[(102, T_SLOT0 + _i)] = _v
EXAMPLE[(102, T_OPT0)], EXAMPLE[(SUMMARY_VIEW, T_BUTTON)] = "View recordings", "Back"
EXAMPLE.update({(REPLAY_VIEW, _m): _v for (_p, _m), _v in list(EXAMPLE.items()) if _p == 101})
EXAMPLE[(REPLAY_VIEW, T_BUTTON)], EXAMPLE[(REPLAY_VIEW, T_STATUS)] = "Stop", "drive-7.csv  0:12"
for _i, _v in enumerate(["drive-7   1 / 5", "12:40", "187 km/h", "302 hp", "410 Nm", "0.97 g", "0.92 g", "0.44 g", "1.02 g",
                         "6,850 rpm", "1.4 bar", "112°C"]):
    EXAMPLE[(SUMMARY_VIEW, T_OPT0 + _i)] = _v
for _c, _v in enumerate([0, 0, 2, 0, 0, 0]):
    EXAMPLE[(103, T_MIS0 + _c)] = str(_v)
for _n, (_g, _i) in enumerate(BAND_CELLS):
    EXAMPLE[(103, T_BAND0 + _n)] = f"{[[91, 8, 1, 0, 0], [18, 79, 3, 0], [25, 74, 1, 0, 0]][_g][_i]:.1f} %"
EXAMPLE[(104, T_BUTTON)], EXAMPLE[(105, T_BUTTON)], EXAMPLE[(105, T_OPT_DIR)] = "Options", "Back", "Change: up"
EXAMPLE[(104, T_RAW)] = "Cold below 25°C, hot above 80°C   Low below 1.8 bar, high above 3.2 bar"
for _i, (_n, _v, _u) in enumerate([("Intake air", "31", "°C"), ("Oil pressure", "4.2", "bar"), ("Rail pressure", "--", "bar"),
                                   ("Oil temp", "104", "°C"), ("Coolant", "92", "°C"), ("Trans temp", "78", "°C")]):
    EXAMPLE[(104, T_SNAME0 + _i)], EXAMPLE[(104, T_SVALUE0 + _i)], EXAMPLE[(104, T_SUNIT0 + _i)] = _n, _v, _u
for _i, _v in enumerate(["°C", "bar", "25°C", "80°C", "1.8 bar", "3.2 bar", "Intake air", "Oil pressure", "Rail pressure",
                         "Oil temp", "Coolant", "Trans temp"]):
    EXAMPLE[(105, T_OPT0 + _i)] = _v
for _i, (_p, _t) in enumerate([("2.4", "40°C"), ("2.4", "41°C"), ("2.5", "38°C"), ("2.5", "39°C")]):
    EXAMPLE[(104, T_PRESS0 + _i)], EXAMPLE[(104, T_TEMP0 + _i)] = _p, _t
for _i, _v in enumerate(["0.61", "0.58", "0.44", "0.97", "1.02"]):
    EXAMPLE[(100, T_GPEAK0 + _i)] = _v


K = 3   # fine lines, circles and icons are drawn this many times bigger and scaled down, so their edges are smooth


class Art:
    """A see-through picture: smooth line work (drawn K times bigger) with words on top."""
    def __init__(self, w=W, h=H):
        self.size, self.words = (w, h), []
        self.big = Image.new("RGBA", (w * K, h * K), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.big)

    def line(self, points, colour, width=1.0, alpha=255):
        self.d.line([(x * K, y * K) for x, y in points], fill=tuple(colour) + (alpha,), width=max(1, round(width * K)), joint="curve")

    def circle(self, cx, cy, r, colour, width=1.0, alpha=255, fill=False):
        box = [(cx - r) * K, (cy - r) * K, (cx + r) * K, (cy + r) * K]
        if fill:
            self.d.ellipse(box, fill=tuple(colour) + (alpha,))
        else:
            self.d.ellipse(box, outline=tuple(colour) + (alpha,), width=max(1, round(width * K)))

    def bar(self, x, y, w, h, colour, alpha=255, r=2):
        self.d.rounded_rectangle([x * K, y * K, (x + w) * K, (y + h) * K], r * K, fill=tuple(colour) + (alpha,))

    def text(self, x, y, words, size, colour=None, bold=False, anchor="lm", room=0):
        """room: how wide a translation may be here (tools/lang_draw.py); the English does not use it."""
        self.words.append((x, y, words, size, colour or DIM, bold, anchor, room))

    def brackets(self, x, y, w, h, c=10):
        for px, py, dx, dy in ((x, y, 1, 1), (x + w, y, -1, 1), (x, y + h, 1, -1), (x + w, y + h, -1, -1)):
            self.line([(px + dx * c, py), (px, py), (px, py + dy * c)], DIM, 1, 190)

    def box(self, box, name, unit=None, unit_at=None, line=GREEN, track=True, name_size=15):
        """A value's frame: corner brackets, its name, the unit where the number ends, a thin line along the bottom."""
        x, y, w, h = box
        self.brackets(x, y, w, h)
        if name:
            self.text(x + 14, y + 18, name, name_size, room=w - 28)
        if unit:
            self.text(x + unit_at[0], y + unit_at[1], unit, unit_at[2])
        if track:
            self.bar(x + 14, y + h - 9, w - 28, 3, line)

    def rings(self, cx, cy, radii=(150, 250, 350)):
        for r in radii:
            self.circle(cx, cy, r, DIM, 1, 30)
        self.line([(cx, 50), (cx, H)], DIM, 1, 22)
        self.line([(RAIL_W + 8, cy), (W, cy)], DIM, 1, 22)

    def picture(self):
        im = self.big.resize(self.size, Image.LANCZOS)
        d = ImageDraw.Draw(im)
        for x, y, words, size, colour, bold, anchor, d.room in self.words:
            d.text((x, y), words, font=fs_tiles.font(size, bold), fill=tuple(colour), anchor=anchor)
        return im


def background(page):
    """The one iDrive page's own picture: empty (each view's picture is drawn over it)."""
    return Image.new("RGBA", (W, H), (0, 0, 0, 0))


def view(page, strip=True):
    """One view's picture: its name, the frames and names of its values and the strip's edge. strip=False: for the
    MTyres app (tools/make_mtyres.py), which has no strip and whose header already says Tyres."""
    a = Art()
    if strip:
        a.line([(RAIL_W + 2, BAND + GAP), (RAIL_W + 2, H - GAP)], LINE)
    if strip or page != 104:
        a.line([(190, 8), (190, 42)], LINE)
        a.text(204, 17, VIEW_TITLE[page], 20, TEXT, True, room=400)
    if page == 100:
        x, y, w, h = CIRCLE
        cx, cy, reach = x + w // 2, y + h // 2, w // 2 - DOT_R
        a.rings(cx, cy, (250, 350, 450))
        for g in (1.5, 1.0, 0.5):
            r = g / G_MAX * reach
            a.circle(cx, cy, r, DIM, 1.4 if g == 1.5 else 1, 170 if g == 1.5 else 100)
            a.text(cx + r - 5, cy - 10, f"{g:g}", 12, anchor="rm")
        a.line([(cx - reach - 12, cy), (cx + reach + 12, cy)], DIM, 1, 100)
        a.line([(cx, cy - reach - 12), (cx, cy + reach + 12)], DIM, 1, 100)
        a.text(cx, cy - reach - 22, "BRAKE", 12, anchor="mm", room=200)
        a.text(cx, cy + reach + 22, "ACCEL", 12, anchor="mm", room=200)
        for box, name in zip(G_LIVE, ("Sideways", "Forward / back")):
            a.box(box, name, "g", (172, 70, 23))
        for box, name in zip(G_PEAK, G_PEAKS):
            a.box(box, "Peak " + name.lower(), "g", (110, 62, 15), BLUE)
    elif page in (101, REPLAY_VIEW):
        a.box(D_POWER, "Power", "hp", (132, 70, 23), name_size=21)   # 2026-12-23: names and scale readable from the seat
        a.box(D_TORQUE, "Torque", "Nm", (132, 70, 23), name_size=21)
        a.box(D_RPM, "Engine speed", "rpm", (152, 64, 23), BLUE, name_size=21)
        for box, name, unit in zip(D_PEAKS, ("Peak power", "Peak torque", "Last run"), ("hp", "Nm", "hp")):   # 2026-12-23: boxes like the live values
            a.box(box, name, unit, (106, 70, 20), BLUE, name_size=21)
        wide = COLS * COL_W
        a.brackets(GX - 74, GY - 22, wide + 88, GH + 44)
        for j in range(5):
            a.line([(GX, GY + GH * j / 4), (GX + wide, GY + GH * j / 4)], DIM, 1, 80 if j == 4 else 22)
            a.text(GX - 8, GY + GH * j / 4, ("100%", "75", "50", "25", "0")[j], 21, TEXT, anchor="rm")
        for k in range(0, COLS + 1, 5):   # one upright line a second
            a.line([(GX + k * COL_W, GY), (GX + k * COL_W, GY + GH)], DIM, 1, 34)
    elif page == 102:
        x, y, w, h = REC_BOX
        a.rings(REC_MID, 262)
        a.brackets(x, y, w, h, 14)
        a.circle(x + 66, y + 75, 30, DIM, 1.5, 170)
        a.circle(x + 66, y + 75, 15, (234, 56, 48), fill=True)
        for i, (sx, sy, sw, sh) in enumerate(REC_SLOTS):
            a.brackets(sx, sy, sw, sh, 8)
            a.text(sx + sw // 2, sy + 19, f"Recording {i + 1}", 13, anchor="mm", room=sw - 12)
        a.text(REC_MID, 384, "Records the live values 5 times a second while on, whatever page is shown.", 15, anchor="mm", room=900)
        a.text(REC_MID, 408, "Up to 5 recordings are kept (2 MB, about 1.5 hours, each); the oldest goes first.", 15, anchor="mm", room=900)
    elif page == SUMMARY_VIEW:
        for box, name in zip(OPT_TILE[2:], SUMMARY_NAMES[1:]):   # the length is the value on the Replay button
            a.box(box, name, line=BLUE, name_size=17)
    elif page == 104:
        cx, cy = CAR[0] + CAR[2] // 2, CAR[1] + CAR[3] // 2
        a.rings(cx, cy)
        scale = CAR[2] / 242
        for (x, y, w, h), (px, py) in zip(TYRE_BOX, WHEEL_AT):
            left = x < cx
            a.box((x, y, w, h), None, track=False)
            ex, ey = (x + w + 10 if left else x - 10), y + 48
            wx, wy = CAR[0] + (px + (-27 if left else 27)) * scale, CAR[1] + py * scale
            a.line([(ex, ey), (ex + (24 if left else -24), ey), (wx, wy)], DIM, 1, 170)
            a.circle(wx, wy, 3, DIM, fill=True)
            tx, ty = x + 20, y + 70   # a thermometer before the temperature
            a.d.rounded_rectangle([(tx - 2) * K, (ty - 10) * K, (tx + 2) * K, (ty + 4) * K], 2 * K, outline=tuple(DIM) + (255,), width=K)
            a.d.ellipse([(tx - 4) * K, (ty + 2) * K, (tx + 4) * K, (ty + 10) * K], outline=tuple(DIM) + (255,), width=K)
        for box in SIDE_BOX:
            a.box(box, None, line=BLUE)
        car = Image.open(CAR_FILE).convert("RGBA").resize((CAR[2] * K, CAR[3] * K), Image.LANCZOS)
        a.big.alpha_composite(car, (CAR[0] * K, CAR[1] * K))
    elif page == 103:
        a.text(MIS_X0, 76, "Misfires per cylinder", 15, room=600)
        a.text(MIS_X0, 186, "Time spent at each temperature (\u00b0C)", 15, room=600)
        for g, (name, names) in enumerate(BAND_NAMES):
            y = BAND_ROW_Y + g * BAND_ROW_GAP
            a.brackets(MIS_X0, y, 1130, 74, 8)
            a.text(MIS_X0 + 16, y + 37, name, 20, TEXT, True, room=BAND_X0 - MIS_X0 - 26)
            for i, band in enumerate(names):
                a.text(BAND_X0 + i * BAND_CELL, y + 22, band, 15, room=100)
    return a.picture()


def rec_tile(name):
    """Options' first button place on Record and on Recording, and its second on Recording (Replay): a plain button,
    its name along the top as Options'."""
    w, h = OPT_TILE[0][2:]
    im = tune_page.tile(KIND, w, h, "")
    a = Art(w, h)
    if name:
        a.text(w / 2, 26, name, 17, anchor="mm", room=w - 12)
    im.alpha_composite(a.picture())
    return im


def corner_red(w, h):
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(im).rounded_rectangle([1, 1, w - 2, h - 2], 12, outline=(230, 40, 40), width=4)
    return im


def unit_word(word):
    """The pressure unit beside all four tyres: one picture, clear between them."""
    a = Art(TUNIT[2], TUNIT[3])
    a.text(0, TUNIT[3] // 2, word, 20)
    im = Image.new("RGBA", UNITS[2:], (0, 0, 0, 0))
    for x, y in UNIT_AT:
        im.alpha_composite(a.picture(), (x - UNITS[0], y - UNITS[1]))
    return im


def dot(i, j):
    """The dot at grid column i (left to right), row j (top = braking, bottom = accelerating), with a halo."""
    x, y, w, h = CIRCLE
    step = (w // 2 - DOT_R) / ((G_STEPS - 1) / 2)
    cx, cy = w // 2 + (i - G_STEPS // 2) * step, h // 2 + (j - G_STEPS // 2) * step
    a = Art(w, h)   # a flat halo, not a blurred glow: 625 blurred dots made the screen file 1.6 MB bigger (2026-12-23)
    a.circle(cx, cy, DOT_R + 6, (230, 60, 40), alpha=70, fill=True)
    a.circle(cx, cy, DOT_R, (232, 62, 42), fill=True)
    a.circle(cx, cy, DOT_R, (255, 255, 255), 2)
    return a.picture()


def ghost(i, j):
    """Where the dot was: a small dim dot at the same grid place."""
    x, y, w, h = CIRCLE
    step = (w // 2 - DOT_R) / ((G_STEPS - 1) / 2)
    cx, cy = w // 2 + (i - G_STEPS // 2) * step, h // 2 + (j - G_STEPS // 2) * step
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(im).ellipse([cx - GHOST_R, cy - GHOST_R, cx + GHOST_R, cy + GHOST_R], fill=(232, 62, 42, 120))
    return im


def mark_box(side):
    """A peak mark's strip along its half of an axis: left, right, accel (down), brake (up)."""
    x, y, w, h = CIRCLE
    cx, cy, reach = x + w // 2, y + h // 2, w // 2 - DOT_R
    return [(cx - reach - 4, cy - MARK_W // 2, reach + 4, MARK_W), (cx, cy - MARK_W // 2, reach + 4, MARK_W),
            (cx - MARK_W // 2, cy, MARK_W, reach + 4), (cx - MARK_W // 2, cy - reach - 4, MARK_W, reach + 4)][side]


def mark(side, n):
    """The peak mark n grid steps (1 to half the grid) from the centre."""
    _x, _y, w, h = mark_box(side)
    at = round(n * (CIRCLE[2] // 2 - DOT_R) / (G_STEPS // 2))
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if side < 2:
        px = at if side == 1 else w - 1 - at
        d.rectangle([px - 1, 0, px + 1, h - 1], fill=tuple(BLUE) + (255,))
    else:
        py = at if side == 2 else h - 1 - at
        d.rectangle([0, py - 1, w - 1, py + 1], fill=tuple(BLUE) + (255,))
    return im


def column(before, step):
    """One column of the power graph: filled under a top that slopes from the column before (before / COL_STEPS of
    the height) to its own (step / COL_STEPS), with a bright edge along it."""
    k = 4
    im = Image.new("RGBA", (COL_W * k, GH * k), (0, 0, 0, 0))
    if before or step:
        y0, y1 = (GH - GH * before / COL_STEPS) * k, (GH - GH * step / COL_STEPS) * k
        d = ImageDraw.Draw(im)
        d.polygon([(0, y0), (COL_W * k, y1), (COL_W * k, GH * k), (0, GH * k)], fill=SAND + (150,))
        d.line([(-k, y0 - (y1 - y0) / COL_W), (COL_W * k + k, y1 + (y1 - y0) / COL_W)], fill=SAND_EDGE + (255,), width=3 * k)
    return im.resize((COL_W, GH), Image.LANCZOS)


def tband(w, colour, h=TBAND[3]):
    a = Art(w, h)
    a.bar(0, 0, w, h, colour, r=2)
    return a.picture()


def hbar(step, bad):
    """A band's share: filled step/HBAR_STEPS from the left; bad bands orange (the accent recolours it)."""
    a = Art(HBAR_W, HBAR_H)
    a.bar(0, 0, HBAR_W, HBAR_H, OFF, r=3)
    if step:
        a.bar(0, 0, max(6, HBAR_W * step // HBAR_STEPS), HBAR_H, fs_tiles.ORANGE if bad else BLUE, r=3)
    return a.picture()


def mis_box(c, bad, w=MIS_W):
    """A cylinder's frame: its number, and a line that is green without misfires and orange with."""
    a = Art(w, MIS_H)
    narrow = w < MIS_W
    a.brackets(0, 0, w - 1, MIS_H - 1, 7 if narrow else 8)
    a.text(10 if narrow else 14, 31, str(c + 1), 14 if narrow else 16)
    a.bar(9 if narrow else 12, MIS_H - 8, w - (18 if narrow else 24), 3, fs_tiles.ORANGE if bad else GREEN)
    return a.picture()


dots = {I_DOT0 + j * G_STEPS + i: dot(i, j) for j in range(G_STEPS) for i in range(G_STEPS)}
ghosts = {I_GHOST0 + j * G_STEPS + i: ghost(i, j) for j in range(G_STEPS) for i in range(G_STEPS)}
marks = [{I_MARK0 + side * (G_STEPS // 2) + n - 1: mark(side, n) for n in range(1, G_STEPS // 2 + 1)} for side in range(4)]
columns = {I_COL0 + b * (COL_STEPS + 1) + s: column(b, s) for b in range(COL_STEPS + 1) for s in range(COL_STEPS + 1)}
tbands = {I_TBAND0 + i: tband(TYRE_BOX[0][2] + TBAND[2], c) for i, c in enumerate((OFF, BLUE, GREEN, AMBER))}
pbands = {I_PBAND0 + i: tband(TYRE_BOX[0][2] + PBAND[2], c, PBAND[3]) for i, c in enumerate((GREEN, AMBER, RED))}
hbars = {**{I_HBAR0 + s: hbar(s, False) for s in range(HBAR_STEPS + 1)},
         **{I_HBARBAD0 + s: hbar(s, True) for s in range(HBAR_STEPS + 1)}}
mis = {**{I_MIS0 + c: mis_box(c, False) for c in range(6)}, **{I_MISBAD0 + c: mis_box(c, True) for c in range(6)}}
misn = {**{I_MISN0 + c: mis_box(c, False, MISN_W) for c in range(12)},
        **{I_MISNBAD0 + c: mis_box(c, True, MISN_W) for c in range(12)}}
units = {I_UNIT_BAR: unit_word("bar"), I_UNIT_PSI: unit_word("psi")}
EXTRA = ([(M_VIEW, 0, 0, W, H, {**{I_VIEW0 + v - 100: view(v) for v in VIEWS + (OPTIONS_VIEW, SUMMARY_VIEW, REPLAY_VIEW)},
                                  I_REC_TILE0: rec_tile(None), I_REC_TILE0 + 1: rec_tile(VIEW_TITLE[SUMMARY_VIEW]),
                                  I_REC_TILE0 + 2: rec_tile(VIEW_TITLE[REPLAY_VIEW])})] +
         [(M_GHOST0 + k, *CIRCLE, ghosts) for k in range(GHOSTS)] +
         [(M_MARK0 + side, *mark_box(side), marks[side]) for side in range(4)] + [(M_DOT, *CIRCLE, dots)] +
         [(M_COL0 + k, GX + k * COL_W, GY, COL_W, GH, columns) for k in range(COLS)] +
         [(M_TBAND0 + i, x + TBAND[0], y + h + TBAND[1], w + TBAND[2], TBAND[3], tbands) for i, (x, y, w, h) in enumerate(TYRE_BOX)] +
         [(M_PBAND0 + i, x + PBAND[0], y + PBAND[1], w + PBAND[2], PBAND[3], pbands) for i, (x, y, w, h) in enumerate(TYRE_BOX)] +
         [(M_HBAR0 + n, BAND_X0 + i * BAND_CELL, BAND_ROW_Y + g * BAND_ROW_GAP + 46, HBAR_W, HBAR_H, hbars)
          for n, (g, i) in enumerate(BAND_CELLS)] +
         [(M_MIS0 + c, MIS_X0 + c * MIS_CELL, MIS_Y, MIS_W, MIS_H, mis) for c in range(6)] +
         [(M_MISN0 + c, MIS_X0 + c * MISN_CELL, MIS_Y, MISN_W, MIS_H, misn) for c in range(12)] +
         [(M_CORNER0 + i, x, y, w, h, {I_CORNER_RED: corner_red(w, h)}) for i, (x, y, w, h) in enumerate(CORNER_BOX)] +
         [(M_TUNIT, *UNITS, units)])
HEADER_FILE = Path(__file__).resolve().parents[1] / "src" / "dash_models_MDrive.h"


def on_tile(w, h, title, sub, size):
    """The lit strip button: orange like M Apps' strip, so MTools' accent colour recolours it (car 2026-12-19: the
    MHybrid green did not follow the accent)."""
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 10, fill=fs_tiles.ORANGE)
    ink = (255, 255, 255) if sum(c * k for c, k in zip(fs_tiles.ORANGE, (.3, .59, .11))) < 150 else (16, 18, 22)   # a light look's button gets dark letters
    d.text((w / 2, h / 2 + (size + 4) / 2), title.strip(), font=fs_tiles.font(size, True), fill=ink, anchor="mm")
    return im


def tile_art(k, picture):
    """The strip buttons' icons, above their names, in the colour of the button's own letters; an Options
    button's name along its top (its value is a text)."""
    w, h = picture.size
    if len(VIEWS) < k <= len(VIEWS) + len(OPTION_NAMES):
        a = Art(w, h)
        a.text(w / 2, 26, OPTION_NAMES[k - len(VIEWS) - 1], 17, anchor="mm")
        picture.alpha_composite(a.picture())
    if k >= len(VIEWS):
        return
    letters = [p[:3] for p in picture.get_flattened_data() if p[3] > 200]
    ground = max(set(letters), key=letters.count)
    colour = max(letters, key=lambda p: sum(abs(u - v) for u, v in zip(p, ground)))   # what stands out most: the letters
    a = Art(w, h)
    cx, cy, r, c = w / 2, h / 2 - 15, 12, colour
    if k == 0:      # G-Force: a target with the dot
        a.circle(cx, cy, r, c, 2)
        a.line([(cx - r - 4, cy), (cx + r + 4, cy)], c)
        a.line([(cx, cy - r - 4), (cx, cy + r + 4)], c)
        a.circle(cx + 5, cy - 4, 3, c, fill=True)
    elif k == 1:    # Dyno: a curve on two axes
        a.line([(cx - r, cy - r), (cx - r, cy + r), (cx + r, cy + r)], c, 2)
        a.line([(cx - r + 3, cy + r - 4), (cx - 4, cy - 2), (cx + 2, cy - r + 2), (cx + r, cy + 2)], c, 2)
    elif k == 2:    # Record
        a.circle(cx, cy, r, c, 2)
        a.circle(cx, cy, 6, c, fill=True)
    elif k == 3:    # Health: an engine
        a.d.rounded_rectangle([(cx - r) * K, (cy - 7) * K, (cx + r) * K, (cy + 10) * K], 3 * K, outline=tuple(c) + (255,), width=2 * K)
        a.d.rectangle([(cx - 6) * K, (cy - 12) * K, (cx + 6) * K, (cy - 7) * K], outline=tuple(c) + (255,), width=2 * K)
        a.line([(cx + r, cy + 1), (cx + r + 5, cy + 1)], c, 2)
        a.line([(cx - r - 5, cy + 1), (cx - r, cy + 1)], c, 2)
    else:           # Tyres
        a.d.rounded_rectangle([(cx - 8) * K, (cy - r) * K, (cx + 8) * K, (cy + r) * K], 6 * K, outline=tuple(c) + (255,), width=2 * K)
        for j in range(1, 5):
            a.line([(cx - 5, cy - r + j * 5), (cx + 5, cy - r + j * 5)], c)
    picture.alpha_composite(a.picture())


def extra_header(path=HEADER_FILE, strip=len(VIEWS)):
    """The ids src/mdrive.cpp needs beyond tools/tune_app.py's (appended to dash_models_MDrive.h; MTyres' has the
    same ones with no strip places, so the one source builds both)."""
    with open(path, "a", encoding="utf-8", newline="\n") as f:
        f.write(f"static const unsigned kViewModel = {M_VIEW}u, kView0 = {I_VIEW0}u, kStripPlaces = {strip}u;\n"
                f"static const unsigned kDotModel = {M_DOT}u, kDot0 = {I_DOT0}u, kDotSteps = {G_STEPS}u;\n"
                f"static const double kDotMaxG = {G_MAX};\n"
                f"static const unsigned kGhostModel0 = {M_GHOST0}u, kGhost0 = {I_GHOST0}u, kGhosts = {GHOSTS}u;\n"
                f"static const unsigned kMarkModel0 = {M_MARK0}u, kMark0 = {I_MARK0}u;\n"
                f"static const unsigned kColModel0 = {M_COL0}u, kCol0 = {I_COL0}u, kColSteps = {COL_STEPS}u, kCols = {COLS}u;\n"
                f"static const unsigned kTyreBandModel0 = {M_TBAND0}u, kTyreBand0 = {I_TBAND0}u;\n"
                f"static const unsigned kHealthBarModel0 = {M_HBAR0}u, kHealthBar0 = {I_HBAR0}u, "
                f"kHealthBarBad0 = {I_HBARBAD0}u, kHealthBarSteps = {HBAR_STEPS}u, kHealthBands = {len(BAND_CELLS)}u;\n"
                f"static const unsigned kMisModel0 = {M_MIS0}u, kMisImage0 = {I_MIS0}u, kMisBadImage0 = {I_MISBAD0}u;\n"
                f"static const unsigned kMisNModel0 = {M_MISN0}u, kMisNImage0 = {I_MISN0}u, kMisNBadImage0 = {I_MISNBAD0}u, "
                f"kTMisN0 = {T_MISN0}u, kMisWide = 6u;\n"
                f"static const unsigned kTMil = {T_MIL}u, kTMis0 = {T_MIS0}u, kTBand0 = {T_BAND0}u;\n"
                f"static const unsigned kCornerModel0 = {M_CORNER0}u, kCornerRed = {I_CORNER_RED}u, "
                f"kTPress0 = {T_PRESS0}u, kTTemp0 = {T_TEMP0}u;\n"
                f"static const unsigned kTyreUnitModel = {M_TUNIT}u, kTyreUnitBar = {I_UNIT_BAR}u, kTyreUnitPsi = {I_UNIT_PSI}u;\n"
                f"static const unsigned kTRecSlot0 = {T_SLOT0}u, kRecSlots = {len(REC_SLOTS)}u;\n"
                f"static const unsigned kTyrePressBandModel0 = {M_PBAND0}u, kTyrePressBand0 = {I_PBAND0}u;\n"
                f"static const unsigned kTSideName0 = {T_SNAME0}u, kTSideValue0 = {T_SVALUE0}u, kTSideUnit0 = {T_SUNIT0}u, "
                f"kSlots = {len(SIDE_BOX)}u;\n"
                f"static const unsigned kOptionsView = {OPTIONS_VIEW}u, kOpt0 = {OPT0}u, kOptPlace0 = {strip + 1}u, "
                f"kOptCount = {len(OPTION_NAMES)}u, kTOpt0 = {T_OPT0}u, kOptDir = {OPT_DIR}u, kTOptDir = {T_OPT_DIR}u;\n")
        if strip:   # MDrive alone: MTyres' header stays as it was
            f.write(f"static const unsigned kSummaryView = {SUMMARY_VIEW}u, kRecTile0 = {I_REC_TILE0}u, "
                    f"kReplayView = {REPLAY_VIEW}u;\n")


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None)
    extra_header()
