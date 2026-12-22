"""2D exhaust-valve pictures for the MCodes exhaust-flap tiles (design preview 2026-11-27, owner: "a 2D exhaust image
or exhaust valve, with the active and non active like we have for MHD").

A chrome tailpipe seen end-on with its butterfly valve inside:
  auto   - the plate half turned (the car decides), a small "A" badge
  open   - the plate edge-on, gas flowing out (warm streaks)
  closed - the plate face-on, sealing the pipe
  revs   - half turned, a small rev-counter badge (opens with the revs)
tile(state, title, active) draws the whole tile: dark polygon background like the MHD tiles, the valve, the title
and, when active, the orange frame and "Active" badge."""
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

from system_fonts import FONTS  # Arial installed on this computer (not shipped)
SS = 3
ORANGE = (236, 84, 32)


def _font(size, bold=True):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


def _background(w, h, active):
    """Dark faceted background in the MHD tiles' colours (deep purple-grey, warm on the left when active)."""
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        k = y / (h - 1)
        d.line([(0, y), (w, y)], fill=(int(46 - 20 * k), int(38 - 16 * k), int(52 - 18 * k), 255))
    facets = [((0, 0), (w * 0.45, 0), (0, h * 0.55)), ((w * 0.45, 0), (w, 0), (w, h * 0.35)),
              ((0, h * 0.55), (w * 0.3, h), (0, h)), ((w, h * 0.35), (w, h), (w * 0.6, h))]
    tints = [(120, 50, 40, 70 if active else 40), (90, 70, 110, 45), (60, 40, 70, 50), (110, 60, 50, 40 if active else 25)]
    ov = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    od = ImageDraw.Draw(ov)
    for pts, c in zip(facets, tints):
        od.polygon(pts, fill=c)
    return Image.alpha_composite(im, ov)


def valve(state, size):
    """The tailpipe end-on with the valve, on a transparent size x size picture."""
    S = size * SS
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c = S / 2
    R = S * 0.42                                    # outer chrome ring
    r = S * 0.33                                    # inside of the pipe
    for i in range(40):                             # chrome: light top-left to dark bottom-right
        k = i / 39
        rr = R - (R - r) * k
        shade = int(230 - 120 * abs(math.sin(k * math.pi)))
        d.ellipse([c - rr, c - rr, c + rr, c + rr], fill=(shade, shade, min(255, shade + 8), 255))
    hl = Image.new("RGBA", (S, S), (0, 0, 0, 0))     # a bright arc on the chrome
    ImageDraw.Draw(hl).arc([c - R * 0.93, c - R * 0.93, c + R * 0.93, c + R * 0.93], 200, 290,
                           fill=(255, 255, 255, 200), width=int(S * 0.025))
    im.alpha_composite(hl.filter(ImageFilter.GaussianBlur(S * 0.006)))
    d = ImageDraw.Draw(im)
    d.ellipse([c - r, c - r, c + r, c + r], fill=(14, 12, 16, 255))          # the dark inside
    if state == "open":                                                       # gas leaving: warm glow inside
        glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        ImageDraw.Draw(glow).ellipse([c - r * 0.8, c - r * 0.8, c + r * 0.8, c + r * 0.8], fill=(236, 84, 32, 110))
        im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(S * 0.06)))
        d = ImageDraw.Draw(im)
    # the butterfly plate: a disc on a vertical spindle; how wide it looks = how far it is turned
    open_frac = {"closed": 1.0, "auto": 0.45, "revs": 0.45, "open": 0.07}[state]
    pw = r * 0.96 * open_frac
    plate = (170, 176, 186, 255) if state != "closed" else (196, 202, 212, 255)
    d.ellipse([c - pw, c - r * 0.96, c + pw, c + r * 0.96], fill=plate)
    if state != "open":
        d.ellipse([c - pw * 0.8, c - r * 0.8, c + pw * 0.8, c + r * 0.8], outline=(140, 146, 156, 255), width=int(S * 0.008))
    d.line([(c, c - r * 1.02), (c, c + r * 1.02)], fill=(90, 94, 104, 255), width=int(S * 0.018))   # spindle
    d.ellipse([c - S * 0.02, c - S * 0.02, c + S * 0.02, c + S * 0.02], fill=(70, 74, 84, 255))
    if state == "open":                                                       # three warm flow streaks
        for dx in (-0.5, 0.0, 0.5):
            x = c + dx * r * 0.9
            d.line([(x, c - r * 0.55), (x + S * 0.03, c), (x, c + r * 0.55)], fill=(255, 160, 90, 230),
                   width=int(S * 0.012), joint="curve")
    if state == "auto":                                                       # "A" badge: the car decides
        b = S * 0.11
        bx, by = c + R * 0.72, c - R * 0.72
        d.ellipse([bx - b, by - b, bx + b, by + b], fill=(60, 130, 200, 255), outline=(255, 255, 255, 255),
                  width=int(S * 0.01))
        d.text((bx, by), "A", font=_font(int(b * 1.3)), fill=(255, 255, 255, 255), anchor="mm")
    if state == "revs":                                                       # a rev counter: needle near the red
        b = S * 0.13
        bx, by = c + R * 0.72, c - R * 0.72
        d.ellipse([bx - b, by - b, bx + b, by + b], fill=(20, 22, 28, 255), outline=(255, 255, 255, 255), width=int(S * 0.01))
        dial = [bx - b * 0.72, by - b * 0.72, bx + b * 0.72, by + b * 0.72]
        d.arc(dial, 150, 320, fill=(200, 206, 216, 255), width=int(S * 0.018))
        d.arc(dial, 320, 390, fill=ORANGE + (255,), width=int(S * 0.018))
        a = math.radians(315)
        d.line([(bx, by), (bx + b * 0.62 * math.cos(a), by + b * 0.62 * math.sin(a))], fill=(255, 255, 255, 255), width=int(S * 0.014))
    if state == "closed":                                                     # a lock bar across: sealed
        d.rounded_rectangle([c - r * 0.55, c - S * 0.025, c + r * 0.55, c + S * 0.025], int(S * 0.02),
                            fill=(236, 84, 32, 255))
    return im.resize((size, size), Image.LANCZOS)


def tile(state, title, active, w=192, h=192):
    """One whole tile like the MHD tiles (192 px art): background, valve, title, Active badge + orange frame."""
    big = _background(w * SS, h * SS, active)
    v = valve(state, int(h * 0.56) * SS)
    big.alpha_composite(v, ((w * SS - v.size[0]) // 2, int(h * 0.06 * SS)))
    d = ImageDraw.Draw(big)
    lines = title.split("\n")
    ty = h * (0.72 if len(lines) == 1 else 0.68)
    for i, line in enumerate(lines):
        d.text((w * SS / 2, (ty + i * 19) * SS), line, font=_font(17 * SS), fill=(255, 255, 255, 255), anchor="mm")
    if active:
        bw, bh = 64, 18
        bx, by = (w - bw) / 2, h - 30
        d.rounded_rectangle([bx * SS, by * SS, (bx + bw) * SS, (by + bh) * SS], 9 * SS, fill=ORANGE + (255,))
        d.text((w * SS / 2, (by + bh / 2) * SS), "Active", font=_font(12 * SS), fill=(255, 255, 255, 255), anchor="mm")
    mask = Image.new("L", big.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, big.size[0] - 1, big.size[1] - 1], 12 * SS, fill=255)
    out = Image.new("RGBA", big.size, (0, 0, 0, 0))
    out.paste(big, (0, 0), mask)
    if active:
        ImageDraw.Draw(out).rounded_rectangle([SS, SS, big.size[0] - SS - 1, big.size[1] - SS - 1], 12 * SS,
                                              outline=ORANGE + (255,), width=2 * SS)
    return out.resize((w, h), Image.LANCZOS)


if __name__ == "__main__":
    import sys
    out = Path(sys.argv[1])
    sheet = Image.new("RGBA", (3 * 212 + 20, 2 * 212 + 20), (8, 9, 11, 255))
    for col, (state, title) in enumerate([("auto", "Disabled\n(car decides)"), ("open", "Force Open"),
                                          ("closed", "Force Closed")]):
        for row, active in enumerate((True, False)):
            sheet.alpha_composite(tile(state, title, active), (20 + col * 212, 20 + row * 212))
    sheet.convert("RGB").save(out)
    print(out)
