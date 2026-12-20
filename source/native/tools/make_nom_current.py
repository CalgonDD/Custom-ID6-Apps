"""The current look without M branding (owner 2026-12-20: "it should remove all the M Branding so logos as well as
the app names so yes MBoost goes to Boost"). For each app this writes plugin/looks/<App>/Current-noM/ with:
  - every screen pack of the app with its title band (picture 55997, tools/fs_header.py) redrawn as the name alone
  - the app's pictures zip with its plain iDrive page (55998, tools/plain_page.py) redrawn the same way
The installer renames the apps in iDrive itself (install.go noMBrandingXML). Read from the staged payload, so run it
after tools/stage_payload.py, then stage again (stage_payload copies plugin/looks to payload/looks).
Apps without the M logo in their title (Airplay, BM3, MGFlasher: their own headers; MHDLive: owner, untouched) are
left out. Pictures drawn with M stripes inside the page itself (MShift's tray) are not changed here.

  python tools/make_nom_current.py"""
import io
import struct
import sys
import zipfile
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import make_screen_pack  # noqa: E402
import pack_index  # noqa: E402
import plain_page  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
PAYLOAD = NATIVE.parent / "payload"
NAMES = {"MTemps": "Temps", "MBoost": "Boost", "MLaunch": "Launch", "MCodes": "Codes", "MService": "Service",
         "MStrobe": "Strobe", "MTools": "Tools", "MShift": "Shift", "MHybrid": "Hybrid", "SaveDiag": "SaveDiag"}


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


def build(app):
    """[written file names] for one app (MApps: each of its five packs with that app's name)."""
    src, out = PAYLOAD / app, NATIVE / "plugin" / "looks" / app / "Current-noM"
    written = []
    for pack in sorted(src.glob("*_screen.pak")):
        part = pack.name[len("MApps_"):-len("_screen.pak")] if app == "MApps" else app
        new = swap_picture(pack.read_bytes(), fs_header.IMAGE_ID, fs_header.name_header(NAMES.get(part, part)))
        if new:
            out.mkdir(parents=True, exist_ok=True)
            (out / pack.name).write_bytes(new)
            written.append(pack.name)
    zip_path = src / f"{app}_ALL_Images.zip"
    page = f"{plain_page.IMAGE_ID}.png"
    with zipfile.ZipFile(zip_path) as old:
        if page in old.namelist() and app in NAMES:
            out.mkdir(parents=True, exist_ok=True)
            with zipfile.ZipFile(out / zip_path.name, "w", zipfile.ZIP_DEFLATED) as new:
                for info in old.infolist():
                    data = old.read(info.filename)
                    new.writestr(info, plain_page_nom(data, NAMES[app]) if info.filename == page else data)
            written.append(zip_path.name)
    return written


if __name__ == "__main__":
    for app in list(NAMES) + ["MApps"]:
        files = build(app)
        print(f"{app}: {', '.join(files) or 'nothing with the M logo'}")
