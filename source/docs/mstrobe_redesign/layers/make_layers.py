"""Build MStrobe's 17 layer PNGs (1056 x 252) from the owner's front (9.jpg) and rear (8.jpg) drawings.

Coordinates below are in SOURCE pixels (2000 x 1116 drawings), measured on gridded crops. The drawings are
mirror-symmetric about x = 1000, so each right-hand lamp is the left one mirrored. Front view: the car's LEFT is
on the RIGHT of the picture. Rear view: the car's left is on the left.
"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

FRONT, REAR, OUT = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
OUT.mkdir(parents=True, exist_ok=True)
W, H, HALF = 1056, 252, 528
CROP = (300, 40, 1700, 1080)                    # the car's extent in both drawings
S = min(HALF / (CROP[2] - CROP[0]), H / (CROP[3] - CROP[1]))
OX = (HALF - (CROP[2] - CROP[0]) * S) / 2
OY = (H - (CROP[3] - CROP[1]) * S) / 2


def pt(view, x, y):
    base = 0 if view == "front" else HALF
    return (base + OX + (x - CROP[0]) * S, OY + (y - CROP[1]) * S)


def mirror(x):
    return 2000 - x


WHITE, AMBER, RED = (255, 255, 255), (255, 170, 20), (255, 40, 55)
GLOW_WHITE, GLOW_AMBER, GLOW_RED = (190, 230, 255), (255, 130, 0), (228, 0, 43)


def glow(layer, shapes, core, halo, width, blur):
    """shapes: list of ('line', [pts]) | ('ring', (cx, cy, r)) | ('dot', (cx, cy, r)) | ('box', (x0, y0, x1, y1))"""
    halo_img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    core_img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    for img, colour, wd in ((halo_img, halo + (255,), width * 2.2), (core_img, core + (255,), width)):
        d = ImageDraw.Draw(img)
        for kind, data in shapes:
            if kind == "line":
                d.line(data, fill=colour, width=max(1, round(wd)), joint="curve")
            elif kind == "ring":
                cx, cy, r = data
                d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=colour, width=max(1, round(wd)))
            elif kind == "dot":
                cx, cy, r = data
                rr = r * (1.6 if img is halo_img else 1.0)
                d.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), fill=colour)
            elif kind == "box":
                d.rounded_rectangle(data, radius=2, fill=colour)
    halo_img = halo_img.filter(ImageFilter.GaussianBlur(blur))
    soft = core_img.filter(ImageFilter.GaussianBlur(blur * 0.25))
    layer.alpha_composite(halo_img)
    layer.alpha_composite(halo_img)          # twice: a stronger halo
    layer.alpha_composite(soft)
    layer.alpha_composite(core_img)


# ---- lamp geometry, source pixels, car's RIGHT side of the front picture = picture-left -------------
F_OUTER = (532, 590, 37)      # outer headlight ring (picture-left = car's right)
F_INNER = (612, 595, 33)      # inner headlight ring
F_IND = [(452, 540), (540, 548), (630, 562)]          # headlight eyebrow strip
F_MIRROR = [(345, 372), (400, 375), (458, 380)]       # mirror lower edge
F_FOG = [(468, 822), (560, 830), (650, 840)]          # bar in the bumper intake
R_BRAKE = (512, 458, 570, 490)                        # rear: inner upper block of the lamp
R_TAIL_UP = [(462, 470), (462, 505), (655, 515)]      # the L-shaped light bar
R_TAIL_LO = [(452, 552), (650, 566)]                  # lower light bar
R_IND = [(470, 528), (560, 532), (640, 536)]          # middle strip
R_REV = (585, 498, 650, 514)                          # small inner block

S_PX = lambda r: r * S


def f(x, y): return pt("front", x, y)
def r(x, y): return pt("rear", x, y)


def ring(view, c, side):
    x, y, rad = c
    x = x if side == "pic_left" else mirror(x)
    cx, cy = pt(view, x, y)
    return ("ring", (cx, cy, rad * S))


def line(view, pts, side):
    return ("line", [pt(view, x if side == "pic_left" else mirror(x), y) for x, y in pts])


def box(view, b, side):
    x0, y0, x1, y1 = b
    if side != "pic_left":
        x0, x1 = mirror(x1), mirror(x0)
    a, c = pt(view, x0, y0), pt(view, x1, y1)
    return ("box", (a[0], a[1], c[0], c[1]))


# Front: car's left = picture right ("pic_right"); rear: car's left = picture left.
def dot_in(view, c, side):
    x, y, rad = c
    x = x if side == "pic_left" else mirror(x)
    cx, cy = pt(view, x, y)
    return ("dot", (cx, cy, rad * S * 0.55))


LAYERS = [
    (1, "01_front_highbeam_left.png", [dot_in("front", F_INNER, "pic_right")], WHITE, GLOW_WHITE, 2.0, 6),
    (2, "02_front_highbeam_right.png", [dot_in("front", F_INNER, "pic_left")], WHITE, GLOW_WHITE, 2.0, 6),
    (3, "03_front_indicator_left.png", [line("front", F_IND, "pic_right")], AMBER, GLOW_AMBER, 2.2, 5),
    (4, "04_front_indicator_right.png", [line("front", F_IND, "pic_left")], AMBER, GLOW_AMBER, 2.2, 5),
    (5, "05_mirror_indicator_left.png", [line("front", F_MIRROR, "pic_right")], AMBER, GLOW_AMBER, 2.0, 4),
    (6, "06_mirror_indicator_right.png", [line("front", F_MIRROR, "pic_left")], AMBER, GLOW_AMBER, 2.0, 4),
    (7, "07_front_fog_both.png", [line("front", F_FOG, "pic_left"), line("front", F_FOG, "pic_right")],
     WHITE, GLOW_WHITE, 2.0, 5),
    (8, "08_front_position_angel_eyes.png",
     [ring("front", c, s) for c in (F_OUTER, F_INNER) for s in ("pic_left", "pic_right")], WHITE, GLOW_WHITE, 1.6, 4),
    (9, "09_rear_brake_left.png", [box("rear", R_BRAKE, "pic_left")], RED, GLOW_RED, 2.0, 6),
    (10, "10_rear_brake_right.png", [box("rear", R_BRAKE, "pic_right")], RED, GLOW_RED, 2.0, 6),
    (11, "11_rear_indicator_left.png", [line("rear", R_IND, "pic_left")], AMBER, GLOW_AMBER, 2.2, 5),
    (12, "12_rear_indicator_right.png", [line("rear", R_IND, "pic_right")], AMBER, GLOW_AMBER, 2.2, 5),
    (13, "13_rear_reverse_left.png", [box("rear", R_REV, "pic_left")], WHITE, GLOW_WHITE, 2.0, 5),
    (14, "14_rear_reverse_right.png", [box("rear", R_REV, "pic_right")], WHITE, GLOW_WHITE, 2.0, 5),
    (15, "15_rear_tail_lights_both.png",
     [line("rear", p, s) for p in (R_TAIL_UP, R_TAIL_LO) for s in ("pic_left", "pic_right")], RED, GLOW_RED, 1.8, 5),
    (16, "16_rear_reverse_both.png", [box("rear", R_REV, "pic_left"), box("rear", R_REV, "pic_right")],
     WHITE, GLOW_WHITE, 2.0, 5),
]

# ---- base (17): both drawings, cropped to the car, on the drawings' own background colour --------------
front, rear = Image.open(FRONT).convert("RGB"), Image.open(REAR).convert("RGB")
bg = front.getpixel((20, 20))
base = Image.new("RGBA", (W, H), bg + (255,))
for img, x0 in ((front, 0), (rear, HALF)):
    car = img.crop(CROP)
    car = car.resize((round(car.width * S), round(car.height * S)), Image.LANCZOS)
    base.paste(car, (round(x0 + OX), round(OY)))
base.save(OUT / "17_base_car_all_off.png")

made = {}
for n, name, shapes, core, halo, width, blur in LAYERS:
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    glow(layer, shapes, core, halo, width, blur)
    layer.save(OUT / name)
    made[n] = layer

# ---- previews (not shipped) -------------------------------------------------------------------------------
def preview(ids, name):
    p = base.copy()
    for i in ids:
        p.alpha_composite(made[i])
    p.save(OUT.parent / name)

preview(range(1, 17), "preview_all_on.png")
preview([1, 3, 5, 9, 11, 13], "preview_left_only.png")
print("scale", round(S, 4), "offset", round(OX, 1), round(OY, 1), "bg", bg)
