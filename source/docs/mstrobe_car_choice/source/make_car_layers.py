"""PREVIEW ONLY (MStrobe car choice, owner 2026-12-09). From one of the owner's front+rear drawings (1344 x 756),
build MStrobe's car picture (17 = all lamps off) and its 16 lamp layers at 1056 x 252, laid out like the M240i:
front view centred at x 262, rear view at x 790.

Lamp coordinates are SOURCE pixels, measured on gridded crops (grid_crop.py), for the picture-LEFT lamp of each
view only; the right one is mirrored about that view's own symmetry axis (found automatically). Front view: the
car's left is on the picture's right. Rear view: the car's left is on the picture's left.
Method and glow style: the same as the earlier M140i (1 Series) preview's layer script.

usage: make_car_layers.py <car name> <drawing> <out dir> <approved full-screen preview png>"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

NAME, SRC, OUT, PAGE = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4])
W, H = 1056, 252
FRONT_X, REAR_X = 262, 790          # where the M240i's front and rear views are centred
PANEL, BG_RGB = (23, 27, 30), (8, 9, 11)

WHITE, AMBER, RED = (255, 255, 255), (255, 170, 20), (255, 40, 55)
GLOW_WHITE, GLOW_AMBER, GLOW_RED = (190, 230, 255), (255, 130, 0), (228, 0, 43)

# ---- per-car lamp geometry (source px, picture-left lamp of each view) -----------------------------------
CARS = {
    "M4_Competition": dict(
        f_angel=[[(157, 405), (152, 413), (155, 425), (160, 429), (187, 429), (190, 423), (190, 410), (187, 405), (157, 405)],
                 [(197, 410), (192, 418), (195, 432), (202, 437), (222, 437), (233, 425), (247, 424), (248, 417),
                  (238, 412), (227, 410), (197, 410)]],
        f_high=(210, 423, 6),
        f_ind=[(135, 396), (170, 398), (217, 403), (250, 413)],
        f_mirror=[(102, 317), (127, 323), (153, 327)],
        f_fog=None,                   # the M4 Competition has no front fog lamps: layer 7 stays dark
        r_tail=[[(753, 357), (767, 345), (790, 342), (807, 346), (830, 360), (873, 363)],
                [(752, 387), (763, 393), (800, 396), (857, 395), (863, 390)]],
        r_brake=(758, 362, 802, 385),
        r_ind=[(822, 385), (853, 388)],
        r_rev=(815, 373, 857, 380),
    ),
    # f_angel items: a list of points (a light guide) or (cx, cy, r) (a round angel eye ring).
    # dim: source boxes (picture-left; mirrored too) where the drawing shows a lamp already lit: dimmed to line grey.
    "M3_Competition": dict(
        f_angel=[(175, 420, 15), (213, 423, 14)],
        f_high=(213, 423, 6),
        f_ind=[(137, 396), (173, 400), (217, 407), (250, 413)],
        f_mirror=[(102, 317), (127, 323), (153, 327)],
        f_fog=None,                   # no front fog lamps
        r_tail=[[(762, 358), (767, 358), (777, 367), (863, 370)], [(762, 380), (800, 382), (863, 377)]],
        r_brake=(765, 363, 800, 380),
        r_ind=[(800, 373), (863, 373)],
        r_rev=(830, 383, 857, 387),
    ),
    "M140i": dict(
        f_angel=[(173, 415, 13), (213, 416, 13)],
        f_high=(213, 416, 6),
        f_ind=[(133, 390), (173, 393), (217, 400), (250, 407)],
        f_mirror=[(103, 318), (130, 325), (157, 329)],
        f_fog=[(160, 490), (190, 488), (220, 490)],
        r_tail=[[(758, 342), (800, 348), (853, 355), (867, 360)], [(763, 380), (800, 383), (847, 378), (857, 375)]],
        r_brake=(760, 353, 800, 373),
        r_ind=[(810, 370), (853, 367)],
        r_rev=(813, 375, 847, 380),
    ),
    "M5_Competition": dict(
        f_angel=[[(142, 403), (147, 418), (152, 423), (180, 424)], [(181, 407), (188, 422), (217, 423), (240, 425)]],
        f_high=(205, 413, 6),
        f_ind=[(140, 392), (183, 397), (247, 405)],
        f_mirror=[(103, 317), (130, 323), (155, 328)],
        f_fog=None,                   # no front fog lamps
        r_tail=[[(772, 357), (775, 370), (787, 370), (873, 368)], [(767, 383), (817, 386), (877, 388)]],
        r_brake=(773, 360, 810, 370),
        r_ind=[(817, 377), (877, 380)],
        r_rev=(855, 392, 878, 396),
        dim=[(130, 393, 252, 432)],
    ),
    "M6_Competition": dict(
        f_angel=[(170, 415, 13), (205, 417, 13)],
        f_high=(205, 417, 6),
        f_ind=[(147, 393), (183, 397), (217, 403), (240, 417)],
        f_mirror=[(100, 317), (123, 323), (147, 327)],
        f_fog=None,                   # no front fog lamps
        r_tail=[[(762, 352), (777, 342), (790, 343), (803, 352), (877, 360)],
                [(753, 387), (800, 388), (863, 385), (877, 377)]],
        r_brake=(765, 363, 800, 380),
        r_ind=[(827, 361), (850, 361)],
        r_rev=(817, 370, 870, 375),
    ),
    "7_Series_750i": dict(
        f_angel=[[(94, 386), (92, 398), (99, 410), (107, 415), (135, 415), (140, 410)],
                 [(145, 392), (142, 405), (150, 419), (197, 420)]],
        f_high=(167, 401, 5),
        f_ind=[(90, 377), (115, 381), (152, 387), (200, 400)],
        f_mirror=[(60, 305), (82, 310), (102, 310)],
        f_fog=None,                   # no front fog lamps
        r_tail=[[(752, 330), (823, 333), (833, 342)], [(767, 344), (994, 345)],   # the light bar runs to the middle
                [(743, 380), (823, 381), (893, 378)]],
        r_brake=(752, 337, 800, 370),
        r_ind=[(800, 365), (890, 368)],
        r_rev=(840, 375, 870, 378),
        dim=[(85, 372, 205, 425)],
    ),
}
G = CARS[NAME]

src = Image.open(SRC).convert("RGB")
grey = src.convert("L")
bg = src.getpixel((8, 8))


def axis(lo, hi, x_from, x_to):
    """The view's mirror axis: the x where the drawing best matches its own mirror image."""
    px = grey.load()
    best = None
    for a in range(lo, hi):
        diff = n = 0
        for d in range(20, 240, 3):
            if a - d < x_from or a + d >= x_to:
                break
            for y in range(200, 600, 4):
                diff += abs(px[a - d, y] - px[a + d, y])
                n += 1
        score = diff / max(n, 1)
        if best is None or score < best[0]:
            best = (score, a)
    return best[1]


AX_F = axis(330, 410, 0, 672)
AX_R = axis(930, 1010, 672, 1344)
mask = grey.point(lambda v: 255 if v > 60 else 0)
_, Y0, _, Y1 = mask.getbbox()
S = (H - 2) / (Y1 - Y0)


def pt(x, y):
    """source -> output: each view keeps its own axis, placed at FRONT_X / REAR_X."""
    ax, cx = (AX_F, FRONT_X) if x < 672 else (AX_R, REAR_X)
    return (cx + (x - ax) * S, 1 + (y - Y0) * S)


def mir(x):
    ax = AX_F if x < 672 else AX_R
    return 2 * ax - x


def side(points, right):
    return [(mir(x), y) if right else (x, y) for x, y in points]


def glow(layer, shapes, core, halo, width, blur):
    halo_img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    core_img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    for img, colour, wd in ((halo_img, halo + (255,), width * 2.2), (core_img, core + (255,), width)):
        d = ImageDraw.Draw(img)
        for kind, data in shapes:
            if kind == "line":
                d.line([pt(*p) for p in data], fill=colour, width=max(1, round(wd)), joint="curve")
            elif kind == "ring":
                (cx, cy), r = pt(data[0], data[1]), data[2] * S
                d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=colour, width=max(1, round(wd)))
            elif kind == "dot":
                (cx, cy), r = pt(data[0], data[1]), data[2] * S * (1.6 if img is halo_img else 1.0)
                d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=colour)
            elif kind == "box":
                a, c = pt(data[0], data[1]), pt(data[2], data[3])
                d.rounded_rectangle((min(a[0], c[0]), a[1], max(a[0], c[0]), c[1]), radius=2, fill=colour)
    halo_img = halo_img.filter(ImageFilter.GaussianBlur(blur))
    layer.alpha_composite(halo_img)
    layer.alpha_composite(halo_img)
    layer.alpha_composite(core_img.filter(ImageFilter.GaussianBlur(blur * 0.25)))
    layer.alpha_composite(core_img)


def lines(sets, right):
    out = []
    for p in sets:
        if isinstance(p, tuple):   # (cx, cy, r): a ring
            out.append(("ring", (mir(p[0]) if right else p[0], p[1], p[2])))
        else:
            out.append(("line", side(p, right)))
    return out


def box(b, right):
    x0, y0, x1, y1 = b
    return ("box", (mir(x0), y0, mir(x1), y1) if right else b)


def dot(c, right):
    return ("dot", (mir(c[0]) if right else c[0], c[1], c[2]))


# Front: picture-right = car's LEFT. Rear: picture-left = car's left.
FL, FR, RL, RR = True, False, False, True
fog = lambda r: lines([G["f_fog"]], r) if G["f_fog"] else []
LAYERS = [
    (1, [dot(G["f_high"], FL)], WHITE, GLOW_WHITE, 2.0, 6),
    (2, [dot(G["f_high"], FR)], WHITE, GLOW_WHITE, 2.0, 6),
    (3, lines([G["f_ind"]], FL), AMBER, GLOW_AMBER, 2.2, 5),
    (4, lines([G["f_ind"]], FR), AMBER, GLOW_AMBER, 2.2, 5),
    (5, lines([G["f_mirror"]], FL), AMBER, GLOW_AMBER, 2.0, 4),
    (6, lines([G["f_mirror"]], FR), AMBER, GLOW_AMBER, 2.0, 4),
    (7, fog(FL) + fog(FR), WHITE, GLOW_WHITE, 2.0, 5),
    (8, lines(G["f_angel"], FL) + lines(G["f_angel"], FR), WHITE, GLOW_WHITE, 1.6, 4),
    (9, [box(G["r_brake"], RL)], RED, GLOW_RED, 2.0, 6),
    (10, [box(G["r_brake"], RR)], RED, GLOW_RED, 2.0, 6),
    (11, lines([G["r_ind"]], RL), AMBER, GLOW_AMBER, 2.2, 5),
    (12, lines([G["r_ind"]], RR), AMBER, GLOW_AMBER, 2.2, 5),
    (13, [box(G["r_rev"], RL)], WHITE, GLOW_WHITE, 2.0, 5),
    (14, [box(G["r_rev"], RR)], WHITE, GLOW_WHITE, 2.0, 5),
    (15, lines(G["r_tail"], RL) + lines(G["r_tail"], RR), RED, GLOW_RED, 1.8, 5),
    (16, [box(G["r_rev"], RL), box(G["r_rev"], RR)], WHITE, GLOW_WHITE, 2.0, 5),
]

# ---- 17: the car, all lamps off, on the M240i picture's panel grey ---------------------------------------
# Lamps the drawing shows already lit (M5, 750i daytime lights): brightness capped at the drawing's line grey.
LINE_MAX = 165
spx = src.load()
for bx0, by0, bx1, by1 in G.get("dim", []):
    for x0d, x1d in ((bx0, bx1), (mir(bx1), mir(bx0))):
        for y in range(by0, by1):
            for x in range(x0d, x1d):
                c = spx[x, y]
                m = max(c)
                if m > LINE_MAX:
                    spx[x, y] = tuple(round(v * LINE_MAX / m) for v in c)
base = Image.new("RGBA", (W, H), PANEL + (255,))
for x0, x1 in ((0, 672), (672, 1344)):
    view = src.crop((x0, Y0, x1, Y1))
    view = view.resize((round(view.width * S), round(view.height * S)), Image.LANCZOS)
    px = view.load()
    for y in range(view.height):
        for x in range(view.width):
            px[x, y] = tuple(min(255, max(p0, c - b + p0)) for c, b, p0 in zip(px[x, y], bg, PANEL))
    left = pt(x0 + 1, Y0)[0]
    base.paste(view, (round(left), 1))
OUT.mkdir(parents=True, exist_ok=True)
base.save(OUT / "17_base_car_all_off.png")
made = {}
for n, shapes, core, halo, width, blur in LAYERS:
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    if shapes:
        glow(layer, shapes, core, halo, width, blur)
    layer.save(OUT / f"{n:02d}.png")
    made[n] = layer

# ---- page previews, placed as tools/make_mstrobe_fullscreen.py does (scale 1.05, panel -> page black) -----
CAR_W, CAR_H = round(W * 1.05), round(H * 1.05)
CAR_X, CAR_Y = (1280 - CAR_W) // 2, 48
page = Image.open(PAGE).convert("RGBA")


def no_border(pic):
    off = tuple(b - a for a, b in zip(PANEL, BG_RGB))
    px = pic.load()
    for y in range(pic.size[1]):
        for x in range(pic.size[0]):
            r, g, b, a = px[x, y]
            if 19 <= r <= 27 and 23 <= g <= 31 and 25 <= b <= 34 and max(r, g, b) - min(r, g, b) <= 9:
                px[x, y] = BG_RGB + (a,)
            else:
                px[x, y] = (max(0, r + off[0]), max(0, g + off[1]), max(0, b + off[2]), a)
    return pic


def preview(ids, status, name):
    pic = base.copy()
    for i in ids:
        pic.alpha_composite(made[i])
    pic = no_border(pic.resize((CAR_W, CAR_H), Image.LANCZOS))
    p = page.copy()
    ImageDraw.Draw(p).rectangle((0, CAR_Y - 2, 1279, CAR_Y + CAR_H + 26), fill=BG_RGB + (255,))
    p.alpha_composite(pic, (CAR_X, CAR_Y))
    font = ImageFont.truetype("C:/Windows/Fonts/arial.ttf", 19)
    d = ImageDraw.Draw(p)
    d.text(((1280 - d.textlength(status, font=font)) / 2, CAR_Y + CAR_H + 4), status, font=font, fill=(140, 151, 166))
    p.convert("RGB").save(OUT.parent / name)


preview([], "Pattern: none  -  Park, 0 km/h", f"{NAME}_page_off.png")
preview(range(1, 17), "Every lamp lit (preview only)", f"{NAME}_page_all_on.png")
preview([1, 3, 5, 9, 11, 13], "Pattern: Front  -  Park, 0 km/h", f"{NAME}_page_left_side.png")
print(NAME, "axes", AX_F, AX_R, "scale", round(S, 3), "rows", Y0, Y1, "bg", bg)
