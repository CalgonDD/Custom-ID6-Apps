"""PC test of mtools-theme-qnx (src/theme_tool.c built with -DACCENT_HOST_TEST): the real program against a fake iDrive.
usage: python -I test_theme_tool.py TOOL_EXE STOCK_LIB M_REGISTRY ALL_REGISTRY WORK_DIR [ACCENT_EXE FACTORY_DIR]
All inputs are private BMW files: STOCK_LIB libhmicoding.so (bb55845b), M_REGISTRY the stock bmwm/widget/variantregistry.pbvar,
ALL_REGISTRY variantregistry_bmwm_ALL.pbvar of the owner's 2026-12-16 pack. With ACCENT_EXE: the accent tool beside it."""
import hashlib, os, re, shutil, subprocess, sys
exe, libp, mp, allp, work = sys.argv[1:6]
accent, fac = (sys.argv[6:8] + [None, None])[:2]
rd = lambda p: open(p, "rb").read()
LIB, MREG, ALL = rd(libp), rd(mp), rd(allp)
BREG = ALL[len(MREG):]                      # what the M list lacks = entries of the normal theme's list
BREG = BREG[:4702] + MREG[:87] + BREG[4702:]   # and one entry both lists have (must not be added twice)
PATCHED = "9b07bfdf", "a8b2"
L, M, B = "lib/libhmicoding.so", "ro/bmwm/widget/variantregistry.pbvar", "ro/bmw/widget/variantregistry.pbvar"
fails = passes = 0
def check(ok, what):
    global fails, passes
    if ok: passes += 1
    else: fails += 1; print("FAIL:", what)
def put(rel, data):
    p = os.path.join(work, rel); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(data)
def fresh(lib=LIB, m=MREG, b=BREG):
    shutil.rmtree(work, ignore_errors=True); os.makedirs(os.path.join(work, "var"))
    put(L, lib); put(M, m); put(B, b)
def run(*a, **env):
    e = dict(os.environ, THEME_TEST_ROOT=work); e.update({k: str(v) for k, v in env.items()})
    return subprocess.run([exe] + list(a), env=e, capture_output=True).returncode
live = lambda rel: rd(os.path.join(work, rel))
def is_on():
    h = hashlib.sha256(live(L)).hexdigest()
    return h.startswith(PATCHED[0]) and h.endswith(PATCHED[1]) and live(M) == ALL
is_off = lambda: live(L) == LIB and live(M) == MREG
safe = lambda: live(M) == ALL or live(L) == LIB      # never the changed library with the stock list: a blank screen
def has(name): return os.path.exists(os.path.join(work, "var", name))

fresh()
check(run() == 2 and run("--on", "x") == 2, "bad arguments")
check(run("--status") == 40 and run("--status", "--brand", "04") == 42 and run("--status", "--brand", "01") == 43, "status: normal, factory M, other brand")
check(run("--on", "--brand", "04") == 12 and run("--on", "--brand", "01") == 12 and is_off(), "a factory M car or another brand is refused")
check(run("--on") == 0 and is_on() and run("--status") == 41, "M theme on: both files exactly the known ones")
check(sum(a != b for a, b in zip(LIB, live(L))) <= 36 and len(live(L)) == len(LIB), "library: at most nine words changed")
check(live("var/factory/libhmicoding.so") == LIB and live("var/factory/variantregistry.pbvar") == MREG, "originals saved")
check(has("probation") and run("--on") == 4 and is_on(), "on again: nothing to do")
check(run("--off") == 0 and is_off() and not has("probation") and run("--off") == 4, "off: both files original again; again: nothing to do")
fresh(); run("--on"); shutil.rmtree(os.path.join(work, "var", "factory"))
check(run("--off") == 0 and is_off(), "off without the saved copies: made from the live files")
fresh(); run("--on"); put("var/factory/libhmicoding.so", b"damaged"); put("var/factory/variantregistry.pbvar", b"damaged")
check(run("--off") == 0 and is_off(), "off with damaged saved copies")

# files we do not know: nothing is written
odd = bytearray(LIB); odd[1000] ^= 1
for what, kw in (("library", dict(lib=bytes(odd))), ("M list", dict(m=MREG + b"x")), ("normal list", dict(b=BREG + b"\x0a\x01x")),
                 ("cut normal list", dict(b=BREG[:-5])), ("empty normal list", dict(b=b""))):
    fresh(**kw); before = live(L), live(M)
    check(run("--on") == 30 and (live(L), live(M)) == before and not has("probation"), "unknown %s: refused, nothing written" % what)
fresh(lib=bytes(odd))
check(run("--status") == 43 and run("--off") == 18 and live(L) == bytes(odd), "another iDrive version: not offered, off leaves it alone")
check(run("--status", "--brand", "04") == 42 and run("--status", "--brand", "01") == 43 and live(L) == bytes(odd), "another iDrive version with its own M theme: BMW M is what is on")
for rel in (L, M, B):
    fresh(); os.remove(os.path.join(work, rel))
    check(run("--on") == 30 and run("--status") in (40, 43), "missing %s refused" % rel)
fresh()
check(run("--on", ACCENT_TEST_FAIL_MOUNT=1) == 14 and is_off(), "system partition stays read-only: nothing changed")

# every write of "on" and "off" failing or reading back wrong
for n in (1, 2):
    for env, code in (("ACCENT_TEST_FAIL_WRITE", 15), ("ACCENT_TEST_BAD_READBACK", 16)):
        fresh()
        check(run("--on", **{env: n}) == code and is_off() and not has("probation"), "on: %s %d -> %d, all original" % (env, n, code))
fresh(); run("--on")
check(run("--off", ACCENT_TEST_FAIL_WRITE=1) == 15 and is_on(), "off: library write fails: M theme stays, complete")
check(run("--off", ACCENT_TEST_BAD_READBACK=1) == 16 and is_on(), "off: library reads back wrong: M theme stays, complete")
fresh(); run("--on")
check(run("--off", ACCENT_TEST_FAIL_WRITE=2) == 0 and live(L) == LIB and live(M) == ALL and run("--status") == 40, "off: list write fails: normal theme, longer list is harmless")
check(run("--on") == 0 and is_on(), "on again from there")
# power cut between the two writes of "on" (list written, library not)
fresh(m=ALL)
check(run("--status") == 40 and run("--on") == 0 and is_on(), "list already long: on works")
fresh(); run("--on"); put(M, MREG)      # never made by the tool; repaired by both ways
check(run("--on") == 0 and is_on(), "library changed, list stock: on repairs the list")
put(M, MREG); check(run("--off") == 0 and is_off(), "and off ends it")

# keep it by opening MTools once; two starts without that: the third puts the normal theme back
fresh(); run("--on")
check([run("--started"), run("--started")] == [41, 41] and is_on(), "two starts counted")
check(run("--started") == 20 and is_off() and has("auto-restored") and not has("probation"), "third start: normal theme back")
check(run("--started") == 40, "then nothing more")
fresh(); run("--on"); run("--started")
check(run("--opened") == 0 and [run("--started") for _ in range(4)] == [41] * 4 and is_on(), "MTools opened: the theme stays")
fresh(); run("--on"); run("--started"); run("--started")
check(run("--started", ACCENT_TEST_FAIL_WRITE=1) == 15 and has("probation") and run("--started") == 20 and is_off(), "a failed put-back is tried again at the next start")
check(run("--on") == 0 and not has("auto-restored"), "on again clears the note")
# car 2026-12-20: the theme went back although every start was fine. A start that ran for five minutes (--long) counts half,
# one in which the owner also used iDrive (--used) not at all, and two of those keep the theme.
fresh(); run("--on")
n = 0
while n < 9 and run("--started") == 41: run("--long"); n += 1
check(n == 4 and is_off() and has("auto-restored"), "long starts without anyone at the controls: back after four, not %d" % n)
fresh(); run("--on"); run("--started"); run("--long")
check([run("--started"), run("--started"), run("--started")] == [41, 41, 20], "a black screen restarted again and again: still back by itself")
fresh(); run("--on"); run("--started")
check(run("--used") == 1 and has("probation"), "one start in use: not proof enough")
check(run("--started") == 41 and run("--long") == 1 and run("--used") == 0 and not has("probation"), "a second start in use: kept")
check([run("--started") for _ in range(5)] == [41] * 5 and is_on(), "and it stays")
fresh(); run("--on"); run("--started"); run("--used")
check([run("--started") for _ in range(3)] == [41, 41, 20] and is_off(), "in use once, then only short starts: back")
fresh()
check(run("--long") == 0 and run("--used") == 0 and not has("probation"), "no trial: nothing to count")

# the owner's requirement: the colour and the theme never touch each other's files
if accent:
    W = "acc/live/bmw/id6l/widgetasset/"   # the accent tool has its own var folder, as on the car
    names = [f for f in os.listdir(fac)]
    fresh()
    src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "accent_core.h"), encoding="utf-8").read()
    for rel, flat in re.findall(r'\{ACC_B "([^"]+)",\s*"([^"]+)"', src):
        if flat in names: put(W + rel, rd(os.path.join(fac, flat)))
    def colour(*a): return subprocess.run([accent] + list(a), env=dict(os.environ, ACCENT_TEST_ROOT=os.path.join(work, "acc")), capture_output=True).returncode
    cur = lambda: live(W + "cursor/Cursor/scene.pbx")
    stock = cur()
    check(run("--on") == 0 and colour("--apply", "0066FF") == 0 and is_on(), "theme on, blue: theme still on")
    blue = cur(); check(blue != stock, "blue written")
    check(colour("--apply", "00C000") == 0 and is_on() and cur() != blue, "green: theme still on")
    check(colour("--restore") == 0 and is_on() and cur() == stock, "colour removed: theme still on, factory colour")
    colour("--apply", "0066FF")
    check(run("--off") == 0 and is_off() and cur() == blue, "theme off keeps the colour")
    check(run("--on") == 0 and is_on() and cur() == blue, "theme on keeps the colour")
print("%d passed, %d failed" % (passes, fails)); sys.exit(1 if fails else 0)
