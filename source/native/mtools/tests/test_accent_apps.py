"""PC test of the accent colour on our apps' buttons (src/accent_apps.h in mtools-accent-qnx, built with
-DACCENT_HOST_TEST): the real program, the real app files from native/plugin and the real accent-apps.map, against
the reference recolour in tools/make_accent_maps.py.
usage: python -I test_accent_apps.py TOOL_EXE FACTORY_DIR WORK_DIR"""
import glob
import io
import os
import shutil
import struct
import subprocess
import sys
import zipfile

exe, fac, work = sys.argv[1:4]
NATIVE = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(NATIVE, "tools"))
import make_accent_maps as ref  # noqa: E402
import png_small  # noqa: E402
import pack_index  # noqa: E402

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
MAPTEXT = open(ref.map_path()).read()
PICS = ref.parse_map(MAPTEXT)
APPFILES = sorted({(a, f) for a, f, _ in PICS})
ORIG = {(a, f): open(ref.source(f), "rb").read() for a, f in APPFILES}
fails = passes = 0


def check(cond, what):
    global fails, passes
    if cond:
        passes += 1
    else:
        fails += 1
        print("FAIL:", what)


def fresh(map_too=True):
    shutil.rmtree(work, ignore_errors=True)
    for rel, flat in FILES:
        p = os.path.join(work, "live", "bmw/id6l/widgetasset", rel)   # the tool works below data/ro since v1.9.0
        os.makedirs(os.path.dirname(p), exist_ok=True)
        shutil.copyfile(os.path.join(fac, flat), p)
    for (a, f), data in ORIG.items():
        os.makedirs(os.path.join(work, "plugins", a), exist_ok=True)
        open(os.path.join(work, "plugins", a, f), "wb").write(data)
    if map_too:
        os.makedirs(os.path.join(work, "plugins", "MTools"), exist_ok=True)
        open(os.path.join(work, "plugins", "MTools", "accent-apps.map"), "w", newline="\n").write(MAPTEXT)


def run(*args):
    r = subprocess.run([exe] + list(args), env=dict(os.environ, ACCENT_TEST_ROOT=work), capture_output=True, text=True)
    if r.stderr.strip():
        print("   ", " ".join(args), "->", r.returncode, r.stderr.strip().replace("\n", " | ")[:300])
    return r.returncode


def live(a, f):
    return open(os.path.join(work, "plugins", a, f), "rb").read()


def all_original():
    return all(live(a, f) == ORIG[(a, f)] for a, f in APPFILES)


def pak_words(data):
    """{id: {(x, y): premultiplied word}}"""
    words = pack_index.plain(data)   # compressed pictures (2026-12-19) read as the plain layout
    ncomp, nmod, nimg = words[3], words[4], words[5]
    at = 6 + 5 * ncomp + 2 * nmod
    out = {}
    for _ in range(nimg):
        iid, ox, oy, cw, ch = words[at:at + 5]
        at += 5
        px = {}
        for y in range(ch):
            spans = words[at]
            at += 1
            x = 0
            for _ in range(spans):
                skip, cnt = words[at], words[at + 1]
                at += 2
                x += skip
                for k in range(cnt):
                    px[(x + k, y)] = words[at + k]
                x += cnt
                at += cnt
        out[iid] = px
    return out


def premul(c):
    a = c[3]
    return a << 24 | ((c[0] * a + 127) // 255) << 16 | ((c[1] * a + 127) // 255) << 8 | ((c[2] * a + 127) // 255)


def coloured_as_reference(hexstr):
    """Every listed picture equals the reference; everything else in each file is untouched."""
    worst = 0
    ok = True
    for a, f in APPFILES:
        got = live(a, f)
        want = ref.recolour_pictures(a, f, ORIG[(a, f)], hexstr, MAPTEXT)
        if f.endswith(".pak"):
            if len(got) != len(ORIG[(a, f)]):
                return False, 99
            g, o = pak_words(got), pak_words(ORIG[(a, f)])
            for iid in o:
                if str(iid) in want:
                    for p, c in want[str(iid)].items():
                        w = premul(c)
                        d = max(abs(((w >> s) & 255) - ((g[iid][p] >> s) & 255)) for s in (0, 8, 16, 24))
                        worst = max(worst, d)
                elif g[iid] != o[iid]:
                    print("   unlisted picture changed:", a, iid)
                    ok = False
            changed = sum(1 for k in want for p in want[k] if g[int(k)][p] != o[int(k)][p])
            ok = ok and changed > 0
        else:
            zg, zo = zipfile.ZipFile(io.BytesIO(got)), zipfile.ZipFile(io.BytesIO(ORIG[(a, f)]))
            if zg.namelist() != zo.namelist() or zg.testzip() is not None:
                return False, 99
            for n in zo.namelist():
                key = n.split(".")[0]
                if key in want:
                    _, _, w, h, px = ref.zip_image(zg, key)
                    for p, c in want[key].items():
                        worst = max(worst, max(abs(x - y) for x, y in zip(c, px.get(p, (0, 0, 0, 0)))))
                elif zg.read(n) != zo.read(n):
                    print("   unlisted zip entry changed:", a, n)
                    ok = False
    return ok and worst <= 1, worst


fresh()
check(run("--apply", "0066FF") == 0, "apply 0066FF (system + apps)")
ok, worst = coloured_as_reference("0066FF")
check(ok, f"apps = reference recolour, nothing else changed (largest difference {worst})")
# owner 2026-12-17: these five did not follow the colour. Every knob ring in their packs becomes the colour itself.
for app, first in (("BM3", 57210), ("MGFlasher", 57210), ("MHybrid", 57210), ("SaveDiag", 57210), ("MService", 56980)):
    before, after = (pak_words(d) for d in (ORIG.get((app, f"{app}_screen.pak"), open(ref.source(f"{app}_screen.pak"), "rb").read()),
                                            live(app, f"{app}_screen.pak") if (app, f"{app}_screen.pak") in ORIG else
                                            open(ref.source(f"{app}_screen.pak"), "rb").read()))
    rings = [i for i in before if first <= i < first + 20]
    line = [w for i in rings for q, w in after[i].items() if before[i][q] >> 24 == 255]
    check(rings and all(max(abs(((w >> s) & 255) - want) for s, want in ((16, 0x00), (8, 0x66), (0, 0xFF))) <= 4 for w in line),
          f"{app}: its {len(rings)} knob rings take the colour")
check(all(len(live(a, f)) <= png_small.LIMIT for a, f in APPFILES if f.endswith(".zip")),
      "coloured picture zips small enough for iDrive: " +
      ", ".join(f"{f} {len(live(a, f))}" for a, f in APPFILES if f.endswith(".zip")))
check(all(open(os.path.join(work, "var", "apps", a, f), "rb").read() == ORIG[(a, f)] for a, f in APPFILES),
      "originals kept in MTools-accent/apps/")
check(run("--apply", "FF0000") == 0 and coloured_as_reference("FF0000")[0], "switch to FF0000: made from the originals")
check(run("--restore") == 0 and all_original(), "restore: every app file original again")
check(run("--apply", "33BBFF") == 0 and run("--apply", "33BBFF") == 4 and coloured_as_reference("33BBFF")[0],
      "same colour twice")

# the installer puts a fresh (original) file in: --apps puts the saved colour back on it
fresh()
run("--apply", "00C000")
open(os.path.join(work, "plugins", "MCodes", "MCodes_screen.pak"), "wb").write(ORIG[("MCodes", "MCodes_screen.pak")])
check(run("--apps") == 0 and coloured_as_reference("00C000")[0], "--apps after an install: colour back on")
run("--restore")
check(run("--apps") == 0 and all_original(), "--apps with Factory orange saved: nothing changes")
shutil.rmtree(os.path.join(work, "var"))
check(run("--apps") == 0 and all_original(), "--apps with no colour ever saved: nothing")

# another version of an app (not this release's file): left alone, the rest still done
fresh()
other = ORIG[("MHDLive", "MHDLive_ALL_Images.zip")] + b"\0"
open(os.path.join(work, "plugins", "MHDLive", "MHDLive_ALL_Images.zip"), "wb").write(other)
check(run("--apply", "0066FF") == 0 and live("MHDLive", "MHDLive_ALL_Images.zip") == other and
      live("MCodes", "MCodes_ALL_Images.zip") != ORIG[("MCodes", "MCodes_ALL_Images.zip")], "other version skipped")
# an app not installed: skipped
fresh()
shutil.rmtree(os.path.join(work, "plugins", "MStrobe"))
check(run("--apply", "0066FF") == 0 and live("MTools", "MTools_screen.pak") != ORIG[("MTools", "MTools_screen.pak")],
      "missing app skipped")
# no map (older MTools): BMW's files still done, apps untouched
fresh(map_too=False)
check(run("--apply", "0066FF") == 0 and all_original(), "no map: apps untouched, system colour still applied")
# a damaged map: refused, apps untouched
fresh()
open(os.path.join(work, "plugins", "MTools", "accent-apps.map"), "w").write(MAPTEXT.replace("end\n", ""))
check(run("--apply", "0066FF") == 0 and all_original(), "damaged map refused")
# automatic restore at start puts the apps back too
fresh()
run("--apply", "0066FF")
codes = [run("--started") for _ in range(4)]
check(codes == [0, 0, 0, 20] and all_original(), "automatic restore: apps original again")


# MStrobe with another car picture (2026-12-09, tools/make_mstrobe_cars.py): the map lists every car's pack, so the
# knob ring is coloured on whichever one the installer put in, and restore gives back that car's own file.
CARS = sorted(glob.glob(os.path.join(ref.PLUGIN, "mstrobe_cars", "*", "MStrobe_screen.pak")))
check(len(CARS) == 7, f"seven car packs to test ({len(CARS)})")


def strobe_as_reference(data, hexstr):
    got = live("MStrobe", "MStrobe_screen.pak")
    want = ref.recolour_pictures("MStrobe", "MStrobe_screen.pak", data, hexstr, MAPTEXT)
    if len(got) != len(data) or not want:
        return False
    g, o = pak_words(got), pak_words(data)
    for iid in o:
        if str(iid) in want:
            for q, c in want[str(iid)].items():
                w = premul(c)
                if max(abs(((w >> s) & 255) - ((g[iid][q] >> s) & 255)) for s in (0, 8, 16, 24)) > 1:
                    return False
        elif g[iid] != o[iid]:
            return False
    return any(g[int(k)][q] != o[int(k)][q] for k in want for q in want[k])


for car in CARS:
    data = open(car, "rb").read()
    name = os.path.basename(os.path.dirname(car))
    fresh()
    open(os.path.join(work, "plugins", "MStrobe", "MStrobe_screen.pak"), "wb").write(data)
    check(run("--apply", "0066FF") == 0 and strobe_as_reference(data, "0066FF") and
          live("MCodes", "MCodes_screen.pak") != ORIG[("MCodes", "MCodes_screen.pak")],
          f"{name}: ring coloured, other apps too")
    check(open(os.path.join(work, "var", "apps", "MStrobe", "MStrobe_screen.pak"), "rb").read() == data,
          f"{name}: its own pack kept as the original")
    check(run("--restore") == 0 and live("MStrobe", "MStrobe_screen.pak") == data, f"{name}: restore gives it back")
# installed again with another car while a colour is saved: --apps colours the new car's pack
fresh()
first, second = (open(c, "rb").read() for c in CARS[:2])
open(os.path.join(work, "plugins", "MStrobe", "MStrobe_screen.pak"), "wb").write(first)
run("--apply", "00C000")
open(os.path.join(work, "plugins", "MStrobe", "MStrobe_screen.pak"), "wb").write(second)
check(run("--apps") == 0 and strobe_as_reference(second, "00C000"), "another car installed: colour back on it")
check(run("--restore") == 0 and live("MStrobe", "MStrobe_screen.pak") == second, "restore: the new car's own pack")
# and back to the default M240i
open(os.path.join(work, "plugins", "MStrobe", "MStrobe_screen.pak"), "wb").write(ORIG[("MStrobe", "MStrobe_screen.pak")])
check(run("--apply", "FF0000") == 0 and strobe_as_reference(ORIG[("MStrobe", "MStrobe_screen.pak")], "FF0000"),
      "back to the default car: coloured")

# MHD Live V2 installed over Classic while a colour is saved (owner's car, 2026-12-12: MHD went back to V1). V2's pack
# is not in the map; the saved Classic original must never be written over it by --apps, --restore or the
# automatic restore.
V2 = open(os.path.join(NATIVE, "plugin", "mhdlive-v2", "MHDLive_screen.pak"), "rb").read()
def put_v2():
    open(os.path.join(work, "plugins", "MHDLive", "MHDLive_screen.pak"), "wb").write(V2)
fresh()
run("--apply", "00C000")
put_v2()
check(run("--apps") == 0 and live("MHDLive", "MHDLive_screen.pak") == V2, "MHD V2 over Classic: --apps leaves V2 alone")
check(run("--apply", "FF0000") == 0 and live("MHDLive", "MHDLive_screen.pak") == V2 and
      live("MCodes", "MCodes_screen.pak") != ORIG[("MCodes", "MCodes_screen.pak")], "MHD V2: a new colour leaves V2 alone")
check(run("--restore") == 0 and live("MHDLive", "MHDLive_screen.pak") == V2, "MHD V2: restore leaves V2 alone")
fresh()
run("--apply", "0066FF")
put_v2()
codes = [run("--started") for _ in range(4)]
check(codes == [0, 0, 0, 20] and live("MHDLive", "MHDLive_screen.pak") == V2, "MHD V2: automatic restore leaves V2 alone")
# and a coloured Classic is still recognised as ours: a colour change and restore still work on it
fresh()
run("--apply", "00C000")
check(run("--apply", "FF0000") == 0 and coloured_as_reference("FF0000")[0] and run("--restore") == 0 and all_original(),
      "coloured Classic still ours: recoloured and restored")

print(f"{passes} passed, {fails} failed")
sys.exit(1 if fails else 0)
