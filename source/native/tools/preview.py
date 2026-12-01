"""Static hover previews for the iDrive app list.

Without a preview model, iDrive renders an app's real page when the app is only
hovered in the list. That page then counts as "visible", so the app starts its
data worker and sends screen updates while iDrive is at its busiest (list
animation + preview), which is when the HMI freeze was hit. NBT-AAD avoids this
with a StatePreview model pointing at a separate page that holds one 549x484
picture; we do the same. The real page (and the live data) only starts once
the app is actually opened.

IDs used in every app (all free in MBoost, MShift and MHDLive):
  model 120 = raPreviewModel (StatePreview -> state 106)
  model 121 = imageIdModel holding the preview picture
  state 106 = preview page, appended LAST so existing state numbers do not move
  component 260 = the picture on that page
"""
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageDraw, ImageFont

PREVIEW_MODEL, PICTURE_MODEL, PREVIEW_STATE, PICTURE_COMPONENT = 120, 121, 106, 260
WIDTH, HEIGHT = 549, 484
BACKGROUND, TEXT, DIM, TRACK, ACCENT = "#0b0f14", "#f0f4fb", "#8c97a6", "#263342", "#ff4f1a"


def add(app, image_id, title):
    """Wire the preview into a <pluginApp> element. Call after all other states exist."""
    app.find("entryButton").set("previewModel", str(PREVIEW_MODEL))
    models = app.find("models")
    ET.SubElement(models, "raPreviewModel", id=str(PREVIEW_MODEL), modelType="StatePreview",
                  previewState=str(PREVIEW_STATE))
    ET.SubElement(models, "imageIdModel", id=str(PICTURE_MODEL), imageId=str(image_id))
    state = ET.SubElement(app.find("hmiStates"), "hmiState", id=str(PREVIEW_STATE), text=title)
    picture = ET.SubElement(ET.SubElement(state, "components"), "image",
                            id=str(PICTURE_COMPONENT), model=str(PICTURE_MODEL))
    properties = ET.SubElement(picture, "properties")
    for prop, value in ((3, "true"), (9, WIDTH), (10, HEIGHT), (20, 0), (21, 0)):
        ET.SubElement(properties, "property", id=str(prop), value=str(value))


CUSTOM = Path(__file__).resolve().parents[1] / "art" / "previews"
PRIVATE = Path(__file__).resolve().parents[1] / "private" / "art" / "previews"   # not published (MHDLive's logo)


def picture(app_name, make_default):
    """The owner's own preview (art/previews/<app_name>.png, any size: it is fitted
    to 549x484 on the dark background) if present, else make_default()."""
    import os
    path = PRIVATE / f"{app_name}.png"
    if not path.is_file() or os.environ.get("ID6_PUBLIC") == "1":
        path = CUSTOM / f"{app_name}.png"
    if not path.is_file():
        return make_default()
    own = Image.open(path).convert("RGBA")
    scale = min(WIDTH / own.width, HEIGHT / own.height)
    own = own.resize((max(1, round(own.width * scale)), max(1, round(own.height * scale))), Image.LANCZOS)
    image = Image.new("RGBA", (WIDTH, HEIGHT), BACKGROUND)
    image.paste(own, ((WIDTH - own.width) // 2, (HEIGHT - own.height) // 2), own)
    return image


def png(image):
    """PNG bytes for an images zip."""
    from io import BytesIO
    data = BytesIO()
    image.save(data, format="PNG", optimize=True)
    return data.getvalue()


def _font(size, bold=False):
    names = (["arialbd.ttf", "Arial Bold.ttf"] if bold else []) + ["arial.ttf", "Arial.ttf"]
    # Arial installed on this computer (not shipped with the project).
    for folder in ("C:/Windows/Fonts", "/System/Library/Fonts/Supplemental"):
        for name in names:
            path = Path(folder) / name
            if path.is_file():
                return ImageFont.truetype(str(path), size)
    return ImageFont.truetype("DejaVuSans.ttf", size)


def _canvas(title):
    image = Image.new("RGBA", (WIDTH, HEIGHT), BACKGROUND)
    draw = ImageDraw.Draw(image)
    draw.text((WIDTH // 2, 46), title, font=_font(40, True), anchor="mm", fill=TEXT)
    draw.text((WIDTH // 2, HEIGHT - 30), "Select to open", font=_font(22), anchor="mm", fill=DIM)
    return image, draw


def gauges(names):
    """MBoost: the eight gauges, empty."""
    image, draw = _canvas("MBoost")
    font = _font(20)
    for i, name in enumerate(names):
        x = 24 + (i // 4) * 262
        y = 96 + (i % 4) * 84
        draw.rounded_rectangle((x, y, x + 238, y + 10), radius=4, fill=TRACK)
        draw.text((x, y + 20), f"{name}   --", font=font, fill=TEXT)
    return image


def shift():
    """MShift: idle rev bar and empty readouts."""
    image, draw = _canvas("MShift")
    for i in range(13):
        x = 40 + i * 36
        draw.ellipse((x, 100, x + 22, 122), outline=TRACK, width=3)
    draw.rounded_rectangle((40, 160, 509, 200), radius=6, fill=TRACK)
    draw.text((WIDTH // 2, 280), "----", font=_font(96, True), anchor="mm", fill=TEXT)
    draw.text((WIDTH // 2, 350), "RPM", font=_font(26), anchor="mm", fill=DIM)
    draw.text((WIDTH // 2, 400), "-- mph", font=_font(30), anchor="mm", fill=DIM)
    return image


def mhdlive(strips):
    """MHDLive: the tile rows (images with no tile highlighted), scaled to fit."""
    image, draw = _canvas("MHDLive")
    top, bottom = strips  # top row image, bottom row image (PIL images)
    scale = min(1.0, (WIDTH - 40) / max(top.width, bottom.width))
    y = 90
    for row in (top, bottom):
        row = row.resize((int(row.width * scale), int(row.height * scale)), Image.LANCZOS)
        image.paste(row, ((WIDTH - row.width) // 2, y), row)
        y += row.height + 16
    return image
