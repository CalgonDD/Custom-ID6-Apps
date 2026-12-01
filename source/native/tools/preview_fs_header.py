"""Design preview (2026-11-26, not built): the full-screen apps with the owner's M logo (stripes + M) and the rest of the name
after them ("Shift", "Temps", "Boost", "Launch") top left. Full-screen covers iDrive's own title bar, so the name is
not shown twice. MShift and MTemps have room above their content; MBoost and MLaunch start near the top edge, so
their content is scaled down evenly (about 6 %) under a 44 px band.

Usage: python tools/preview_fs_header.py <frames folder> <output folder>
  frames folder: mshift.png, mtemps.png, mboost.png, mlaunch.png (1280 x 480 renders of each page)"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from system_fonts import FONTS  # Arial installed on this computer (not shipped)
SS = 3
BAND = 44


def header(name, background):
    """The same header the full-screen packs get (tools/fs_header.py): the owner's M logo, then the name."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import fs_header
    return fs_header.header(name)


def with_header(frame, name, make_room):
    frame = frame.convert("RGBA")
    background = frame.getpixel((640, 2))
    out = Image.new("RGBA", (1280, 480), background)
    if make_room:   # content scaled evenly into 1280 x (480 - BAND), centred
        top = BAND
        scale = (480 - top) / 466.0
        content = frame.crop((0, 13, 1280, 479))
        content = content.resize((round(1280 * scale), 480 - top), Image.LANCZOS)
        out.alpha_composite(content, ((1280 - content.width) // 2, top))
    else:
        out.alpha_composite(frame)
    out.alpha_composite(header(name, background))
    return out.convert("RGB")


if __name__ == "__main__":
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])
    dst.mkdir(parents=True, exist_ok=True)
    for file, name, room in (("mshift", "Shift", False), ("mtemps", "Temps", False), ("mboost", "Boost", True),
                             ("mlaunch", "Launch", True)):
        with_header(Image.open(src / f"{file}.png"), name, room).save(dst / f"M{name}_fullscreen_header.png")
    print("ok")
