"""The full-screen apps' header (owner approved 2026-11-26): the three M stripes stand for the "M", followed by the
rest of the app's name ("Shift", "Temps", "Boost", "Launch"), top left. Full-screen covers iDrive's own title bar,
so the name is shown once. Only in the full-screen picture pack (tools/make_screen_pack.py), never on the iDrive page.
Previews: Previews/Fullscreen_header_2026-11-26 (tools/preview_fs_header.py draws the same thing)."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from system_fonts import FONTS  # Arial installed on this computer (not shipped)
SS = 3
W, BAND = 1280, 44
IMAGE_ID = 55997          # free in every app's zip; the header is only ever in a pack
MODEL = 127               # a model no page uses: always shows IMAGE_ID (its pack default)


# The owner's M logo (sent 2026-11-26): three stripes and a white M, traced from the owner's picture
# (1680x756, logo box x 476-1424, y 261-596). Polygons in that picture's pixels.
_M_BOX = (476, 261, 1424, 596)
_M_SHAPES = (
    ((0, 102, 177), [(671, 261), (810, 261), (616, 596), (476, 596)]),
    ((0, 59, 120), [(810, 261), (950, 261), (755, 596), (616, 596)]),
    ((227, 38, 25), [(950, 261), (1089, 261), (894, 596), (755, 596)]),
    ((255, 255, 255), [(1089, 261), (1217, 261), (1217, 399), (1298, 261), (1424, 261), (1424, 596), (1306, 596),
                       (1306, 458), (1226, 596), (1114, 596), (1114, 458), (1034, 596), (894, 596)]),
)
LOGO_H, LOGO_X = 24, 18


def header(name):
    """The owner's M logo followed by the name ("Shift", ...), on a transparent W x BAND picture."""
    big = Image.new("RGBA", (W * SS, BAND * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    x0, y0, x1, y1 = _M_BOX
    k = LOGO_H / (y1 - y0)
    top = (BAND - LOGO_H) / 2
    for colour, pts in _M_SHAPES:
        d.polygon([((LOGO_X + (x - x0) * k) * SS, (top + (y - y0) * k) * SS) for x, y in pts], fill=colour + (255,))
    # Owner: the name's capitals exactly as tall as the logo, sitting on the same bottom line, close to the M.
    font = cap_font(LOGO_H * SS)
    text_x = LOGO_X + (x1 - x0) * k + TEXT_GAP
    d.text((text_x * SS, (top + LOGO_H) * SS), name, font=font, fill=(236, 240, 244, 255), anchor="ls")
    return big.resize((W, BAND), Image.LANCZOS)


TEXT_GAP = 5   # px between the M and the name


def cap_font(cap_px):
    """Arial Bold (owner, 2026-11-26) at the largest size whose capital H is no taller than cap_px (top of H to
    the baseline), so the bold name never stands taller than the logo."""
    path = str(FONTS / "arialbd.ttf")
    cap = lambda size: -ImageFont.truetype(path, size).getbbox("H", anchor="ls")[1]
    size = cap_px * 3 // 2
    while size > 1 and cap(size) > cap_px:
        size -= 1
    return ImageFont.truetype(path, size)


# MHD Tuning's logo is not published: it lives in native/private/ (owner 2026-11-30). Without it, or with
# ID6_PUBLIC=1 (the public pack in the repo), MHDLive gets the usual stripes + name header.
LOGOS = {"MHDLive": Path(__file__).resolve().parents[1] / "private" / "art" / "mhd_tuning_logo.png"}
PUBLIC_NAMES = {"MHDLive": "HDLive"}   # the name after the M stripes when the logo is not used


def has_logo(app):
    import os
    return app in LOGOS and LOGOS[app].is_file() and os.environ.get("ID6_PUBLIC") != "1"


def logo_header(app, height=40):
    """The owner's logo instead of the stripes + name (MHDLive: the MHD Tuning logo), top left in the same band.
    The logo file is on black; black becomes see-through (alpha = brightest channel), so it sits on any background."""
    src = Image.open(LOGOS[app]).convert("RGB")
    src = src.resize((round(src.width * height / src.height), height), Image.LANCZOS)
    px = []
    for r, g, b in src.getdata():
        a = max(r, g, b)
        px.append((0, 0, 0, 0) if a == 0 else (r * 255 // a, g * 255 // a, b * 255 // a, a))
    logo = Image.new("RGBA", src.size)
    logo.putdata(px)
    img = Image.new("RGBA", (W, BAND), (0, 0, 0, 0))
    img.alpha_composite(logo, (16, (BAND - height) // 2))
    return img


# Apps whose header is the name alone, without the M logo (owner 2026-11-30: "remove the M logo from just the
# Airplay App" in this version).
NAME_ONLY = {"Airplay"}


def name_header(name):
    """The name alone, in the same font, size and place the name has after the M logo in header()."""
    big = Image.new("RGBA", (W * SS, BAND * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    top = (BAND - LOGO_H) / 2
    d.text((LOGO_X * SS, (top + LOGO_H) * SS), name, font=cap_font(LOGO_H * SS), fill=(236, 240, 244, 255), anchor="ls")
    return big.resize((W, BAND), Image.LANCZOS)


def header_for(app, name):
    if app in ("BM3", "MGFlasher"):   # the tune apps: "Live Control" + the tune maker's logo as "works with"
        import tune_page
        return tune_page.header(app)
    if app in NAME_ONLY:
        return name_header(name)
    if has_logo(app):
        return logo_header(app)
    return header(name or PUBLIC_NAMES.get(app, app))


def pack_extra(name, app=None):
    """(model, x, y, w, h, image id, picture) for make_screen_pack.build(extras=...)."""
    return (MODEL, 0, 0, W, BAND, IMAGE_ID, header_for(app, name))
