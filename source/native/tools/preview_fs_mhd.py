"""Design preview (2026-11-26, not built): full-screen MHDLive driven by the knob
(proven from their binaries): real iDrive buttons sit under the picture at the same places as the drawn tiles; each
button's selectAction tells us the knob moved the highlight onto it, its action means it was pushed.

All 9 controls on one page (today they are spread over 3 iDrive pages): Maps 1-4 on top, Exhaust OEM / Force Open /
Force Closed and Max Cooling On / Off below, the "last accepted by DME" line at the bottom. Top left: the owner's MHD Tuning logo (tools/art). Tiles are our existing
MHDLive art (tools/make_drive_apps.py strips, 192 px tiles) shown at 150 px. "Active" (orange frame + badge, from the
art) = what the DME has; the knob highlight = a blue ring around the tile.

Usage: python tools/preview_fs_mhd.py <out dir>"""
import io
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
from system_fonts import FONTS  # noqa: E402  Arial installed on this computer
FONT = str(FONTS / "arial.ttf")
W, H, BG = 1280, 480, (8, 9, 11)
TILE, SRC, SRC_STEP = 150, 192, 220          # shown size; art tile size and pitch inside the strips
GAP, GROUP_GAP = 20, 60
DIM, TEXT, RING = (140, 151, 166), (236, 240, 244), (96, 170, 236)
# The pictures before make_mhd_fullscreen.py shrinks the exhaust strips in the shipped zip.
ZIP = zipfile.ZipFile(NATIVE / "private" / "art" / "MHDLive_ALL_Images_full.zip")


def strip(image_id):
    return Image.open(io.BytesIO(ZIP.read(f"{image_id}.png"))).convert("RGBA")


def tile(image_id, slot):
    s = strip(image_id).crop((slot * SRC_STEP, 0, slot * SRC_STEP + SRC, SRC))
    return s.resize((TILE, TILE), Image.LANCZOS)


# (label, strip with none active, first "slot active" strip id) per control, in knob order.
MAPS = [("Map %d" % (i + 1), 56001, 56003, i) for i in range(4)]
EXHAUST = [(n, 56007, 56008, i) for i, n in enumerate(("Exhaust OEM", "Exhaust Force Open", "Exhaust Force Closed"))]
COOLING = [(n, 56012, 56013, i) for i, n in enumerate(("Max Cooling On", "Max Cooling Off"))]


def layout():
    """(control, x, y) for the 9 tiles, plus the section captions."""
    out, caps = [], []
    top = 4 * TILE + 3 * GAP
    x0, y1 = (W - top) // 2, 78
    caps.append(("MAPS", x0, y1 - 22))
    out += [(c, x0 + i * (TILE + GAP), y1) for i, c in enumerate(MAPS)]
    ex, co = 3 * TILE + 2 * GAP, 2 * TILE + GAP
    x0, y2 = (W - (ex + GROUP_GAP + co)) // 2, 78 + TILE + 36
    caps.append(("EXHAUST", x0, y2 - 22))
    out += [(c, x0 + i * (TILE + GAP), y2) for i, c in enumerate(EXHAUST)]
    x1 = x0 + ex + GROUP_GAP
    caps.append(("MAX COOLING", x1, y2 - 22))
    out += [(c, x1 + i * (TILE + GAP), y2) for i, c in enumerate(COOLING)]
    return out, caps


def frame(focus, active, status):
    """focus: knob index 0-8 (or None); active: {"map": i, "exhaust": i, "cooling": i}."""
    img = Image.new("RGBA", (W, H), BG + (255,))
    img.alpha_composite(fs_header.header_for("MHDLive", None), (0, 0))   # owner's MHD Tuning logo
    d = ImageDraw.Draw(img)
    small = ImageFont.truetype(FONT, 15)
    tiles, caps = layout()
    for text, x, y in caps:
        d.text((x + 2, y), text, font=small, fill=DIM)
    groups = (["map"] * 4) + (["exhaust"] * 3) + (["cooling"] * 2)
    for k, ((label, none_id, first_id, slot), x, y) in enumerate(tiles):
        on = active.get(groups[k]) == slot
        t = tile(first_id + slot if on else none_id, slot)
        if k == focus:   # knob highlight: blue ring with a soft glow, outside the tile
            glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
            ImageDraw.Draw(glow).rounded_rectangle((x - 9, y - 9, x + TILE + 8, y + TILE + 8), 16,
                                                  outline=RING + (200,), width=8)
            img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(6)))
        img.alpha_composite(t, (x, y))
        if k == focus:
            d.rounded_rectangle((x - 6, y - 6, x + TILE + 5, y + TILE + 5), 14, outline=RING + (255,), width=4)
    d.text((W // 2, 452), status, font=ImageFont.truetype(FONT, 22), fill=TEXT, anchor="mm")
    return img.convert("RGB")


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    act = {"map": 0, "exhaust": 0, "cooling": 1}
    frame(1, act, "Last accepted by DME: Map 1  |  Exhaust OEM  |  Max Cooling Off").save(out / "1_knob_on_map2.png")
    frame(5, act, "Last accepted by DME: Map 1  |  Exhaust OEM  |  Max Cooling Off").save(out / "2_knob_on_force_open.png")
    act2 = dict(act, exhaust=1)
    frame(5, act2, "Accepted by DME: Exhaust Force Open").save(out / "3_after_push.png")
    print("ok", out)
