"""Draw the MBoost gauge page (state 100) from plugin/MBoost.xml and MBoost_ALL_Images.zip at 1280x480, with
sample values, the way mboost.cpp picks images (Range colour zones, 16-step bars, 12-step dials, strips).

Usage: python tools/render_mboost_page.py <output folder>
Text is drawn with Arial; the car uses its own HMI font and size, so text placement is approximate."""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[1]
OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
app = ET.parse(next(p for p in (NATIVE / "tools" / "layouts" / "MBoost.xml", NATIVE / "plugin" / "MBoost.xml") if p.exists())).getroot().find("pluginApp")
images = zipfile.ZipFile(NATIVE / "plugin" / "MBoost_ALL_Images.zip")
from system_fonts import FONTS  # Arial installed on this computer (not shipped)
W, H, BG = 1280, 480, (8, 10, 12)
defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
page = next(s for s in app.find("hmiStates") if s.get("id") == "100")
components = list(page.find("components"))

BLUE, SILVER, ORANGE, RED, GRADIENT = 1, 3, 0, 7, 8
ZONES = {"OIL TEMP": (70, 125, 135), "COOLANT": (60, 108, 115), "TRANS TEMP": (40, 100, 115),
         "INTAKE AIR": (-100, 50, 65)}


def img(image_id):
    return Image.open(io.BytesIO(images.read(f"{image_id}.png"))).convert("RGBA")


def props(c):
    p = {int(x.get("id")): x.get("value") for x in c.iter("property")}
    return int(p.get(20, 0)), int(p.get(21, 0)), int(p.get(9, 0)), int(p.get(10, 0))


def zone_palette(caption, celsius, vertical):
    if caption not in ZONES:
        return GRADIENT if vertical else SILVER
    cold, warm, hot = ZONES[caption]
    return RED if celsius >= hot else ORANGE if celsius >= warm else BLUE if celsius < cold else SILVER


def render(gauges, dials=False, banner="OK - ALL SYSTEMS NORMAL", alert=False):
    """gauges: 9 tuples (caption, value text, fill 0..1, celsius or None, forced palette or None)."""
    models = dict(defaults)
    texts = {119: banner}
    for i, (caption, label, fill, celsius, forced) in enumerate(gauges):
        vertical = i == 8
        texts[370 + i], texts[300 + i] = caption, label
        if fill is None:
            continue
        palette = forced if forced is not None else zone_palette(caption, celsius if celsius is not None else 0,
                                                                 vertical)
        if dials:
            models[320 + i] = 58400
            dial_palette = SILVER if (vertical and palette == GRADIENT) else palette
            models[330 + i] = 58401 + dial_palette * 13 + round(fill * 12)
        else:
            step = round(fill * 16)
            base = 56100 if vertical else 55000
            models[320 + i] = base + (palette * 16 + step if step else 0)
    caption, label, fill, celsius, forced = gauges[8]
    if label != "--":
        texts[308], unit = label.split(" ")[0], (label.split(" ") + [""])[1]
    else:
        unit = "psi"
    units = ["psi", "bar", "kPa", "deg", "°C", "°F", "%", "V", "rpm", "km/h", "mph", "g/s", "L/h"]
    models[362] = 55450 + units.index(unit) if unit in units else 58400
    if dials:
        models[361] = 58400
    elif fill is not None and round(fill * 16):
        palette = forced if forced is not None else zone_palette(caption, celsius or 0, True)
        models[361] = 55300 + palette * 16 + round(fill * 16)
    models[68] = 58399 if alert else 55500
    canvas = Image.new("RGBA", (W, H), BG + (255,))
    draw = ImageDraw.Draw(canvas)
    for c in components:
        if c.tag != "image":
            continue
        x, y, w, h = props(c)
        picture = img(models[int(c.get("model"))])
        if picture.size not in ((w, h), (1, 1)):
            picture = picture.resize((w, h))
        canvas.alpha_composite(picture, (x, y))
    for c in components:
        if c.tag != "label":
            continue
        x, y, w, h = props(c)
        model = int(c.get("model"))
        text = texts.get(model)
        if not text:
            continue
        if 300 <= model < 309:
            size, bold, colour = 38, True, (240, 244, 248)
        elif model == 119:
            size, bold, colour = 22, False, (255, 236, 238) if alert else (176, 186, 198)
        else:
            size, bold, colour = 22, False, (150, 160, 172)
        font = ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)
        tx = x + (w - draw.textlength(text, font=font)) / 2 if model == 119 else x
        draw.text((tx, y + (h - size) / 2 - 2), text, font=font, fill=colour)
    return canvas.convert("RGB")


warm = [("OIL TEMP", "102 °C", (102 - 40) / 110, 102, None), ("COOLANT", "94 °C", 94 / 130, 94, None),
        ("TRANS TEMP", "88 °C", 88 / 150, 88, None), ("INTAKE AIR", "34 °C", (34 + 20) / 120, 34, None),
        ("OIL PRESS.", "61.0 psi", 4.2 / 8, None, None), ("RAIL PRESS.", "2611 psi", 180 / 250, None, None),
        ("TIMING", "12.5 deg", (12.5 + 20) / 70, None, None), ("AFR", "14.7", (14.7 - 9) / 10, None, None),
        ("BOOST", "22.5 psi", 22.5 / 35, None, None)]
cold = [("OIL TEMP", "38 °C", 0.0, 38, None), ("COOLANT", "41 °C", 41 / 130, 41, None),
        ("TRANS TEMP", "27 °C", 27 / 150, 27, None), ("INTAKE AIR", "12 °C", 32 / 120, 12, None),
        ("OIL PRESS.", "65.3 psi", 4.5 / 8, None, None), ("RAIL PRESS.", "754 psi", 52 / 250, None, None),
        ("TIMING", "6.0 deg", 26 / 70, None, None), ("AFR", "14.6", 5.6 / 10, None, None),
        ("BOOST", "0.0 psi", 0.0, None, None)]
hot = list(warm)
hot[1] = ("COOLANT", "117 °C", 117 / 130, 117, RED)
hot[0] = ("OIL TEMP", "128 °C", 88 / 110, 128, None)
none = [(g[0], "--", None, None, None) for g in warm]

render(warm).save(OUT / "mboost_A1_bars_range_warm.png")
# No dials: the Gauge style option is gone (owner, 2026-11-23), MBoost always shows the bars.
render(cold).save(OUT / "mboost_A3_bars_range_cold_start.png")
render(hot, banner="COOLANT HOT", alert=True).save(OUT / "mboost_A4_bars_coolant_alert.png")
render(none, banner="").save(OUT / "mboost_A5_no_data.png")
print("ok")
