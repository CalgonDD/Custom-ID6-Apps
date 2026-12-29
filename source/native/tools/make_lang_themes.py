"""Picture words of the gauge apps' themes in other languages (app languages, 2026-12-22).
The themes are drawn by a design kit in a browser (tools/design), so make_lang_patches.py cannot redraw them;
this runs the same export with &lang= (tools/design/lang.js), which draws only the pictures with words.

  python tools/make_lang_themes.py <design folder> <out folder> <codes, e.g. de,ru> <Apps, e.g. MBoost,MShift> <Looks> [jobs]
Writes <out>/<code>/<App>_<Look>[_noM][_top5000]_<picture>.png ("en" too: the approved pictures again, which
english_pictures() checks against the look's screen file) and <out>/report.jsonl (every word: size, width, room, fits).
Then puts what the words change into native/out/lang/<code>/pictures, beside what make_lang_patches.py <code> made
(run that first), for tools/make_lang_pack.py. Needs a Chromium (tools/design/headless.py) and, the first time, the internet for the design fonts (kept in <out>/fonts)."""
import concurrent.futures
import glob
import hashlib
import http.server
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request
from pathlib import Path

from PIL import Image, ImageChops

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lang_draw  # noqa: E402
import make_lang_patches  # noqa: E402
import make_mapps  # noqa: E402
import make_mapps_looks  # noqa: E402
import make_screen_pack  # noqa: E402

TOOL = Path(__file__).resolve().parent / "design"
TYPES = {".js": "text/javascript", ".html": "text/html", ".png": "image/png", ".svg": "image/svg+xml"}
FONT_HOSTS = ("https://fonts.googleapis.com/", "https://fonts.gstatic.com/", "https://cdn.jsdelivr.net/")
# The design kit fetches its fonts itself: through this server they are downloaded once, not once per picture run.
FETCH = """<script>{const f=window.fetch;window.fetch=(u,o)=>f(/^https:/.test(u)?"/font?u="+encodeURIComponent(u):u,o)}</script>"""
UNITS = re.compile(r"[-\d. ]*(rpm x\d+|x\d|km/h|mph|deg|g/s|l/h|s|ok|rpm|psi|bar|kpa|v)$", re.I)   # as they are in every language
NOISE = 60   # of 255; measured 2026-12-22: at most 30 between the browser versions, at least 131 for a changed word
SHORT = json.loads((TOOL / "short_words.json").read_text(encoding="utf-8"))   # for a place the translation does not fit
LOCK = threading.Lock()
WORDS, MISSING = set(), set()   # every text drawn; (code, text) without a translation


def translations(code, texts):
    """{English: [translation, shorter ones for a tight place]} of the texts that have one (lang_draw.translation: app names, units stay English)."""
    with LOCK:   # lang_draw holds one language at a time
        lang_draw.TABLE, lang_draw.UPPER, lang_draw.CODE = tables(code)
        found = {t: [tr, *short_words(code, t)] for t in texts if (tr := themed(t))}
        if code == "en":
            WORDS.update(t for t in texts if needs_words(t))
        else:
            MISSING.update((code, t) for t in texts if t not in found and needs_words(t))
        return found


def themed(text):
    """The theme's own word first ("NOW": a short word lang_draw keeps); numbers in it as %d ("SHIFT AT %d")."""
    if text.strip() in lang_draw.NAMES and text != "Apps":   # "Apps" is a heading here (Tools), not the app's name
        return None
    numbers = re.findall(r"\d+", text)
    tr = lang_draw.TABLE.get(text) or lang_draw.TABLE.get(re.sub(r"\d+", "%d", text))
    if tr:
        return numbered(tr, numbers)
    for phrase, whole in lang_draw.TABLE.items():   # a look draws "charging  /  using" as two words
        sides, done = phrase.split("  /  "), str(whole).split("  /  ")
        if text in sides and len(sides) == len(done) > 1:
            return done[sides.index(text)]
    return lang_draw.translation(text)


def numbered(text, numbers):
    return text.replace("%d", "{}").format(*numbers) if "%d" in text else text


def short_words(code, text):
    return [numbered(s, re.findall(r"\d+", text)) for s in SHORT.get(code, {}).get(re.sub(r"\d+", "%d", text), [])]


def needs_words(text):
    """A text with letters that is not an app name or a unit (those stay English). Short words in capitals ("GO", "NOW")
    count too: lang_draw keeps them, a theme does not."""
    core = text.strip()
    if not any(c.isalpha() for c in core) or UNITS.match(core) or core in lang_draw.NAMES:
        return False
    return bool(re.fullmatch("[A-Z]{2,3}", core)) or not lang_draw.make_lang.KEEP.match(core)


def tables(code, made={}):
    if code not in made:
        table = lang_draw.make_lang.load(code)
        made[code] = (table, {k.upper(): lang_draw.make_lang.capitals(v, code) for k, v in table.items()}, code)
    return made[code]


def handler(design, out):
    class Handler(http.server.BaseHTTPRequestHandler):
        def answer(self, data, kind="application/json"):
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            url = urllib.parse.urlsplit(self.path)
            if url.path == "/font":
                return self.font(urllib.parse.parse_qs(url.query)["u"][0])
            root, _, rest = url.path.lstrip("/").partition("/")
            base = {"design": design, "tool": TOOL}.get(root)
            file = (base / rest).resolve() if base else None
            if not file or base not in file.parents or not file.is_file():
                return self.send_error(404)
            data = file.read_bytes()
            if file.name == "export.html":
                data = data.replace(b"<script>", FETCH.encode() + b"<script>", 1)
            self.answer(data, TYPES.get(file.suffix, "application/octet-stream"))

        def font(self, url):
            if not url.startswith(FONT_HOSTS):
                return self.send_error(403)
            kept = out / "fonts" / hashlib.sha256(url.encode()).hexdigest()
            with LOCK:
                if not kept.is_file():
                    kept.parent.mkdir(parents=True, exist_ok=True)
                    ask = urllib.request.Request(url, headers={"User-Agent": self.headers["User-Agent"].replace("Headless", "")})
                    kept.write_bytes(urllib.request.urlopen(ask, timeout=60).read())
            self.answer(kept.read_bytes(), "text/css" if "googleapis" in url else "font/woff2")

        def do_POST(self):
            body = self.rfile.read(int(self.headers.get("content-length", 0)))
            part = self.path.strip("/").split("/")
            if part[0] == "tr":
                return self.answer(json.dumps(translations(part[1], json.loads(body))).encode())
            if part[0] == "report":
                with LOCK, (out / "report.jsonl").open("a", encoding="utf-8") as f:
                    f.writelines(json.dumps(line, ensure_ascii=False) + "\n" for line in json.loads(body))
                return self.answer(b"{}")
            m = re.fullmatch(r"/out/([\w\-]+?)__([\w\-]+)_(\d+)\.png(?:\?x=(-?\d+)&y=(-?\d+))?", self.path)
            if not m:
                return self.send_error(400, f"bad save: {self.path}")
            top = re.search(r"[?&]top=(\d{4})\b", self.headers.get("Referer", ""))
            file = out / m[1] / f"{m[2]}{'_top' + top[1] if top else ''}_{m[3]}.png"
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(body)
            if m[4]:
                file.with_suffix(".at").write_text(f"{m[4]} {m[5]}")   # record() reads it
            else:
                file.with_suffix(".at").unlink(missing_ok=True)
            self.answer(b"{}")

        def log_message(self, *args):
            pass
    return Handler


def page_after(chrome, url):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as own:   # its own profile: several can run at once
        return subprocess.run([chrome, "--headless=new", "--disable-gpu", "--no-first-run", f"--user-data-dir={own}",
                               "--virtual-time-budget=3600000", "--dump-dom", url],
                              capture_output=True, text=True, encoding="utf8", errors="replace", timeout=1800).stdout


def draw(port, app, look, codes, nom=False, top=0):
    """One look of one app in every language; returns (seconds, the page's last line). Raises with the page's log."""
    chrome = os.environ.get("CHROME") or sorted(glob.glob(os.path.expandvars(r"%LOCALAPPDATA%\ms-playwright\chromium-*\chrome-win\chrome.exe")))[-1]
    url = f"http://127.0.0.1:{port}/tool/export.html?app={app}&lang=en,{','.join(codes)}" + (f"&look={look}" if look != "Clean" else "") + ("&nom=1" if nom else "") + (f"&top={top}" if top else "")
    start, dom = time.time(), ""
    for _ in range(2):   # a browser that did not start on a busy PC gives an empty page: once more
        if '<pre id="log">' not in dom:
            dom = page_after(chrome, url)
    log = re.search(r'<pre id="log">(.*?)</pre>', dom, re.S)
    if "<title>Design export done</title>" not in dom:
        raise RuntimeError(f"{app} {look}{' noM' if nom else ''} {top or ''}: {log.group(1)[-1500:] if log else dom[:1500]}")
    return time.time() - start, log.group(1).strip().splitlines()[-1]


def stem_of(app, look, nom=False, top=0):
    return app + ("" if look == "Clean" else "_" + look) + ("_noM" if nom else "") + (f"_top{top}" if top else "")


def drawn(out, app, look, nom=False, top=0):
    """The mark main() leaves when a look's page finished: with it, no pictures means the look has no words."""
    return Path(out) / "en" / (stem_of(app, look, nom, top) + ".drawn")


def record(picture, file):
    """A drawn picture as a screen file holds it (pack_index.plain): number, place, size, runs."""
    ox, oy, cw, ch, words = make_screen_pack.runs(Image.open(file))
    at = Path(file).with_suffix(".at")
    x, y = map(int, at.read_text().split()) if at.is_file() else (0, 0)
    return (picture, ox + x & 0xFFFFFFFF, oy + y & 0xFFFFFFFF, cw, ch, *words)


def difference(a, b):
    """The strongest difference of two picture records in any 4 x 4 pixel patch, 0-255. The first looks were exported
    with another browser version: their edges are smoothed a little differently (up to about NOISE); a word, colour or
    place that changed gives much more."""
    pictures = []
    for rec in (a, b):
        ox, oy, pic, _ = make_mapps.read_picture(list(rec), 1)
        whole = Image.new("RGBa", (1280, 1440))
        if pic:
            whole.paste(pic, (ox, oy))
        pictures.append(whole)
    def apart(dx, dy):
        moved = ImageChops.offset(pictures[1], dx, dy)
        return max(ImageChops.difference(x, y).reduce(4).getextrema()[1] for x, y in zip(pictures[0].split(), moved.split()))
    worst = apart(0, 0)   # another browser version may also put a whole picture one pixel aside (MHybrid Neon, 2026-12-23)
    return worst if worst <= NOISE else min(apart(dx, dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1))


def english_pictures(out, stem, english, partial=False):
    """{picture: its export} of a look's pictures with words (english: {picture: record} of its screen file). Raises when
    the export's own English is not what that file holds. partial: a rev range's file, only what it draws differently."""
    found, wrong = {}, []
    for file in sorted((Path(out) / "en").glob(f"{stem}_*.png")):
        number = file.stem[len(stem) + 1:]
        if not number.isdigit() or (partial and int(number) not in english):
            continue
        picture = int(number)
        drawn = record(picture, file)
        if picture not in english or english[picture] != drawn and difference(english[picture], drawn) > NOISE:
            wrong.append(picture)
        found[picture] = file
    if not found and not (Path(out) / "en" / f"{stem}.drawn").is_file():   # a failed drawing must not count as "nothing to translate"
        raise RuntimeError(f"{stem}: its pictures were not drawn")
    if wrong:
        raise RuntimeError(f"{stem}: the design now draws {len(wrong)} English pictures differently from the look's screen file "
                           f"({wrong[:5]}): export the look again (docs/BUILD.md) or use the approved design folder")
    return found


def in_mapps(app, rec):
    """The same picture as M Apps shows it beside its strip (make_mapps_looks.py)."""
    ox, oy, pic, _ = make_mapps.read_picture(list(rec), 1)
    t = make_mapps.Transform(app, make_mapps_looks.PAGE)
    return tuple([rec[0]] + make_mapps.picture_words(*make_mapps.scaled(ox, oy, pic, t)))


def patches(out, codes, payload, folder_of, app, look, top=0):
    """Writes every language's pictures of one look of one app, with and without the M, and of M Apps' copies, into
    folder_of(code). Returns {code: {screen file: (pictures, bytes)}}, (0, 0) for a file with nothing to change."""
    out, made, sizes = Path(out), {}, {code: {} for code in codes}
    name = f"{app}_screen{f'_{top}' if top else ''}.pak"
    for nom in ("", "-noM"):
        screen, copy = (payload / "looks" / a / (look + nom) / n for a, n in ((app, name), ("MApps", "MApps_" + name)))
        if not screen.is_file():   # a menu app without the M: only the pictures that differ from the look's screen
            screen = screen.with_name(f"{app}_patch.pak")
        if not screen.is_file():   # this rev range draws nothing differently
            continue
        english = {r[0]: r for r in make_lang_patches.final_records(payload, screen.relative_to(payload).as_posix())}
        have = {r[0]: r for r in make_lang_patches.records(copy.read_bytes())} if copy.is_file() else {}
        stem = stem_of(app, look, bool(nom), top)
        pieces = {}   # the pictures already there stay: a menu app's other pages are make_lang_patches.py's
        for code in codes:
            for path in ([screen, copy] if have else [screen]):
                there = folder_of(code) / "payload" / path.relative_to(payload)
                pieces[code, path] = make_lang_patches.pieces(there.read_bytes()) if there.is_file() else {}
        for picture, file in english_pictures(out, stem, english, bool(top)).items():
            old, small = english[picture], have.get(picture)
            if have and in_mapps(app, old) != small:
                raise RuntimeError(f"{copy.name} {look}{nom}: M Apps' pictures are not made from this look; run tools/make_mapps_looks.py {look}")
            for code in codes:
                other = out / code / file.name
                for path in (screen, copy):
                    pieces.get((code, path), {}).pop(picture, None)
                if not other.is_file():
                    continue
                at = other.with_suffix(".at")
                key = (picture, hash(old), hash(small), other.read_bytes(), at.read_text() if at.is_file() else "")
                if key not in made:   # most pictures are the same without the M, and in several languages
                    new = record(picture, other)
                    made[key] = None if new == record(picture, file) else (
                        make_lang_patches.piece(new, old), small and make_lang_patches.piece(in_mapps(app, new), small))
                if made[key]:
                    for path, data in zip((screen, copy), made[key]):
                        if data:
                            pieces[code, path][picture] = data
        for (code, path), found in pieces.items():
            rel = "payload/" + path.relative_to(payload).as_posix()
            sizes[code][rel] = (0, 0)
            target = folder_of(code) / rel
            target.unlink(missing_ok=True)
            if found:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(make_lang_patches.small([found[i] for i in sorted(found)]))
                sizes[code][rel] = (len(found), target.stat().st_size)
    return sizes


def language_folder(code):
    return make_lang_patches.NATIVE / "out" / "lang" / code / "pictures"   # make_lang_pack.py reads it


def join(out, codes, apps, looks, jobs):
    """Adds the drawn themes to the pictures make_lang_patches.py made; its patches.json then counts them as redrawn."""
    payload, failed = make_lang_patches.SOURCE / "payload", 0
    lists = {code: json.loads((language_folder(code).parent / "patches.json").read_text(encoding="utf-8")) for code in codes}
    todo = [(a, look, top) for a, look, top in all_looks(apps, looks)]
    with concurrent.futures.ProcessPoolExecutor(jobs) as pool:
        for job, done in [(j, pool.submit(patches, out, codes, payload, language_folder, *j)) for j in todo]:
            try:
                for code, files in done.result().items():
                    for rel, (count, size) in files.items():
                        entry = lists[code]["files"][rel]
                        if job[0] not in make_lang_patches.MENU_APPS:   # their other pages count as make_lang_patches.py found them
                            entry["unmatched"] = 0
                        entry.update(translated=count, **({"bytes": size} if size else {}))
            except Exception as e:   # that look keeps its "unmatched" pictures: make_lang_pack.py builds no download
                failed += 1
                print(f"{' '.join(map(str, job))}: FAILED {e}", flush=True)
    for code, listing in lists.items():
        (language_folder(code).parent / "patches.json").write_text(json.dumps(listing, indent=1) + "\n", encoding="utf-8")
    return failed


def all_looks(apps, looks):
    return [(a, look, top) for a in apps for look in looks if (a, look) != ("MShift", "Clean")   # MShift has none
            for top in ((0, 5000, 6000, 7000) if a == "MShift" else (0,))]


def main(argv):
    if len(argv) < 5:
        raise SystemExit(__doc__)
    design, out = Path(argv[0]).resolve(), Path(argv[1]).resolve()
    codes, apps, looks = (a.split(",") for a in argv[2:5])
    for code in codes:
        if not (language_folder(code).parent / "patches.json").is_file():
            raise SystemExit(f"{code}: run tools/make_lang_patches.py {code} first (it empties the folder these pictures go into)")
    out.mkdir(parents=True, exist_ok=True)
    (out / "report.jsonl").unlink(missing_ok=True)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler(design, out))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    jobs = [(a, look, codes, nom, top) for a, look, top in all_looks(apps, looks) for nom in (False, True)]
    failed, at_once = 0, int(argv[5]) if len(argv) > 5 else 6
    (out / "en").mkdir(exist_ok=True)
    for a, look, _codes, nom, top in jobs:
        drawn(out, a, look, nom, top).unlink(missing_ok=True)
    with concurrent.futures.ThreadPoolExecutor(at_once) as pool:
        for job, done in [(j, pool.submit(draw, server.server_port, *j)) for j in jobs]:
            name = f"{job[0]} {job[1]}{' noM' if job[3] else ''}{f' {job[4]}' if job[4] else ''}"
            try:
                seconds, line = done.result()
                drawn(out, job[0], job[1], job[3], job[4]).touch()
                print(f"{name}: {seconds:.0f} s, {line}", flush=True)
            except Exception as e:   # the other looks go on; the exit code says one failed
                failed += 1
                print(f"{name}: FAILED {e}", flush=True)
    server.shutdown()
    (out / "words.json").write_text(json.dumps(sorted(WORDS), ensure_ascii=False, indent=0), encoding="utf-8")
    for code, text in sorted(MISSING):
        print(f"{code}: {text!r} has no translation in i18n/{code}.json; it stays English on the picture")
    failed += join(out, codes, apps, looks, at_once)
    return 1 if failed or MISSING else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
