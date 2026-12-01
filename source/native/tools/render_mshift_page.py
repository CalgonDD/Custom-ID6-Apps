"""Draw the MShift page (state 100) from plugin/MShift.xml and MShift_ALL_Images.zip at 1280x480 for sample RPM,
speed and target values, choosing images the way src/mshift.cpp does (bar, lights, flag with hysteresis,
digits, target label and tick, status strip).

Usage: python tools/render_mshift_page.py <output folder>"""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image

NATIVE = Path(__file__).resolve().parents[1]
OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
app = ET.parse(next(p for p in (NATIVE / "tools" / "layouts" / "MShift.xml", NATIVE / "plugin" / "MShift.xml") if p.exists())).getroot().find("pluginApp")
images = zipfile.ZipFile(NATIVE / "plugin" / "MShift_ALL_Images.zip")
defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
page = next(s for s in app.find("hmiStates") if s.get("id") == "100")
TARGETS = (5800, 6000, 6250, 6500, 6700)


def props(c):
    p = {int(x.get("id")): x.get("value") for x in c.iter("property")}
    return int(p.get(20, 0)), int(p.get(21, 0)), int(p.get(9, 0)), int(p.get(10, 0))


def digits(models, first, width, text, base, centre):
    offset = 0 if len(text) >= width else (width - len(text)) if centre == "right" else (width - len(text)) // 2 if centre else 0
    for i in range(width):
        c = text[i - offset] if offset <= i < offset + len(text) else " "
        models[first + i] = base + (11 if c == " " else 10 if c == "-" else int(c))


def render(rpm, mph, target_index, live=True):
    models = dict(defaults)
    target = TARGETS[target_index]
    shift = live and rpm >= target
    models[57] = 55915 if shift else 55914
    models[56], models[68] = 55880 + target_index, 55920 + target_index
    bars = min(32, (rpm + 125) // 250) if live and rpm > 0 else 0
    models[54] = 55800 + min(bars, 16)   # the tachometer's two halves (src/mshift.cpp)
    models[59] = 55833 + max(0, bars - 16)
    approach = rpm - (target - 2000)
    models[55] = 55866 + (13 if shift else approach * 12 // 2000 if live and approach > 0 else 0)
    shown = "--" if not live else str(min(9999, (rpm + 50) // 100 * 100))
    digits(models, 60, 4, shown, 55902 if shift else 55890, True)
    digits(models, 70, 3, str(mph) if live else "--", 55890, "right")
    models[69] = 55925 + target_index if live else 55930
    models[58] = 55951 + (min(45, round(mph * 45 / 160)) if live else 0)   # live speed scale, 0-160 mph
    canvas = Image.new("RGBA", (1280, 480), (8, 9, 11, 255))
    for c in page.find("components"):
        if c.tag != "image":
            continue
        x, y, w, h = props(c)
        picture = Image.open(io.BytesIO(images.read(f"{models[int(c.get('model'))]}.png"))).convert("RGBA")
        if picture.size not in ((w, h), (1, 1)):
            picture = picture.resize((w, h))
        canvas.alpha_composite(picture, (x, y))
    return canvas.convert("RGB")


render(6500, 82, 3).save(OUT / "mshift_1_shift_6500.png")
render(5200, 64, 3).save(OUT / "mshift_2_approaching.png")
render(2400, 38, 3).save(OUT / "mshift_3_cruise.png")
render(0, 0, 3, live=False).save(OUT / "mshift_4_no_data.png")
row = Image.new("RGB", (1280, 480 * 5 // 2), (0, 0, 0))
for i, rpm in enumerate(TARGETS):   # every target, just before and at its shift point
    small = render(rpm, 70 + i, i).resize((640, 240))
    row.paste(small, ((i % 2) * 640, (i // 2) * 240))
row.save(OUT / "mshift_5_all_targets.png")
print("ok")
