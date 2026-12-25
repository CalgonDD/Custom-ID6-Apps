"""MTyres (2026-12-25, owner: "As well as it being in MDrive I want a individual MTyres app"): MDrive's Tyres view
and its Options as an app of their own. Everything is tools/make_mdrive.py's: the same pictures, places, texts and
ids at the same coordinates, less the strip and the other four views, so src/mdrive.cpp builds both apps
(src/mtyres.cpp sets MTYRES_APP). The page opens on Tyres; its button opens Options.
Usage (from native/): python tools/make_mtyres.py [preview dir]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_mdrive as m  # noqa: E402
import set_list_order  # noqa: E402
import tune_app  # noqa: E402

APP, KIND, CONNECTOR, PREVIEW_WORD, HEADER_NAME = "MTyres", "hybrid", 211, "TYRES", "Tyres"   # 210 is Android Auto's (coexist_test.go)
BG, W, H = m.BG, m.W, m.H
PAGES, PARENT, TITLE, GOTO = (100,), {}, {100: "MTyres"}, {100: 10}
SHOWN = (104, m.OPTIONS_VIEW)
OPTIONS = [m.OPTIONS[0], m.OPTIONS[-1]]   # raw values, all back to default; the units and limits are on Options
STRIP = len(m.VIEWS)
# 0 the button, 1-12 Options' buttons, 13 "Change: up / down". With no strip beside it the grid sits in the middle
# of the screen (owner 2026-12-25): its buttons and their texts move left by DX.
DX = (W - (m.OPT_TILE[3][0] + m.OPT_TILE[3][2] - m.OPT_TILE[0][0])) // 2 - m.OPT_TILE[0][0]
GRID = range(m.T_OPT0, m.T_OPT0 + len(m.OPTION_NAMES))
PLACES = [((p[0][0] + DX,) + p[0][1:],) + p[1:] if p[0] in m.OPT_TILE else p for p in m.PLACES[STRIP:]]
TILE_SIZE, LIT, GREYABLE, STYLES = {}, set(), set(), m.STYLES
TYRE_TEXTS = ({m.T_STATUS, m.T_RAW, m.T_BUTTON} | set(range(m.T_PRESS0, m.T_SLOT0)) |
              set(range(m.T_SNAME0, m.T_OPT_DIR + 1)))
TEXTS = [(t[0], t[1] + DX) + t[2:] if t[0] in GRID else t for t in m.TEXTS if t[0] in TYRE_TEXTS]
EXAMPLE = {key: text for key, text in m.EXAMPLE.items() if key[0] in SHOWN}
TYRE_MODELS = {m.M_TBAND0, m.M_PBAND0, m.M_CORNER0, m.M_TUNIT}
EXTRA = ([(m.M_VIEW, 0, 0, W, H, {m.I_VIEW0 + v - 100: m.view(v, strip=False) for v in SHOWN})] +
         [e for e in m.EXTRA if e[0] - e[0] % 10 in TYRE_MODELS])
HEADER_FILE = Path(__file__).resolve().parents[1] / "src" / "dash_models_MTyres.h"
background = m.background


def tile_art(k, picture):
    m.tile_art(k + STRIP, picture)


if __name__ == "__main__":
    weight = set_list_order.weights().get(APP, 0)
    tune_app.build(sys.modules[__name__], weight, sys.argv[1] if len(sys.argv) > 1 else None)
    m.extra_header(HEADER_FILE, 0)
