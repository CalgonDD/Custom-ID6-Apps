"""App languages (2026-12-21, docs/superpowers/specs/2026-12-21-app-languages-design.md).

Every text a driver reads, in one list, and each language's file for the car.

  python tools/make_lang.py strings            writes i18n/strings.json: every English text and where it is used
  python tools/make_lang.py check [--strict]   checks every language file against that list (--strict: none missing)
  python tools/make_lang.py bin <code> <out>   the car's ID6-lang.bin for one language (src/lang.h reads it)
  python tools/make_lang.py xml <code> <dir>   the apps' iDrive menus (plugin/*.xml) with their texts translated

Where the texts come from:
  - tr("...") and N_("...") in src/, mtools/src/ (adjacent literals joined, C escapes read);
  - text="..." in plugin/*.xml and plugin/mhdlive-v2/*.xml (the menus iDrive draws from the app's own file).
Translations: i18n/<code>.json = {"English": "translation"}. A missing line stays English on the car."""
import json
import re
import sys
import unicodedata
from pathlib import Path
from xml.sax.saxutils import escape, unescape

NATIVE = Path(__file__).resolve().parents[1]
I18N = NATIVE / "i18n"
CODES = ["bg", "cs", "da", "de", "el", "es", "et", "fi", "fr", "hr", "hu", "it", "ja", "lt", "lv", "nl",
         "no", "pl", "pt", "ro", "ru", "sk", "sl", "sr", "sv", "tr", "uk", "zh-Hans"]   # the installer's, without English
SOURCES = [NATIVE / "src", NATIVE / "mtools" / "src"]
XML_DIRS = [NATIVE / "plugin", NATIVE / "plugin" / "mhdlive-v2"]
# Texts that stay English everywhere: app names, units, short car words (design: "Stays English").
KEEP = re.compile(r"^(M ?Apps|MBoost|MTemps|MShift|MLaunch|MStrobe|MCodes|MHDLive|MHybrid|MService|MTools|BM3|MGFlasher|"
                  r"Airplay|Save Diagnostics|MDrive|MxDrive|xDrive|MDPF|MTyres|km/h|mph|rpm|bar|psi|kPa|kOhm|Nm|hp|kW|lb-ft|[A-Z0-9%°/.:+\-]{1,3}|[\d\s.,:%°/+\-]*|[\d,]+ RPM)$")
OWN_WORD = {"AFR"}   # a KEEP text a language may still translate (German has its own word); not asked of the others

_LIT = r'"(?:[^"\\\n]|\\.)*"'
_CALL = re.compile(r"\b(?:tr|N_)\s*\(\s*((?:" + _LIT + r"\s*)+)\)")
_TEXT = re.compile(r'\btext="([^"]*)"')
_ESC = {"n": "\n", "t": "\t", "r": "\r", "\\": "\\", '"': '"', "'": "'", "a": "\a", "0": "\0"}


def c_string(literals):
    """The bytes of adjacent C string literals as text (UTF-8 source, C escapes)."""
    out = bytearray()
    for lit in re.findall(_LIT, literals):
        body, i = lit[1:-1], 0
        while i < len(body):
            ch = body[i]
            if ch != "\\":
                out += ch.encode("utf-8")
                i += 1
                continue
            nxt = body[i + 1]
            if nxt == "x":
                m = re.match(r"[0-9a-fA-F]+", body[i + 2:])
                out.append(int(m.group(0), 16) & 0xFF)
                i += 2 + len(m.group(0))
            elif nxt in "01234567":
                m = re.match(r"[0-7]{1,3}", body[i + 1:])
                out.append(int(m.group(0), 8) & 0xFF)
                i += 1 + len(m.group(0))
            else:
                out += _ESC[nxt].encode()
                i += 2
    try:
        return out.decode("utf-8")
    except UnicodeDecodeError:
        raise SystemExit(f"{literals.strip()}: a marked text must be UTF-8 (write \\xc2\\xb0 for the degree sign, not \\xb0)")


def strip_comments(code):
    """C/C++ source without comments (string literals kept), so commented-out calls are not texts."""
    return re.sub(_LIT + r"|//[^\n]*|/\*.*?\*/", lambda m: m.group(0) if m.group(0)[0] == '"' else " ", code, flags=re.S)


def collect():
    """{english: sorted list of 'file' where it is used}."""
    found = {}
    for root in SOURCES:
        for path in sorted(root.glob("*")):
            if path.suffix not in (".c", ".cpp", ".h", ".def"):
                continue
            for m in _CALL.finditer(strip_comments(path.read_text(encoding="utf-8"))):
                text = c_string(m.group(1))
                if text and not KEEP.match(text):
                    found.setdefault(text, set()).add(path.relative_to(NATIVE).as_posix())
    for folder in XML_DIRS:
        for path in sorted(folder.glob("*.xml")):
            for m in _TEXT.finditer(path.read_text(encoding="utf-8")):
                text = unescape(m.group(1), {"&quot;": '"', "&apos;": "'"})
                if text.strip() and not KEEP.match(text):
                    found.setdefault(text, set()).add(path.relative_to(NATIVE).as_posix())
    return {k: sorted(v) for k, v in sorted(found.items())}


_SPEC = re.compile(r"%(?:%|[-+ #0-9.*hlLqjzt]*[a-zA-Z])")


def specs(text):
    """The printf conversions of a text, in order ("%%" left out), as src/lang.h compares them."""
    return [s for s in _SPEC.findall(text) if s != "%%"]


def load(code):
    path = I18N / f"{code}.json"
    return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}


def capitals(text, code):
    """The text in capitals; Greek capitals carry no accent (ΘΕΡΜΟΚΡΑΣΙΑ), the two dots stay."""
    if code == "el":
        text = unicodedata.normalize("NFC", unicodedata.normalize("NFD", text).replace("\u0301", ""))
    return text.upper()


def problems(code, strings, strict=False):
    """Every reason a language file is not ready, one plain line each."""
    out = []
    table = load(code)
    words = I18N / "picture_words.json"   # words drawn in pictures (tools/lang_draw.py) are used too
    pictures = json.loads(words.read_text(encoding="utf-8")).get("picture_words", {}) if words.is_file() else {}
    for en, tr in table.items():
        if en not in strings and en not in pictures and en not in OWN_WORD:
            out.append(f"{code}: {en!r} is no longer used by any app; remove it")
        elif specs(en) != specs(tr):
            out.append(f"{code}: {en!r}: the translation must keep {specs(en) or 'no'} placeholders in the same order, has {specs(tr)}")
        elif not tr.strip():
            out.append(f"{code}: {en!r} has an empty translation")
        elif len(tr) > 1.6 * len(en) + 6:
            out.append(f"{code}: {en!r} -> {tr!r} is much longer than the English; shorten it so it fits (warning)")
    if strict:
        out += [f"{code}: {en!r} is not translated" for en in strings if en not in table]
    return out


def lang_bin(code, strings):
    """ID6-lang.bin: "ID6LANG1 <code>\\n" then (English, translation) NUL-terminated pairs sorted by English bytes."""
    table = {en: tr for en, tr in load(code).items() if (en in strings or en in OWN_WORD) and specs(en) == specs(tr) and tr.strip()}
    out = bytearray(f"ID6LANG1 {code}\n".encode())
    for en in sorted(table, key=lambda s: s.encode("utf-8")):
        if "\0" in en or "\0" in table[en]:
            raise SystemExit(f"{code}: {en!r} contains a NUL")
        out += en.encode("utf-8") + b"\0" + table[en].encode("utf-8") + b"\0"
    return bytes(out)


def translate_xml(xml, table):
    """An app's menu file with its text="..." translated (everything else byte for byte the same)."""
    def one(m):
        en = unescape(m.group(1), {"&quot;": '"', "&apos;": "'"})
        tr = table.get(en)
        return f'text="{escape(tr, {chr(34): "&quot;"})}"' if tr else m.group(0)
    return _TEXT.sub(one, xml)


def main(argv):
    if not argv:
        raise SystemExit(__doc__)
    if argv[0] == "strings":
        strings = collect()
        I18N.mkdir(exist_ok=True)
        (I18N / "strings.json").write_text(json.dumps(strings, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
        print(f"i18n/strings.json: {len(strings)} texts")
    elif argv[0] == "check":
        strings = collect()
        listed = json.loads((I18N / "strings.json").read_text(encoding="utf-8"))
        found = [] if listed == strings else ["i18n/strings.json is out of date: run python tools/make_lang.py strings"]
        for code in CODES:
            found += problems(code, strings, "--strict" in argv)
        errors = [p for p in found if not p.endswith("(warning)")]
        for p in found:
            print(p)
        print(f"{len(strings)} texts, {len(errors)} problem(s), {len(found) - len(errors)} warning(s)")
        return 1 if errors else 0
    elif argv[0] == "bin" and len(argv) == 3:
        data = lang_bin(argv[1], collect())
        Path(argv[2]).write_bytes(data)
        print(f"{argv[2]}: {len(data)} bytes")
    elif argv[0] == "xml" and len(argv) == 3:
        table, out = load(argv[1]), Path(argv[2])
        for folder in XML_DIRS:
            for path in sorted(folder.glob("*.xml")):
                target = out / path.relative_to(NATIVE / "plugin")
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(translate_xml(path.read_bytes().decode("utf-8"), table).encode("utf-8"))   # line ends kept
        print(f"{out}: menus translated")
    else:
        raise SystemExit(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
