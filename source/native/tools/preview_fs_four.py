"""Design previews (2026-11-27, not built): full-screen MCodes, MTools and MStrobe in the approved full-screen
style (fs_header's M-stripe header, black page, rounded tiles, blue knob ring, orange "Active" / "On" badges, the
knob moves the ring and a push does what the tile says, as MHDLive full-screen).

Usage: python tools/preview_fs_four.py <out dir>"""
import io
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import exhaust_art  # noqa: E402
import fs_header  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
from system_fonts import FONTS  # Arial installed on this computer (not shipped)
W, H, BG = 1280, 480, (8, 9, 11)
DIM, TEXT, RING, ORANGE = (140, 151, 166), (236, 240, 244), (96, 170, 236), (236, 84, 32)
TILE_TOP, TILE_BOT = (36, 40, 48), (22, 24, 30)
OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)


def font(size, bold=False):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


def page(name):
    im = Image.new("RGBA", (W, H), BG + (255,))
    im.alpha_composite(fs_header.header(name), (0, 0))
    return im


def tile(im, box, title, sub=None, active=None, ring=False, title_size=26):
    x0, y0, x1, y1 = box
    t = Image.new("RGBA", (x1 - x0, y1 - y0), (0, 0, 0, 0))
    g = Image.new("RGBA", t.size)
    gd = ImageDraw.Draw(g)
    for y in range(t.size[1]):   # gentle top-to-bottom shade
        k = y / max(1, t.size[1] - 1)
        gd.line([(0, y), (t.size[0], y)], fill=tuple(int(a + (b - a) * k) for a, b in zip(TILE_TOP, TILE_BOT)) + (255,))
    mask = Image.new("L", t.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, t.size[0] - 1, t.size[1] - 1], 12, fill=255)
    t.paste(g, (0, 0), mask)
    im.alpha_composite(t, (x0, y0))
    d = ImageDraw.Draw(im)
    if active:
        d.rounded_rectangle(box, 12, outline=ORANGE, width=2)
    cy = (y0 + y1) / 2 - (14 if sub or active else 0)
    lines = title.split("\n")
    for i, line in enumerate(lines):
        d.text(((x0 + x1) / 2, cy + (i - (len(lines) - 1) / 2) * (title_size + 4)), line, font=font(title_size, True),
               fill=TEXT, anchor="mm")
    if sub:
        d.text(((x0 + x1) / 2, cy + 22 + (len(lines) - 1) * 15), sub, font=font(18), fill=DIM, anchor="mt")
    if active:
        bw = 70
        bx, by = (x0 + x1) / 2 - bw / 2, y1 - 34
        d.rounded_rectangle([bx, by, bx + bw, by + 20], 10, fill=ORANGE)
        d.text(((x0 + x1) / 2, by + 10), active, font=font(13, True), fill=(255, 255, 255), anchor="mm")
    if ring:
        glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        ImageDraw.Draw(glow).rounded_rectangle([x0 - 4, y0 - 4, x1 + 4, y1 + 4], 15, outline=RING + (160,), width=6)
        im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(4)))
        ImageDraw.Draw(im).rounded_rectangle([x0 - 4, y0 - 4, x1 + 4, y1 + 4], 15, outline=RING, width=4)


def label(im, xy, text, size=18, colour=DIM, bold=False, anchor="la"):
    ImageDraw.Draw(im).text(xy, text, font=font(size, bold), fill=colour, anchor=anchor)


def section(im, x, y, text):
    label(im, (x, y), text.upper(), 17, DIM)


def save(im, name):
    im.convert("RGB").save(OUT / name)
    print(OUT / name)


# ---------------------------------------------------------------------------------------------------- MCodes
def mcodes():
    im = page("Codes")
    w, gap = 330, 30
    x = (W - 3 * w - 2 * gap) // 2
    for i, (t, s) in enumerate([("Engine\nFault Codes", "3 codes  |  read 16:20"),
                                ("Battery &\nservice", "12.64 V"), ("Exhaust\nflap", "Disabled (car)")]):
        tile(im, (x + i * (w + gap), 120, x + i * (w + gap) + w, 340), t, s, ring=i == 0, title_size=30)
    label(im, (W // 2, 420), "Turn the knob to choose, push to open", 18, DIM, anchor="mm")
    save(im, "MCodes_1_menu.png")

    im = page("Codes")
    label(im, (W - 24, 22), "ENGINE FAULT CODES", 18, DIM, anchor="rm")
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([40, 56, W - 40, 92], 8, fill=(26, 30, 38))
    label(im, (56, 74), "3 fault codes in the DME  -  read today 16:20", 19, TEXT, anchor="lm")
    label(im, (W - 56, 74), "Page 1 of 1", 17, DIM, anchor="rm")
    rows = [("120308", "Stored", "DME: Intake VANOS, position control - too slow", "45,210 km"),
            ("130A18", "Present", "DME: Charge-air pressure - deviation below target", "45,388 km"),
            ("1B2004", "Stored", "DME: Oil level sensor - signal implausible", "44,902 km")]
    y = 104
    for i in range(6):
        d.rounded_rectangle([40, y, W - 40, y + 40], 6, fill=(20, 23, 29) if i % 2 == 0 else (16, 18, 23))
        if i < len(rows):
            code, state, desc, km = rows[i]
            d.rectangle([40, y + 6, 43, y + 34], fill=ORANGE if state == "Present" else (96, 170, 236))
            label(im, (60, y + 20), code, 20, TEXT, True, "lm")
            label(im, (160, y + 20), state, 17, ORANGE if state == "Present" else DIM, anchor="lm")
            label(im, (260, y + 20), desc, 19, TEXT, anchor="lm")
            label(im, (W - 56, y + 20), km, 17, DIM, anchor="rm")
        y += 44
    bw, bg = 270, 24
    x = (W - 4 * bw - 3 * bg) // 2
    for i, t in enumerate(["Read fault codes", "Clear fault codes...", "Previous page", "Next page"]):
        tile(im, (x + i * (bw + bg), 380, x + i * (bw + bg) + bw, 448), t, ring=i == 0, title_size=21)
    save(im, "MCodes_2_fault_codes.png")

    im = page("Codes")
    label(im, (W - 24, 22), "BATTERY & SERVICE", 18, DIM, anchor="rm")
    tile(im, (240, 80, 640, 330), "")
    label(im, (440, 120), "BATTERY VOLTAGE", 18, DIM, anchor="mm")
    label(im, (440, 210), "12.64", 96, TEXT, True, "mm")
    label(im, (440, 290), "volts", 20, DIM, anchor="mm")
    tile(im, (680, 80, 1040, 330), "Service intervals", "coming soon", title_size=26)
    tile(im, (490, 370, 790, 440), "Read again", ring=True, title_size=22)
    save(im, "MCodes_3_battery.png")

    im = page("Codes")
    label(im, (W - 24, 22), "EXHAUST FLAP", 18, DIM, anchor="rm")
    w, gap = 230, 40
    x = (W - 3 * w - 2 * gap) // 2
    for i, (st, t) in enumerate([("auto", "Disabled\n(car decides)"), ("open", "Force Open"), ("closed", "Force Closed")]):
        x0 = x + i * (w + gap)
        im.alpha_composite(exhaust_art.tile(st, t, i == 0, w, w), (x0, 80))
        if i == 1:   # the knob ring
            glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
            ImageDraw.Draw(glow).rounded_rectangle([x0 - 4, 76, x0 + w + 4, 84 + w], 15, outline=RING + (160,), width=6)
            im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(4)))
            ImageDraw.Draw(im).rounded_rectangle([x0 - 4, 76, x0 + w + 4, 84 + w], 15, outline=RING, width=4)
    label(im, (W // 2, 360), "Flap: the car's own control (DME)", 21, TEXT, anchor="mm")
    label(im, (W // 2, 395), "Forced positions hold while MCodes keeps the request on", 18, DIM, anchor="mm")
    save(im, "MCodes_4_exhaust_flap.png")


# ---------------------------------------------------------------------------------------------------- MTools
def mtools():
    im = page("Tools")
    section(im, 70, 62, "Screen effects")
    w, gap = 270, 24
    for i, (t, on) in enumerate([("Snow", False), ("Rain", True), ("Meteor\nshower", False)]):
        tile(im, (70 + i * (w + gap), 90, 70 + i * (w + gap) + w, 250), t, None if on else "Off",
             active="On" if on else None, ring=i == 2, title_size=30)
    section(im, 70, 282, "Car")
    for i, (t, s) in enumerate([("Car picture", "install from USB / restore"), ("Restart iDrive", "asks first")]):
        tile(im, (70 + i * (w + gap), 310, 70 + i * (w + gap) + w, 430), t, s, title_size=26)
    label(im, (950, 370), "One effect at a time:\nchoosing one switches\nthe other off.", 18, DIM)
    # the rain itself, as it would fall over the page
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    save(im, "MTools_1_main.png")

    im = page("Tools")
    label(im, (W - 24, 22), "CAR PICTURE", 18, DIM, anchor="rm")
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([70, 70, W - 70, 150], 10, fill=(26, 30, 38))
    label(im, (100, 96), "Put mtools-picture.png (378 x 243 pixels, transparent PNG) in the root of a USB stick,", 19, TEXT)
    label(im, (100, 122), "then choose Install.", 19, TEXT)
    w, gap = 340, 30
    x = (W - 3 * w - 2 * gap) // 2
    for i, (t, s) in enumerate([("Install picture\nfrom USB", None), ("Restore factory\npicture", None),
                                ("Restart iDrive", "shows the new picture")]):
        tile(im, (x + i * (w + gap), 200, x + i * (w + gap) + w, 380), t, s, ring=i == 0, title_size=26)
    save(im, "MTools_2_car_picture.png")

    im = page("Tools")
    label(im, (W - 24, 22), "RESTART IDRIVE", 18, DIM, anchor="rm")
    label(im, (W // 2, 150), "Restart iDrive now?", 34, TEXT, True, "mm")
    label(im, (W // 2, 200), "Navigation, phone and music stop until it is back.", 21, DIM, anchor="mm")
    tile(im, (330, 260, 620, 360), "Yes, restart now", ring=False, title_size=24)
    tile(im, (660, 260, 950, 360), "Back", ring=True, title_size=24)
    save(im, "MTools_3_restart.png")


# ---------------------------------------------------------------------------------------------------- MStrobe
def rendered(app):
    tmp = Path(tempfile.mkdtemp()) / f"{app}.png"
    subprocess.run([sys.executable, "-B", str(Path(__file__).resolve().parent / "render_any_page.py"), app, "100",
                    str(tmp)], check=True, capture_output=True)
    return Image.open(tmp).convert("RGBA")


def mstrobe():
    src = rendered("MStrobe")
    cars = src.crop((54, 14, 1106, 262))
    # Owner 2026-11-27: no grey border round the cars. The car picture is line art on a flat (23, 27, 30) panel:
    # shifting every pixel by (page black - panel) makes the panel the page's own black and keeps the lines.
    # The rear car sits on its own slightly different grey patch ((23, 27, 28) vs (23, 27, 30)): every near-panel
    # grey becomes exactly the page black, so neither patch shows; the lines are shifted by the same amount.
    off = tuple(b - a for a, b in zip((23, 27, 30), BG))
    px = cars.load()
    for y in range(cars.size[1]):
        for x in range(cars.size[0]):
            r, g, bl, al = px[x, y]
            if 19 <= r <= 27 and 23 <= g <= 31 and 25 <= bl <= 34 and max(r, g, bl) - min(r, g, bl) <= 9:
                px[x, y] = BG + (al,)
            else:
                px[x, y] = (max(0, r + off[0]), max(0, g + off[1]), max(0, bl + off[2]), al)
    im = page("Strobe")
    k = 1.05
    cw, ch = int(cars.size[0] * k), int(cars.size[1] * k)
    im.alpha_composite(cars.resize((cw, ch), Image.LANCZOS), ((W - cw) // 2, 48))
    label(im, (W // 2, 48 + ch + 18), "Pattern: none  -  Park, 0 km/h", 19, DIM, anchor="mm")
    w, gap = 210, 20
    x = (W - 5 * w - 4 * gap) // 2
    for i, t in enumerate(["Front", "Rear", "UK covert", "Custom", "Stop"]):
        tile(im, (x + i * (w + gap), 360, x + i * (w + gap) + w, 448), t.upper(), ring=i == 0, title_size=24)
    save(im, "MStrobe_fullscreen.png")


mcodes()
mtools()
mstrobe()
