"""Draw any app's page from plugin/<App>.xml and <App>_ALL_Images.zip with every model at its layout default,
labels as their fixed text (or the model number in grey). A quick layout view, not an exact render.

Usage: python tools/render_any_page.py <App> <state> <output.png>"""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[1]
name, state, out = sys.argv[1], sys.argv[2], Path(sys.argv[3])
app = ET.parse(NATIVE / "plugin" / f"{name}.xml").getroot().find("pluginApp")
images = zipfile.ZipFile(NATIVE / "plugin" / f"{name}_ALL_Images.zip")
have = set(images.namelist())
defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
page = next(s for s in app.find("hmiStates") if s.get("id") == state)
font = ImageFont.truetype(str(__import__("system_fonts").FONTS / "arial.ttf"), 22)


def props(c):
    p = {int(x.get("id")): x.get("value") for x in c.findall("properties/property")}
    return int(p.get(20, 0)), int(p.get(21, 0)), int(p.get(9, 0)), int(p.get(10, 0))


canvas = Image.new("RGBA", (1280, 480), (0, 0, 0, 255))
draw = ImageDraw.Draw(canvas)


def walk(parent, dx=0, dy=0):
    for c in parent.find("components") if parent.find("components") is not None else []:
        x, y, w, h = props(c)
        if c.tag == "image":
            key = f"{defaults.get(int(c.get('model', -1)), -1)}.png"
            if key in have:
                canvas.alpha_composite(Image.open(io.BytesIO(images.read(key))).convert("RGBA"), (x + dx, y + dy))
            else:
                draw.rectangle([x + dx, y + dy, x + dx + w, y + dy + h], outline=(80, 80, 80))
        elif c.tag in ("label", "button"):
            text = c.get("text") or f"[{c.tag} {c.get('model') or c.get('id')}]"
            draw.rectangle([x + dx, y + dy, x + dx + w, y + dy + h], outline=(40, 60, 40))
            draw.text((x + dx + 4, y + dy + h / 2), text, font=font, fill=(150, 150, 150), anchor="lm")
        else:
            draw.rectangle([x + dx, y + dy, x + dx + w, y + dy + h], outline=(90, 40, 40))
            draw.text((x + dx + 4, y + dy + 4), c.tag, font=font, fill=(120, 80, 80))


walk(page)
canvas.convert("RGB").save(out)
