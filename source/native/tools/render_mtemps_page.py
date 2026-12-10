"""Draw the MTemps page (state 100) from plugin/MTemps.xml and MTemps_ALL_Images.zip at 1280x480 for sample
readings, choosing images the way src/mtemps.cpp does. The status label is drawn with Arial; the car uses its
own HMI font and size, so its placement is approximate.

Usage: python tools/render_mtemps_page.py <output folder>"""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[1]
OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
app = ET.parse(next(p for p in (NATIVE / "tools" / "layouts" / "MTemps.xml", NATIVE / "plugin" / "MTemps.xml") if p.exists())).getroot().find("pluginApp")
images = zipfile.ZipFile(NATIVE / "plugin" / "MTemps_ALL_Images.zip")
defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
page = next(s for s in app.find("hmiStates") if s.get("id") == "100")
TARGET, WARN = (85, 75, 40), (130, 110, 115)   # as src/mtemps.cpp


def step_for(i, c):   # as src/mtemps.cpp barStep()
    if c <= 0:
        return 0
    if c < TARGET[i]:
        return int(c * 14 / TARGET[i])
    if c < WARN[i]:
        return min(19, 15 + int((c - TARGET[i]) * 5 / (WARN[i] - TARGET[i])))
    return 20


def props(c):
    p = {int(x.get("id")): x.get("value") for x in c.iter("property")}
    return int(p.get(20, 0)), int(p.get(21, 0)), int(p.get(9, 0)), int(p.get(10, 0))


def render(name, temps, status, guide_rpm):
    models = dict(defaults)
    for i, c in enumerate(temps):
        if c is not None:
            # src/mtemps.cpp's four centred cells (2026-12-09): the digits and "°C"; odd counts half-shifted
            glyphs = [10 if ch == "-" else int(ch) for ch in str(round(c))[:3]] + [12]
            start, base = (4 - len(glyphs)) // 2, 58720 if len(glyphs) % 2 else 58700
            for k, m in enumerate((70 + 3 * i, 71 + 3 * i, 72 + 3 * i, 79 + 3 * i)):
                models[m] = base + (glyphs[k - start] if start <= k < start + len(glyphs) else 11)
            models[60 + i] = 58100 + step_for(i, c)
    models[54] = {0: 58160, 2500: 58161, 3500: 58162}[guide_rpm]
    canvas = Image.new("RGBA", (1280, 480), (0, 0, 0, 255))
    draw = ImageDraw.Draw(canvas)
    for c in page.find("components"):
        x, y, w, h = props(c)
        if c.tag == "image":
            img = Image.open(io.BytesIO(images.read(f"{models[int(c.get('model'))]}.png"))).convert("RGBA")
            canvas.alpha_composite(img, (x, y))
        elif c.tag == "label" and c.get("model") == "53" and status:
            f = ImageFont.truetype(str(__import__("system_fonts").FONTS / "arial.ttf"), 24)
            draw.text((x, y + h / 2), status, font=f, fill=(210, 214, 220), anchor="lm")
    canvas.convert("RGB").save(OUT / f"{name}.png")


render("mtemps_1_warming", (64, 72, 38), "ESTIMATED WARM-UP  3:40", 3500)
render("mtemps_2_cold", (12, 15, 8), "MEASURING WARM-UP TREND", 2500)
render("mtemps_3_warm", (96, 88, 62), "TEMPERATURE TARGETS REACHED", 0)
render("mtemps_4_hot", (134, 112, 90), "TEMPERATURE TARGETS REACHED", 0)
render("mtemps_5_no_data", (None, None, None), "WAITING FOR TEMPERATURE READINGS", 0)
print("ok")
