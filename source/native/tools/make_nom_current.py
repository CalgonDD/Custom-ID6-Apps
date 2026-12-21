"""The current look without M branding (owner 2026-12-20: "it should remove all the M Branding so logos as well as
the app names so yes MBoost goes to Boost"). For each app this writes plugin/looks/<App>/Current-noM/ with:
  - every screen pack of the app with its title band (picture 55997, tools/fs_header.py) redrawn as the name alone
  - the app's pictures zip with its plain iDrive page (55998, tools/plain_page.py) redrawn the same way, and its My
    Vehicle hover picture (the one its XML's StatePreview page shows) redrawn as the carbon with the name alone, the
    style the owner chose for Airplay (owner 2026-12-21: M branding off must also drop the M from that picture)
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
import add_still_previews  # noqa: E402
import fs_header  # noqa: E402
import make_screen_pack  # noqa: E402
import pack_index  # noqa: E402
import plain_page  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
PAYLOAD = NATIVE.parent / "payload"
NAMES = {"MTemps": "Temps", "MBoost": "Boost", "MLaunch": "Launch", "MCodes": "Codes", "MService": "Service",
         "MStrobe": "Strobe", "MTools": "Tools", "MShift": "Shift", "MHybrid": "Hybrid", "SaveDiag": "SaveDiag"}

# The word on each app's hover picture today, without the M logo above it (MApps' preview is MShift's).
PREVIEW_WORDS = {"MTemps": "TEMPS", "MBoost": "BOOST", "MLaunch": "LAUNCH", "MCodes": "CODES", "MService": "SERVICE",
                 "MStrobe": "STROBE", "MTools": "TOOLS", "MShift": "SHIFT", "MHybrid": "HYBRID",
                 "SaveDiag": "SAVE\nDIAGNOSTICS", "BM3": "BM3", "MGFlasher": "MG FLASHER", "MApps": "SHIFT"}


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


def preview_nom(word):
    buf = io.BytesIO()
    add_still_previews.name_only_artwork(word).save(buf, "PNG", optimize=True)
    return buf.getvalue()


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
    packs = sorted(src.glob("*_screen.pak")) if app in NAMES or app == "MApps" else []   # BM3, MGFlasher: own titles
    for pack in packs:
        part = pack.name[len("MApps_"):-len("_screen.pak")] if app == "MApps" else app
        new = swap_picture(pack.read_bytes(), fs_header.IMAGE_ID, fs_header.name_header(NAMES.get(part, part)))
        if new:
            out.mkdir(parents=True, exist_ok=True)
            (out / pack.name).write_bytes(new)
            written.append(pack.name)
    zip_path = src / f"{app}_ALL_Images.zip"
    page = f"{plain_page.IMAGE_ID}.png" if app in NAMES else None
    hover = preview_image_id((src / f"{app}.xml").read_text(encoding="utf-8", errors="replace"))
    hover = f"{hover}.png" if hover is not None and app in PREVIEW_WORDS else None
    with zipfile.ZipFile(zip_path) as old:
        names = old.namelist()
        if (page and page in names) or (hover and hover in names):
            out.mkdir(parents=True, exist_ok=True)
            with zipfile.ZipFile(out / zip_path.name, "w", zipfile.ZIP_DEFLATED) as new:
                for info in old.infolist():
                    data = old.read(info.filename)
                    if info.filename == page:
                        data = plain_page_nom(data, NAMES[app])
                    elif info.filename == hover:
                        data = preview_nom(PREVIEW_WORDS[app])
                    new.writestr(info, data)
            written.append(zip_path.name)
    return written


if __name__ == "__main__":
    for app in PREVIEW_WORDS:
        files = build(app)
        print(f"{app}: {', '.join(files) or 'nothing with the M logo'}")
