"""PC test of mtools-theme-qnx on every iDrive version it knows (built as for test_theme_tool.py), and after an iDrive update.
usage: python -I test_theme_versions.py TOOL_EXE CAR_LIB Y24073J_LIB VERSIONS_DIR WORK_DIR
All inputs are private BMW files: CAR_LIB V20153I's libhmicoding.so, Y24073J_LIB a tester's, VERSIONS_DIR what
Firmware_Analysis/Theme_files_versions/tools/extract_theme.py saved from PSdZData."""
import hashlib, os, shutil, subprocess, sys
exe, car, y24, vdir, work = sys.argv[1:6]
rd = lambda *p: open(os.path.join(*p), "rb").read()
sha = lambda b: hashlib.sha256(b).hexdigest()[:8]
lib = lambda v: rd(vdir, v, "00002720", "ID5_lib_libhmicoding.so")
bmw = lambda v: rd(vdir, v, "00002719", "ID5_data_ro_bmw_widget_variantregistry.pbvar")
MREG = rd(vdir, "007_047_001", "00002720", "ID5_data_ro_bmwm_widget_variantregistry.pbvar")
OLD, NEW = bmw("007_001_016"), bmw("007_047_001")
# name: library, normal theme's list, sha256 of the changed library and of the long list (theme_version_facts.py, 2026-12-17)
VERSIONS = {"S19221I": (lib("007_001_016"), OLD, "962ce83f", "deb916f7"), "V20153I": (rd(car), NEW, "9b07bfdf", "dd1d5e3b"),
            "X20511I": (lib("007_030_001"), NEW, "f20ea407", "dd1d5e3b"), "Y21432J": (lib("007_039_008"), NEW, "62fe2da2", "dd1d5e3b"),
            "Y22292I": (lib("007_047_001"), NEW, "21ca216f", "dd1d5e3b"), "Y24073J": (rd(y24), NEW, "b2099a40", "dd1d5e3b")}
VERSIONS = {v: (*f, MREG) for v, f in VERSIONS.items()}
# the 006 versions (emulator 2026-12-22): BMW's M list is shorter there and differs, and the reader sits 16 bytes nearer
mreg = lambda v: rd(vdir, v, "00002720", "ID5_data_ro_bmwm_widget_variantregistry.pbvar")
for name, v, changed, long in (("M17345I", "006_006_006", "709af418", "c6bc4d94"), ("O18184I", "006_025_001", "93ae2f35", "3becc423"),
                               ("P18362I", "006_027_001", "c2c1c1c8", "ad103cf4")):
    VERSIONS[name] = (lib(v), bmw(v), changed, long, mreg(v))
# emulator 2026-12-23: four more whose M list is the 007 one (R19144I's library is 006_032_012's too; W20204I's files are V20153I's)
for name, v, changed, long in (("R19144I", "006_072_002", "78ca46f7", "da150cc7"), ("S19322I", "007_005_013", "fce15782", "dd1d5e3b"),
                               ("U20083I", "007_007_008", "7e8e9b30", "dd1d5e3b"), ("Y23236I", "007_049_001", "0ab04e3a", "dd1d5e3b")):
    VERSIONS[name] = (lib(v), bmw(v), changed, long, mreg(v))
L, M, B = "lib/libhmicoding.so", "ro/bmwm/widget/variantregistry.pbvar", "ro/bmw/widget/variantregistry.pbvar"
fails = passes = 0
def check(ok, what):
    global fails, passes
    if ok: passes += 1
    else: fails += 1; print("FAIL:", what)
def put(rel, data):
    p = os.path.join(work, rel); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(data)
def idrive(v):      # an iDrive update: its own files, our var folder stays
    put(L, VERSIONS[v][0]); put(M, VERSIONS[v][4]); put(B, VERSIONS[v][1])
def fresh(v):
    shutil.rmtree(work, ignore_errors=True); os.makedirs(os.path.join(work, "var")); idrive(v)
def run(*a): return subprocess.run([exe] + list(a), env=dict(os.environ, THEME_TEST_ROOT=work), capture_output=True).returncode
live = lambda rel: rd(work, rel)
def has(name): return os.path.exists(os.path.join(work, "var", name))
is_on = lambda v: (sha(live(L)), sha(live(M))) == VERSIONS[v][2:4]
is_off = lambda v: live(L) == VERSIONS[v][0] and live(M) == VERSIONS[v][4]

for v in VERSIONS:
    fresh(v)
    check(run("--status") == 40 and run("--on") == 0 and is_on(v) and run("--status") == 41, v + ": on")
    check(run("--off") == 0 and is_off(v) and run("--status") == 40, v + ": off")
    run("--on"); shutil.rmtree(os.path.join(work, "var", "factory"), True)
    check(run("--off") == 0 and is_off(v), v + ": off without the saved copies")
    run("--on")
    check([run("--started") for _ in range(3)] == [41, 41, 20] and is_off(v), v + ": put back by itself")

# the files of one version with the normal list of another: refused
for v, other in (("S19221I", NEW), ("X20511I", OLD)):
    fresh(v); put(B, other)
    check(run("--on") == 30 and is_off(v) and not has("probation"), v + " with another version's list: refused")

# an iDrive update while the M theme was on: the old version's saved library must never come back
for old, new in (("V20153I", "Y24073J"), ("S19221I", "X20511I"), ("Y24073J", "V20153I"), ("P18362I", "S19221I"), ("M17345I", "O18184I")):
    what = "%s -> %s: " % (old, new)
    fresh(old); run("--on"); idrive(new)
    check(has("probation") and run("--started") == 40 and not has("probation") and is_off(new), what + "the old probation is dropped")
    check(run("--off") == 4 and is_off(new), what + "off changes nothing")
    check(run("--on") == 0 and is_on(new) and run("--off") == 0 and is_off(new), what + "on and off use the new files")
    fresh(old); run("--on"); kept = live("var/factory/libhmicoding.so"); idrive(new); run("--on")
    put("var/factory/libhmicoding.so", kept)
    check(run("--off") == 0 and is_off(new), what + "an old saved copy is not used")
# an update to a version we do not know
fresh("V20153I"); run("--on"); odd = VERSIONS["V20153I"][0][:-1] + b"\x7f"; put(L, odd)
check([run("--started") for _ in range(4)] == [43] * 4 and not has("probation") and live(L) == odd, "an update to an unknown version: left alone")
# a theme another MTools build set (another brand number at the same words): MTools can go back, or on to BMW M
for v in VERSIONS:
    fresh(v); run("--on"); m = bytearray(live(L)); shutil.rmtree(os.path.join(work, "var"))
    at = next(i for i in range(0, len(m), 4) if m[i:i + 4] == b"\x10\x10\x81\xe3" and VERSIONS[v][0][i:i + 4] != m[i:i + 4])
    m[at] = 4; other = bytes(m)
    def another(): fresh(v); put(L, other)
    another(); check(run("--status") == 44 and run("--started") == 44 and live(L) == other, v + ": another build's theme is seen, not touched")
    check(run("--off") == 0 and is_off(v) and run("--status") == 40, v + ": another build's theme -> BMW")
    another(); check(run("--on") == 0 and is_on(v) and run("--off") == 0 and is_off(v), v + ": another build's theme -> BMW M -> BMW")
    bad = bytearray(other); bad[-1] ^= 1; another(); put(L, bytes(bad))
    check(run("--status") == 43 and run("--off") == 18 and run("--on") == 30 and live(L) == bytes(bad), v + ": anything else changed: refused")
print("%d passed, %d failed" % (passes, fails)); sys.exit(1 if fails else 0)
