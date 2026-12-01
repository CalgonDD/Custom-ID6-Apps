"""Draw the MStrobe page from plugin/MStrobe.xml and MStrobe_ALL_Images.zip, as laid out on the 1280x480 screen.

Usage: python tools/render_mstrobe_page.py <native folder> <output folder>

Writes three pictures: the page at rest, the page while a pattern plays, and a labelled version."""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

native = Path(sys.argv[1])
out = Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
app = ET.parse(native / "plugin" / "MStrobe.xml").getroot().find("pluginApp")
images = zipfile.ZipFile(native / "plugin" / "MStrobe_ALL_Images.zip")
font_path = __import__("system_fonts").FONTS / "arial.ttf"
W, H = 1280, 480
BG = (11, 15, 20)

defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}


def img(image_id):
    return Image.open(io.BytesIO(images.read(f"{image_id}.png"))).convert("RGBA")


def props(component):
    p = {int(x.get("id")): x.get("value") for x in component.iter("property")}
    return int(p.get(20, 0)), int(p.get(21, 0)), int(p.get(9, 0)), int(p.get(10, 0))


page = next(s for s in app.find("hmiStates") if s.get("id") == "100")
components = list(page.find("components"))
options = [b.get("text") for b in page.iter("button") if b.get("text")]


def render(models, status, labelled=False):
    canvas = Image.new("RGBA", (W, H), BG + (255,))
    draw = ImageDraw.Draw(canvas)
    font = ImageFont.truetype(str(font_path), 28)
    small = ImageFont.truetype(str(font_path), 20)
    for c in components:
        x, y, w, h = props(c)
        if c.tag == "image":
            picture = img(models[int(c.get("model"))])
            if picture.size != (w, h) and picture.size != (1, 1):
                picture = picture.resize((w, h))
            canvas.alpha_composite(picture, (x, y))
        elif c.tag == "label" and status:
            draw.text((x, y + 4), status, font=font, fill=(240, 244, 251))
        elif c.tag == "button":
            pass   # the button's own picture is the image under it (models 60-64); imageModel 65 is blank
    if labelled:
        for c in components:
            x, y, w, h = props(c)
            colour = {"image": (255, 79, 26), "label": (80, 200, 255), "button": (120, 255, 120)}[c.tag]
            draw.rectangle([x, y, x + w - 1, y + h - 1], outline=colour, width=2)
            what = f"{c.tag} {c.get('id')}"
            if c.get("model"):
                what += f" / model {c.get('model')}"
            if c.get("action"):
                what += f" / action {c.get('action')}"
            ty = y + 2 if c.tag != "button" else y + h - 24
            if c.tag == "label":
                x = x + w - 16 - int(draw.textlength(what, font=small))
            draw.rectangle([x + 2, ty, x + 8 + draw.textlength(what, font=small), ty + 22], fill=(0, 0, 0))
            draw.text((x + 5, ty), what, font=small, fill=colour)
    return canvas


def with_options(canvas, title):
    """Add a strip under the page: the page title and the OPTION menu entries."""
    font = ImageFont.truetype(str(font_path), 24)
    full = Image.new("RGBA", (W, H + 70), (24, 30, 38, 255))
    full.alpha_composite(canvas, (0, 0))
    d = ImageDraw.Draw(full)
    d.text((16, H + 8), title, font=font, fill=(240, 244, 251))
    d.text((16, H + 38), "OPTION menu: " + ("  |  ".join(options) if options else "(none)"), font=font,
           fill=(140, 151, 166))
    return full.convert("RGB")


rest = render(defaults, "")
with_options(rest, "At rest (page just opened): what the layout shows before MStrobe writes anything").save(
    out / "mstrobe_1_at_rest.png")
def lit(layers, status, title, name):
    """Layer N (1-16) lit = model 69+N shows image 57600+N; the hint hides while a status line shows."""
    models = dict(defaults)
    for n in layers:
        models[69 + n] = 57600 + n
    models[66] = 57625
    with_options(render(models, status), title).save(out / name)


lit([1, 4], "Playing exterior light pattern  |  via MOST",
    "Police, first step: high beam LEFT + front indicator RIGHT", "mstrobe_2_playing.png")
lit([9], "Playing exterior light pattern  |  via MOST", "Rear wig-wag: brake light LEFT", "mstrobe_4_rear_wigwag.png")
lit([1, 2, 7], "Playing exterior light pattern", "Front pattern (both sides): high beam + fog",
    "mstrobe_5_front_pattern.png")
lit([3, 5, 11], "Playing exterior light pattern", "Hazard-style left side: front, mirror and rear indicator LEFT",
    "mstrobe_6_left_indicators.png")
lit([13], "Rear lamp test  |  5/6  Reversing light LEFT  |  via MOST", "Rear lamp test, step 5",
    "mstrobe_7_rear_test.png")
lit(range(1, 17), "Every layer lit (never happens in a pattern)", "All 16 layers on", "mstrobe_8_all_layers.png")
lit([1, 3, 5], "Playing exterior light pattern  |  via MOST", "Custom: Wig-wag + Side chase together (first moment)",
    "mstrobe_9_custom.png")
with_options(render(defaults, "", labelled=True),
             "Labelled: component id / model / action, as in plugin/MStrobe.xml").save(out / "mstrobe_3_labelled.png")
print("ok", sorted(p.name for p in out.glob("mstrobe_*.png")))
