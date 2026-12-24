"""App languages (2026-12-21): each language's download for a release (English is built into the installer).

  python tools/make_lang_pack.py TAG OUTDIR [code ...]     default: every language in i18n/ (make_lang.CODES)

Per language C writes OUTDIR/ID6-Lang-C.zip and OUTDIR/ID6-Lang-C.json (the format the installer checks,
source/applang*.go): lang/C/ID6-lang.bin (the car's language file, make_lang.py) and lang/C/letters/<screen
file>.letters (make_lang_letters.py) and lang/C/pictures/<screen file> (tools/make_lang_patches.py's, in
native/out/lang/C/pictures: the pictures with words drawn in the language; not built without them, made for exactly
these app files); with "bases": the hash of every pack of the app files, also those with nothing to change (the
installer refuses a screen file the list does not name). With the owner's key file named in ID6_PACK_KEY it also signs each list
(ID6-Lang-C.json.sig, tools/packkey sign)."""
import hashlib
import io
import json
import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

import make_lang
import make_lang_letters

NATIVE = Path(__file__).resolve().parents[1]
SOURCE = NATIVE.parent


def sha(data):
    return hashlib.sha256(data).hexdigest()


def pack(tag, code, out, letters_dir, bin_data, source=SOURCE, pictures_dir=None):
    """Writes ID6-Lang-<code>.zip and .json from the car file, a folder of .letters files and a folder of picture
    patches (make_lang_patches.py, by screen file path); returns the list."""
    files = {f"lang/{code}/ID6-lang.bin": bin_data}
    # every pack of the app files, also those with nothing to change: the installer refuses a screen file the list
    # does not name (a download made for other app files), so none goes to the car half in English
    bases = {p.relative_to(source).as_posix(): sha(p.read_bytes()) for p in sorted((source / "payload").rglob("*.pak"))}
    for path in sorted(letters_dir.rglob("*.letters")):
        rel = path.relative_to(letters_dir).as_posix()
        if "mstrobe-cars/" in rel:   # never read by the installer: MStrobe's car pictures have no words
            continue
        files[f"lang/{code}/letters/{rel}"] = path.read_bytes()
        bases[rel[:-len(".letters")]] = sha((source / rel[:-len(".letters")]).read_bytes())
    for path in sorted(pictures_dir.rglob("*.pak")) if pictures_dir else []:
        rel = path.relative_to(pictures_dir).as_posix()
        if "mstrobe-cars/" in rel:
            continue
        files[f"lang/{code}/pictures/{rel}"] = path.read_bytes()
        bases[rel] = sha((source / rel).read_bytes())
    first, same = {}, {}   # a file the same as one before it is in no zip: "same" names that one (most looks share)
    for name in sorted(files):
        same_as = first.setdefault(files[name], name)
        if same_as != name:
            same[name] = same_as
    files = {name: data for name, data in files.items() if name not in same}
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, data in files.items():
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))   # fixed date: the same input gives the same zip
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    zdata = buf.getvalue()
    info = {"format": 1, "version": tag, "language": code, "zip_sha256": sha(zdata), "zip_size": len(zdata),
            "files": {name: sha(data) for name, data in files.items()}, "bases": bases, "same": same}
    (out / f"ID6-Lang-{code}.zip").write_bytes(zdata)
    (out / f"ID6-Lang-{code}.json").write_bytes(json.dumps(info, indent=1, sort_keys=True).encode() + b"\n")
    return info


def pictures_problems(pictures_dir, source=SOURCE):
    """Why make_lang_patches.py's word pictures (pictures_dir, its patches.json beside it) are not the ones for these
    app files: missing, a page maker that failed, or not made for every pack of the payload. [] when they are."""
    listing = Path(pictures_dir).parent / "patches.json"
    if not listing.is_file():
        return [f"no word pictures: run tools/make_lang_patches.py for this language first ({listing} is missing)"]
    made = json.loads(listing.read_text(encoding="utf-8"))
    problems = [f"a page maker failed, its pictures would stay English: {' '.join(step)}" for step in made.get("failed_steps", [])]
    payload = {p.relative_to(source).as_posix() for p in (source / "payload").rglob("*.pak")}
    missing, extra = sorted(payload - set(made.get("files", {}))), sorted(set(made.get("files", {})) - payload)
    if missing or extra:
        problems.append("the word pictures were made for other app files (run tools/make_lang_patches.py again): "
                        + ", ".join(missing[:5] + extra[:5]) + (" ..." if len(missing) + len(extra) > 10 else ""))
    english = {}   # app: its looks whose pictures were (nearly) all drawn by something make_lang_patches.py does not run
    for rel, entry in made.get("files", {}).items():
        numbers_only = "/Current" in rel and rel[:-len(".pak")].endswith(("_5000", "_6000", "_7000"))   # MShift's rev ranges
        if 2 * entry.get("unmatched", 0) > entry.get("pictures", 0) and not numbers_only:
            parts = rel.split("/")
            english.setdefault(parts[-3], set()).add(parts[-2])
    if english:
        problems.append("not redrawn in the language, their words would stay English: "
                        + "; ".join(f"{app}: {', '.join(sorted(looks))}" for app, looks in sorted(english.items())))
    return problems


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    tag, out, codes = argv[0], Path(argv[1]), argv[2:] or make_lang.CODES
    out.mkdir(parents=True, exist_ok=True)
    strings = make_lang.collect()
    for code in codes:
        with tempfile.TemporaryDirectory() as tmp:
            make_lang_letters.build(code, Path(tmp))
            pictures = NATIVE / "out" / "lang" / code / "pictures"   # tools/make_lang_patches.py's
            if problems := pictures_problems(pictures):
                raise SystemExit(f"{code}: not built: " + "; ".join(problems))
            info = pack(tag, code, out, Path(tmp), make_lang.lang_bin(code, strings), SOURCE,
                        pictures)
        if os.environ.get("ID6_PACK_KEY"):
            subprocess.run(["go", "run", "-mod=vendor", "./tools/packkey", "sign", str(out / f"ID6-Lang-{code}.json")],
                           check=True, cwd=SOURCE)
        print(f"{code}: {info['zip_size'] // 1024} KB, {len(info['bases'])} screen files with letters or pictures")


if __name__ == "__main__":
    main(sys.argv[1:])
