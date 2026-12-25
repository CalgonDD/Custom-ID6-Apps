"""Picture words in another language (app languages, 2026-12-21): one choke point instead of ~30 page makers.

use(code) makes Pillow draw and measure every whole text in the language: ImageDraw.text / textbbox / textlength and
FreeTypeFont.getbbox / getlength / getmask / getmask2 look the text up in i18n/<code>.json (make_lang.load; English ->
translation, same keep rules as make_lang.KEEP: app names, units and short all-caps words stay English; an all-caps
text uses the upper-case translation). The page makers centre and right-align from these measurements, so the words
stand where the English did. Texts not in the table are drawn as they are; with English (or no table) nothing is
touched, so the outputs stay byte for byte the same.

Fit: a translation may be at most GROW x the English width, or fill its button (_button), or the room its page maker
gives (the ImageDraw's .room, in pixels, e.g. make_mdrive.Art); if it is wider it is drawn a size smaller, step by step, never below SMALLEST of the size. Still too wide at that size, or past the picture's
edge: it is listed in REPORT (generator, English, translation, widths, size) and drawn anyway at the smallest size.
Letters the font lacks (Cyrillic in some look fonts, Japanese and Chinese everywhere) come from make_lang_letters'
fallbacks (Segoe UI at the matching weight; Yu Gothic for ja, Microsoft YaHei for zh-Hans at size x 1.15) on the
same baseline.

  python tools/lang_draw.py <code> tools/make_x.py [args...]    runs a page maker with its words in <code>
Environment: LANG_DRAW_REPORT=<file> appends the fit report (one JSON line each), LANG_DRAW_RECORD=<file> appends
every text drawn (JSON lines {"gen", "text"}; with "en" too, nothing changes then)."""
import atexit
import collections
import functools
import inspect
import json
import math
import os
import re
import runpy
import sys
import threading
from pathlib import Path

from PIL import ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_lang  # noqa: E402
import make_lang_letters as letters  # noqa: E402

GROW, SMALLEST = 1.15, 0.7
# the app names without the M (the title bands with M branding off): names stay English, like make_lang.KEEP's
NAMES = {"Boost", "Shift", "Temps", "Launch", "Strobe", "Codes", "Service", "Tools", "Hybrid", "Apps", "Diagnostics"}
# Short all-capital texts that are words, not units: make_lang.KEEP takes up to three capitals for a unit (PSI, RPM,
# KW), which kept MTools' heading "CAR" English in every language (owner 2026-12-25). Name each one here.
WORDS = {"CAR"}


def _kept(core):
    """Stays English: an app name, a unit, a short all-capital text that is no word of ours."""
    return core in NAMES or (bool(make_lang.KEEP.match(core)) and core not in WORDS)

CODE, TABLE, UPPER, SEEN = "en", {}, {}, None
REPORT = []
_ORIG = {}
_local = threading.local()
_fonts = {}   # id(font) -> (font, {english: plan}); the font is kept so its id is not reused
_has = {}
_other = {}
_boxes = collections.deque(maxlen=400)   # (picture, box) of the rounded rectangles drawn: the buttons
_recent = []   # the last whole texts translated: (English, translation)


class _Quiet:
    """Inside: Pillow as it is (our own measuring and drawing, and Pillow calling itself)."""
    def __enter__(self):
        self.was = getattr(_local, "quiet", False)
        _local.quiet = True

    def __exit__(self, *exc):
        _local.quiet = self.was


def _quiet():
    return getattr(_local, "quiet", False)


def translation(text):
    """The text in the language (surrounding spaces kept), or None to draw it as it is."""
    if not TABLE or not isinstance(text, str) or "\n" in text:
        return None
    core = text.strip()
    tr = _line_of(core) if core else None   # a line of a name just measured whole: before its words' own lines
    if tr is None:
        if not core or _kept(core):
            return None
        tr = _lookup(core)
        if tr:
            _recent[:] = [(core, tr)]
        else:   # words, then a number or a distance ("Tile 3", "READY 0-60 MPH"): the words translated
            m = _TAIL.match(core)
            tr = m and _lookup(m.group(1)) and _lookup(m.group(1)) + m.group(2)
    return text.replace(core, tr, 1) if tr is not None and tr != core else None


def _halves(text):
    """A text split at the space that makes its two lines most alike in length (make_mstrobe_fullscreen.fit_label);
    one word: in the middle (with a hyphen unless it is Japanese or Chinese)."""
    if " " not in text and "-" in text.strip("-"):   # "Turbo-Anlauf": after the hyphen nearest the middle
        cut = min((i + 1 for i, c in enumerate(text) if c == "-" and 0 < i < len(text) - 1),
                  key=lambda i: abs(len(text) - 2 * i))
        return text[:cut], text[cut:]
    if " " not in text:
        mid = (len(text) + 1) // 2
        return (text[:mid], text[mid:]) if CODE in letters.CJK or len(text) < 2 else (text[:mid] + "-", text[mid:])
    words = text.split(" ")
    cut = min(range(1, len(words)), key=lambda i: abs(len(" ".join(words[:i])) - len(" ".join(words[i:]))))
    return " ".join(words[:cut]), " ".join(words[cut:])


def _line_of(core):
    """A page maker that measured a whole name and then draws it in two lines: the language's name in two lines."""
    for en, tr in _recent[:1]:   # the name measured last (the page maker measures it, then draws its lines)
        words = en.split(" ")
        for k in range(1, len(words)):
            first, rest = " ".join(words[:k]), " ".join(words[k:])
            if core in (first, rest):
                return _halves(tr)[core == rest]
    return None


_TAIL = re.compile(r"^(.*[^\W\d_].*?)(\s+\d[\d.,\-–]*(?:\s*(?:KM/H|MPH|RPM|km/h|mph|rpm))?)$")


def _lookup(core):
    if _kept(core):
        return None
    return TABLE.get(core) or (UPPER.get(core) if core.isupper() else None)


def _weight(font):
    name = Path(str(font.path)).name
    for file, _variation, weight in letters.FACES:
        if file.lower() == name.lower():
            return weight
    m = re.search(r"-(\d00)\.", name)
    if m:
        return int(m.group(1))
    low = name.lower()
    return 900 if "blk" in low or "black" in low else 700 if "bd" in low or "bold" in low else \
        600 if "semibold" in low or "sb." in low else 400


def _has_letter(font, ch):
    if ch.isspace():
        return True
    key = (str(font.path), font.index, ch)
    if key not in _has:
        _has[key] = letters.has_letter(font, ch)
    return _has[key]


def _fallback(font):
    """make_lang_letters' typeface for the letters this font lacks, at this font's size."""
    key = (str(font.path), font.index, font.size)
    if key not in _other:
        m, _, _ = letters.mask(font, "H")
        found = ("arial.ttf", None, _weight(font), font.size, (0, 0, 0), 0, m.height if m else font.size)
        _other[key] = letters.faces_for(found, CODE)[1]
        if CODE == "zh-Hans":   # YaHei fills its box: at x 1.15 a button's name ran into the line below it
            _other[key] = _variant(_other[key], font.size)
    return _other[key]


def _variant(font, size):
    new = type(font)(font.path, size, font.index, font.encoding, font.layout_engine)
    for k, v in vars(font).items():
        vars(new).setdefault(k, v)   # e.g. menu_look's LookFont.shift
    return new


class Plan:
    """How one translated text is drawn: runs of (font, letters) on one baseline."""
    def __init__(self, font, text):
        self.font = font
        self.runs = []
        for ch in text:
            f = font if _has_letter(font, ch) else _fallback(font)
            if self.runs and self.runs[-1][0] is f:
                self.runs[-1][1] += ch
            else:
                self.runs.append([f, ch])
        self.width = sum(f.getlength(s) for f, s in self.runs)

    def primary_text(self):
        text = "".join(s for f, s in self.runs if f is self.font).strip()
        return text if any(c.isalnum() for c in text) else "H"   # the dots of a Japanese date alone stand too high

    def baseline(self, anchor):
        """Where the baseline is below the anchor point (anchor's vertical letter)."""
        v = (anchor or "la")[1]
        if v == "s":
            return 0
        text = self.primary_text()
        return self.font.getmask2(text, "L", anchor="l" + v)[1][1] - self.font.getmask2(text, "L", anchor="ls")[1][1]

    def left(self, anchor):
        return {"m": -self.width / 2, "r": -self.width}.get((anchor or "la")[0], 0)

    def bbox(self, anchor):
        """The ink box relative to the anchor point."""
        x, y = self.left(anchor), self.baseline(anchor)
        box = (0, 0, 0, 0)   # nothing to draw
        for f, s in self.runs:
            b = f.getbbox(s, anchor="ls")
            b = (b[0] + x, b[1] + y, b[2] + x, b[3] + y)
            box = b if box == (0, 0, 0, 0) else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
            x += f.getlength(s)
        return (math.floor(box[0]), math.floor(box[1]), math.ceil(box[2]), math.ceil(box[3]))


def _button(draw, xy, anchor):
    """The button around a centred text, (x0, y0, x1, y1): the last rounded rectangle with the same middle, else a small
    picture of its own. None when that is not known (then only a little more than the English is allowed)."""
    im = getattr(draw, "im", None)
    if im is None or (anchor or "la")[0] != "m":
        return None
    for owner, (x0, y0, x1, y1) in reversed(_boxes):
        if owner is im and y0 <= xy[1] <= y1 and abs((x0 + x1) / 2 - xy[0]) <= max(2, (x1 - x0) * .02):
            return x0, y0, x1, y1
    w, h = im.size
    return (0, 0, w, h) if w < 6 * h and w <= 700 and abs(w / 2 - xy[0]) <= 3 else None


def _two_lines(font, tr, xy, anchor, box):
    """The lines of a text too long for its button, as (plan, y): when it is the button's only text (in its middle) and
    two lines fit it; else None. On a low button smaller and closer: MTools draws a bar below the chosen effect."""
    high = box[3] - box[1]
    size, apart = (font.size, .6) if 2.4 * font.size <= .7 * high else (round(font.size * .9), .53)
    if " " not in tr.strip() or anchor != "mm" or abs((box[1] + box[3]) / 2 - xy[1]) > 2 or 2.4 * size > .75 * high:
        return None
    small = font if size == font.size else _variant(font, size)
    lines = [Plan(small, line) for line in _halves(tr.strip())]
    if max(p.width for p in lines) > .9 * (box[2] - box[0]):
        return None
    return [(p, xy[1] + side * apart * size) for p, side in zip(lines, (-1, 1))]


def plan(font, english, tr, room=0):
    """The plan for a translation: the font's own size when it fits, else a smaller one (never below SMALLEST)."""
    _, plans = _fonts.setdefault(id(font), (font, {}))
    if (english, room) in plans:
        return plans[english, room]
    with _Quiet():
        limit = max(font.getlength(english) * GROW + 0.5, room)
        size, smallest = font.size, math.ceil(font.size * SMALLEST)
        for s in range(int(size), smallest - 1, -1) if size == int(size) else [size]:
            p = Plan(font if s == size else _variant(font, s), tr)
            if p.width <= limit:
                break
        else:
            _report(english, tr, p.width, limit, p.font.size, size)
        p.limit = limit
    plans[english, room] = p
    return p


def _report(english, tr, width, limit, size, original, why="too wide"):
    REPORT.append({"generator": Path(sys.argv[0]).name if sys.argv and sys.argv[0] else "", "english": english,
                   "translation": tr, "width": round(width, 1), "limit": round(limit, 1), "size": size,
                   "original_size": original, "why": why})


def _bind(name, args, kw):
    b = inspect.signature(_ORIG[name]).bind(*args, **kw)
    return b, b.arguments


def _lines(a):
    """Draws a text of several lines line by line, where Pillow would, when a line is translated (Pillow draws every line
    in the one font, letters it lacks as empty boxes, and knows no button). False: nothing drawn, Pillow can do it."""
    font, lines = a.get("font"), a["text"].split("\n")
    if not isinstance(font, ImageFont.FreeTypeFont):
        return False
    if not any(translation(line) for line in lines):
        return False
    anchor, align = a.get("anchor") or "la", a.get("align", "left")
    widths = [font.getlength(line) for line in lines]
    with _Quiet():
        step = font.getbbox("A")[3] + a.get("spacing", 4)
    x, y = a["xy"]
    y -= {"m": .5, "d": 1}.get(anchor[1], 0) * (len(lines) - 1) * step
    for i, line in enumerate(lines):
        room = max(widths) - widths[i]
        at = x + room * ({"center": .5, "right": 1}.get(align, 0) - {"m": .5, "r": 1}.get(anchor[0], 0))
        if line:
            a["self"].text((at, y + i * step), line, fill=a.get("fill"), font=font, anchor=anchor)
    return True


def _wrap_draw(name):
    def wrapper(*args, **kw):
        b, a = _bind(name, args, kw)
        text = a.get("text")
        if SEEN is not None and not _quiet() and name == "text" and isinstance(text, str):
            SEEN.add(text)
        if name == "text" and not _quiet() and isinstance(text, str) and "\n" in text and _lines(a):
            return None
        tr = None if _quiet() else translation(text)
        if tr is None:
            return _ORIG[name](*args, **kw)
        if name == "text" and _recent and _recent[0][0] == text.strip():   # drawn whole: no lines of it follow
            _recent.clear()
        self = a["self"]
        font = a.get("font") or self.getfont()
        if not isinstance(font, ImageFont.FreeTypeFont):
            a["text"] = tr
            return _ORIG[name](*b.args, **b.kwargs)
        anchor = a.get("anchor")
        box = _button(self, a["xy"], anchor) if name == "text" else None
        p = plan(font, text, tr, .9 * (box[2] - box[0]) if box else getattr(self, "room", 0) if name == "text" else 0)
        with _Quiet():
            if name == "textlength":
                return p.width
            if name == "textbbox":
                x0, y0, x1, y1 = p.bbox(anchor)
                return (x0 + a["xy"][0], y0 + a["xy"][1], x1 + a["xy"][0], y1 + a["xy"][1])
            # text
            lines = _two_lines(font, tr, a["xy"], anchor, box) if box and p.font.size < .88 * font.size else None
            if lines:
                for line, y in lines:
                    pen, base = a["xy"][0] + line.left(anchor), y + line.baseline(anchor)
                    for f, s in line.runs:
                        self.text((pen, base), s, font=f, anchor="ls", fill=a.get("fill"))
                        pen += f.getlength(s)
                return None
            box = p.bbox(anchor)
            x, y = a["xy"]
            size = getattr(self, "im", None) and self.im.size
            if size and (x + box[0] < -1 or y + box[1] < -1 or x + box[2] > size[0] + 1 or y + box[3] > size[1] + 1):
                _report(text, tr, p.width, p.limit, p.font.size, font.size, "past the picture's edge")
            if len(p.runs) == 1:
                a["text"], a["font"] = p.runs[0][1], p.runs[0][0]
                return _ORIG[name](*b.args, **b.kwargs)
            pen, base = x + p.left(anchor), y + p.baseline(anchor)
            for f, s in p.runs:
                a["xy"], a["text"], a["font"], a["anchor"] = (pen, base), s, f, "ls"
                _ORIG[name](*b.args, **b.kwargs)
                pen += f.getlength(s)
            return None
    return wrapper


def _wrap_font(name):
    def wrapper(*args, **kw):
        b, a = _bind(name, args, kw)
        text = a.get("text")
        tr = None if _quiet() else translation(text)
        if tr is None:
            return _ORIG[name](*args, **kw)
        p = plan(a["self"], text, tr)
        with _Quiet():
            if name == "getlength":
                return p.width
            if name == "getbbox":
                return p.bbox(a.get("anchor"))
            # getmask / getmask2: one font only (Pillow's own drawing goes through ImageDraw.text instead)
            a["text"] = "".join(s for _f, s in p.runs)
            a["self"] = p.font
            return _ORIG[name](*b.args, **b.kwargs)
    return wrapper


def _wrap_box(name):
    def wrapper(*args, **kw):
        b, a = _bind(name, args, kw)
        xy = a["xy"]
        x0, y0, x1, y1 = xy if len(xy) == 4 else (*xy[0], *xy[1])
        _boxes.append((a["self"].im, (x0, y0, x1, y1)))
        return _ORIG[name](*args, **kw)
    return wrapper


_TARGETS = [(ImageDraw.ImageDraw, "rounded_rectangle", _wrap_box)] + \
           [(ImageDraw.ImageDraw, n, _wrap_draw) for n in ("text", "textbbox", "textlength")] + \
           [(ImageFont.FreeTypeFont, n, _wrap_font) for n in ("getbbox", "getlength", "getmask", "getmask2")]


def reset():
    """Pillow as it was."""
    global TABLE, UPPER, SEEN, CODE
    for cls, name, _ in _TARGETS:
        if name in _ORIG:
            setattr(cls, name, _ORIG.pop(name))
    CODE, TABLE, UPPER, SEEN = "en", {}, {}, None
    REPORT.clear()
    _fonts.clear()
    _other.clear()
    _boxes.clear()
    _recent.clear()


def use(code, table=None, record=False):
    """Draw every word in this language from now on (table: {English: translation}, default i18n/<code>.json)."""
    global CODE, TABLE, UPPER, SEEN
    reset()
    CODE = code
    TABLE = dict(table) if table is not None else ({} if code == "en" else make_lang.load(code))
    UPPER = {en.upper(): make_lang.capitals(tr, code) for en, tr in TABLE.items()}
    SEEN = set() if record else None
    if not TABLE and SEEN is None:
        return
    for cls, name, wrap in _TARGETS:
        _ORIG[name] = getattr(cls, name)
        setattr(cls, name, functools.wraps(_ORIG[name])(wrap(name)))   # keeps the signature scripts read (menu_look.LookFont)


def _write(env, lines):
    path = os.environ.get(env)
    if path and lines:
        with open(path, "a", encoding="utf-8") as f:
            f.writelines(json.dumps(line, ensure_ascii=False) + "\n" for line in lines)


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    code, script = argv[0], argv[1]
    use(code, record=bool(os.environ.get("LANG_DRAW_RECORD")))
    gen = Path(script).name

    def done():
        _write("LANG_DRAW_REPORT", REPORT)
        _write("LANG_DRAW_RECORD", [{"gen": gen, "text": t} for t in sorted(SEEN or ())])
        if REPORT:
            print(f"lang_draw {code} {gen}: {len(REPORT)} text(s) still too long", file=sys.stderr)
    atexit.register(done)
    sys.argv = [script] + argv[2:]
    sys.path.insert(0, str(Path(script).resolve().parent))
    runpy.run_path(script, run_name="__main__")


if __name__ == "__main__":
    main(sys.argv[1:])
