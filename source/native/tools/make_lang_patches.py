"""Picture words per language (app languages, 2026-12-21): for every screen file of the payload, a patch pack with the
pictures whose words are drawn in the language (tools/lang_draw.py), of each only what the words change.

  python tools/make_lang_patches.py <code> [<out folder>] [--work <folder>] [--only <App>]
      default out: native/out/lang/<code>/pictures; work: <source>/../lang_work (two copies of native/, ~400 MB each)
Writes <out>/<payload path of the screen file> (e.g. payload/MTools/MTools_screen.pak,
payload/looks/MCodes/Classic-noM/MCodes_patch.pak) in the download's form (small(), source/lang_pictures.go),
<out>/../patches.json (what was written; "unmatched": pictures of the file the English rebuild did not make byte for
byte, which stay English: e.g. a look built by an older page maker; "failed_steps") and
<out>/../fit.jsonl (texts still too long: tools/lang_draw.py REPORT). Run it in a scratch copy of source/: the page
makers write into native/. Needs Windows' own fonts.

How the payload's screen files are made (the recipe, RECIPE below, run from native/ as tools/stage_payload.py and
docs/BUILD.md describe it):
  - the gauge apps' art (make_mtemps_art, make_mshift_art (also MShift_screen.pak, version 1), make_mlaunch_art) draws
    pictures into plugin/<App>_ALL_Images.zip; make_dash_pack (MTemps, MBoost), make_mlaunch_fullscreen,
    make_mhd_fullscreen, make_mcodes_fullscreen, make_mservice, make_mstrobe_fullscreen, make_mtools_fullscreen and
    tune_app's apps (make_savediag, make_mhybrid, make_bm3, make_mgflasher, make_mdrive, make_mxdrive,
    make_mdpf) write plugin/<App>_screen.pak;
    make_airplay_app --pak the Airplay page; make_mapps the five plugin/MApps_<App>_screen.pak from those;
    make_mstrobe_cars plugin/mstrobe_cars/<car>/; make_mhd_v2 private/plugin/mhdlive-v2/MHDLive_screen.pak;
  - menu_look.py <Look> <App> / cars: the menu apps' looks, plugin/looks/<App>/<Look>/<App>_screen.pak and
    <Look>-noM/<App>_patch.pak (the title without the M), plugin/looks/mstrobe-cars/<car>/<Look>_patch.pak;
  - not rebuilt here: the gauge apps' looks (make_design_pack.py from the design kit's browser export: their words are
    drawn by the browser) and Current-noM (make_nom_current.py: the app's own pictures with another title band);
  - tools/stage_payload.py copies plugin/ (private/plugin first) to payload/ unchanged.
The recipe is run twice in copies of native/: in English and in the language (python tools/lang_draw.py <code> ...).
Every picture whose English rebuild differs from the language rebuild is a translated picture, known by its English
picture (the record's words). A payload file's picture that is exactly such an English picture gets the language
picture, whichever file it is in (so Current-noM, the cars and the private packs with the same pictures get them
too); pictures the rebuild does not make byte for byte (patches.json "unmatched") stay as they are. For a look patch
the pictures are the ones after the patch is put in its screen (<Look>/<App>_screen.pak, MStrobe's look for a car).

iDrive's own pages (<App>_ALL_Images.zip) are not changed here; patches.json "idrive_zips" counts the zip pictures
that have translated words."""
import hashlib
import io
import json
import os
import shutil
import struct
import subprocess
import sys
import time
import zipfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pack_index  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
SOURCE = NATIVE.parent
MENU_APPS = ("MCodes", "MTools", "MService", "MHybrid", "MStrobe", "SaveDiag", "MDrive", "MxDrive", "MDPF", "MTyres", "cars")
RECIPE = [["make_mtemps_art.py"], ["make_mshift_art.py"], ["make_mlaunch_art.py"],
          ["make_dash_pack.py", "MTemps"], ["make_dash_pack.py", "MBoost"], ["make_mlaunch_fullscreen.py"],
          ["make_mhd_fullscreen.py"], ["make_mcodes_fullscreen.py"], ["make_mservice.py"],
          ["make_mstrobe_fullscreen.py"], ["add_still_previews.py", "MStrobe"], ["make_mtools_fullscreen.py"],
          ["make_savediag.py"], ["make_mhybrid.py"], ["make_bm3.py"], ["make_mgflasher.py"],
          ["make_mdrive.py"], ["make_mxdrive.py"], ["make_mdpf.py"], ["make_mtyres.py"],
          ["make_airplay_app.py", "--pak"], ["make_mapps.py"], ["make_mstrobe_cars.py"], ["make_mhd_v2.py"]]


def looks():
    sys.path.insert(0, str(NATIVE / "tools"))
    import menu_look   # noqa: E402  (its LOOKS only)
    return list(menu_look.LOOKS)


def recipe(only=None):
    """Every step, or (--only <App>) the ones that draw that app alone: its page maker and its looks."""
    steps = RECIPE + [["menu_look.py", look, what] for look in looks() for what in MENU_APPS]
    steps += [["make_mapps_looks.py", look] for look in looks()]   # M Apps' copy of MStrobe in each look, from the look just drawn
    return [s for s in steps if not only or s[0].startswith(f"make_{only.lower()}") or only in s[1:]
            or only == "MStrobe" and s[0] == "make_mapps_looks.py"]


def of_app(rel, only):
    """A payload screen file of that app (payload/<App>/..., payload/looks/<App>/...); every file when no app is given."""
    return not only or f"/{only}/" in "/" + rel or "/looks/MApps/" in rel and rel.endswith(f"/MApps_{only}_screen.pak")


# ---- screen files ----
def records(data):
    """Every picture record of a screen file, uncompressed (pack_index.plain), in file order."""
    words = pack_index.plain(data)
    return [tuple(words[a:b]) for a, b in pack_index._records(words)[1]]


def packs(native):
    """The screen files a build made (plugin/ and private/plugin/)."""
    for path in sorted(native.glob("plugin/**/*.pak")) + sorted(native.glob("private/plugin/**/*.pak")):
        data = path.read_bytes()
        if len(data) % 4 == 0 and data[:4] == b"MSP1":
            yield path


def changed_pictures(english, lang):
    """{picture id: language record} for each picture that differs between two builds of one screen file."""
    old = {r[0]: r for r in records(english)}
    return {r[0]: r for r in records(lang) if r[0] in old and old[r[0]] != r}


def final_records(payload, rel):
    """The English pictures of a payload screen file as installed: a look patch put into its screen."""
    data = (payload / rel).read_bytes()
    parts = rel.split("/")
    if not parts[-1].endswith("_patch.pak"):
        return records(data)
    if parts[1] == "mstrobe-cars":   # looks/mstrobe-cars/<car>/<Look>_patch.pak into MStrobe's look
        base = payload / "looks" / "MStrobe" / parts[-1][:-len("_patch.pak")] / "MStrobe_screen.pak"
    else:                            # looks/<App>/<Look>-noM/<App>_patch.pak into looks/<App>/<Look>/<App>_screen.pak
        base = payload / "looks" / parts[1] / parts[2].removesuffix("-noM") / parts[-1].replace("_patch", "_screen")
    pictures = {r[0]: r for r in records(base.read_bytes())}
    pictures.update((r[0], r) for r in records(data))
    return list(pictures.values())


# ---- the download's form: only what the words change (source/lang_pictures.go) ----
SMALL, RUN = b"ID6P", 4   # RUN: the shortest piece worth taking from the English picture, in words


def _rows(rec):
    """{line of the screen: (start, end)} of a record's rows."""
    out, at = {}, 5
    for y in range(rec[4]):
        start = at
        for _ in range(rec[start]):
            at += 2 + rec[at + 2]
        at += 1
        out[rec[2] + y & 0xFFFFFFFF] = (start, at)
    return out


def steps(english, new):
    """The new record's rows as steps over the English record's (lang_pictures.go): move, words to copy, new words."""
    old, todo = _rows(english), []   # todo: [copy from, count, new words]

    def copy(at, n):
        if todo and not todo[-1][2] and todo[-1][0] + todo[-1][1] == at:
            todo[-1][1] += n
        else:
            todo.append([at, n, []])

    def add(words):
        if not todo:
            todo.append([5, 0, []])
        todo[-1][2].extend(words)

    for y, (a, b) in _rows(new).items():
        c, d = old.get(y, (0, 0))
        if new[a:b] == english[c:d]:
            copy(c, b - a)
            continue
        places = {}
        for i in range(c, d - RUN + 1):
            places.setdefault(english[i:i + RUN], []).append(i)
        i, shift = a, c - a
        while i < b:
            found = places.get(new[i:i + RUN], ()) if i + RUN <= b else ()
            best = (0, 0)
            for f in ([i + shift] if i + shift in found else []) + list(found[:8]):
                n = RUN
                while i + n < b and f + n < d and new[i + n] == english[f + n]:
                    n += 1
                best = max(best, (n, f), key=lambda x: x[0])
            if best[0]:
                n, f = best
                copy(f, n)
                shift = f - i
                i += n
            else:
                add(new[i:i + 1])
                i += 1
    out, end = [], 5
    for at, n, words in todo:
        out += [at - end & 0xFFFFFFFF, n, len(words), *words]
        end = at + n
    return out


def piece(new, english):
    """One picture as the download holds it: the language's record over the English one it goes in place of."""
    todo = steps(english, new)
    flat = [*new[:5], zlib.crc32(struct.pack(f"<{len(english) - 5}I", *english[5:])), len(todo), *todo]
    return struct.pack(f"<{len(flat)}I", *flat)


def small(pieces):
    return SMALL + zlib.compress(b"".join(pieces), 9)


def pieces(data):
    """{picture: its piece} of a file small() made."""
    raw, out, at = zlib.decompress(data[len(SMALL):]), {}, 0
    while at < len(raw):
        end = at + 4 * (7 + struct.unpack_from("<I", raw, at + 24)[0])
        out[struct.unpack_from("<I", raw, at)[0]] = raw[at:end]
        at = end
    return out


def real_failures(failed, english):
    """The failed steps to report. make_mapps' XML step fails in English too, after its screen files are written; any
    other step failing in both leaves its pages English (2026-12-24: menu_look.py without build/redesign)."""
    return [f for f in failed if f not in english or not f.startswith("make_mapps.py")]


# ---- building ----
def copy_native(to):
    if to.exists():
        shutil.rmtree(to)
    shutil.copytree(NATIVE, to, ignore=shutil.ignore_patterns("out", "build_host_mtools_accent", "__pycache__",
                                                               "lang_work", "*.o", "*.exe"))


def build(code, native, log, only=None):
    """Runs the recipe in a copy of native/ with the words in this language; texts still too long go to fit.jsonl."""
    env = dict(os.environ, LANG_DRAW_REPORT=str(log.with_name("fit.jsonl")), PYTHONDONTWRITEBYTECODE="1")
    if code == "en":
        env["LANG_DRAW_RECORD"] = str(log.with_name("words.jsonl"))
    failed, start = [], time.time() - 2
    with log.open("w", encoding="utf-8") as out:
        for step in recipe(only):
            r = subprocess.run([sys.executable, "-B", "tools/lang_draw.py", code, "tools/" + step[0], *step[1:]],
                               cwd=native, env=env, stdout=out, stderr=subprocess.STDOUT)
            out.write(f"== {' '.join(step)}: exit {r.returncode}\n")
            out.flush()
            if r.returncode:
                failed.append(" ".join(step))
    (log.parent / "failed.json").write_text(json.dumps(failed))
    rebuilt = [p.relative_to(native).as_posix() for p in packs(native) if p.stat().st_mtime >= start]
    (log.parent / "rebuilt.json").write_text(json.dumps(rebuilt, indent=0))
    return failed


def translated_map(english, lang):
    """{English record: language record} over every screen file the two builds made."""
    found = {}
    for path in packs(english):
        other = lang / path.relative_to(english)
        if other.is_file() and other.read_bytes() != path.read_bytes():
            old = {r[0]: r for r in records(path.read_bytes())}
            for r in records(other.read_bytes()):
                if r[0] in old and old[r[0]] != r:
                    found.setdefault(old[r[0]], r)
    return found


def idrive_zips(english, lang):
    """{zip: pictures with translated words} for iDrive's own picture zips (not changed by this tool)."""
    out = {}
    for path in sorted(english.rglob("*_ALL_Images.zip")):
        other = lang / path.relative_to(english)
        if not other.is_file():
            continue
        with zipfile.ZipFile(path) as a, zipfile.ZipFile(other) as b:
            names = set(a.namelist()) & set(b.namelist())
            n = sum(a.read(x) != b.read(x) for x in names)
        if n:
            out[path.relative_to(english).as_posix()] = n
    return out


def tools_stamp(tools):
    """What the English copy was drawn with: every page maker and lang_draw.py."""
    return hashlib.sha256(b"".join(p.name.encode() + p.read_bytes() for p in sorted(tools.glob("*.py")))).hexdigest()


def english_stale(done, tools):
    """A kept English copy drawn by older tools matches no new picture: rebuild it."""
    return not done.is_file() or done.read_text() != tools_stamp(tools)


def make(code, out, work, only=None):
    work.mkdir(parents=True, exist_ok=True)
    english = work / "en" / "native"
    if english_stale(work / "en" / "done", NATIVE / "tools"):
        copy_native(english)
        build("en", english, work / "en" / "build.log", only)
        (work / "en" / "done").write_text(tools_stamp(NATIVE / "tools"))
    lang = work / code / "native"
    copy_native(lang)
    (work / code / "fit.jsonl").unlink(missing_ok=True)
    failed = build(code, lang, work / code / "build.log", only)
    english_failed = json.loads((work / "en" / "failed.json").read_text()) if (work / "en" / "failed.json").is_file() else []
    failed = real_failures(failed, english_failed)
    found = translated_map(english, lang)
    known = set()   # pictures the English rebuild made: a payload picture not among them can not be translated here
    rebuilt = work / "en" / "rebuilt.json"
    for path in [english / r for r in json.loads(rebuilt.read_text())] if rebuilt.is_file() else packs(english):
        known.update(hash(r) for r in records(path.read_bytes()))   # hashes: the records themselves took ~27 GB
    payload = SOURCE / "payload"
    before = out.parent / "patches.json"   # --only: the other apps' files and their entries stay as they are
    listing = json.loads(before.read_text(encoding="utf-8"))["files"] if only and before.is_file() else {}
    for path in sorted(payload.rglob("*.pak")):
        rel = path.relative_to(SOURCE).as_posix()
        if not of_app(rel, only):
            continue
        (out / rel).unlink(missing_ok=True)
        final = final_records(payload, path.relative_to(payload).as_posix())
        pictures = {r[0]: found[r] for r in final if r in found}
        entry = {"pictures": len(final), "unmatched": sum(hash(r) not in known for r in final), "translated": len(pictures)}
        if pictures:
            english_records = {r[0]: r for r in final}
            data = small([piece(pictures[i], english_records[i]) for i in sorted(pictures)])
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            entry["bytes"] = len(data)
        listing[rel] = entry
    if not only:   # the too-long report covers a whole run
        shutil.copyfile(work / code / "fit.jsonl", out.parent / "fit.jsonl") if (work / code / "fit.jsonl").is_file() \
            else (out.parent / "fit.jsonl").write_text("")
    summary = {"language": code, "failed_steps": failed, "files": listing, "idrive_zips": json.loads(before.read_text(encoding="utf-8")).get("idrive_zips", {}) if only and before.is_file() else idrive_zips(english, lang),
               "patches": sum("bytes" in e for e in listing.values()),
               "bytes": sum(e.get("bytes", 0) for e in listing.values())}
    (out.parent / "patches.json").write_text(json.dumps(summary, indent=1) + "\n", encoding="utf-8")
    shutil.rmtree(lang, ignore_errors=True)
    return summary


def main(argv):
    if not argv:
        raise SystemExit(__doc__)
    work = SOURCE.parent / "lang_work"
    if "--work" in argv:
        i = argv.index("--work")
        work = Path(argv[i + 1])
        del argv[i:i + 2]
    only = None
    if "--only" in argv:
        i = argv.index("--only")
        only = argv[i + 1]
        del argv[i:i + 2]
    code = argv[0]
    out = Path(argv[1]) if len(argv) > 1 else NATIVE / "out" / "lang" / code / "pictures"
    if out.exists() and not only:
        shutil.rmtree(out)
    out.mkdir(parents=True, exist_ok=True)
    s = make(code, out, work, only)
    print(f"{code}: {s['patches']} screen files with translated pictures, {s['bytes'] // 1024} KB -> {out}")
    if s["failed_steps"]:
        raise SystemExit(f"{code}: these page makers failed in the language (see the work folder's build.log): "
                         + ", ".join(s["failed_steps"]))


if __name__ == "__main__":
    main(sys.argv[1:])
