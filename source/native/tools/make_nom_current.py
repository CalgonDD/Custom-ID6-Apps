"""The current look without M branding (owner 2026-12-20: "it should remove all the M Branding so logos as well as
the app names so yes MBoost goes to Boost"). For each app this writes plugin/looks/<App>/Current-noM/ with:
  - every screen pack of the app with its title band (picture 55997, tools/fs_header.py) redrawn as the name alone
  - the app's pictures zip with its plain iDrive page (55998, tools/plain_page.py) redrawn the same way, and its My
    Vehicle hover picture (the one its XML's StatePreview page shows) redrawn without the M (owner 2026-12-21) as
    tools/nom_preview.py draws it (owner 2026-12-23: the name alone on carbon looked boring)
  - its texts zip when an app's name is in it (MTools: its My Vehicle name)
  - M Apps: also its side strip (picture 60002) and its five plain pages with the plain names
MStrobe's other car pictures (plugin/mstrobe_cars) get the same, into plugin/looks/mstrobe-cars/<car>/ (install.go
mstrobeCarFiles).
The installer renames the apps in iDrive itself (install.go noMBrandingXML). Read from the staged payload, so run it
after tools/stage_payload.py, then stage again (stage_payload copies plugin/looks to payload/looks).
Airplay (no M anywhere) and MHDLive (owner, untouched) are left out; BM3 and MGFlasher only get the hover picture. Pictures drawn with M stripes inside the page itself (MShift's tray) are not changed here.

  python tools/make_nom_current.py"""
import io
import re
import struct
import sys
import zipfile
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import make_mapps  # noqa: E402
import make_screen_pack  # noqa: E402
import nom_preview  # noqa: E402
import pack_index  # noqa: E402
import page_stills  # noqa: E402
import plain_page  # noqa: E402
import png_small  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
PAYLOAD = NATIVE.parent / "payload"
NAMES = {"MTemps": "Temps", "MBoost": "Boost", "MLaunch": "Launch", "MCodes": "Codes", "MService": "Service",
         "MStrobe": "Strobe", "MTools": "Tools", "MShift": "Shift", "MHybrid": "Hybrid", "SaveDiag": "Save Diagnostics",
         "MDrive": "Drive", "MxDrive": "xDrive", "MDPF": "DPF", "MTyres": "Tyres"}

PREVIEW_APPS = nom_preview.APPS   # the apps whose hover picture is redrawn (MApps' own, not MShift's)


def preview_image_id(xml):
    """The picture the app's My Vehicle hover page shows: entryButton previewModel -> its StatePreview state -> the
    image on that page -> that model's imageId. None when the app has no hover page."""
    m = re.search(r'<entryButton[^>]*previewModel="(\d+)"', xml)
    if not m:
        return None
    state = re.search(r'id="%s"[^>]*previewState="(\d+)"' % m.group(1), xml).group(1)
    page = re.search(r'<hmiState id="%s".*?</hmiState>' % state, xml, re.S).group(0)
    model = re.search(r'<image id="\d+" model="(\d+)"', page).group(1)
    return int(re.search(r'<imageIdModel id="%s" imageId="(\d+)"' % model, xml).group(1))


def preview_nom(app):
    """As png_small (256 colours, no dithering, 8-bit RGBA: iDrive drops zips near 1 MB) but with median-cut colours:
    png_small's octree showed the soft glow as rings."""
    colours = 64 if app in ("MShift", "MTemps") else 256   # those two picture files are at the size limit already
    reduced = nom_preview.picture(app).quantize(colors=colours, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    out = io.BytesIO()
    reduced.convert("RGBA").save(out, "PNG", optimize=True)
    return out.getvalue()


def swap_picture(data, image_id, picture):
    """The pack with picture image_id replaced (None: the pack had no such picture)."""
    words = pack_index.plain(data)
    first, records, end = pack_index._records(words)
    out, found = words[:first], False
    for start, stop in records:
        if words[start] == image_id:
            ox, oy, cw, ch, rows = make_screen_pack.runs(picture)
            out += [image_id, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch] + rows
            found = True
        else:
            out += words[start:stop]
    if not found:
        return None
    out += words[end:]
    return pack_index.with_index(struct.pack(f"<{len(out)}I", *out))


def plain_page_nom(old_png, name):
    """The plain iDrive page: its own background colour, the name alone in the title band."""
    old = Image.open(io.BytesIO(old_png)).convert("RGBA")
    img = Image.new("RGBA", old.size, old.getpixel((old.width // 2, old.height - 2)))
    img.alpha_composite(fs_header.name_header(name), (0, 0))
    buf = io.BytesIO()
    img.convert("RGB").save(buf, "PNG", optimize=True)
    return buf.getvalue()


def nom_pack(data, name):
    """A screen pack without the M: its title, and in M Apps' packs the side strip (None: it has no title of ours)."""
    in_mapps = name.startswith("MApps_")
    app = name[len("MApps_") if in_mapps else 0:-len("_screen.pak")]
    data = swap_picture(data, fs_header.IMAGE_ID, fs_header.name_header(NAMES[app]))
    if in_mapps:
        data = swap_picture(data, make_mapps.STRIP_IMAGE, mapps_strip(make_mapps.APPS.index(app)))
    return data


def mapps_strip(k):
    return make_mapps.strip_picture(k, [NAMES[a] for a in make_mapps.APPS])


def mapps_plain_pages():
    """{file name: which of the five apps} of M Apps' plain iDrive pages (src/mapps_ids.h, written by make_mapps.py)."""
    ids = (NATIVE / "src" / "mapps_ids.h").read_text(encoding="utf-8")
    listed = re.search(r"kMAppsPlainImage\[kMAppsCount\] = \{([^}]*)\}", ids).group(1)
    return {f"{int(i)}.png": k for k, i in enumerate(listed.split(","))}


def mapps_plain_nom(old_png, k):
    """One of them: the title band and the strip redrawn, the page itself kept."""
    img = Image.open(io.BytesIO(old_png)).convert("RGBA")
    img.paste(img.getpixel((img.width - 10, 20)), (0, 0, img.width, make_mapps.BAND))
    img.alpha_composite(fs_header.name_header(NAMES[make_mapps.APPS[k]]), (0, 0))
    img.alpha_composite(mapps_strip(k), (0, make_mapps.BAND))
    return make_mapps.png(img)


def stills_nom(app, pack):
    """{file name: png} of the app's still pages (tools/page_stills.py), drawn from its screen file without the M."""
    if app not in NAMES or app not in page_stills.APPS or not pack.is_file():
        return {}
    looks = page_stills.looks(app)
    return {f"{image}.png": page_stills.still_png(pack, looks[page], app)
            for page, image in page_stills.still_ids(app).items()}


def build_zip(app, old_path, hover, out):
    """The app's pictures zip without the M; False when it has no such picture."""
    stills = stills_nom(app, out / f"{app}_screen.pak")
    page = f"{plain_page.IMAGE_ID}.png" if app in NAMES else None
    plains = mapps_plain_pages() if app == "MApps" else {}
    with zipfile.ZipFile(old_path) as old:
        if not {page, hover, *plains} & set(old.namelist()):
            return False
        out.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(out / f"{app}_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as new:
            for info in old.infolist():
                data = old.read(info.filename)
                if info.filename in stills:
                    data = stills[info.filename]
                elif info.filename == page:
                    data = plain_page_nom(data, NAMES[app])
                elif info.filename == hover:
                    data = preview_nom(app)
                elif info.filename in plains:
                    data = mapps_plain_nom(data, plains[info.filename])
                new.writestr(info, data)
    return True


M_NAME = re.compile(rb"\bM ?(Boost|Shift|Temps|Launch|Strobe|Codes|Service|Tools|Hybrid|Apps)\b|\bM(Drive|xDrive|DPF|Tyres)\b")   # install.go mBrandedName


def build_texts(old_path, out):
    """The app's texts zip without the M (MTools' name in My Vehicle is a text there); False when it has no M name."""
    with zipfile.ZipFile(old_path) as old:
        entries = [(info, old.read(info.filename)) for info in old.infolist()]
    if not any(M_NAME.search(data) for _, data in entries):
        return False
    out.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out / old_path.name, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, M_NAME.sub(rb"\1\2", data))
    return True


def hover_picture(app):
    hover = preview_image_id((PAYLOAD / app / f"{app}.xml").read_text(encoding="utf-8", errors="replace"))
    return f"{hover}.png" if hover is not None and app in PREVIEW_APPS else None


def build(app):
    """[written file names] for one app (MApps: each of its five packs with that app's name)."""
    src, out = PAYLOAD / app, NATIVE / "plugin" / "looks" / app / "Current-noM"
    written = []
    packs = sorted(src.glob("*_screen.pak")) if app in NAMES or app == "MApps" else []   # BM3, MGFlasher: own titles
    for pack in packs:
        new = nom_pack(pack.read_bytes(), pack.name)
        if new:
            out.mkdir(parents=True, exist_ok=True)
            (out / pack.name).write_bytes(new)
            written.append(pack.name)
    if build_zip(app, src / f"{app}_ALL_Images.zip", hover_picture(app), out):
        written.append(f"{app}_ALL_Images.zip")
    if app in NAMES and build_texts(src / f"{app}_ALL_Texts.zip", out):
        written.append(f"{app}_ALL_Texts.zip")
    return written


def build_cars():
    """MStrobe's other car pictures: the installer swaps these in last, so they need their own files without the M."""
    for car in sorted(p for p in (PAYLOAD / "mstrobe-cars").iterdir() if p.is_dir()):
        out = NATIVE / "plugin" / "looks" / "mstrobe-cars" / car.name
        out.mkdir(parents=True, exist_ok=True)
        for pack in car.glob("*_screen.pak"):
            (out / pack.name).write_bytes(nom_pack(pack.read_bytes(), pack.name))
        build_zip("MStrobe", car / "MStrobe_ALL_Images.zip", hover_picture("MStrobe"), out)
        print(f"MStrobe {car.name}: {len(list(out.iterdir()))} files")


if __name__ == "__main__":
    for app in PREVIEW_APPS:
        files = build(app)
        print(f"{app}: {', '.join(files) or 'nothing with the M logo'}")
    build_cars()
