"""PC test of the look helper (look_tool.c built with -DACCENT_HOST_TEST). usage: python -I -B test_look_tool.py EXE [test-name ...]
A fake car under LOOK_TEST_WORK (default: work/ beside this file): Plugins/<App>/ (app flash), MTools-look/ (notes), data/ID6Looks/ (hard disk)."""
import hashlib, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
EXE = os.path.abspath(sys.argv[1])
ROOT = os.path.abspath(os.environ.get("LOOK_TEST_WORK", HERE + "/work")).replace("\\", "/")
P, N, D = ROOT + "/Plugins", ROOT + "/MTools-look", ROOT + "/data/ID6Looks"
sha = lambda b: hashlib.sha256(b).hexdigest()


def blob(tag, n):
    """n bytes that depend on tag"""
    out, i = b"", 0
    while len(out) < n:
        out += hashlib.sha256(("%s/%d" % (tag, i)).encode()).digest()
        i += 1
    return out[:n]


# app -> look files and their sizes (sizes around the hash's block edges and the 64 KiB copy block)
APPS = {
    "MDrive": {"MDrive_screen.pak": 200000, "MDrive_ALL_Images.zip": 65537},
    "MBoost": {"MBoost_screen.pak": 65536, "MBoost_ALL_Images.zip": 55},
    "MApps": {"MApps_MBoost_screen.pak": 131072, "MApps_MLaunch_screen.pak": 56, "MApps_MShift_screen.pak": 63,
              "MApps_MStrobe_screen.pak": 64, "MApps_MTemps_screen.pak": 65, "MApps_ALL_Images.zip": 1},
}
LOOKS = {"MDrive": ["Current", "Neon", "Retro"], "MBoost": ["Current", "Neon", "Clean"], "MApps": ["Current", "Neon"]}
look_file = lambda app, look, name: blob("%s/%s/%s" % (app, look, name), APPS[app][name])
fixed = lambda app: {"lib%s.so" % app: blob(app + "/so", 70000), app + ".xml": blob(app + "/xml", 3000),
                     app + ".manifest": b"manifest\n"}


def rd(p):
    with open(p, "rb") as f:
        return f.read()


def wr(p, b):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(b)


def app_index(app, looks, files=None, needs=None, names=None):
    """the per-app index text; files: look -> {name: bytes}"""
    files = files or {l: {n: look_file(app, l, n) for n in APPS[app]} for l in looks}
    needs = fixed(app) if needs is None else needs
    t = "ID6LOOK 1\napp %s\n" % app
    for n in ("lib%s.so" % app, app + ".xml"):
        if n in needs:
            t += "need %s %s\n" % (sha(needs[n]), n)
    for l in looks:
        t += "look %s %s\n" % (l, (names or {}).get(l, l.replace("_", " ")))
        for n, b in files[l].items():
            t += "file %s %d %s\n" % (sha(b), len(b), n)
    return t, files


def store(app, looks, **kw):
    t, files = app_index(app, looks, **kw)
    for l in looks:
        for n, b in files[l].items():
            wr("%s/%s/%s/%s" % (D, app, l, n), b)
    wr("%s/%s/index.txt" % (D, app), t.encode())


def install(app, look="Inst"):
    """the app on the flash, in a look ('Inst': the installer's, not one of the stored ones)"""
    for n, b in fixed(app).items():
        wr("%s/%s/%s" % (P, app, n), b)
    for n in APPS[app]:
        wr("%s/%s/%s" % (P, app, n), look_file(app, look, n))


def car(apps=("MDrive", "MBoost", "MApps"), disk=True, looks=True):
    shutil.rmtree(ROOT, ignore_errors=True)
    os.makedirs(P)
    for a in apps:
        install(a)
    if disk:
        os.makedirs(ROOT + "/data")
    if disk and looks:
        for a in apps:
            store(a, LOOKS[a])
        wr(D + "/index.txt", ("ID6LOOKS 1\n" + "".join("app %s\n" % a for a in apps)).encode())


def run(*a, **env):
    r = subprocess.run([EXE] + list(a), env=dict(os.environ, LOOK_TEST_ROOT=ROOT, **env), capture_output=True)
    return r.returncode, r.stdout.decode().replace("\r", "").splitlines(), r.stderr.decode().replace("\r", "")


code = lambda *a, **env: run(*a, **env)[0]


def flash():
    """every file on the app flash and every note"""
    out = {}
    for top in (P, N):
        for d, _, fs in os.walk(top):
            for f in fs:
                p = os.path.join(d, f)
                out[os.path.relpath(p, ROOT).replace("\\", "/")] = rd(p)
    return out


def has(app, look):
    return all(rd("%s/%s/%s" % (P, app, n)) == look_file(app, look, n) for n in APPS[app])


def note(app, kind="look"):
    p = "%s/%s.%s" % (N, app, kind)
    return rd(p).decode().strip() if os.path.exists(p) else None


no_temps = lambda: not [k for k in flash() if k.endswith("-new")]
TESTS = []


def test(f):
    TESTS.append(f)
    return f


def eq(got, want, what=""):
    assert got == want, "%s: got %r, want %r" % (what or "value", got, want)


@test
def status_and_list_without_disk():
    car(disk=False)
    eq(run("--status")[:2], (0, ["disk=no apps=0"]))
    eq([code("--list"), code("--list", "MDrive"), code("--set", "MDrive", "Neon"), code("--verify")], [50] * 4)


@test
def status_and_list_without_looks_folder():
    car(looks=False)
    eq(run("--status")[:2], (0, ["disk=yes apps=0"]))
    eq([code("--list"), code("--list", "MDrive"), code("--set", "MDrive", "Neon"), code("--verify")], [51] * 4)


@test
def disk_not_ready():
    car()
    before = flash()
    e = {"LOOK_TEST_DISK_NOT_READY": "1"}
    eq(run("--status", **e)[:2], (0, ["disk=notready apps=0"]))
    eq([code("--list", **e), code("--list", "MDrive", **e), code("--set", "MDrive", "Neon", **e), code("--verify", **e)], [52] * 4)
    eq(flash(), before, "flash")


@test
def status_with_disk():
    car()
    eq(run("--status")[:2], (0, ["disk=yes apps=3"]))
    shutil.rmtree(P + "/MBoost")
    eq(run("--status")[:2], (0, ["disk=yes apps=2"]), "one app not installed")


@test
def list_apps_in_index_order_with_look_in_use():
    car()
    eq(run("--list")[:2], (0, ["app MDrive ? -", "app MBoost ? -", "app MApps ? -"]))
    eq(code("--set", "MBoost", "Clean"), 0)
    eq(run("--list")[:2], (0, ["app MDrive ? -", "app MBoost Clean - Clean", "app MApps ? -"]))
    shutil.rmtree(P + "/MDrive")   # stored but not installed: left out
    wr(D + "/MApps/index.txt", b"rubbish\n")   # a damaged index: that app is left out, the others stay
    eq(run("--list")[:2], (0, ["app MBoost Clean - Clean"]))


@test
def list_one_apps_looks():
    car()
    eq(run("--list", "MDrive")[:2], (0, ["look Current - Current", "look Neon - Neon", "look Retro - Retro"]))
    eq(code("--set", "MDrive", "Neon"), 0)
    eq(run("--list", "MDrive")[:2], (0, ["look Current - Current", "look Neon * Neon", "look Retro - Retro"]))
    eq(run("--list", "MBoost")[:2], (0, ["look Current - Current", "look Neon - Neon", "look Clean - Clean"]), "another app's own set")


@test
def list_leaves_out_damaged_looks():
    car()
    os.remove(D + "/MDrive/Neon/MDrive_screen.pak")
    wr(D + "/MDrive/Retro/MDrive_ALL_Images.zip", look_file("MDrive", "Retro", "MDrive_ALL_Images.zip")[:-1])
    eq(run("--list", "MDrive")[:2], (0, ["look Current - Current"]))


@test
def list_display_names():
    car(apps=("MDrive",))
    store("MDrive", ["Current", "Light_Grid"] if False else ["Current", "Neon"], names={"Current": "Standard", "Neon": "Light Grid 2"})
    eq(run("--list", "MDrive")[:2], (0, ["look Current - Standard", "look Neon - Light Grid 2"]))


@test
def list_apps_shows_the_name_of_each_look_in_use():
    """the apps page shows each app's theme by the installer's name for it, not its id"""
    car(apps=("MDrive", "MBoost"))
    store("MDrive", ["Current", "Neon"], names={"Current": "Standard", "Neon": "Light Grid 2"})
    eq(run("--list")[:2], (0, ["app MDrive ? -", "app MBoost ? -"]))   # not known: no name
    for look, shown in (("Neon", "Light Grid 2"), ("Current", "Standard")):
        eq(code("--set", "MDrive", look), 0)
        eq(run("--list")[:2], (0, ["app MDrive %s - %s" % (look, shown), "app MBoost ? -"]))
    wr(N + "/MDrive.look", b"Gone\n")   # a marker for a look no longer stored: its id is all there is
    eq(run("--list")[:2], (0, ["app MDrive Gone - Gone", "app MBoost ? -"]))
    wr(N + "/MDrive.pending", b"Neon\n")
    eq(run("--list")[:2], (0, ["app MDrive Gone Neon Gone", "app MBoost ? -"]))


@test
def list_64_and_more_looks_in_order():
    car(apps=("MBoost",))
    looks = ["Current"] + ["L%03d" % ((i * 37) % 100) for i in range(99)]   # 100 looks, not in sorted order
    files = {l: {n: blob("many/%s/%s" % (l, n), 40) for n in APPS["MBoost"]} for l in looks}
    store("MBoost", looks, files=files)
    eq(run("--list", "MBoost")[:2], (0, ["look %s - %s" % (l, l) for l in looks]))
    eq(code("--set", "MBoost", looks[77]), 0)
    eq(rd(P + "/MBoost/MBoost_screen.pak"), files[looks[77]]["MBoost_screen.pak"])
    eq(run("--list", "MBoost")[1][77], "look %s * %s" % (looks[77], looks[77]))


@test
def damaged_or_unsafe_index_is_refused():
    def bad(text, what):
        car(apps=("MDrive",))
        before = flash()
        wr(D + "/MDrive/index.txt", text.encode())
        eq([code("--list", "MDrive"), code("--set", "MDrive", "Neon"), code("--verify")], [53] * 3, what)
        eq(flash(), before, what)
    good, _ = app_index("MDrive", ["Current", "Neon"])
    car(apps=("MDrive",))
    wr(D + "/MDrive/index.txt", good.encode())
    eq(code("--list", "MDrive"), 0, "the good one")
    bad("rubbish", "rubbish")
    bad(good.replace("ID6LOOK 1", "ID6LOOK 2"), "another format version")
    bad(good.replace("app MDrive", "app MBoost"), "another app's index")
    bad(app_index("MDrive", ["Neon", "Retro"])[0], "no standard look")
    bad(good.replace("MDrive_screen.pak", "../MDrive_screen.pak"), "a path")
    bad(good.replace("file ", "file x", 1), "a bad hash")
    bad(good + "look Neon again\n", "a look twice")
    bad(good + "look Empty Empty\n", "a look without files")
    bad(good + "what is this\n", "an unknown line")
    f = {l: dict({n: look_file("MDrive", l, n) for n in APPS["MDrive"]}) for l in ("Current", "Neon")}
    f["Neon"].pop("MDrive_ALL_Images.zip")
    bad(app_index("MDrive", ["Current", "Neon"], files=f)[0], "looks with different files")
    for name in ("libMDrive.so", "MDrive.xml", "MDrive.manifest", "MBoost_screen.pak"):   # only this app's packs and pictures
        f = {l: {name: blob(l, 50)} for l in ("Current", "Neon")}
        bad(app_index("MDrive", ["Current", "Neon"], files=f)[0], name)
    f = {l: {"MDrive_ALL_Images.zip": blob(l, 1000000)} for l in ("Current", "Neon")}   # iDrive shows nothing from 1,000,000 bytes
    bad(app_index("MDrive", ["Current", "Neon"], files=f)[0], "pictures zip too big")


@test
def set_happy_path_three_apps():
    car()
    for app in APPS:
        before = flash()
        rc, out, err = run("--set", app, "Neon")
        eq(rc, 0, app + " " + err)
        assert has(app, "Neon"), app + ": files are not the stored look's"
        eq(note(app), "Neon", app + " marker")
        eq(note(app, "pending"), None, app + " pending")
        assert no_temps(), "temporary files left"
        after = flash()
        for k in before:   # every other app, and this app's other files, as they were
            if not k.startswith("Plugins/%s/%s_" % (app, app)):
                eq(after[k], before[k], k)
    eq(run("--list")[1], ["app MDrive Neon - Neon", "app MBoost Neon - Neon", "app MApps Neon - Neon"])


@test
def two_apps_on_different_looks():
    car()
    eq([code("--set", "MDrive", "Retro"), code("--set", "MBoost", "Clean"), code("--set", "MApps", "Current")], [0, 0, 0])
    assert has("MDrive", "Retro") and has("MBoost", "Clean") and has("MApps", "Current")
    eq(run("--list")[1], ["app MDrive Retro - Retro", "app MBoost Clean - Clean", "app MApps Current - Current"])
    eq(code("--set", "MDrive", "Current"), 0)
    assert has("MDrive", "Current") and has("MBoost", "Clean"), "back to the standard look, the other app kept"


@test
def app_with_a_single_look():
    car(apps=("MDrive", "MBoost"))
    store("MBoost", ["Current"])
    eq(run("--list", "MBoost")[:2], (0, ["look Current - Current"]))
    eq(code("--set", "MBoost", "Current"), 0)
    assert has("MBoost", "Current")
    eq(code("--set", "MBoost", "Current"), 4)
    eq(code("--set", "MBoost", "Neon"), 54, "a look only the other app has")


@test
def set_twice_is_already_set():
    car()
    eq(code("--set", "MDrive", "Neon"), 0)
    before = flash()
    times = {k: os.stat(ROOT + "/" + k).st_mtime_ns for k in before}
    eq(code("--set", "MDrive", "Neon"), 4)
    eq(flash(), before, "flash")
    eq({k: os.stat(ROOT + "/" + k).st_mtime_ns for k in before}, times, "nothing rewritten")


@test
def installer_look_already_there_gets_its_marker():
    car()
    install("MDrive", "Retro")   # the installer put Retro there and wrote no marker
    eq(code("--set", "MDrive", "Retro"), 0)
    eq(note("MDrive"), "Retro")
    eq(code("--set", "MDrive", "Retro"), 4)


@test
def corrupt_stored_file_changes_nothing():
    for app in APPS:
        for i, name in enumerate(APPS[app]):
            for how in ("flip", "short", "long", "gone"):
                car()
                eq(code("--set", "MBoost" if app != "MBoost" else "MDrive", "Neon"), 0)
                before = flash()
                p = "%s/%s/Neon/%s" % (D, app, name)
                b = bytearray(rd(p))
                if how == "flip":
                    b[len(b) // 2] ^= 1
                    wr(p, bytes(b))
                elif how == "short":
                    wr(p, bytes(b[:-1]))
                elif how == "long":
                    wr(p, bytes(b) + b"x")
                else:
                    os.remove(p)
                what = "%s file %d %s" % (app, i, how)
                eq(code("--set", app, "Neon"), 55, what)
                eq(flash(), before, what)
                eq(code("--set", app, "Current"), 0, what + ": another look still sets")


@test
def flash_full_changes_nothing():
    car()
    before = flash()
    need = sum(APPS["MDrive"].values()) + 2 * 1048576
    eq(code("--set", "MDrive", "Neon", LOOK_TEST_FLASH_FREE="0"), 36)
    eq(code("--set", "MDrive", "Neon", LOOK_TEST_FLASH_FREE=str(need - 1)), 36)
    eq(flash(), before, "flash")
    eq(code("--set", "MDrive", "Neon", LOOK_TEST_FLASH_FREE=str(need)), 0, "exactly enough")
    eq(code("--set", "MDrive", "Neon", LOOK_TEST_FLASH_FREE="0"), 4, "nothing to copy needs no room")


def fail_at_every_file(hook, want):
    for app in APPS:
        for i in range(1, len(APPS[app]) + 1):
            car()
            eq(code("--set", "MBoost" if app != "MBoost" else "MDrive", "Neon"), 0)
            before = flash()
            what = "%s %s=%d" % (app, hook, i)
            eq(code("--set", app, "Neon", **{hook: str(i)}), want, what)
            eq(flash(), before, what)
        eq(code("--set", app, "Neon", **{hook: str(len(APPS[app]) + 1)}), 0, app + ": one past the last file")


@test
def write_failure_at_each_file_changes_nothing():
    fail_at_every_file("LOOK_TEST_FAIL_WRITE", 58)


@test
def bad_read_back_at_each_file_changes_nothing():
    fail_at_every_file("LOOK_TEST_BAD_READBACK", 59)


@test
def out_of_room_while_writing_is_flash_full():
    car()
    before = flash()
    eq(code("--set", "MApps", "Neon", LOOK_TEST_FAIL_WRITE="3", LOOK_TEST_ENOSPC="1"), 36)
    eq(flash(), before, "flash")


@test
def rename_failure_at_each_file_then_finish_or_go_back():
    for app in APPS:
        names = list(APPS[app])
        for i in range(1, len(names) + 1):
            for then in ("Neon", "Current"):
                car()
                eq(code("--set", app, "Current"), 0)
                eq(code("--set", "MBoost" if app != "MBoost" else "MDrive", "Retro" if app == "MBoost" else "Clean"), 0)
                before = flash()
                what = "%s rename %d then %s" % (app, i, then)
                rc, out, err = run("--set", app, "Neon", LOOK_TEST_FAIL_RENAME=str(i))
                eq(rc, 61, what)
                after = flash()
                for k, name in enumerate(names):   # each file whole: the new one before the failure, the old one from it on
                    eq(after["Plugins/%s/%s" % (app, name)], look_file(app, "Neon" if k < i - 1 else "Current", name), what + " " + name)
                    assert ("new: " if k < i - 1 else "old: ") + name in err, what + ": the report does not say " + name
                eq(note(app), "Current", what + " marker")
                eq(note(app, "pending"), "Neon", what + " pending")
                assert no_temps(), what + ": temporary files left"
                for k in before:
                    if not k.startswith("Plugins/%s/%s_" % (app, app)):
                        eq(after[k], before[k], what + " " + k)
                assert "app %s Current Neon Current" % app in run("--list")[1], what + ": the list does not show it unfinished"
                eq(code("--set", app, then), 0, what + ": second run")
                assert has(app, then), what + ": second run's files"
                eq((note(app), note(app, "pending")), (then, None), what + " notes after")
                eq(code("--set", app, then), 4, what + ": third run")


@test
def look_for_another_app_version_language_or_m_setting_is_refused():
    for name, what in (("libMDrive.so", "app version"), ("MDrive.xml", "language or M setting")):
        car()
        wr("%s/MDrive/%s" % (P, name), b"another build")
        before = flash()
        eq(code("--set", "MDrive", "Neon"), 56, what)
        eq(run("--list", "MDrive")[:2], (56, []), what)
        eq(flash(), before, what)
        eq(code("--set", "MBoost", "Neon"), 0, "the other app is not affected")
    car()
    os.remove(P + "/MDrive/MDrive.xml")
    eq(code("--set", "MDrive", "Neon"), 56, "page file missing")
    car()
    os.remove(P + "/MDrive/MDrive_screen.pak")
    before = flash()
    eq(code("--set", "MDrive", "Neon"), 56, "a file the app does not have is never created")
    eq(flash(), before)


@test
def symlinks_are_refused():
    # The Windows test program cannot see a real link (no lstat): LOOK_TEST_LINK names the path to treat as one.
    for path in (P + "/MDrive", P + "/MDrive/MDrive_screen.pak", P + "/MDrive/MDrive_ALL_Images.zip", P + "/MDrive/libMDrive.so",
                 D + "/MDrive/Neon/MDrive_screen.pak"):
        car()
        before = flash()
        eq(code("--set", "MDrive", "Neon", LOOK_TEST_LINK=path), 55 if path.startswith(D) else 57, path)
        eq(flash(), before, path)
    car()
    eq(run("--list", LOOK_TEST_LINK=P + "/MDrive")[1], ["app MBoost ? -", "app MApps ? -"], "a linked app folder is not listed")
    eq(code("--list", "MDrive", LOOK_TEST_LINK=P + "/MDrive"), 57)


@test
def verify_good_and_bad():
    car()
    rc, out, err = run("--verify")
    eq((rc, out), (0, ["ok %d" % sum(len(APPS[a]) * len(LOOKS[a]) for a in APPS)]))
    for how in ("flip", "short", "gone"):
        car()
        p = D + "/MApps/Neon/MApps_MShift_screen.pak"
        b = bytearray(rd(p))
        b[0] ^= 0x80
        os.remove(p) if how == "gone" else wr(p, bytes(b) if how == "flip" else bytes(b[:-1]))
        rc, out, err = run("--verify")
        eq((rc, out), (55, ["bad MApps/Neon/MApps_MShift_screen.pak"]), how)
    car()
    os.remove(D + "/MBoost/index.txt")
    eq(run("--verify")[:2], (53, ["bad MBoost/index.txt"]), "an app's index gone")
    car()
    shutil.rmtree(P)   # no app installed: the stored files still check
    os.makedirs(P)
    eq(code("--verify"), 0, "no apps installed")


@test
def unknown_app_unknown_look_bad_arguments():
    car(apps=("MDrive", "MBoost"))
    install("MApps")   # installed, nothing stored for it
    before = flash()
    eq(code("--set", "MApps", "Neon"), 64, "installed app without stored looks")
    eq(code("--set", "Nothing", "Neon"), 64, "unknown app")
    eq(code("--list", "Nothing"), 64, "unknown app's list")
    eq(code("--set", "MDrive", "Clean"), 54, "a look only MBoost has")
    eq(code("--set", "MDrive", "Nothing"), 54, "unknown look")
    shutil.rmtree(P + "/MBoost")
    eq(code("--set", "MBoost", "Neon"), 64, "stored but not installed")
    install("MBoost")
    for a in ([], ["--set"], ["--set", "MDrive"], ["--set", "../x", "Neon"], ["--set", "MDrive", "a/b"], ["--frob"], ["--list", "a", "b"],
              ["--set", "MDrive", "Neon", "x"], ["--status", "x"]):
        eq(code(*a), 2, a)
    eq(flash(), before, "flash")


@test
def note_write_failures():
    car()
    eq(code("--set", "MBoost", "Clean"), 0)
    before = flash()
    eq(code("--set", "MDrive", "Neon", LOOK_TEST_FAIL_NOTE="pending"), 60)
    eq(flash(), before, "pending note failed: nothing changed")
    eq(code("--set", "MDrive", "Neon", LOOK_TEST_FAIL_NOTE="marker"), 62)
    assert has("MDrive", "Neon") and note("MDrive") is None and note("MDrive", "pending") == "Neon"
    eq(note("MBoost"), "Clean", "the other app's marker")
    eq(code("--set", "MDrive", "Neon"), 0, "second run writes the marker")
    eq((note("MDrive"), note("MDrive", "pending")), ("Neon", None))


@test
def leftover_temporary_from_a_power_cut_is_cleared():
    car()
    wr(P + "/MDrive/MDrive_screen.pak.look-new", b"half a file")
    eq(code("--set", "MDrive", "Neon"), 0)
    assert has("MDrive", "Neon") and no_temps()


only = sys.argv[2:]
failed = 0
for t in TESTS:
    if only and t.__name__ not in only:
        continue
    try:
        t()
        print("PASS", t.__name__)
    except AssertionError as e:
        failed += 1
        print("FAIL", t.__name__, "-", str(e)[:300])
shutil.rmtree(ROOT, ignore_errors=True)
print("%d of %d failed" % (failed, len(only) or len(TESTS)))
sys.exit(1 if failed else 0)
