"""The accent colour on our apps' buttons (2026-12-07, MTOOLS_ACCENT_COLOUR_DESIGN 0.12; owner: "the gauges themselves
can be excluded from the accents. Just buttons" / "or even just the outline of buttons in our custom apps").

Writes plugin/accent-apps.map (read by src/accent_apps.h in mtools-accent-qnx, shipped with MTools): for each picture
that is a button outline, which pixels the colour tool changes:
  g  the "Active"/"On" frame and badge: the pixels where the active button differs from its not-active twin and are
     orange (test G's family), recoloured with test G's rule;
  r  the knob ring (our blue 96,170,236): the whole picture, every pixel of the ring's blue family moved so the ring's
     own blue becomes exactly the accent colour;
  w  a white knob ring (MGFlasher): the whole picture takes the accent colour, its light and dark kept.
Gauges, bars, zones, lights, logos and art are never listed. Each file's sha256 is in the map so a different version
of an app (not this release) is left alone.

Also the reference recolour (recolour_file) the PC tests compare the C tool with, and --preview <dir> <RRGGBB>:
before/after sheets of every listed picture.
Usage: python tools/make_accent_maps.py [--check] [--preview <dir> <RRGGBB>]   (ID6_PUBLIC=1: the published map)"""
import colorsys
import hashlib
import io
import math
import os
import struct
import sys
import zipfile
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
PLUGIN = NATIVE / "plugin"
# Option 2 (2026-11-30): the owner's build ships some files from native/private/plugin (MHDLive's pack with MHD's
# logo, never published). The map must hold the sha256 of the file that is shipped, so the owner's map goes to
# native/private/plugin/accent-apps.map (stage_payload.source_of picks it) and the published map in native/plugin is
# made from the published files. ID6_PUBLIC=1 makes the published one while the private files are there.
PRIVATE = NATIVE / "private" / "plugin"
PUBLIC_ONLY = os.environ.get("ID6_PUBLIC") == "1"


def source(name):
    """Where a shipped plugin file comes from (the same rule as tools/stage_payload.py source_of)."""
    if not PUBLIC_ONLY and (PRIVATE / name).is_file():
        return PRIVATE / name
    return PLUGIN / name


def uses_private():
    return any(source(file_name(app, kind)).parent == PRIVATE for app, kind, *_ in PICS)


def map_path():
    return (PRIVATE if uses_private() else PLUGIN) / "accent-apps.map"
RING = (96, 170, 236)   # tools/fs_tiles.py RING

# (app, file kind, picture, rule, twin): kind "zip", "pak", or one of M Apps' five packs by its app name; twin = the not-active picture for rule g.
PICS = []
for k in range(18):   # Effects page (tools/mtools_effects_page.py): chosen tile 63041 + 2k (orange bar) vs 63040 + 2k
    PICS.append(("MTools", "pak", 63041 + 2 * k, "g", 63040 + 2 * k))
for ring in (55930, 55931, 55932, 55933, 55934, 63002, 63004, 63005, 63007, 63008, 63009, 63024, 63031):
    PICS.append(("MTools", "pak", ring, "r", None))
for active, twin in ((56922, 56919), (56923, 56920), (56924, 56921), (56927, 56926)):
    PICS.append(("MCodes", "pak", active, "g", twin))
for ring in range(56940, 56946):
    PICS.append(("MCodes", "pak", ring, "r", None))
for active, twin in ((57010, 57011), (57011, 57012), (57012, 57010)):
    PICS.append(("MCodes", "zip", active, "g", twin))
for k in range(9):
    PICS.append(("MHDLive", "pak", 58120 + k, "g", 58100 + k))
PICS.append(("MHDLive", "pak", 58140, "r", None))
# Not the exhaust strips (56008-56010): no iDrive page shows them since MHDLive went full-screen, and a recoloured picture
# grows (emulator 2026-12-17: the zip passed 1 MiB and iDrive dropped it, so the app list picture was blank).
for strips, twin in (((56003, 56004, 56005, 56006), 56001), ((56013, 56014), 56012)):
    for s in strips:
        PICS.append(("MHDLive", "zip", s, "g", twin))
# MStrobe: the main tiles' ring, then the patterns page: the grid / tab / small rings and the chosen tab's frame
# (tools/make_mstrobe_fullscreen.py). M Apps' MStrobe pack has the same pictures.
for pack in (("MStrobe", "pak"), ("MApps", "MStrobe")):
    for ring in (55978, 56230, 56231, 56232):
        PICS.append((*pack, ring, "r", None))
    PICS.append((*pack, 56053, "g", 56052))
# MLaunch Split Stealth (tools/make_mlaunch_fullscreen.py): the 8 mode tiles' "chosen" frame (P_TILE0 + 8*set +
# 2*place + 1, twin + 0) and the knob ring 58780.
for pack in (("MLaunch", "pak"), ("MApps", "MLaunch")):
    for tile in range(4 * 2):
        PICS.append((*pack, 58760 + 2 * tile + 1, "g", 58760 + 2 * tile))
    PICS.append((*pack, 58780, "r", None))
# MService (tools/make_mservice.py RING_IMAGE0) and the apps in MHybrid's style (tools/tune_app.py RING_IMAGE0): one knob
# ring per tile size. BM3's is orange (57210.. against the blank picture), MGFlasher's white.
for app, first, sizes, kind, twin in (("MService", 56980, 11, "r", None), ("MHybrid", 57210, 4, "r", None),
                                      ("SaveDiag", 57210, 1, "r", None), ("BM3", 57210, 6, "g", 56899),
                                      ("MGFlasher", 57210, 10, "w", None)):
    for k in range(sizes):
        PICS.append((app, "pak", first + k, kind, twin))
# M Apps (tools/make_mapps.py RING_ON): the ring on the strip at the left, in all five packs, and the strip itself
# (STRIP_IMAGE: its lit button, issue 60; the rest of the strip is neutral grey, which the ring rule leaves alone).
for member in ("MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"):
    PICS.append(("MApps", member, 60001, "r", None))
    PICS.append(("MApps", member, 60002, "r", None))
# The apps in MHybrid's style (tools/tune_app.py RING_IMAGE0): one knob ring per tile size.
# (MHybrid and SaveDiag are in the loop above.)
for app, sizes in (("MDrive", 3), ("MTyres", 2), ("MxDrive", 3), ("MDPF", 2)):   # MDrive: strip, button, Options' buttons (2026-12-24)
    for k in range(sizes):
        PICS.append((app, "pak", 57210 + k, "r", None))
# MDrive's lit strip button (tools/make_mdrive.py on_tile, ON_IMAGE0 + k) against its plain tile (TILE_IMAGE0 + k).
for k in range(5):   # G-Force, Dyno, Record, Health (2026-12-19), Tyres (2026-12-21)
    PICS.append(("MDrive", "pak", 57100 + k, "g", 56910 + k))


def file_name(app, kind):
    return {"zip": f"{app}_ALL_Images.zip", "pak": f"{app}_screen.pak"}.get(kind, f"{app}_{kind}_screen.pak")


# ---------- pictures ----------
def pak_images(data):
    """{id: (ox, oy, w, h, {(x, y): (r, g, b, a)} straight colour)} - unpremultiplied round-to-nearest like C."""
    import pack_index   # compressed pictures (2026-12-19): walk the plain layout (the listed ones are never compressed)
    words = pack_index.plain(data)
    assert words[0] == 0x3150534D
    ncomp, nmod, nimg = words[3], words[4], words[5]
    at = 6 + 5 * ncomp + 2 * nmod
    out = {}
    for _ in range(nimg):
        iid, ox, oy, cw, ch = words[at:at + 5]
        at += 5
        px = {}
        for y in range(ch):
            spans = words[at]
            at += 1
            x = 0
            for _ in range(spans):
                skip, cnt = words[at], words[at + 1]
                at += 2
                x += skip
                for k in range(cnt):
                    p = words[at + k]
                    a = p >> 24
                    if a:
                        px[(x + k, y)] = tuple(min(255, (((p >> s) & 255) * 255 + a // 2) // a) for s in (16, 8, 0)) + (a,)
                x += cnt
                at += cnt
        out[iid] = (ox, oy, cw, ch, px)
    return out


def zip_image(z, iid):
    from PIL import Image
    im = Image.open(io.BytesIO(z.read(f"{iid}.png")))
    assert im.mode == "RGBA", (iid, im.mode)
    w, h = im.size
    data = im.load()
    return (0, 0, w, h, {(x, y): data[x, y] for y in range(h) for x in range(w) if data[x, y][3]})


def orange(c):
    h, s, v = colorsys.rgb_to_hsv(c[0] / 255, c[1] / 255, c[2] / 255)
    return s >= 0.3 and (h <= 60 / 360 or h >= 340 / 360)


def mask(active, twin):
    """Pixels of the active picture that differ from the twin (same place on screen) and are orange."""
    ox, oy, w, h, px = active
    tx, ty, tw, th, tpx = twin
    keep = set()
    for (x, y), c in px.items():
        other = tpx.get((x + ox - tx, y + oy - ty), (0, 0, 0, 0))
        if other != c and orange(c):
            keep.add((x, y))
    return keep


def spans(points):
    rows = {}
    for x, y in points:
        rows.setdefault(y, []).append(x)
    out = []
    for y in sorted(rows):
        xs = sorted(rows[y])
        start = prev = xs[0]
        for x in xs[1:] + [None]:
            if x is not None and x == prev + 1:
                prev = x
                continue
            out.append((y, start, prev - start + 1))
            if x is not None:
                start = prev = x
    return out


def load(app, kind):
    data = source(file_name(app, kind)).read_bytes()
    return data


def variants(app, kind):
    """Other versions of an app's file the installer may put on the car instead: MStrobe's pack for each car picture
    (tools/make_mstrobe_cars.py, owner 2026-12-09). Same name, same listed pictures (only the car differs)."""
    # and the app without M branding (tools/make_nom_current.py: only the title differs), so the accent colour follows
    # there too (owner 2026-12-23: the orange must match the accent). Other looks have their own colours: never listed.
    # not M Apps: its listed title picture (60002) is the one that differs without the M
    nom = [p for p in [PLUGIN / "looks" / app / "Current-noM" / file_name(app, kind)] if app != "MApps" and p.is_file()]
    if (app, kind) not in (("MStrobe", "pak"), ("MApps", "MStrobe")):
        return nom
    return sorted((PLUGIN / "mstrobe_cars").glob(f"*/{file_name(app, kind)}")) + nom


def build_map():
    lines = ["MTOOLS-ACCENT-APPS 1"]
    files = []
    for app, kind, *_ in PICS:
        if (app, kind) not in files:
            files.append((app, kind))
    cache = {}
    for app, kind in files:
        data = load(app, kind)
        lines.append(f"file {app} {file_name(app, kind)} {hashlib.sha256(data).hexdigest()}")
        for other in variants(app, kind):   # the same file in another version: its pictures are listed once for all
            lines.append(f"file {app} {file_name(app, kind)} {hashlib.sha256(other.read_bytes()).hexdigest()}")
        cache[(app, kind)] = pak_images(data) if kind != "zip" else zipfile.ZipFile(io.BytesIO(data))
    total = 0
    for app, kind, pic, rule, twin in PICS:
        src = cache[(app, kind)]
        get = (lambda i: src[i]) if kind != "zip" else (lambda i: zip_image(src, i))
        if rule != "g":
            get(pic)   # must exist
            lines.append(f"pic {app} {file_name(app, kind)} {pic} {rule} 0")
            continue
        sp = spans(mask(get(pic), get(twin)))
        if not sp:
            raise SystemExit(f"{app} {pic}: nothing to change (twin {twin})")
        total += sum(c for _, _, c in sp)
        lines.append(f"pic {app} {file_name(app, kind)} {pic} g {len(sp)}")
        lines += [f"{y} {x} {c}" for y, x, c in sp]
    lines.append("end")
    return "\n".join(lines) + "\n", total


# ---------- the reference recolour (C: accent_core.h acc_remap, accent_apps.h acc_ring) ----------
def target(hexstr):
    r, g, b = (int(hexstr[i:i + 2], 16) / 255 for i in (0, 2, 4))
    return colorsys.rgb_to_hsv(r, g, b)


RING_HSV = colorsys.rgb_to_hsv(*(c / 255 for c in RING))


def rule(c, kind, t):
    h, s, v = colorsys.rgb_to_hsv(c[0] / 255, c[1] / 255, c[2] / 255)
    if kind == "g":
        if not (s >= 0.3 and (h <= 60 / 360 or h >= 340 / 360)):
            return c
        ns, nv = min(1.0, s * t[1]), min(1.0, v * t[2])
    elif kind == "w":
        ns, nv = t[1], v * t[2]
    else:
        if not (s >= 0.2 and 180 / 360 <= h <= 240 / 360):
            return c
        ns, nv = min(1.0, s * t[1] / RING_HSV[1]), min(1.0, v * t[2] / RING_HSV[2])
    return tuple(int(round(x * 255)) for x in colorsys.hsv_to_rgb(t[0], ns, nv)) + c[3:]


def parse_map(text):
    pics = {}
    lines = text.splitlines()
    i = 1
    while lines[i] != "end":
        f = lines[i].split()
        i += 1
        if f[0] == "pic":
            n = int(f[5])
            pts = set()
            for y, x, c in (map(int, lines[i + k].split()) for k in range(n)):
                pts |= {(x + j, y) for j in range(c)}
            i += n
            pics[(f[1], f[2], f[3])] = (f[4], pts if f[4] == "g" else None)
    return pics


def recolour_pictures(app, fname, data, hexstr, text=None):
    """{picture: {(x, y): straight RGBA}} after the colour, for every listed picture of the file (reference)."""
    pics = parse_map(text or map_path().read_text())
    t = target(hexstr)
    out = {}
    for (a, f, key), (kind, pts) in pics.items():
        if a != app or f != fname:
            continue
        if fname.endswith(".pak"):
            ox, oy, w, h, px = pak_images(data)[int(key)]
        else:
            ox, oy, w, h, px = zip_image(zipfile.ZipFile(io.BytesIO(data)), key)
        out[key] = {p: (rule(c, kind, t) if pts is None or p in pts else c) for p, c in px.items()}
    return out


def preview(out, hexstr):
    from PIL import Image, ImageDraw
    out.mkdir(parents=True, exist_ok=True)
    pics = parse_map(map_path().read_text())
    by_file = {}
    for (app, f, key), v in pics.items():
        by_file.setdefault((app, f), []).append(key)
    for (app, f), keys in by_file.items():
        data = (PLUGIN / f).read_bytes()
        after = recolour_pictures(app, f, data, hexstr)
        cell = 300
        sheet = Image.new("RGB", (cell * 2, len(keys) * (cell // 2 + 20)), (8, 9, 11))
        d = ImageDraw.Draw(sheet)
        for row, key in enumerate(keys):
            if f.endswith(".pak"):
                _, _, w, h, before = pak_images(data)[int(key)]
            else:
                _, _, w, h, before = zip_image(zipfile.ZipFile(io.BytesIO(data)), key)
            for col, px in enumerate((before, after[key])):
                im = Image.new("RGBA", (w, h))
                for p, c in px.items():
                    im.putpixel(p, c)
                im.thumbnail((cell - 10, cell // 2 - 10))
                bg = Image.new("RGBA", im.size, (8, 9, 11, 255))
                bg.alpha_composite(im)
                sheet.paste(bg.convert("RGB"), (col * cell + 5, row * (cell // 2 + 20) + 18))
            d.text((5, row * (cell // 2 + 20) + 2), f"{key} before / after #{hexstr}", fill=(230, 230, 230))
        sheet.save(out / f"{app}_{f.split('_')[-1].split('.')[0]}_{hexstr}.png")


if __name__ == "__main__":
    if "--preview" in sys.argv:
        k = sys.argv.index("--preview")
        preview(Path(sys.argv[k + 1]), sys.argv[k + 2])
        sys.exit(0)
    text, total = build_map()
    MAP = map_path()
    if "--check" in sys.argv:
        if not MAP.exists() or MAP.read_text() != text:
            raise SystemExit(f"{MAP} is out of date; run python tools/make_accent_maps.py "
                             "(and with ID6_PUBLIC=1 for the published map)")
        print(f"{MAP} up to date")
    else:
        MAP.write_text(text, newline="\n")
        print(f"wrote {MAP} ({len(PICS)} pictures, {total} frame pixels, {len(text)} bytes)")
