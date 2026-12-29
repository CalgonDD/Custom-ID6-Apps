"""The My Vehicle hover picture of an app without M branding (2026-12-23: the plain word on carbon looked
boring and unprofessional), in a "Colour tile" style. Each app has its own colour: a glossy
rounded tile with a white line drawing of what the app does, a glow of that colour behind, the name under it.
No logo, nothing but shapes we draw here. Used by tools/make_nom_current.py. Fonts: Windows' Arial (the build PC's).

  python tools/nom_preview.py <folder>    writes every app's picture there, to look at"""
import colorsys
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import preview  # noqa: E402

W, H, S = preview.WIDTH, preview.HEIGHT, 3   # S: drawn this many times bigger, then shrunk (smooth edges)
F = "C:/Windows/Fonts/"
CLEAR = (0, 0, 0, 0)

# app: (name on the picture, sub line, icon, the tile's hue)
APPS = {
    "MTemps": ("TEMPS", "TEMPERATURES", "temps", 0.04), "MBoost": ("BOOST", "BOOST GAUGE", "boost", 0.10),
    "MLaunch": ("LAUNCH", "ACCELERATION TIMER", "launch", 0.38), "MCodes": ("CODES", "FAULT CODES", "codes", 0.13),
    "MService": ("SERVICE", "SERVICE HISTORY", "service", 0.55), "MStrobe": ("STROBE", "EXTERIOR LIGHTS", "strobe", 0.16),
    "MTools": ("TOOLS", "IDRIVE EXTRAS", "tools", 0.60), "MShift": ("SHIFT", "SHIFT LIGHTS", "shift", 0.02),
    "MHybrid": ("HYBRID", "HIGH-VOLTAGE BATTERY", "hybrid", 0.42), "SaveDiag": ("SAVE DIAGNOSTICS", "DIAGNOSTIC REPORT", "diag", 0.58),
    "BM3": ("BM3", "ENGINE TUNING", "chip_curve", 0.47), "MGFlasher": ("MG FLASHER", "ENGINE TUNING", "chip_bolt", 0.08),
    "MApps": ("APPS", "FIVE APPS, ONE PAGE", "apps", 0.52), "MDrive": ("DRIVE", "G-FORCE  DYNO  TYRES", "drive", 0.03),
    "MxDrive": ("XDRIVE", "REAR-WHEEL DRIVE MODE", "xdrive", 0.50), "MDPF": ("DPF", "PARTICULATE FILTER", "dpf", 0.09),
    "MTyres": ("TYRES", "PRESSURE  TEMPERATURE", "tyres", 0.33),
}


class Pen:
    """Line drawing in unit coordinates (-1..1, y down) on a square transparent layer; a = main colour, b = accent."""

    def __init__(self, n, a, b, lw=0.075):
        self.n, self.a, self.b, self.lw = n, a, b, lw
        self.im = Image.new("RGBA", (n, n), CLEAR)
        self.d = ImageDraw.Draw(self.im)

    def p(self, x, y):
        return (self.n / 2 + x * self.n * 0.45, self.n / 2 + y * self.n * 0.45)

    def u(self, v):
        return v * self.n * 0.45

    def line(self, pts, col=None, w=None, closed=False):
        col, w = col or self.a, max(1, round(self.u(w or self.lw)))
        px = [self.p(*q) for q in pts]
        if closed:
            px.append(px[0])
        self.d.line(px, fill=col, width=w, joint="curve")
        for x, y in px:   # round ends
            self.d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=col)

    def poly(self, pts, col=None):
        self.d.polygon([self.p(*q) for q in pts], fill=col or self.a)

    def circle(self, x, y, r, col=None, fill=False, w=None):
        cx, cy = self.p(x, y)
        r = self.u(r)
        col = col or self.a
        self.d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=col if fill else None,
                       outline=None if fill else col, width=max(1, round(self.u(w or self.lw))))

    def arc(self, x, y, r, a0, a1, col=None, w=None):
        cx, cy = self.p(x, y)
        r, w = self.u(r), max(1, round(self.u(w or self.lw)))
        self.d.arc([cx - r, cy - r, cx + r, cy + r], a0, a1, fill=col or self.a, width=w)
        for a in (a0, a1):   # round ends
            ex, ey = cx + (r - w / 2) * math.cos(math.radians(a)), cy + (r - w / 2) * math.sin(math.radians(a))
            self.d.ellipse([ex - w / 2, ey - w / 2, ex + w / 2, ey + w / 2], fill=col or self.a)

    def box(self, x0, y0, x1, y1, rad=0.1, col=None, fill=False, w=None):
        a, b = self.p(x0, y0), self.p(x1, y1)
        col = col or self.a
        self.d.rounded_rectangle([a[0], a[1], b[0], b[1]], self.u(rad), fill=col if fill else None,
                                 outline=None if fill else col, width=max(1, round(self.u(w or self.lw))))


def polar(r, deg, cx=0.0, cy=0.0):
    return (cx + r * math.cos(math.radians(deg)), cy + r * math.sin(math.radians(deg)))


# ---- the icons: what each app does, drawn from lines and circles ----
def i_boost(g):
    g.arc(0, 0.1, 0.85, 150, 390)
    for a in range(150, 391, 40):
        g.line([polar(0.62, a, 0, 0.1), polar(0.72, a, 0, 0.1)], w=0.05)
    g.arc(0, 0.1, 0.85, 310, 390, col=g.b, w=0.11)
    g.line([(0, 0.1), polar(0.58, 318, 0, 0.1)], col=g.b, w=0.09)
    g.circle(0, 0.1, 0.11, col=g.b, fill=True)


def i_temps(g):
    g.line([(-0.1, -0.75), (-0.1, 0.3)], w=0.34)
    g.circle(-0.1, 0.5, 0.34, fill=True)
    g.line([(-0.1, -0.75), (-0.1, 0.3)], col=CLEAR, w=0.19)
    g.circle(-0.1, 0.5, 0.25, col=CLEAR, fill=True)
    g.line([(-0.1, -0.2), (-0.1, 0.4)], col=g.b, w=0.11)
    g.circle(-0.1, 0.5, 0.18, col=g.b, fill=True)
    for y in (-0.6, -0.3, 0.0):
        g.line([(0.25, y), (0.5, y)], w=0.06)


def i_launch(g):
    g.circle(0.1, 0.12, 0.68)
    g.line([(0.1, -0.56), (0.1, -0.8)], w=0.1)
    g.line([(-0.08, -0.84), (0.28, -0.84)], w=0.1)
    g.line([(0.62, -0.5), (0.72, -0.6)], w=0.09)
    g.line([(0.1, 0.12), (0.4, -0.22)], col=g.b, w=0.09)
    g.circle(0.1, 0.12, 0.09, col=g.b, fill=True)
    for y, x in ((-0.15, -0.95), (0.12, -0.85), (0.39, -0.95)):   # speed lines
        g.line([(x, y), (x + 0.22, y)], col=g.b, w=0.06)


def i_track(g):   # a circuit, its start/finish line and the car on it
    pts = []
    for i in range(48):
        t = i * 2 * math.pi / 48
        r = 0.66 + 0.14 * math.sin(3 * t) + 0.06 * math.cos(5 * t)
        pts.append((r * math.cos(t), r * 0.8 * math.sin(t)))
    g.line(pts, closed=True, w=0.1)
    g.line([(0.62, -0.18), (0.98, -0.18)], col=g.b, w=0.1)
    g.circle(pts[30][0], pts[30][1], 0.12, col=g.b, fill=True)


def i_codes(g):
    g.line([(0, -0.72), (0.82, 0.62), (-0.82, 0.62)], closed=True, w=0.1)
    g.line([(0, -0.25), (0, 0.18)], col=g.b, w=0.13)
    g.circle(0, 0.41, 0.075, col=g.b, fill=True)


def i_service(g):
    g.line([(-0.55, 0.55), (0.28, -0.28)], w=0.24)
    g.circle(0.42, -0.42, 0.36, fill=True)
    g.poly([(0.36, -0.52), (0.56, -0.95), (0.95, -0.56), (0.52, -0.36)], col=CLEAR)   # the jaw
    g.circle(-0.55, 0.55, 0.07, col=CLEAR, fill=True)
    g.arc(-0.1, 0.1, 0.92, 100, 170, col=g.b, w=0.06)


def i_strobe(g):
    cx, cy = g.p(-0.1, 0)
    r = g.u(0.6)
    w = max(1, round(g.u(g.lw)))
    g.d.arc([cx - r, cy - r, cx + r, cy + r], 90, 270, fill=g.a, width=w)
    g.line([(-0.1, -0.56), (-0.1, 0.56)])
    for k, y in enumerate((-0.48, -0.16, 0.16, 0.48)):
        g.line([(0.1, y), (0.4, y * 1.15)], col=g.b, w=0.08)
        g.line([(0.58, y * 1.3), (0.9, y * 1.5)], col=g.b, w=0.08)


def i_tools(g):
    for y, x in ((-0.5, 0.3), (0.0, -0.35), (0.5, 0.1)):
        g.line([(-0.8, y), (0.8, y)], w=0.07)
        g.circle(x, y, 0.17, col=g.b, fill=True)


def i_shift(g):
    for k in range(5):
        x, y = polar(1.6, 244 + k * 13, 0, 1.0)
        if k < 4:
            g.circle(x, y, 0.14, col=g.b, fill=True)
        else:
            g.circle(x, y, 0.13, w=0.055)
    g.line([(-0.42, 0.3), (0, -0.08), (0.42, 0.3)], w=0.13)
    g.line([(-0.42, 0.72), (0, 0.34), (0.42, 0.72)], w=0.13)


def bolt(g, cx, cy, s, col):
    g.poly([(cx + 0.12 * s, cy - 0.5 * s), (cx - 0.3 * s, cy + 0.08 * s), (cx - 0.02 * s, cy + 0.08 * s),
            (cx - 0.12 * s, cy + 0.5 * s), (cx + 0.3 * s, cy - 0.08 * s), (cx + 0.02 * s, cy - 0.08 * s)], col=col)


def i_hybrid(g):
    g.box(-0.82, -0.42, 0.66, 0.42, rad=0.12)
    g.box(0.72, -0.17, 0.88, 0.17, rad=0.05, fill=True)
    bolt(g, -0.08, 0, 0.62, g.b)


def i_diag(g):
    g.line([(-0.55, -0.82), (0.2, -0.82), (0.55, -0.47), (0.55, 0.82), (-0.55, 0.82)], closed=True)
    g.line([(0.2, -0.82), (0.2, -0.47), (0.55, -0.47)], w=0.06)
    g.line([(-0.36, 0.1), (-0.18, 0.1), (-0.07, -0.2), (0.07, 0.38), (0.18, 0.1), (0.36, 0.1)], col=g.b, w=0.07)
    g.line([(-0.3, 0.58), (0.3, 0.58)], w=0.06)


def chip(g):
    g.box(-0.56, -0.56, 0.56, 0.56, rad=0.12)
    for t in (-0.3, 0.0, 0.3):
        for a, b in (((t, -0.6), (t, -0.84)), ((t, 0.6), (t, 0.84)), ((-0.6, t), (-0.84, t)), ((0.6, t), (0.84, t))):
            g.line([a, b], w=0.07)


def i_chip_curve(g):
    chip(g)
    g.line([(-0.34, 0.3), (-0.12, 0.22), (0.08, -0.02), (0.34, -0.32)], col=g.b, w=0.09)


def i_chip_bolt(g):
    chip(g)
    bolt(g, 0, 0, 0.72, g.b)


def i_apps(g):
    for k, (x, y) in enumerate(((-0.72, -0.72), (0.08, -0.72), (-0.72, 0.08), (0.08, 0.08))):
        if k == 1:
            g.box(x, y, x + 0.64, y + 0.64, rad=0.14, col=g.b, fill=True)
        else:
            g.box(x, y, x + 0.64, y + 0.64, rad=0.14)


def i_drive(g):
    g.circle(0, 0, 0.84)
    g.circle(0, 0, 0.44, w=0.045)
    for a in (0, 90, 180, 270):
        g.line([polar(0.56, a), polar(0.98, a)], w=0.05)
    g.line([(0, 0), (0.33, -0.27)], col=g.b, w=0.045)
    g.circle(0.33, -0.27, 0.15, col=g.b, fill=True)


def i_xdrive(g):
    g.line([(0, -0.55), (0, 0.55)], w=0.07)
    g.line([(-0.45, -0.55), (0.45, -0.55)], w=0.07)
    g.line([(-0.45, 0.55), (0.45, 0.55)], w=0.07)
    g.circle(0, 0, 0.14, fill=True)
    for x in (-0.72, 0.42):
        g.box(x, -0.86, x + 0.3, -0.24, rad=0.09)                      # front wheels: outline
        g.box(x, 0.24, x + 0.3, 0.86, rad=0.09, col=g.b, fill=True)    # rear wheels: driven


def i_dpf(g):
    g.box(-0.5, -0.42, 0.5, 0.42, rad=0.14)
    g.line([(-0.92, 0), (-0.54, 0)], w=0.16)
    g.line([(0.54, 0), (0.92, 0)], w=0.16)
    for x in (-0.05, 0.15, 0.35):
        g.line([(x, -0.26), (x, 0.26)], w=0.05)
    for x, y in ((-0.34, -0.2), (-0.25, 0.02), (-0.36, 0.2), (-0.2, -0.14), (-0.22, 0.2)):   # soot
        g.circle(x, y, 0.055, col=g.b, fill=True)


def i_tyres(g):
    g.circle(0, 0, 0.84)
    g.circle(0, 0, 0.4, w=0.045)
    for a in range(0, 360, 45):
        g.line([polar(0.6, a), polar(0.82, a)], w=0.05)
    g.circle(0, 0, 0.13, col=g.b, fill=True)


def icon(app, n, a, b, lw=0.075):
    g = Pen(n, a, b, lw)
    globals()["i_" + APPS[app][2]](g)
    return g.im


# ---- shared helpers ----
def font(file, size, variation=None):
    f = ImageFont.truetype(F + file, size)
    if variation:
        try:
            f.set_variation_by_name(variation)
        except Exception:
            pass
    return f


def fit(file, text, size, width, variation=None):
    f = font(file, size, variation)
    while f.getlength(text) > width:
        size -= 2
        f = font(file, size, variation)
    return f


def spaced(d, xy, text, f, fill, gap, anchor="m"):
    """Text with wider letter spacing; anchor m = centred on x, l = starts at x. y is the text's middle."""
    widths = [f.getlength(c) for c in text]
    total = sum(widths) + gap * (len(text) - 1)
    x = xy[0] - (total / 2 if anchor == "m" else 0)
    for c, w in zip(text, widths):
        d.text((x, xy[1]), c, font=f, fill=fill, anchor="lm")
        x += w + gap


def radial(size, inner, outer, centre, reach):
    """A soft round shade: inner colour at centre, outer from `reach` pixels out."""
    w, h = size
    small = Image.new("L", (w // 8, h // 8))
    px = small.load()
    for y in range(h // 8):
        for x in range(w // 8):
            k = min(1.0, math.hypot(x * 8 - centre[0], y * 8 - centre[1]) / reach)
            px[x, y] = int(255 * (1 - k) ** 1.6)
    mask = small.resize(size, Image.BICUBIC)
    return Image.composite(Image.new("RGB", size, inner), Image.new("RGB", size, outer), mask).convert("RGBA")



def picture(app):
    """The app's hover picture (RGB, preview.WIDTH x preview.HEIGHT)."""
    name, sub, _, hue = APPS[app]
    rgb = lambda l, s: tuple(int(c * 255) for c in colorsys.hls_to_rgb(hue, l, s))  # noqa: E731
    w, h = W * S, H * S
    im = radial((w, h), rgb(0.20, 0.75), (9, 10, 13), (w / 2, 200 * S), 400 * S)
    t = 216 * S
    x0, y0 = (w - t) // 2, 62 * S
    shadow = Image.new("RGBA", (w, h), CLEAR)
    ImageDraw.Draw(shadow).rounded_rectangle([x0, y0 + 14 * S, x0 + t, y0 + t + 14 * S], 48 * S, fill=(0, 0, 0, 190))
    im.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(16 * S)))
    grad = Image.new("RGBA", (t, t))
    gd = ImageDraw.Draw(grad)
    top, bot = rgb(0.60, 0.92), rgb(0.36, 0.88)
    for y in range(t):
        k = y / (t - 1)
        gd.line([(0, y), (t, y)], fill=tuple(int(a + (b - a) * k) for a, b in zip(top, bot)) + (255,))
    mask = Image.new("L", (t, t), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, t - 1, t - 1], 48 * S, fill=255)
    im.paste(grad, (x0, y0), mask)
    ImageDraw.Draw(im).rounded_rectangle([x0, y0, x0 + t - 1, y0 + t - 1], 48 * S, outline=rgb(0.74, 0.9) + (255,), width=2 * S)
    n = 164 * S
    dark = rgb(0.16, 0.7) + (255,)
    ic = icon(app, n, (255, 255, 255, 255), dark, lw=0.085)
    off = (x0 + (t - n) // 2, y0 + (t - n) // 2)
    sh = Image.new("RGBA", ic.size, (0, 0, 0, 0))
    sh.paste((0, 0, 0, 90), (0, 0), ic.getchannel("A"))
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(3 * S)), (off[0], off[1] + 4 * S))
    im.alpha_composite(ic, off)
    d = ImageDraw.Draw(im)
    d.text((w / 2, 352 * S), name, font=fit("arialbd.ttf", name, 76 * S, w - 60 * S), fill=(255, 255, 255), anchor="mm")
    d.rounded_rectangle([w / 2 - 34 * S, 402 * S, w / 2 + 34 * S, 407 * S], 3 * S, fill=rgb(0.58, 0.9))
    spaced(d, (w / 2, 440 * S), sub, font("arialbd.ttf", 18 * S), (176, 184, 198), 3 * S)
    return im.resize((W, H), Image.LANCZOS).convert("RGB")


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for name in APPS:
        picture(name).save(out / f"{name}.png")
