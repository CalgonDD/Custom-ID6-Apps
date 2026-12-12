"""Preview only: each new car picture fitted into MStrobe's car area (1056 x 252, lamps off), next to the M240i."""
import io
import sys
import zipfile
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[3] / "native"   # source/native in this repository
CARS = NATIVE / "art" / "mstrobe_cars"   # the six owner drawings
OUT = Path(sys.argv[1])
W, H = 1056, 252
BG = (8, 9, 11)


def fit(path):
    im = Image.open(path).convert("RGB")
    grey = im.convert("L")
    # the line art: anything clearly brighter than the dark background
    mask = grey.point(lambda v: 255 if v > 60 else 0)
    box = mask.getbbox()
    pad = 6
    box = (max(0, box[0] - pad), max(0, box[1] - pad), min(im.width, box[2] + pad), min(im.height, box[3] + pad))
    car = im.crop(box)
    s = min(W / car.width, H / car.height)
    car = car.resize((round(car.width * s), round(car.height * s)), Image.LANCZOS)
    # the background grey becomes the page black; lines keep their brightness above it
    px = car.load()
    for y in range(car.height):
        for x in range(car.width):
            r, g, b = px[x, y]
            px[x, y] = tuple(max(c0, c - 14) for c, c0 in zip((r, g, b), BG))
    page = Image.new("RGB", (W, H), BG)
    page.paste(car, ((W - car.width) // 2, (H - car.height) // 2))
    return page, s


z = zipfile.ZipFile(NATIVE / "plugin" / "MStrobe_ALL_Images.zip")
m240 = Image.new("RGBA", (W, H), BG + (255,))
m240.alpha_composite(Image.open(io.BytesIO(z.read("57600.png"))).convert("RGBA"))
rows = [("M240i (current, default)", m240.convert("RGB"))]
for name in ["M140i", "M2_Competition", "M3_Competition", "M4_Competition", "M5_Competition", "M6_Competition", "7_Series_750i"]:
    page, s = fit(CARS / f"{name}.webp")
    rows.append((name.replace("_", " "), page))
    print(name, "scale", round(s, 3))
font = ImageFont.truetype("arial.ttf", 20)
sheet = Image.new("RGB", (W + 40, len(rows) * (H + 40) + 10), BG)
d = ImageDraw.Draw(sheet)
for i, (label, page) in enumerate(rows):
    y = 10 + i * (H + 40)
    d.text((20, y), label, font=font, fill=(160, 170, 180))
    sheet.paste(page, (20, y + 28))
OUT.mkdir(parents=True, exist_ok=True)
sheet.save(OUT / "MStrobe_cars_fitted_lamps_off.png")
