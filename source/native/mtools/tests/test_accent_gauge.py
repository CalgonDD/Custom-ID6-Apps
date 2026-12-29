"""PC test of the Sport displays gauge's colour (mtools-accent-qnx --gauge, src/accent_tool.c built with
-DACCENT_HOST_TEST): the real program on BMW's pictures in a fake iDrive tree.
usage: python -I test_accent_gauge.py TOOL_EXE STOCK_RO_DIR WORK_DIR   (.../data/ro of a stock head unit; private: run by hand)"""
import colorsys, os, shutil, subprocess, sys
from PIL import Image
exe, ro, work = sys.argv[1:4]
G = "common/widgetasset/id5_sport_instruments/bitmaps/"
OURS = ["090125ce8e89955btex_sporttube_inactive_bitmap.png", "2e14db34c88c32catex_sporttube_active_bitmap.png",
        "9c734ac84b71fc61tex_cursor_bitmap.png", "f612d95337ba0541tex_marker_bitmap.png",
        "9e62c0acadd18af5tex_cursor_m_bitmap.png", "30a9bdbf424133d5tex_marker_m_bitmap.png"]
M_RINGS = ["52bf5afe9f255473tex_sporttube_inactive_m_bitmap.png", "6448083326f0656atex_sporttube_active_m_bitmap.png"]
stock = os.path.join(ro, G)
rd = lambda p: open(p, "rb").read()
STOCK = {n: rd(os.path.join(stock, n)) for n in OURS + M_RINGS}
W = "bmw/id6l/widgetasset/"
ACCENT = [W + d + "/scene.pbx" for d in ("controller", "cursor/Cursor", "cursor/CursorBG", "pad", "progressbar_pad_asset",
          "progressbar_player_asset", "progressbar_timeshift_bar", "progressbar_volume_asset")] + \
    [W + "cursor/Cursor/shaders/" + f for f in ("mat_frame.vert.shd", "mat_frame4.vert.shd")] + \
    [W + "controller_arrow/bitmaps/" + f for f in ("49ad320bdddb5156tex_arrow_bitmap.png", "a9092c249d29cbc5tex_arrow_pressed_bitmap.png",
     "b95f00181d8a861ctex_arrow_speller_bitmap.png", "30e145c5717b81a9tex_arrow_speller1_bitmap.png")]
ACCENT = {rel: rd(os.path.join(ro, rel)) for rel in ACCENT}
fails = passes = 0
def check(cond, what):
    global fails, passes
    if cond: passes += 1
    else: fails += 1; print("FAIL:", what)
def path(n): return os.path.join(work, "live", G + n)
def live(n): return rd(path(n))
def var(n): return os.path.join(work, "var", n)
def fresh():
    shutil.rmtree(work, ignore_errors=True); os.makedirs(var(""))
    for rel in ACCENT:
        p = os.path.join(work, "live", rel); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(ACCENT[rel])
    os.makedirs(os.path.dirname(path("x")))
    for n, d in STOCK.items(): open(path(n), "wb").write(d)
def run(*args, **env):
    e = dict(os.environ, ACCENT_TEST_ROOT=work); e.update({k: str(v) for k, v in env.items()})
    r = subprocess.run([exe] + list(args), env=e, capture_output=True); return r.returncode
def stock_all(): return all(live(n) == d for n, d in STOCK.items())
def want(n, hexc):   # the recolour rule (recolour.py of the gauge pack): hue and saturation of the colour, lightness kept
    hue, _, sat = colorsys.rgb_to_hls(*(int(hexc[i:i + 2], 16) / 255 for i in (0, 2, 4)))
    im = Image.open(os.path.join(stock, n)).convert("RGBA"); seen = {}; out = []
    for r, g, b, a in im.get_flattened_data():
        if (r, g, b) not in seen:
            _, l, s = colorsys.rgb_to_hls(r / 255, g / 255, b / 255)
            seen[r, g, b] = tuple(round(v * 255) for v in colorsys.hls_to_rgb(hue, l, s * sat))
        out.append(seen[r, g, b] + (a,) if a else None)
    return im.size, out
def coloured(hexc):
    for n in OURS:
        im = Image.open(path(n)); size, px = want(n, hexc)
        if im.size != size or im.mode != "RGBA" or any(w and w != p for w, p in zip(px, im.get_flattened_data())): return False
    return all(live(n) == STOCK[n] for n in M_RINGS)

fresh()
check(run("--apply", "0066FF") == 0 and stock_all(), "switch off: a colour leaves the gauge as BMW's")
check(run("--gauge", "on") == 0 and coloured("0066FF") and os.path.exists(var("gauge")), "on: the gauge takes the colour in use, M rings stay silver")
check(os.path.exists(var("probation")), "the trial is on before the gauge changes")
check(run("--gauge", "on") == 4 and coloured("0066FF"), "on again: nothing to do")
check(run("--apply", "FF80FF") == 0 and coloured("FF80FF"), "a new colour takes the gauge with it")
check(run("--gauge", "off") == 0 and stock_all() and not os.path.exists(var("gauge")), "off: BMW's pictures")
check(run("--gauge", "off") == 4, "off again: nothing to do")
check(run("--gauge", "on") == 0 and run("--restore") == 0 and stock_all() and os.path.exists(var("gauge")), "factory colour: BMW's gauge, still switched on")
check(run("--apply", "C0C8D0") == 0 and coloured("C0C8D0"), "and it follows the next colour")
fresh()
check(run("--gauge", "on") == 5 and stock_all() and not os.path.exists(var("gauge")), "no colour set: 5, switch stays off")
fresh(); run("--apply", "0066FF"); open(path(OURS[0]), "ab").write(b"x"); odd = live(OURS[0])
check(run("--gauge", "on") == 30 and live(OURS[0]) == odd and all(live(n) == STOCK[n] for n in OURS[1:] + M_RINGS) and not os.path.exists(var("gauge")),
      "a picture that is not BMW's: refused, nothing changed")
check(run("--gauge", "off") == 4 and live(OURS[0]) == odd, "off never touches somebody else's picture")
for env, code in (({"ACCENT_TEST_FAIL_WRITE": 3}, 15), ({"ACCENT_TEST_BAD_READBACK": 4}, 16)):
    fresh(); run("--apply", "0066FF")
    check(run("--gauge", "on", **env) == code and stock_all() and not os.path.exists(var("gauge")), "failure %s -> %d, BMW's gauge" % (env, code))
fresh(); run("--apply", "0066FF")
check(run("--gauge", "on", ACCENT_TEST_FAIL_MOUNT=1) == 14 and stock_all() and not os.path.exists(var("gauge")), "mount fails: nothing changed")
fresh(); run("--apply", "0066FF"); run("--gauge", "on")
check([run("--started") for _ in range(4)] == [0, 0, 0, 20] and stock_all() and not os.path.exists(var("gauge")), "four short starts: BMW's gauge, switched off")
fresh(); run("--apply", "0066FF"); run("--healthy"); run("--healthy"); run("--healthy"); run("--gauge", "on")
check(open(var("probation")).read().strip() == "pending=0 healthy=0", "the gauge gets a trial of its own")
# a colour of its own (2026-12-27: or choose different colours)
note = lambda: open(var("gauge")).read() if os.path.exists(var("gauge")) else ""
fresh()
check(run("--gauge", "FF80FF") == 0 and coloured("FF80FF") and note() == "FF80FF\n", "its own colour, without an accent colour")
check(os.path.exists(var("probation")), "with a trial of its own")
check(run("--gauge", "FF80FF") == 4 and note() == "FF80FF\n", "the same again: nothing to do")
check(run("--apply", "0066FF") == 0 and coloured("FF80FF"), "a new accent colour leaves it alone")
check(run("--apply", "0066FF") == 4 and coloured("FF80FF"), "the same accent colour again: nothing to do")
check(run("--restore") == 0 and coloured("FF80FF") and note() == "FF80FF\n", "and so does the factory accent colour")
run("--apply", "0066FF")
check(run("--gauge", "00C000") == 0 and coloured("00C000"), "another colour of its own")
check(run("--gauge", "on") == 0 and coloured("0066FF") and note() == "1\n", "to the accent colour")
check(run("--gauge", "0066FF") == 4 and note() == "0066FF\n", "its own colour is the accent's: nothing changes, but it stays from now on")
check(run("--apply", "FF80FF") == 0 and coloured("0066FF"), "it does")
check(run("--gauge", "off") == 0 and stock_all() and note() == "", "BMW's own")
check(run("--gauge", "0066FF") == 0 and run("--gauge", "zz") == 2 and run("--gauge", "0066F") == 2 and coloured("0066FF"), "not a colour: refused")
os.remove(var("gauge"))   # the installer, before it removes Tools
check(run("--restore") == 0 and stock_all(), "uninstall: BMW's own")
fresh(); run("--gauge", "FF80FF")
check([run("--started") for _ in range(4)] == [0, 0, 0, 20] and stock_all() and note() == "", "four short starts: BMW's gauge, also from a colour of its own")
print("%d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
