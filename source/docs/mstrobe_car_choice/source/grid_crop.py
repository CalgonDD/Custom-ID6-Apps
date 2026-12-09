"""Gridded, enlarged crop of a car drawing for measuring lamp positions (source pixels).
usage: grid_crop.py image out.png x0 y0 x1 y1 [zoom] [step]"""
import sys
from PIL import Image, ImageDraw, ImageFont

src, out = sys.argv[1], sys.argv[2]
x0, y0, x1, y1 = map(int, sys.argv[3:7])
zoom = float(sys.argv[7]) if len(sys.argv) > 7 else 3
step = int(sys.argv[8]) if len(sys.argv) > 8 else 10
im = Image.open(src).convert("RGB").crop((x0, y0, x1, y1))
im = im.resize((round(im.width * zoom), round(im.height * zoom)), Image.LANCZOS)
d = ImageDraw.Draw(im)
font = ImageFont.truetype("arial.ttf", 11)
for x in range((x0 // step + 1) * step, x1, step):
    X = (x - x0) * zoom
    major = x % (step * 5) == 0
    d.line([(X, 0), (X, im.height)], fill=(0, 140, 255) if major else (0, 70, 120), width=1)
    if major:
        d.text((X + 2, 2), str(x), font=font, fill=(0, 200, 255))
for y in range((y0 // step + 1) * step, y1, step):
    Y = (y - y0) * zoom
    major = y % (step * 5) == 0
    d.line([(0, Y), (im.width, Y)], fill=(255, 120, 0) if major else (110, 55, 0), width=1)
    if major:
        d.text((2, Y + 2), str(y), font=font, fill=(255, 170, 0))
im.save(out)
