"""PC test of mtools-accent-qnx (src/accent_tool.c built with -DACCENT_HOST_TEST): the real program against a
fake iDrive tree. usage: python -I test_accent_tool.py TOOL_EXE FACTORY_DIR TEST_G_DIR WORK_DIR [STOCK_RO_DIR [EXAMPLE_DIR]]
TEST_G_DIR: the reference files, with the eight scenes of EXAMPLE_DIR/bmw over it (2026-12-16: the colours named CO, CO1, CA too).
STOCK_RO_DIR (.../data/ro of a stock head unit): also the optional files (CarPlay pad, M theme).
EXAMPLE_DIR (example_0066FF of the 2026-12-16 M theme pack): our #0066FF files must be those."""
import os, shutil, subprocess, sys
exe, fac, gdir, work = sys.argv[1:5]
stock = sys.argv[5] if len(sys.argv) > 5 else None
example = sys.argv[6] if len(sys.argv) > 6 else None
W = "bmw/id6l/widgetasset/"
FILES = [("controller/scene.pbx", "controller__scene.pbx"), ("cursor/Cursor/scene.pbx", "cursor_Cursor__scene.pbx"),
 ("cursor/CursorBG/scene.pbx", "cursor_CursorBG__scene.pbx"), ("pad/scene.pbx", "pad__scene.pbx"),
 ("progressbar_pad_asset/scene.pbx", "progressbar_pad_asset__scene.pbx"),
 ("progressbar_player_asset/scene.pbx", "progressbar_player_asset__scene.pbx"),
 ("progressbar_timeshift_bar/scene.pbx", "progressbar_timeshift_bar__scene.pbx"),
 ("progressbar_volume_asset/scene.pbx", "progressbar_volume_asset__scene.pbx"),
 ("cursor/Cursor/shaders/mat_frame.vert.shd", "cursor_Cursor_shaders__mat_frame.vert.shd"),
 ("cursor/Cursor/shaders/mat_frame4.vert.shd", "cursor_Cursor_shaders__mat_frame4.vert.shd")] + [
 ("controller_arrow/bitmaps/" + p, "controller_arrow_bitmaps__" + p) for p in (
  "49ad320bdddb5156tex_arrow_bitmap.png", "a9092c249d29cbc5tex_arrow_pressed_bitmap.png",
  "b95f00181d8a861ctex_arrow_speller_bitmap.png", "30e145c5717b81a9tex_arrow_speller1_bitmap.png")]
FILES = [(W + rel, flat) for rel, flat in FILES]
FACT = {rel: open(os.path.join(fac, flat), "rb").read() for rel, flat in FILES}
fails = passes = 0
def check(cond, what):
    global fails, passes
    if cond: passes += 1
    else: fails += 1; print("FAIL:", what)
def fresh(repo=False):
    shutil.rmtree(work, ignore_errors=True)
    for rel, _ in FILES:
        for base in (["live"] + (["repo"] if repo else [])):
            p = os.path.join(work, base, rel); os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(FACT[rel])
def run(*args, **env):
    e = dict(os.environ, ACCENT_TEST_ROOT=work); e.update({k: str(v) for k, v in env.items()})
    return subprocess.run([exe] + list(args), env=e, capture_output=True).returncode
def live(rel): return open(os.path.join(work, "live", rel), "rb").read()
def all_factory(): return all(live(rel) == FACT[rel] for rel, _ in FILES)
def var(name):
    p = os.path.join(work, "var", name)
    return open(p).read().strip() if os.path.exists(p) else None
def is_g(): return all(live(rel) == open(os.path.join(gdir, rel[len(W):]), "rb").read() for rel, _ in FILES if not rel.endswith(".png"))

fresh()
check(run("--check") == 0, "--check on factory files")
check(run("--apply", "0066FF", "--brand", "01") == 12 and all_factory(), "brand 01 refused, nothing changed")
# Issue 29 (2026-12-14): M cars report HMI_BRAND 04 (BMW M) and must be recoloured like BMW (00).
check(run("--apply", "0066FF", "--brand", "04") == 0 and is_g(), "brand 04 (BMW M) recoloured")
check(run("--restore", "--brand", "04") == 0 and all_factory(), "brand 04 restored")
check(run("--apply", "12345") == 2, "bad colour refused")
check(run("--apply", "0066FF") == 0, "apply 0066FF")
check(is_g(), "live scenes/shaders = test G")
check(all(open(os.path.join(work, "var", "factory", flat), "rb").read() == FACT[rel] for rel, flat in FILES), "factory copies saved")
check(var("probation") == "pending=0 healthy=0" and var("colour") == "0066FF", "probation + colour file")
check(run("--apply", "0066FF") == 4 and is_g(), "same colour again: 4, nothing written")
check(run("--apply", "FF0000") == 0 and not is_g() and not all_factory() and var("colour") == "FF0000", "switch to FF0000")
check(run("--restore") == 0 and all_factory() and var("probation") is None and var("colour") == "factory", "restore")
check(run("--restore") == 0 and all_factory(), "restore again: nothing to do")

# failures while switching colours: everything back to factory, never a mix
for env, code in (({"ACCENT_TEST_FAIL_WRITE": 6}, 15), ({"ACCENT_TEST_BAD_READBACK": 9}, 16)):
    fresh(); run("--apply", "00C000")
    check(run("--apply", "0066FF", **env) == code and all_factory() and var("probation") is None and var("colour") == "factory",
          "failure %s -> %d, all factory" % (env, code))
fresh(); run("--apply", "00C000"); before = {rel: live(rel) for rel, _ in FILES}
check(run("--apply", "0066FF", ACCENT_TEST_FAIL_MOUNT=1) == 14 and all(live(r) == before[r] for r in before), "mount fails: nothing changed")

# unknown files: refused before anything is written
fresh(); p = os.path.join(work, "live", FILES[3][0]); open(p, "ab").write(b"x")
check(run("--check") == 30 and run("--apply", "0066FF") == 30, "unknown file refused")
check(all(live(rel) == FACT[rel] for rel, _ in FILES if rel != FILES[3][0]) and var("probation") is None, "nothing written")
# a file missing
fresh(); os.remove(os.path.join(work, "live", FILES[0][0]))
check(run("--apply", "0066FF") == 12, "missing file refused")

# restore when our saved copies are gone: the update repository's copy
fresh(repo=True); run("--apply", "0066FF"); shutil.rmtree(os.path.join(work, "var", "factory"))
check(run("--restore") == 0 and all_factory(), "restore from the repository copy")
# restore with no factory source at all
fresh(); run("--apply", "0066FF"); shutil.rmtree(os.path.join(work, "var", "factory"))
check(run("--restore") == 18 and not all_factory(), "restore without any factory copy -> 18")
# apply over a coloured car whose saved copies are gone and no repo: refused (the live files are not factory)
check(run("--apply", "FF0000") == 30, "apply without a factory source -> 30")

# probation: 3 starts that never reach a minute, the 4th start puts factory back
fresh(); run("--apply", "0066FF")
check([run("--started") for _ in range(3)] == [0, 0, 0] and is_g(), "3 short starts counted")
check(run("--started") == 20 and all_factory() and var("auto-restored") == "1" and var("colour") == "factory", "4th start restores")
fresh(); run("--apply", "0066FF")
for _ in range(3): run("--started"); run("--healthy")
check(var("probation") is None and is_g(), "3 healthy starts end the probation")
check(run("--started") == 0 and is_g(), "after probation: starts do nothing")
# Optional files (2026-12-14): the CarPlay pad's glow and the M theme's copies. Changed with the rest when they are
# BMW's; a missing or unknown one is left alone and never stops the colour.
if stock:
    M = "bmwm/id6l/widgetasset/"
    OPT = [W + "AppleCarPlay_Pad/resources/carplay_selected.png", W + "AppleCarPlay_Pad/resources/carplay_touch.png"] + [
        M + r for r in ("controller/scene.pbx", "cursor/Cursor/scene.pbx", "cursor/CursorBG/scene.pbx", "pad/scene.pbx",
                        "progressbar_player_asset/scene.pbx", "progressbar_timeshift_bar/scene.pbx",
                        "progressbar_volume_asset/scene.pbx", "AppleCarPlay_Pad/resources/carplay_selected.png",
                        "AppleCarPlay_Pad/resources/carplay_touch.png")] + [
        M + "controller_arrow/bitmaps/" + p for p in ("49ad320bdddb5156tex_arrow_bitmap.png",
        "a9092c249d29cbc5tex_arrow_pressed_bitmap.png", "b95f00181d8a861ctex_arrow_speller_bitmap.png",
        "30e145c5717b81a9tex_arrow_speller1_bitmap.png")]
    M_FRAME = M + "cursor/Cursor/shaders/mat_frame_M_GmbH.vert.shd"
    OPT.append(M_FRAME)
    FILL = [W + "cursor/CursorBG/shaders/mat_bg.frag.shd", W + "pad/shaders/mat_bg.vert.shd",
            M + "cursor/CursorBG/shaders/mat_bg_M_GmbH.frag.shd", M + "cursor/CursorBG/shaders/mat_bg_seeall_M.frag.shd"]
    TAB = "common/widgetasset/AppleCarPlay_Panel/resources/lasche_touch.png"
    OPT += FILL + [M + "pad/bitmaps/1ccafa4b34055d16tex_arrow_m_bitmap.png", TAB]
    STOCK = {rel: open(os.path.join(stock, rel), "rb").read() for rel in OPT}
    def fresh_opt(skip=()):
        fresh()
        for rel in OPT:
            if rel in skip: continue
            p = os.path.join(work, "live", rel); os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(STOCK[rel])
    fresh_opt()
    check(run("--apply", "0066FF") == 0 and is_g(), "apply with the optional files")
    changed = [rel for rel in OPT if live(rel) != STOCK[rel]]
    check(set(changed) >= set(OPT) - set(FILL) - {M + "controller_arrow/bitmaps/b95f00181d8a861ctex_arrow_speller_bitmap.png",
                                      M + "controller_arrow/bitmaps/30e145c5717b81a9tex_arrow_speller1_bitmap.png"},
          "CarPlay pad and M theme recoloured (%d of %d changed)" % (len(changed), len(OPT)))
    # 2026-12-18 on a real car: zeroing the pressed red in the fill programs removes the whole row fill on the real
    # graphics chip (emulator draws it). They stay BMW's, and a v2.0.1 car's zeroed copy goes back to BMW's.
    check(all(live(rel) == STOCK[rel] for rel in FILL), "fill programs left as BMW's")
    if example:   # every file of the reference blue set but the M outline (that one is made another way)
        from PIL import Image
        for theme, base in (("bmw", W), ("bmwm", M), ("common", "common/")):
            for d, _, names in os.walk(os.path.join(example, theme)):
                for name in names:
                    p = os.path.join(d, name); rel = base + os.path.relpath(p, os.path.join(example, theme)).replace(os.sep, "/")
                    if rel == M_FRAME or rel in FILL: continue   # the fill programs: see above (2026-12-18)
                    q = os.path.join(work, "live", rel)
                    same = list(Image.open(p).convert("RGBA").getdata()) == list(Image.open(q).convert("RGBA").getdata()) \
                        if name.endswith(".png") else open(p, "rb").read() == live(rel)
                    check(same, "same as the reference blue file: " + rel)
    # issue 42: MTools was updated with a colour set: the files it did not know before follow when it is chosen again
    RED = bytes.fromhex("3e051eb83cf5c28f3cf5c28f")
    for rel in FILL: open(os.path.join(work, "live", rel), "wb").write(STOCK[rel].replace(RED, bytes(12), 1))
    open(os.path.join(work, "live", OPT[0]), "wb").write(STOCK[OPT[0]])
    check(run("--apply", "0066FF") == 0 and live(OPT[0]) != STOCK[OPT[0]] and all(live(rel) == STOCK[rel] for rel in FILL),
          "the same colour again does the files still in factory colours and puts BMW's fill programs back")
    check(run("--apply", "0066FF") == 4, "and then there is nothing left to do")
    # issue 28: the M theme's thin outline follows too: it gets the normal theme's outline in the colour
    check(live(M_FRAME) == live(W + "cursor/Cursor/shaders/mat_frame4.vert.shd"), "M outline = the recoloured normal outline")
    check(run("--apply", "FF0000") == 0 and live(M_FRAME) == live(W + "cursor/Cursor/shaders/mat_frame4.vert.shd"),
          "M outline follows a second colour")
    check(run("--restore") == 0 and all_factory() and all(live(rel) == STOCK[rel] for rel in OPT), "optional files restored")
    fresh_opt(); p = os.path.join(work, "live", OPT[0]); open(p, "ab").write(b"x"); odd = live(OPT[0])
    check(run("--apply", "0066FF") == 0 and is_g() and live(OPT[0]) == odd and live(OPT[1]) != STOCK[OPT[1]],
          "an unknown optional file is left alone, the rest still change")
    fresh_opt(skip=OPT)
    check(run("--apply", "0066FF") == 0 and is_g(), "no optional files at all: the colour still works")
    check(run("--restore") == 0 and all_factory(), "and restores")
print("%d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
