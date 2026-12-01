"""Draw the MLaunch page (state 100) from plugin/MLaunch.xml and MLaunch_ALL_Images.zip at 1280x480 for sample
states, choosing images the way src/mlaunch.cpp does (right-aligned glyph rows, the status per state).

Usage: python tools/render_mlaunch_page.py <output folder>"""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image

NATIVE = Path(__file__).resolve().parents[1]
OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
app = ET.parse(next(p for p in (NATIVE / "tools" / "layouts" / "MLaunch.xml", NATIVE / "plugin" / "MLaunch.xml") if p.exists())).getroot().find("pluginApp")
images = zipfile.ZipFile(NATIVE / "plugin" / "MLaunch_ALL_Images.zip")
defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
page = next(s for s in app.find("hmiStates") if s.get("id") == "100")
GLYPHS = "0123456789. "


def row(models, first, width, base, text):
    text = text[-width:]
    pad = width - len(text)
    for i in range(width):
        models[first + i] = base + (11 if i < pad else GLYPHS.index(text[i - pad]))


def secs(ms):
    return f"{ms // 1000}.{ms % 1000 // 10:02d}" if ms else ""


def render(name, mode, status, elapsed_ms, speed, bar, history, best=False):
    models = dict(defaults)
    models[50] = 58200 + mode
    models[51] = 58270 + status
    models[54] = 58330 + 8 * mode + status
    models[53] = 58279 if best else 58278
    models[52] = 58280 + bar
    row(models, 60, 5, 58230 if best else 58210, secs(elapsed_ms) or "0.00")
    row(models, 70, 3, 58312, "" if speed is None else str(speed))
    for k, (first, ms) in enumerate(zip((75, 80, 85), history)):
        row(models, first, 5, 58250, secs(ms))
        models[55 + k] = 58324 if ms else 58325
    canvas = Image.new("RGBA", (1280, 480), (0, 0, 0, 255))
    for c in page.find("components"):
        p = {int(x.get("id")): int(x.get("value")) for x in c.iter("property") if x.get("value").lstrip("-").isdigit()}
        img = Image.open(io.BytesIO(images.read(f"{models[int(c.get('model'))]}.png"))).convert("RGBA")
        canvas.alpha_composite(img, (p.get(20, 0), p.get(21, 0)))
    canvas.convert("RGB").save(OUT / f"{name}.png")


render("mlaunch_1_new_best", 0, 4, 3840, 60, 31, (3910, 4020, 4150), best=True)
render("mlaunch_2_ready", 0, 1, 0, 0, 0, (3910, 4020, 4150))
render("mlaunch_3_running", 0, 2, 2170, 41, 21, (3910, 4020, 4150))
render("mlaunch_4_done_60_130", 1, 3, 11240, 130, 31, (11240, 10980, 0))
render("mlaunch_5_aborted_kmh", 2, 5, 1960, 37, 11, (4410, 0, 0))
render("mlaunch_6_no_data", 3, 6, 0, None, 0, (0, 0, 0))
print("ok")
