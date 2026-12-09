"""PREVIEW ONLY: the installer's Install card with the proposed MStrobe car-picture dropdown (dark theme colours from
web/app.css). Shown open, so every choice is visible. Not the real installer."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

OUT = Path(sys.argv[1])
BG, CARD, BORDER, TEXT, MUTED, FAINT, ACCENT, INPUT, INPUT_B, HOVER = (
    "#15171c", "#1f222a", "#2a2e38", "#e7e9ee", "#9aa1ae", "#6b7280", "#5b8cff", "#15171c", "#30343f", "#262a33")
f = lambda s, b=False: ImageFont.truetype("C:/Windows/Fonts/segoeuib.ttf" if b else "C:/Windows/Fonts/segoeui.ttf", s)
im = Image.new("RGB", (760, 600), BG)
d = ImageDraw.Draw(im)
d.rounded_rectangle((20, 20, 740, 580), 10, fill=CARD, outline=BORDER)
d.text((44, 40), "Install", font=f(18, True), fill=TEXT)
d.text((44, 68), "Tick the apps to install.", font=f(13), fill=MUTED)


def check(x, y, label, on):
    d.rounded_rectangle((x, y, x + 16, y + 16), 3, fill=ACCENT if on else INPUT, outline=ACCENT if on else INPUT_B)
    if on:
        d.line([(x + 4, y + 8), (x + 7, y + 11), (x + 12, y + 5)], fill="#0b1020", width=2)
    d.text((x + 24, y - 2), label, font=f(13), fill=TEXT)


apps = ["MApps", "MBoost", "MCodes", "MHDLive", "MLaunch", "MService", "MShift", "MStrobe", "MTemps", "MTools"]
for i, a in enumerate(apps):
    check(44 + (i % 2) * 330, 100 + (i // 2) * 30, a, a in ("MStrobe", "MCodes"))
y = 100 + 5 * 30 + 14
d.line([(44, y), (716, y)], fill=BORDER)
y += 16
d.text((44, y), "MStrobe car picture", font=f(13, True), fill=TEXT)
d.text((44, y + 20), "The car MStrobe draws (also in M Apps). To change it later, install MStrobe again.",
       font=f(12), fill=MUTED)
y += 48
d.rounded_rectangle((44, y, 364, y + 32), 6, fill=INPUT, outline=ACCENT)
d.text((56, y + 6), "M240i (2 Series)  -  default", font=f(13), fill=TEXT)
d.polygon([(340, y + 13), (350, y + 13), (345, y + 19)], fill=MUTED)
cars = ["M240i (2 Series)  -  default", "M140i (1 Series)", "M3 Competition", "M4 Competition", "M5 Competition",
        "M6 Competition", "7 Series (750i)"]
y += 36
d.rounded_rectangle((44, y, 364, y + 8 + 28 * len(cars)), 6, fill="#1c1f26", outline=INPUT_B)
for i, c in enumerate(cars):
    yy = y + 4 + 28 * i
    if i == 0:
        d.rounded_rectangle((48, yy, 360, yy + 26), 4, fill=HOVER)
        d.line([(338, yy + 13), (342, yy + 17), (350, yy + 8)], fill=ACCENT, width=2)
    d.text((58, yy + 4), c, font=f(13), fill=TEXT)
OUT.mkdir(parents=True, exist_ok=True)
im.save(OUT / "Installer_car_dropdown.png")
