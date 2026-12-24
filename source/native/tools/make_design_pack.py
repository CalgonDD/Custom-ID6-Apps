"""Design to screen pack (2026-12-20, owner: "a tool that turns these designs into screen files").

Step 1 draws the app with the design kit in a browser (tools/design/serve.py + export.html + apps/<App>.js), saving
<App>[_noM].json, its pictures and its letters. Step 2, this script, checks that against what the car can show and
writes the version-2 pack src/dash_screen.c reads (format: src/dash_view.h, written by tools/fs_pack.py):

  python tools/make_design_pack.py <export folder> <App> <Look> [--nom]
  -> plugin/looks/<App>/<Look>[-noM]/<App>_screen.pak     (tools/stage_payload.py copies plugin/looks to payload/looks)

The design draws its own title, so the pack has no separate header picture. Every problem is reported with what is
wrong, where, and what to change, and nothing is written while any is left."""
import json
import os
import struct
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_pack  # noqa: E402
import make_dash_pack  # noqa: E402
import make_screen_pack  # noqa: E402
import pack_index  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
# The car's limits: src/dash_view.h (DV_MAX_*), the design rule of 28 live texts.
MAX_TEXTS, MAX_STYLES, MAX_MODELS, MAX_GLYPHS = 28, 16, make_dash_pack.HEADER_SLOT - 1, 128
MAX_GRAPHS = 16   # DV_MAX_GRAPHS
ALLOWED = set(range(32, 127)) | {0xB0}


def colour(hex_text):
    return int(hex_text.lstrip("#"), 16)


def graph_words(graphs):
    """The export's graphs for fs_pack.write_pack: "#RRGGBB" / "#RRGGBBAA" as premultiplied 0xAARRGGBB."""
    def pre(text):
        r, g, b, a = bytes.fromhex((text.lstrip("#") + "FF")[:8])
        return a << 24 | round(r * a / 255) << 16 | round(g * a / 255) << 8 | round(b * a / 255)
    return [(*g[:9], pre(g[9]), pre(g[10])) for g in graphs]


def problems(spec, folder):
    """Everything the car could not show as the export asks, each as one plain line naming the fix."""
    out = []
    name = spec["app"] + ("_noM" if spec["nom"] else "")
    if len(spec["texts"]) > MAX_TEXTS:
        out.append(f"{len(spec['texts'])} text labels; the car draws at most {MAX_TEXTS}. Draw fixed words into a picture.")
    if len(spec["styles"]) > MAX_STYLES:
        out.append(f"{len(spec['styles'])} text styles; at most {MAX_STYLES}. Use fewer size/weight/colour mixes.")
    if len(spec["models"]) > MAX_MODELS:
        out.append(f"{len(spec['models'])} models; at most {MAX_MODELS}.")
    for model, x, y, w, h in spec["comps"]:
        if h == 1440:   # three screens in one picture, on purpose (tempsParts' own shapes)
            continue
        if w <= 0 or h <= 0 or x < 0 or y < 0 or x + w > 1280 or y + h > 480:
            out.append(f"model {model}: box {x},{y} {w}x{h} is outside the 1280x480 screen. Fix its box in apps/{spec['app']}.js.")
    for model, image in spec["defaults"].items():
        if str(image) not in spec["images"]:
            out.append(f"model {model}: starts on picture {image}, which the export did not draw. Add it with X.picture or X.blank.")
    for image, file in spec["images"].items():
        if file and not (folder / file).is_file():
            out.append(f"picture {image}: {file} is missing from {folder}. Run the export again.")
    for sid, st in spec["styles"].items():
        if not (folder / st["file"]).is_file():
            out.append(f"text style {sid}: {st['file']} is missing from {folder}. Run the export again.")
        bad = [c for c, _ in st["glyphs"] if c not in ALLOWED]
        if bad or len(st["glyphs"]) > MAX_GLYPHS:
            out.append(f"text style {sid}: letters the car cannot draw ({bad[:5]}) or more than {MAX_GLYPHS}.")
    for model, x, y, w, sid, align, *alert in spec["texts"]:
        if str(sid) not in spec["styles"]:
            out.append(f"text model {model}: style {sid} has no letters. Run the export again.")
        if x < 0 or x + w > 1280 or y > 480:
            out.append(f"text model {model}: {x},{y} width {w} runs off the screen. Fix it in apps/{spec['app']}.js.")
    graphs = spec.get("graphs", [])
    if len(graphs) > MAX_GRAPHS:
        out.append(f"{len(graphs)} history graphs; the car draws at most {MAX_GRAPHS}. Give fewer readings a graph.")
    for model, kind, _first, _count, steps, x, y, w, h, *_ in graphs:
        if kind > 1:   # as src/dash_view.h dv_parse refuses it
            out.append(f"graph on model {model}: kind {kind} is not one the car draws (0 or 1). Fix the graph in the look.")
        elif kind == 0 and not 1 <= steps <= 4096:
            out.append(f"graph on model {model}: {steps} steps; the car draws 1 to 4096. Fix the graph in the look.")
        if w < 8 or h < 8 or x < 0 or y < 0 or x + w > 1280 or y + h > 480:
            out.append(f"graph on model {model}: box {x},{y} {w}x{h} is outside the 1280x480 screen (or under 8 px). Fix its box in the look.")
        if model not in spec["models"]:
            out.append(f"graph on model {model}: the look shows no such model. Take the graph out of the look.")
    if not spec["comps"]:
        out.append(f"{name}.json has no components: the export plan drew nothing.")
    return out


def letters(folder, style):
    """[(code, advance, picture, pen x, pen y)] cut from the style's strip of equal cells."""
    strip = Image.open(folder / style["file"]).convert("RGBA")
    cw, ch = style["cell"]
    px, py = style["pen"]
    return [(code, advance, strip.crop((i * cw, 0, (i + 1) * cw, ch)), px, py)
            for i, (code, advance) in enumerate(style["glyphs"])]


def write_picture_pack(path, spec, images):
    """A version-1 pack (src/screen_pack.h): components by model, default pictures, pictures."""
    out = [make_screen_pack.MAGIC, 1, 0xFF000000 | colour(spec["background"]), len(spec["comps"]), len(spec["defaults"]), len(images)]
    for comp in spec["comps"]:
        out += comp
    for model in sorted(spec["defaults"], key=int):
        out += [int(model), spec["defaults"][model]]
    for image in sorted(images):
        ox, oy, cw, ch, words = make_screen_pack.runs(images[image]) if images[image] else (0, 0, 0, 0, [])
        out += [image, ox, oy, cw, ch] + words
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))
    return len(images)


# MSHIFT_TOP=5000|6000|7000: the pack of a design exported with &top= for that rev range (mshift_range.go).
RANGE = "_" + os.environ["MSHIFT_TOP"] if os.environ.get("MSHIFT_TOP", "8000") != "8000" else ""


def build(folder, app, look, nom):
    folder = Path(folder)
    file = folder / f"{app}{'' if look == 'Clean' else '_' + look}{'_noM' if nom else ''}.json"
    if not file.is_file():
        raise SystemExit(f"{file} not found. Export it first: python tools/design/serve.py <design source> {folder}, "
                         f"then open /tool/export.html?app={app}{'' if look == 'Clean' else '&look=' + look}{'&nom=1' if nom else ''}.")
    spec = json.loads(file.read_text(encoding="utf-8"))
    found = problems(spec, folder)
    if found:
        raise SystemExit(f"{app} {look}{' without M' if nom else ''}: nothing written, {len(found)} problem(s):\n  - "
                         + "\n  - ".join(found))
    images = {int(i): (Image.open(folder / f).convert("RGBA") if f else None) for i, f in spec["images"].items()}
    styles = {("design", int(sid)): int(sid) for sid in spec["styles"]}
    fonts = {int(sid): letters(folder, st) for sid, st in spec["styles"].items()}
    fs_pack._HEADER.clear()   # the design draws its own title
    out = NATIVE / "plugin" / "looks" / app / (look + ("-noM" if nom else "")) / f"{app}_screen{RANGE}.pak"
    out.parent.mkdir(parents=True, exist_ok=True)
    if app == "MShift":   # its own screen program (src/mshift_screen.c): pictures only, no text, version 1
        kept = write_picture_pack(out, spec, images)
        if RANGE:   # another rev range: only what it draws differently (source/mshift_range.go swaps it in)
            # with M: from the 0-8,000 export beside it; without M: from this range's export with M
            other = folder / file.name.replace("_noM", "") if nom else folder.parent / "top8000" / file.name
            base = json.loads(other.read_text(encoding="utf-8"))
            assert all(spec[k] == base[k] for k in spec if k not in ("images", "nom")), \
                f"{file.name}: this range moves things, not only redraws them"
            ids = {int(i) for i, f in spec["images"].items()
                   if (f and (folder / f).read_bytes()) != (base["images"].get(i) and (other.parent / base["images"][i]).read_bytes())}
            out.write_bytes(pack_index.patch(out.read_bytes(), ids)) if ids else out.unlink()
            kept = len(ids)
        return out, kept, spec
    kept = fs_pack.write_pack(out, colour(spec["background"]), [tuple(c) for c in spec["comps"]],
                              {int(m): int(i) for m, i in spec["defaults"].items()}, images, spec["models"],
                              [tuple(t[:6]) + ((tuple(t[6]),) if len(t) > 6 and t[6] else ()) for t in spec["texts"]],
                              styles, fonts, graph_words(spec.get("graphs", [])))
    return out, kept, spec


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--nom"]
    if len(args) != 3:
        raise SystemExit(__doc__)
    path, kept, spec = build(args[0], args[1], args[2], "--nom" in sys.argv)
    print(f"{path.relative_to(NATIVE)}: {kept} pictures, {len(spec['comps'])} components, {len(spec['texts'])} texts, "
          f"{len(spec['styles'])} text styles, {path.stat().st_size // 1024 if path.is_file() else 0} KB")
