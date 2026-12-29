"""App languages (2026-12-21): the letters a language needs on the full screens, for every screen file.

The full screens draw text from letter pictures inside each screen file (src/dash_view.h): printable ASCII and the
degree sign, drawn when the file was made, in that look's typeface, size and colour. A translation needs more
letters (ä, ł, д, 日...). The screen files came from many generators (Arial in make_dash_pack.py, the design kit's
own typeface in the browser export...), and none of them records its typeface, so this tool works it out from the
letters already there: for each font it tries the installed typefaces at the size whose "H" is as tall as the
font's, keeps the one whose letters look most alike, takes the colour from the letters' pixels, and draws the
missing letters with it (Japanese: Yu Gothic, Chinese: Microsoft YaHei, at the same weight) on the same baseline.

Only the letters of the texts an app can show are added to that app's files (i18n/strings.json says which source
file uses which text), so a Japanese MTools file gets MTools' kanji only.

  python tools/make_lang_letters.py <code> [<out folder>]     default out: native/out/lang/<code>/letters

Writes one <screen file path>.letters per screen file that needs letters (format: applang.go addLetters), with
the screen file's path under source/ (payload/MBoost/MBoost_screen.pak -> letters/payload/MBoost/...letters).
Needs Windows' own fonts (not shipped)."""
import json
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

import make_screen_pack

NATIVE = Path(__file__).resolve().parents[1]
SOURCE = NATIVE.parent
WINFONTS = Path("C:/Windows/Fonts")
LETTERS_MAGIC = 0x4C364449
MAX_GLYPHS = 1024   # DV_MAX_GLYPHS (src/dash_view.h)
SAMPLE = "aegnoqsRSWbdh58"
# (file, (weight, width) or None, weight): the typefaces the screen files were drawn with or look like (the design
# kit's Barlow ~ Bahnschrift, whose weight and width can be set in steps).
FACES = [("arial.ttf", None, 400), ("arialbd.ttf", None, 700), ("ARIALN.TTF", None, 400),
         ("ARIALNB.TTF", None, 700), ("ariblk.ttf", None, 900), ("segoeui.ttf", None, 400),
         ("seguisb.ttf", None, 600), ("segoeuib.ttf", None, 700)] + \
        [("bahnschrift.ttf", (w, n), w) for w in range(300, 701, 50) for n in (100, 87, 75)]
# Letters a matched typeface lacks (Bahnschrift has no Cyrillic) come from Segoe UI at the nearest weight.
FALLBACK = [(450, "segoeui.ttf"), (650, "seguisb.ttf"), (2000, "segoeuib.ttf")]
CJK = {"ja": ("YuGothM.ttc", "YuGothB.ttc"), "zh-Hans": ("msyh.ttc", "msyhbd.ttc")}
# Which app's screens show the texts of a source file (by file name start); M Apps shows its five apps' texts.
APP_OF = [("mboost", "MBoost"), ("boost_signals", "MBoost"), ("dial_scales", "MBoost"), ("mtemps", "MTemps"),
          ("mshift", "MShift"), ("mlaunch", "MLaunch"), ("mstrobe", "MStrobe"), ("dash_models_MStrobe", "MStrobe"),
          ("mcodes", "MCodes"), ("mhdlive", "MHDLive"), ("mhybrid", "MHybrid"), ("mservice", "MService"),
          ("cbs", "MService"), ("sh_request", "MService"), ("mtools", "MTools"), ("dash_models_MTools", "MTools"),
          ("savediag", "SaveDiag"), ("bm3", "BM3"), ("mgf", "MGFlasher"), ("mdrive", "MDrive"), ("mxdrive", "MxDrive"),
          ("mdpf", "MDPF"), ("airplay", "Airplay")]
SHARED = {"collector": ("MCodes", "MBoost", "MHDLive", "MShift"),   # one worker, several apps
          "mdrive.": ("MDrive", "MTyres"), "boost_signals": ("MBoost", "MDrive", "MTyres")}   # one source, two apps (src/mtyres.cpp); their side readings' names
IN_MAPPS = {"MBoost", "MTemps", "MShift", "MLaunch", "MStrobe"}


def app_letters(code):
    """{app: set of letters its full screens can show in this language}."""
    strings = json.loads((NATIVE / "i18n" / "strings.json").read_text(encoding="utf-8"))
    table = json.loads((NATIVE / "i18n" / f"{code}.json").read_text(encoding="utf-8"))
    out = {}
    for en, files in strings.items():
        text = table.get(en, "")
        for f in files:
            name = f.split("/")[-1]
            if name.endswith(".xml"):
                continue   # iDrive's own menus: iDrive draws those letters
            apps = next((a for p, a in SHARED.items() if name.startswith(p)), None) or \
                [a for p, a in APP_OF if name.startswith(p)][:1]
            for app in apps:
                for a in [app] + (["MApps"] if app in IN_MAPPS else []):
                    out.setdefault(a, set()).update(text)
    return out


def app_of_pack(rel):
    parts = rel.split("/")
    name = parts[-1]
    if name.startswith("MApps_"):
        return "MApps"
    if parts[1] == "mhdlive-v2":
        return "MHDLive"
    return parts[2] if parts[1] == "looks" else parts[1]


def read_pack_fonts(data):
    """(fonts, words) of an indexed version-2 screen file: fonts = [(id, {code: (advance, ox, oy, picture)})]."""
    w = struct.unpack(f"<{len(data) // 4}I", data)
    if w[0] != 0x3150534D or w[-1] != 0x4950534D or w[1] != 2:
        return None
    at = w[-4]
    at += 1 + 2 * w[at]
    at += 1 + 9 * w[at]
    fonts = []
    nf, at = w[at], at + 1
    for _ in range(nf):
        fid, n = w[at], w[at + 1]
        at += 2
        glyphs = {}
        for _ in range(n):
            code, adv, ox, oy, cw, ch = w[at:at + 6]
            at += 6
            img, at = picture(w, at, cw, ch)
            glyphs[code] = (adv, ox - (1 << 32) if ox >> 31 else ox, oy - (1 << 32) if oy >> 31 else oy, img)
        fonts.append((fid, glyphs))
    return fonts


def picture(w, at, cw, ch):
    """A screen file picture's rows (plain or zlib, src/screen_pack.h) as an RGBA image."""
    if ch & 0x80000000:
        ch &= 0x7FFFFFFF
        nbytes = w[at + 1]
        raw = zlib.decompress(struct.pack(f"<{(nbytes + 3) // 4}I", *w[at + 2:at + 2 + (nbytes + 3) // 4])[:nbytes])
        w, at = struct.unpack(f"<{len(raw) // 4}I", raw), 0
    img = Image.new("RGBA", (max(cw, 1), max(ch, 1)))
    px = img.load()
    for y in range(ch):
        spans, at = w[at], at + 1
        x = 0
        for _ in range(spans):
            skip, count = w[at], w[at + 1]
            x += skip
            for v in w[at + 2:at + 2 + count]:
                a = v >> 24
                px[x, y] = tuple(min(255, (c * 255 + a // 2) // a) if a else 0
                                 for c in ((v >> 16) & 255, (v >> 8) & 255, v & 255)) + (a,)
                x += 1
            at += 2 + count
    return img, at


def read_mhd_glyphs(data):
    """MHDLive's own letters (src/mhd_view.h): pictures 58200 + character, advances in models 128 + character - 32;
    returned as one font, id 1, where the installer adds the language's letters (fonts = [(1, glyphs)])."""
    w = struct.unpack(f"<{len(data) // 4}I", data)
    if w[0] != 0x3150534D or w[-1] != 0x4950534D or w[-4] != w[-3]:
        return None
    defaults = {}
    at = 6 + 5 * w[3]
    for i in range(w[4]):
        defaults[w[at + 2 * i]] = w[at + 2 * i + 1]
    index = {}
    for i in range(w[-2]):
        e = w[w[-3] + 7 * i:w[-3] + 7 * i + 7]
        index[e[0]] = e
    glyphs = {}
    for c in list(range(32, 127)) + [127]:
        e = index.get(58200 + c)
        if not e:
            continue
        img, _ = picture(w, e[5] + 5, e[3], w[e[5] + 4])
        code = 0xB0 if c == 127 else c
        glyphs[code] = (defaults.get(128 + c - 32, 0), e[1] - (1 << 32) if e[1] >> 31 else e[1],
                        e[2] - (1 << 32) if e[2] >> 31 else e[2], img)
    return [(1, glyphs)] if ord("H") in glyphs else None


def load_face(name, variation, size):
    font = ImageFont.truetype(str(WINFONTS / name), size)
    if variation:
        font.set_variation_by_axes(list(variation))
    return font


def mask(font, ch):
    """The letter's coverage, cut to its box, and the box's top-left relative to the pen on the baseline."""
    size = font.size
    img = Image.new("L", (4 * size, 4 * size))
    ImageDraw.Draw(img).text((size, 2 * size), ch, font=font, fill=255, anchor="ls")
    box = img.getbbox()
    if not box:
        return None, 0, 0
    return img.crop(box), box[0] - size, box[1] - 2 * size


def has_letter(font, ch):
    """False when the typeface would draw its 'missing letter' box instead."""
    m, _, _ = mask(font, ch)
    missing, _, _ = mask(font, "\U0010FFFF")
    return m is not None and (missing is None or m.tobytes() != missing.tobytes() or m.size != missing.size)


def size_for(name, variation, height):
    """The size at which the typeface's "H" is height pixels tall (None if it never is)."""
    for s in range(max(4, height), 4 * height + 8):
        m, _, _ = mask(load_face(name, variation, s), "H")
        if m is not None and m.height >= height:
            return s
    return None


def match(glyphs):
    """(file, variation, weight, size, colour, baseline, H height) of the installed typeface most like this font's letters."""
    if ord("H") not in glyphs:
        return None
    _, _, oy_h, h_img = glyphs[ord("H")]
    height = h_img.getbbox()[3] - h_img.getbbox()[1] if h_img.getbbox() else h_img.height
    baseline = oy_h + h_img.height
    pixels = [p for p in h_img.getdata() if p[3] > 200] or [p for p in h_img.getdata() if p[3]]
    colour = tuple(sorted(p[i] for p in pixels)[len(pixels) // 2] for i in range(3)) if pixels else (255, 255, 255)
    best = None
    for name, variation, bold in FACES:
        if not (WINFONTS / name).is_file():
            continue
        size = size_for(name, variation, height)
        if size is None:
            continue
        font = load_face(name, variation, size)
        score = 0.0
        for ch in SAMPLE:
            if ord(ch) not in glyphs:
                continue
            adv, _, _, have = glyphs[ord(ch)]
            m, _, _ = mask(font, ch)
            if m is None:
                continue
            a = have.getchannel("A").crop(have.getchannel("A").getbbox() or (0, 0, 1, 1))
            w, h = max(a.width, m.width), max(a.height, m.height)
            pa, pm = Image.new("L", (w, h)), Image.new("L", (w, h))
            pa.paste(a, (0, 0))
            pm.paste(m, (0, 0))
            diff = ImageChops.difference(pa, pm)
            score += sum(diff.getdata()) / 255.0 + 4 * abs(adv - font.getlength(ch))
        if best is None or score < best[0]:
            best = (score, name, variation, bold, size)
    if best is None:
        return None
    return best[1:] + (colour, baseline, height)


def faces_for(found, code):
    """(typeface, typeface for the letters it lacks, colour, baseline) for a matched font."""
    name, variation, weight, size, colour, baseline, height = found
    face = load_face(name, variation, size)
    cjk = CJK.get(code)
    if cjk:   # CJK letters a little taller than the capitals, as those typefaces draw them
        return face, ImageFont.truetype(str(WINFONTS / cjk[weight >= 600]), round(size * 1.15)), colour, baseline
    alt = next(f for w, f in FALLBACK if weight <= w)
    return face, ImageFont.truetype(str(WINFONTS / alt), size_for(alt, None, height)), colour, baseline


def glyph_words(font, ch, colour, baseline):
    m, left, top = mask(font, ch)
    advance = round(font.getlength(ch))
    if m is None:
        return [ord(ch), advance, 0, 0, 0, 0]
    img = Image.new("RGBA", m.size, colour + (0,))
    img.putalpha(m)
    _, _, cw, ch_, words = make_screen_pack.runs(img)
    box = img.getbbox()
    ox, oy = left + box[0], baseline + top + box[1]
    return [ord(ch), advance, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch_] + words


def build(code, out):
    letters = app_letters(code)
    written = skipped = 0
    for pak in sorted(SOURCE.glob("payload/**/*_screen.pak")):
        rel = pak.relative_to(SOURCE).as_posix()
        app = app_of_pack(rel)
        want = {c for c in letters.get(app, ()) if ord(c) > 126 and c != "\xb0"}
        if not want:
            continue
        data = pak.read_bytes()
        # MHDLive's letters are pictures of its own; the installer adds a font 1 beside them
        fonts = read_mhd_glyphs(data) if app == "MHDLive" or "mhdlive" in rel else read_pack_fonts(data)
        if fonts is None:
            skipped += 1   # version-1 (pictures only) or MHDLive v2's own format
            continue
        body, count = [], 0
        for fid, glyphs in fonts:
            missing = sorted(c for c in want if ord(c) not in glyphs)
            found = match(glyphs) if missing else None
            if not found:
                continue
            face, other, colour, baseline = faces_for(found, code)
            words = []
            for c in missing[:MAX_GLYPHS - len(glyphs)]:
                words += glyph_words(face if has_letter(face, c) else other, c, colour, baseline)
            body += [fid, len(missing[:MAX_GLYPHS - len(glyphs)])] + words
            count += 1
        if not body:
            continue
        target = out / (rel + ".letters")
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(struct.pack(f"<{3 + len(body)}I", LETTERS_MAGIC, 1, count, *body))
        written += 1
    return written, skipped


def main(argv):
    if not argv:
        raise SystemExit(__doc__)
    code = argv[0]
    out = Path(argv[1]) if len(argv) > 1 else NATIVE / "out" / "lang" / code / "letters"
    written, skipped = build(code, out)
    print(f"{code}: {written} screen files get letters ({skipped} pictures-only files skipped) -> {out}")


if __name__ == "__main__":
    main(sys.argv[1:])
