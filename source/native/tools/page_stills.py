"""Each full-screen app's iDrive page shows a still of its own screen instead of the plain page (2026-12-18;
without it a video showed a quarter to half a second of plain page at every app open, page change and OPTION).

Why: our full-screen picture is a layer over iDrive's page. Whenever it steps aside (OPTION, iDrive sliding a page
in, the moment before it comes up) iDrive's own page shows, and that page held only the plain picture
(tools/plain_page.py: background colour and header). Now it holds the page as the app's screen file draws it before
any value arrives: background, tiles, gauges and header; no numbers, no knob ring. iDrive's slide and OPTION's menu
then move over the app's own screen.

    page 100 (the first page)   its still replaces the plain picture (plain_page.IMAGE_ID, model plain_page.MODEL)
    the app's other pages       each its own still: picture STILL_IMAGE0 + j, model STILL_MODEL0 + j (j = 1, 2, ...),
                                the page's plain image component switched to that model
Every copy of an app's images zip gets the still of the screen file beside it: plugin/, private/plugin/ (staged
first: MGFlasher's logo) and MStrobe's other cars (plugin/mstrobe_cars/<car>/, tools/make_mstrobe_cars.py - run that
first, it copies the M240i's zip).
Pages page_stills does not know (MTools, MStrobe's patterns page, MBoost's settings page) keep what they show now, and
so does MHDLive (its V2 look swaps the page and screen file but not the zip, so V2 would show V1's still).
MTemps and MShift: their images zips (942 / 927 KB) are near the limit, so their stills have 16 colours (19 / 32 KB)
and the zips may pass the 950 KB png_small.LIMIT up to 1,000,000 bytes (2026-12-18).
Stills are saved like every other car-proven picture (tools/png_small.py: at most 256 colours, 8-bit RGBA).

Run from native/ after an app's generator (each writes the plain picture and plain pages again):
    python tools/page_stills.py [App ...]
tests/test_page_stills.py fails when a still is missing or out of date."""
import io
import re
import struct
import sys
import zipfile
from functools import lru_cache
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import plain_page  # noqa: E402
import png_small  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
W, H = 1280, 480
STILL_IMAGE0, STILL_MODEL0 = 55980, 1260   # + j for the app's j-th other page (55980-55996 and 1260+ free, 2026-12-18)
BG_MODEL0, TILE_MODEL0, BG_IMAGE0, TILE_IMAGE0 = 700, 710, 56900, 56910   # the paged apps' numbering (tune_app.py)


def _file(name):
    private = NATIVE / "private" / "plugin" / name
    return private if private.exists() else NATIVE / "plugin" / name


def plugin_xml(app):
    return _file(f"{app}.xml")


def targets(app):
    """[(images zip, the screen file its stills come from)] for every copy of the app's zip."""
    plugin, private = NATIVE / "plugin", NATIVE / "private" / "plugin"
    zip_name, pak_name = f"{app}_ALL_Images.zip", f"{app}_screen.pak"
    out = [(plugin / zip_name, plugin / pak_name)]
    if (private / zip_name).exists():
        out.append((private / zip_name, private / pak_name if (private / pak_name).exists() else plugin / pak_name))
    if app == "MStrobe":
        out += [(d / zip_name, d / pak_name) for d in sorted((plugin / "mstrobe_cars").glob("*")) if (d / zip_name).exists()]
    return out


def _paged(pages, place_pages, tile=lambda k: (TILE_MODEL0 + k, TILE_IMAGE0 + k)):
    """Page i: its background (model 700 + i) and every tile place on it in its first picture."""
    out = {}
    for i, page in enumerate(pages):
        look = {BG_MODEL0 + i: BG_IMAGE0 + i}
        look.update(tile(k) for k, p in enumerate(place_pages) if p == page)
        out[page] = look
    return out


def _tune(module):
    import tune_app
    spec = __import__(module)
    return _paged(spec.PAGES, [p[1] for p in spec.PLACES], lambda k: (tune_app.tile_model(k), tune_app.tile_image(k)))


def _mservice():
    import make_mservice as m

    def tile(k):
        if k < m.FIRST_BLOCK:
            return m.TILE_MODEL0 + k, m.TILE_IMAGE0 + k
        return m.TILE_MODEL1 + k - m.FIRST_BLOCK, m.TILE_IMAGE1 + k - m.FIRST_BLOCK
    return _paged(m.PAGES, [p[1] for p in m.PLACES], tile)


def _mcodes():
    import make_mcodes_fullscreen as m

    def tile(k):   # as fsImages() in src/mcodes.cpp: the last two exhaust tiles have pictures of their own
        return m.TILE_MODEL0 + k, {m.REVS_PLACE: m.REVS_IMAGE, m.WHEEL_PLACE: m.WHEEL_IMAGE}.get(k, m.TILE_IMAGE0 + k)
    return _paged(m.PAGES, m.PLACE_PAGE, tile)


def _mdrive():
    """MDrive opens on G-Force: that view's picture and its strip button lit (src/mdrive.cpp dashValues)."""
    import make_mdrive as m
    import tune_app
    looks = _tune("make_mdrive")
    looks[100].update({m.M_VIEW: m.I_VIEW0, TILE_MODEL0: tune_app.ON_IMAGE0})
    for k in range(len(m.VIEWS) + 1, len(m.PLACES)):   # Options' buttons are drawn on Options only
        del looks[100][TILE_MODEL0 + k]
    return looks


def _mtyres():
    """MTyres opens on Tyres (MDrive's view 104); Options' buttons are drawn on Options only."""
    import make_mdrive as m
    looks = _tune("make_mtyres")
    looks[100] = {BG_MODEL0: BG_IMAGE0, m.M_VIEW: m.I_VIEW0 + 4, TILE_MODEL0: TILE_IMAGE0}
    return looks


# app -> its pages' looks {page: {model: picture}} ({} = what the screen file shows before any value)
APPS = {
    "MTemps": lambda: {100: {}}, "MShift": lambda: {100: {}},
    "MBoost": lambda: {100: {}}, "MLaunch": lambda: {100: {}},
    "MStrobe": lambda: {100: {}}, "Airplay": lambda: {100: {}},
    "MCodes": _mcodes, "MService": _mservice,
    "BM3": lambda: _tune("make_bm3"), "MGFlasher": lambda: _tune("make_mgflasher"),
    "MHybrid": lambda: _tune("make_mhybrid"), "SaveDiag": lambda: _tune("make_savediag"),
    "MxDrive": lambda: _tune("make_mxdrive"), "MDPF": lambda: _tune("make_mdpf"), "MDrive": _mdrive, "MTyres": _mtyres,
}


SMALL = {"MTemps", "MShift"}   # 16-colour stills, zip limit ZIP_MAX instead of png_small.LIMIT
ZIP_MAX = 1_000_000           # tests/test_plugin_xml.py; about 1 MiB or more is dropped


def looks(app):
    return APPS[app]()


@lru_cache(maxsize=2)
def _pack(pak):
    """(background, components, defaults, {picture: (ox, oy, cw, ch, word offset)}, {model: slot}, words, raw)."""
    import pack_index   # compressed pictures (2026-12-19): read the pack in the old, plain layout
    w = pack_index.plain(Path(pak).read_bytes())
    raw = struct.pack(f"<{len(w)}I", *w)
    assert w[1] in (1, 2), f"{pak}: not a screen file"
    background, ncomp, nmodels, nimages = w[2], w[3], w[4], w[5]
    at = 6
    comps = [w[at + 5 * i:at + 5 * i + 5] for i in range(ncomp)]
    at += 5 * ncomp
    defaults = {w[at + 2 * i]: w[at + 2 * i + 1] for i in range(nmodels)}
    at += 2 * nmodels
    pictures = {}
    for _ in range(nimages):
        pid, ox, oy, cw, ch = w[at:at + 5]
        at += 5
        pictures[pid] = (ox, oy, cw, ch, at)
        for _ in range(ch):
            spans = w[at]
            at += 1
            for _ in range(spans):
                at += 2 + w[at + 1]
    n = w[at] if w[1] == 2 else 0   # version 1 (MShift): no model table, and only its defaults are drawn here
    slots = {w[at + 1 + 2 * i]: w[at + 2 + 2 * i] for i in range(n)}
    return background, comps, defaults, pictures, slots, w, raw


def _picture(pak, pid):
    _, _, _, pictures, _, w, raw = _pack(pak)
    ox, oy, cw, ch, at = pictures[pid]
    if not cw or not ch:
        return None
    buf = bytearray(cw * ch * 4)
    for y in range(ch):
        spans = w[at]
        at += 1
        x = 0
        for _ in range(spans):
            x += w[at]
            count = w[at + 1]
            at += 2
            row = (y * cw + x) * 4
            buf[row:row + 4 * count] = raw[4 * at:4 * (at + count)]
            x += count
            at += count
    # the words are premultiplied 0xAARRGGBB, little-endian: B, G, R, A in memory
    return Image.frombuffer("RGBA", (cw, ch), bytes(buf), "raw", "BGRa", 0, 1)


def render(pak, look):
    """The screen as the full-screen program draws it from screen file `pak` with `look` ({model: picture}) set."""
    background, comps, defaults, pictures, slots, _, _ = _pack(str(pak))
    shown = dict(defaults)
    for model, pid in look.items():
        shown[slots[model]] = pid
    canvas = Image.new("RGBA", (W, H), ((background >> 16) & 255, (background >> 8) & 255, background & 255, 255))
    for slot, x, y, _, _ in comps:
        pid = shown.get(slot)
        if pid not in pictures:
            continue
        pic = _picture(str(pak), pid)
        if pic is None:
            continue
        sx, sy = x - (1 << 32) * (x >> 31) + pictures[pid][0], y - (1 << 32) * (y >> 31) + pictures[pid][1]
        box = (max(0, -sx), max(0, -sy), pic.width, pic.height)
        canvas.alpha_composite(pic.crop(box), (max(0, sx), max(0, sy)))
    return canvas


def still_png(pak, look, app=None):
    if app not in SMALL:
        return png_small.small_png(render(pak, look).convert("RGB"))
    im = render(pak, look).convert("RGB").quantize(colors=16, method=Image.Quantize.FASTOCTREE,
                                                    dither=Image.Dither.NONE)
    out = io.BytesIO()
    im.convert("RGBA").save(out, "PNG", optimize=True)   # the same 8-bit RGBA format as png_small
    return out.getvalue()


def still_ids(app):
    """{page: picture id} - page 100 (the first) keeps the plain picture's id, the others STILL_IMAGE0 + j."""
    pages = sorted(looks(app))
    return {page: plain_page.IMAGE_ID if j == 0 else STILL_IMAGE0 + j for j, page in enumerate(pages)}


def _point_page(text, page, model, image_id):
    """Page `page`'s plain image component shows `model` (= image_id); idempotent."""
    start = text.index(f'<hmiState id="{page}"')
    end = text.index("</hmiState>", start)
    state = re.sub(rf'(<image id="\d+" model=")(?:{plain_page.MODEL}|12[67]\d)(">)',   # 126, or a still model from an earlier run
                   rf"\g<1>{model}\2", text[start:end], count=1)
    text = text[:start] + state + text[end:]
    if f'<imageIdModel id="{model}"' not in text:
        m = re.search(rf'\n( *)<imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}" />', text)
        assert m, "no plain picture model to put the still model next to"
        text = text[:m.end()] + f'\n{m.group(1)}<imageIdModel id="{model}" imageId="{image_id}" />' + text[m.end():]
    return text


def _write_zip(zp, stills, app):
    """The zip with `stills` ({name: png}) put in (replacing pictures of the same name, other entries untouched)."""
    with zipfile.ZipFile(zp) as z:
        entries = [(info, z.read(info)) for info in z.infolist()]
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for info, data in entries:
            if info.filename not in stills:
                z.writestr(info, data)
        date = entries[0][0].date_time if entries else (2026, 12, 18, 0, 0, 0)
        for name, data in stills.items():
            z.writestr(zipfile.ZipInfo(name, date), data, zipfile.ZIP_DEFLATED)
    zp.write_bytes(out.getvalue())
    if app in SMALL:
        assert zp.stat().st_size < ZIP_MAX, f"{zp.name} is {zp.stat().st_size} bytes"
        return zp.stat().st_size
    return png_small.check_size(zp)


def build(app):
    pages, ids = looks(app), still_ids(app)
    first = min(pages)
    xml_path = plugin_xml(app)
    raw = xml_path.read_bytes()
    crlf = b"\r\n" in raw
    text = raw.decode("utf-8").replace("\r\n", "\n")
    for j, page in enumerate(sorted(pages)):
        if page != first:
            text = _point_page(text, page, STILL_MODEL0 + j, ids[page])
    xml_path.write_bytes((text.replace("\n", "\r\n") if crlf else text).encode("utf-8"))
    for zp, pak in targets(app):
        size = _write_zip(zp, {f"{ids[page]}.png": still_png(pak, look, app) for page, look in pages.items()}, app)
        print(f"{app}: {len(pages)} still(s) in {zp.relative_to(NATIVE)} ({size // 1024} KB)")


def main(argv):
    for app in argv or list(APPS):
        build(app)


if __name__ == "__main__":
    main(sys.argv[1:])
