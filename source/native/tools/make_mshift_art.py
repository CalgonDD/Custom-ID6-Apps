"""MShift "M-View" art and layout (2026-11-23): mirrored rounded chevron wings with double outlines and a soft M
blue / M red glow, a tachometer of thin slanted ticks rising along the right wing, a curved speed scale in the left
wing, a top row of M-Track shift lights, a glowing SHIFT flag, fine angled centre framing with M tricolour accents
and a bottom status line.

Run after tools/make_drive_apps.py (which writes the older MShift art, layout and src/shift_assets.h): this
rewrites MShift's images in plugin/MShift_ALL_Images.zip and the positions on page 100 of plugin/MShift.xml, and
adds the status strip (model 69). Every image keeps its ID and model (shift_assets.h is unchanged):
  55800 + n / 55833 + n  tachometer, 0-32 ticks lit (250 rpm each), normal / warning (model 54)
  55866 + n              shift lights, 0-12 lit, 13 = all red (model 55)
  55701 + target         target label, e.g. "6500" (model 56);  55721 + target: target marker on the wing (model 68)
  55890 + g / 55902 + g  digits 0-9, '-', blank, white / red (models 60-63 RPM, 70-72 speed), centred in their slots
  55817 + g              the white digits half a slot to the right (2026-12-09; owner: the digits sat off-centre): an
                         odd number of free slots uses these (src/mshift.cpp digits(), src/shift_view.h sv_digits).
                         Every digit picture is DIGIT_PIC_W wide (room for the shift).
  55914 / 55915          SHIFT flag off / on (model 57)
  55916 / 55917          left / right wing frames, speed scale, RPM legend (models 64 / 65)
  55761 / 55762          speed legend MPH / KM/H (model 73, the MShift speed-unit setting, 2026-11-26)
  55918 / 55919          centre framing, top / bottom half (models 66 / 67)
  55760 / 55930          status line "TARGET ____ RPM" / "NO DATA" (model 69; XML default NO DATA)
  55741 + target / 55763 the status line's number "6500" / nothing (model 74, drawn over model 69; default nothing)
  55951 + lit            live speed scale, 0-45 ticks lit, 0-160 mph (model 58, new; XML default 55951 = none)
Full-screen only (in MShift_screen.pak, not in the image zip, which is near its size limit; owner approved
2026-11-29, size A):
  55764 + g / 55776 + g  gear readout in the centre, g = 0-7 1st-8th, 8 P, 9 R, 10 N, 11 "-"; white / red (model 76)
  55788                  status line "S H I F T" (model 69 at the shift point; the centre SHIFT flag stays off)
The hover preview 55950 is kept. Shift-light targets (2026-11-26): 5,500-7,000 RPM in 100 RPM steps, target index
= (rpm - 5500) / 100; the status line is split into a fixed part and a number so 16 targets fit the image limit.

Usage: python tools/make_mshift_art.py   (from native/)"""
import io
import math
import os
import re
import zipfile
from pathlib import Path

import plain_page
from png_small import check_size, small_png
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ZIP = ROOT / "plugin" / "MShift_ALL_Images.zip"
XML = ROOT / "plugin" / "MShift.xml"
from system_fonts import FONTS  # Arial installed on this computer (not shipped)
SS = 3
# The rev range (owner 2026-12-22: chosen in the installer). 8000 is the page, the zip and src/shift_assets.h; with
# MSHIFT_TOP=5000 / 6000 / 7000 only plugin/MShift_screen_<top>.pak is written. The 32 ticks, their colours and the
# 16 shift points keep their places on the dial; the same table is in src/shift_view.h (sv_target_min) and
# tools/design/looks/parts.js (T0).
RANGES = {5000: 3000, 6000: 4000, 7000: 5000, 8000: 5500}   # top of the dial: the first shift point
TOP = int(os.environ.get("MSHIFT_TOP", "8000"))
TARGETS = tuple(range(RANGES[TOP], RANGES[TOP] + 1501, 100))   # src/shift_assets.h kShiftTargetMin/Step/Count

# ---- screen layout (page coordinates) ----
WING_W, WING_H = 330, 400
LEFT = (24, 34)
RIGHT = (866, 34)
CENTRE_TOP = (364, 34, 492, 200)
CENTRE_BOTTOM = (364, 234, 492, 200)
LIGHTS = (380, 37, 460, 72)   # room round the lights for their glow
FLAG = (460, 189, 300, 90)
STATUS = (460, 380, 300, 32)
GLYPH_W, GLYPH_H = 62, 116
GEAR = (530, 140, 160, 170)   # the gear readout, in the middle of the centre panel (610) like FLAG and STATUS (full-screen only)
GEAR_MODEL, GEAR_BASE, GEAR_WARN, STATUS_SHIFT = 76, 55764, 55776, 55788
GEAR_CHARS = "12345678PRN-"
SCREEN_DX = 30   # full-screen: the page's middle (610) on the screen's (640) (owner 2026-12-21: more black on the right)
RPM_DIGITS_X, DIGITS_Y = 852, 160
SPEED_DIGITS_X = 158   # speed is centred in its three slots, over the legend
DIGIT_HALF = 55817
DIGIT_PIC_W = GLYPH_W + GLYPH_W // 2

WHITE, DIM, FAINT = (240, 244, 248), (128, 138, 150), (52, 58, 68)
M_LIGHT_BLUE, M_DARK_BLUE, M_RED = (60, 160, 235), (20, 60, 140), (226, 16, 48)
AMBER, ORANGE, GREEN = (255, 176, 46), (245, 120, 20), (48, 214, 96)
UNLIT = (44, 47, 54)


def font(size, bold=True):
    return ImageFont.truetype(str(FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)


def canvas(w, h):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    return big, ImageDraw.Draw(big)


def done(big, w, h):
    return big.resize((w, h), Image.LANCZOS)


def with_glow(big, radius, strength=1.0):
    """Composite a blurred copy (each pixel's own colour) under the drawing."""
    halo = big.filter(ImageFilter.GaussianBlur(radius * SS))
    if strength != 1.0:
        halo.putalpha(halo.split()[3].point(lambda v: min(255, int(v * strength))))
    out = Image.new("RGBA", big.size, (0, 0, 0, 0))
    out.alpha_composite(halo)
    out.alpha_composite(big)
    return out


def mix(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


# ---- geometry: polylines with rounded corners ----
def rounded(points, radius, steps=14):
    out = [points[0]]
    for i in range(1, len(points) - 1):
        p0, p1, p2 = points[i - 1], points[i], points[i + 1]
        l0, l1 = math.dist(p0, p1), math.dist(p1, p2)
        d0 = ((p1[0] - p0[0]) / l0, (p1[1] - p0[1]) / l0)
        d1 = ((p2[0] - p1[0]) / l1, (p2[1] - p1[1]) / l1)
        a = (p1[0] - d0[0] * radius, p1[1] - d0[1] * radius)
        b = (p1[0] + d1[0] * radius, p1[1] + d1[1] * radius)
        for k in range(steps + 1):   # quadratic Bezier a -> p1 -> b
            t = k / steps
            out.append(((1 - t) ** 2 * a[0] + 2 * (1 - t) * t * p1[0] + t * t * b[0],
                        (1 - t) ** 2 * a[1] + 2 * (1 - t) * t * p1[1] + t * t * b[1]))
    out.append(points[-1])
    return out


def length(path):
    return sum(math.dist(path[i], path[i + 1]) for i in range(len(path) - 1))


def at(path, s):
    """(point, unit tangent) at arc length s."""
    for i in range(len(path) - 1):
        a, b = path[i], path[i + 1]
        seg = math.dist(a, b)
        if seg == 0:
            continue
        if s <= seg or i == len(path) - 2:
            t = max(0.0, min(1.0, s / seg))
            return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t), ((b[0] - a[0]) / seg, (b[1] - a[1]) / seg)
        s -= seg


def inward(d, right):
    return (d[1], -d[0]) if right else (-d[1], d[0])


def offset(path, amount, right, samples=240):
    total = length(path)
    out = []
    for j in range(samples + 1):
        p, d = at(path, total * j / samples)
        n = inward(d, right)
        out.append((p[0] + n[0] * amount, p[1] + n[1] * amount))
    return out


def scaled(points):
    return [(x * SS, y * SS) for x, y in points]


# Right wing ">" in wing-local coordinates; the left wing is its mirror image. The tachometer runs the whole
# bracket: from the bottom-left, along the bottom, round the point and back along the top to the top-left end
# (0 rpm bottom-left, 8000 rpm top-left).
BRACKET = [(18, 374), (196, 374), (302, 200), (196, 26), (18, 26)]
RIGHT_FRAME = rounded(BRACKET, 46)
TACH = RIGHT_FRAME


def mirror(path):
    return [(WING_W - x, y) for x, y in path]


LEFT_FRAME = mirror(RIGHT_FRAME)
TICKS, BAND = 32, 28


def tick_polygon(path, k, count, right, band=26, inset=2, lean=0.36, width_frac=0.6):
    """One tachometer bar, as the owner's screenshot: each side of the bar starts on the outer edge of the track and
    runs inward, leaning to the left on screen (bottom row leans back, top row forward, flat at the point), so the
    bars fan round the corners like the reference instead of all shearing one way along the path."""
    total = length(path)
    pitch = total / count
    w = pitch * width_frac
    centre = (k + 0.5) * pitch

    def side(s):
        q, d = at(path, max(0.0, min(total, s)))
        n = inward(d, right)
        v = (n[0] - lean, n[1])
        scale = band / (1.0 - lean * n[0])          # every bar reaches the same depth into the track
        outer = (q[0] + n[0] * inset, q[1] + n[1] * inset)
        return outer, (outer[0] + v[0] * scale, outer[1] + v[1] * scale)

    o0, i0 = side(centre - w / 2)
    o1, i1 = side(centre + w / 2)
    return scaled([o0, o1, i1, i0])


def tick_colour(k):
    """As the screenshot: white low down, warm orange towards the shift points, a deep (not bright) red beyond."""
    rpm = (k + 1) * 250
    if rpm <= 3750:
        return (224, 228, 234)
    if rpm <= 5250:
        return mix((236, 186, 120), (232, 128, 44), (rpm - 3750) / 1500)
    if rpm <= 6250:
        return mix((226, 96, 40), (204, 44, 40), (rpm - 5250) / 1000)
    return mix((196, 38, 40), (150, 26, 34), min(1.0, (rpm - 6250) / 1750))


def tachometer(lit, first=0, count=TICKS):
    """Only the lit ticks of one half (ticks first .. first+count-1, `lit` of them), with their glow and a lighter top
    face: the track and the unlit ticks are in the RPM wing frame (55917), which page 100 draws first. Two halves
    (models 54 and 59) so each picture holds at most half the ticks: the image file must stay small for the head
    unit."""
    base, bd = canvas(WING_W, WING_H)
    layer, d = canvas(WING_W, WING_H)
    ticks = range(first, first + min(lit, count))
    for k in ticks:
        d.polygon(tick_polygon(TACH, k, TICKS, True), fill=tick_colour(k) + (255,))
    big = with_glow(layer, 2.5, 0.8) if lit else layer
    d = ImageDraw.Draw(big)
    for k in ticks:               # a lighter top face on each lit tick
        poly = tick_polygon(TACH, k, TICKS, True)
        d.line([poly[0], poly[1]], fill=mix(tick_colour(k), (255, 255, 255), 0.35) + (255,), width=SS)
    base.alpha_composite(big)
    return done(base, WING_W, WING_H)


def target_marker(target):
    """A small white wedge just inside the tachometer at the target RPM."""
    big, d = canvas(WING_W, WING_H)
    p, dirn = at(TACH, length(TACH) * target / float(TOP))
    n = inward(dirn, True)
    tip = (p[0] + n[0] * (SPEED_TRACK + 1), p[1] + n[1] * (SPEED_TRACK + 1))
    back = (p[0] + n[0] * (SPEED_TRACK + 10), p[1] + n[1] * (SPEED_TRACK + 10))
    side = (dirn[0] * 5, dirn[1] * 5)
    d.polygon(scaled([tip, (back[0] + side[0], back[1] + side[1]), (back[0] - side[0], back[1] - side[1])]),
              fill=(226, 52, 60, 255))
    return done(big, WING_W, WING_H)


def target_label_box():
    """Fixed spot for the target label: inside the tachometer beside the shift targets' stretch (top-right)."""
    p, dirn = at(TACH, length(TACH) * 6250 / 8000.0)
    n = inward(dirn, True)
    cx, cy = p[0] + n[0] * 56 - 26, p[1] + n[1] * 56
    return (int(RIGHT[0] + cx - 45), int(RIGHT[1] + cy - 13), 90, 26)


TARGET_LABEL = target_label_box()


def part(path, a, b, samples=240):
    """The stretch of a path between fractions a and b of its length, densely sampled."""
    total = length(path)
    return [at(path, total * (a + (b - a) * j / samples))[0] for j in range(samples + 1)]


def offset_part(path, amount, right, a, b, samples=240):
    total = length(path)
    out = []
    for j in range(samples + 1):
        q, d = at(path, total * (a + (b - a) * j / samples))
        n = inward(d, right)
        out.append((q[0] + n[0] * amount, q[1] + n[1] * amount))
    return out


SPEED_TRACK = 30


# The speed gauge's own outline (wing-local, mirrored ">" i.e. "<", running from the bottom end to the top end).
# As the owner's screenshot: the bottom row is short (ticks end at x 236), the top row long (to the end cap at
# x 300); the bezel band stops at x 219 at both ends, where its outer edge steps in (the indent) and carries on as a
# thin line to the right-hand edge.
SPEED_POINTS = [(236, 374), (134, 374), (28, 200), (134, 26), (304, 26)]
SPEED_PATH = rounded(SPEED_POINTS, 46)
BEZEL_PATH = rounded([(219, 374)] + SPEED_POINTS[1:4] + [(219, 26)], 46)
INNER_PATH = rounded([(330, 374)] + SPEED_POINTS[1:4] + [(330, 26)], 46)
BEZEL_IN, BEZEL_OUT = -2.5, -16.5      # the band's inner and outer edges (outward = negative)


def speed_wing():
    """The speed gauge, as the owner's screenshot: a steel-blue bezel band with a light inner rim and a bright outer
    rim (blue at the top-left, red at the bottom) and a soft glow outside it; at each end the band's outer edge steps
    in and continues as a thin line to the edge. Inside, a black track carries the white scale (long majors, short
    minors, a grey end cap at the top end), and a thin blue-grey inner line frames the digits."""

    def rim(t):                  # t along the bezel, 0 = bottom end, 1 = top end
        return mix((190, 44, 66), (96, 156, 226), min(1.0, max(0.0, (t - 0.18) / 0.5)))

    # Glow outside the bezel: blue at the top-left, a broader red haze along the bottom.
    halo, hd = canvas(WING_W, WING_H)
    outer = offset(BEZEL_PATH, BEZEL_OUT, False)
    for i in range(len(outer) - 1):
        hd.line(scaled([outer[i], outer[i + 1]]), fill=rim(i / (len(outer) - 2)) + (255,), width=9 * SS)
    halo = halo.filter(ImageFilter.GaussianBlur(13 * SS))
    halo.putalpha(halo.split()[3].point(lambda v: min(255, int(v * 1.9))))
    red_halo, rd = canvas(WING_W, WING_H)
    rd.line(scaled(offset_part(BEZEL_PATH, BEZEL_OUT - 2, False, 0.0, 0.32)), fill=(214, 36, 58, 255),
            width=12 * SS, joint="curve")
    red_halo = red_halo.filter(ImageFilter.GaussianBlur(11 * SS))
    red_halo.putalpha(red_halo.split()[3].point(lambda v: min(255, int(v * 1.5))))
    big, d = canvas(WING_W, WING_H)
    big.alpha_composite(halo)
    big.alpha_composite(red_halo)
    d = ImageDraw.Draw(big)

    # The black track for the scale (runs the whole speed path, past the bezel's ends).
    track = [offset(SPEED_PATH, -1, False), offset(SPEED_PATH, SPEED_TRACK, False)]
    d.polygon(scaled(track[0] + track[1][::-1]), fill=(7, 8, 10, 255))

    # The bezel band: steel blue, a little lighter towards its outer edge.
    inner_edge, outer_edge = offset(BEZEL_PATH, BEZEL_IN, False), offset(BEZEL_PATH, BEZEL_OUT, False)
    d.polygon(scaled(inner_edge + outer_edge[::-1]), fill=(42, 62, 98, 255))
    d.line(scaled(offset(BEZEL_PATH, BEZEL_OUT + 4, False)), fill=(60, 86, 130, 255), width=4 * SS, joint="curve")
    for i in range(len(outer_edge) - 1):   # the bright outer rim
        u = i / (len(outer_edge) - 2)
        d.line(scaled([outer_edge[i], outer_edge[i + 1]]), fill=rim(u) + (255,), width=2 * SS)
    d.line(scaled(inner_edge), fill=(128, 140, 158, 255), width=SS + 1, joint="curve")   # light inner rim

    # The indent at each end: the outer edge steps in, then a thin line carries on to the right-hand edge.
    step = 6
    for y_out, y_in, colour in ((26 - BEZEL_OUT * -1 * -1, None, rim(1.0)), (374 + -BEZEL_OUT, None, rim(0.0))):
        pass
    top_out, bottom_out = 26 + BEZEL_OUT, 374 - BEZEL_OUT
    top_line, bottom_line = top_out + step, bottom_out - step
    d.polygon(scaled([(219, 26 + BEZEL_IN), (219, top_out), (219 + step, top_line), (219 + step, 26 + BEZEL_IN)]),
              fill=(42, 62, 98, 255))
    d.polygon(scaled([(219, 374 - BEZEL_IN), (219, bottom_out), (219 + step, bottom_line), (219 + step, 374 - BEZEL_IN)]),
              fill=(42, 62, 98, 255))
    for y_from, y_to, colour in ((top_out, top_line, (150, 76, 118)), (bottom_out, bottom_line, (176, 46, 66))):
        d.line(scaled([(219, y_from), (219 + step, y_to)]), fill=colour + (255,), width=2 * SS)
        x, fade_start = 219 + step, 250             # full strength to x 250, then fading to nothing at the edge
        while x < WING_W:
            alpha = 255 if x < fade_start else int(255 * (1 - (x - fade_start) / (WING_W - fade_start)) ** 1.4)
            d.line(scaled([(x, y_to), (x + 1, y_to)]), fill=colour + (alpha,), width=2 * SS)
            x += 1

    # The scale's ticks, all grey here; the live speed_scale() images (model 58) draw the lit ones over them. The
    # grey end cap at the top end.
    total = length(SPEED_PATH)
    for k in range(SPEED_TICKS):
        q, dirn = at(SPEED_PATH, total * (0.012 + 0.948 * k / (SPEED_TICKS - 1)))
        n = inward(dirn, False)
        major = k % 4 == 0
        a = (q[0] + n[0] * 2, q[1] + n[1] * 2)
        b = (q[0] + n[0] * (SPEED_TRACK - 3 if major else 14), q[1] + n[1] * (SPEED_TRACK - 3 if major else 14))
        d.line(scaled([a, b]), fill=((70, 74, 82) if major else (52, 56, 63)) + (255,), width=(4 if major else 2) * SS)
    q, dirn = at(SPEED_PATH, total * 0.988)
    n = inward(dirn, False)
    d.line(scaled([(q[0] + n[0] * 2, q[1] + n[1] * 2), (q[0] + n[0] * (SPEED_TRACK - 3), q[1] + n[1] * (SPEED_TRACK - 3))]),
           fill=(128, 132, 140, 255), width=6 * SS)

    inner_line = offset(INNER_PATH, SPEED_TRACK + 9, False, samples=600)
    fade_start = 250                    # like the thin rim lines: full strength to x 250, then fading out at the edge
    for i in range(len(inner_line) - 1):
        x = inner_line[i][0]
        alpha = 255 if x < fade_start else int(255 * max(0.0, 1 - (x - fade_start) / (WING_W - fade_start)) ** 1.4)
        if alpha:
            d.line(scaled([inner_line[i], inner_line[i + 1]]), fill=(64, 94, 134, alpha), width=SS)
    # The MPH / KM/H legend is its own image now (speed_legend(), model 73), so the speed unit can change.
    return done(big, WING_W, WING_H)


# Where the speed legend sits: under the middle of the three speed slots (2026-12-09; it was under a right-aligned
# 2-digit speed, and 1- and 3-digit speeds sat off it).
LEGEND_X, LEGEND_Y = SPEED_DIGITS_X + 3 * GLYPH_W // 2, DIGITS_Y + GLYPH_H + 2
LEGEND = (LEGEND_X - 50, LEGEND_Y, 100, 30)


def speed_legend(text):
    big, d = canvas(LEGEND[2], LEGEND[3])
    d.text((LEGEND[2] / 2 * SS, 0), text, font=font(20 * SS, False), fill=(196, 202, 210, 255), anchor="mt")
    return done(big, LEGEND[2], LEGEND[3])


SPEED_TICKS, SPEED_MAX_MPH = 45, 160   # 0-160 mph along the scale, about 3.6 mph a tick

# The RPM wing mirrors the speed wing (owner's close-ups): a short bottom row, a long top row, the bezel band
# stopping at x 111 at both ends with the same indent, thin lines fading out to the left.
RPM_POINTS = [(WING_W - x, y) for x, y in SPEED_POINTS]
RPM_PATH = rounded(RPM_POINTS, 46)                         # bottom end -> point -> top end
RPM_BEZEL = rounded([(WING_W - 219, 374)] + RPM_POINTS[1:4] + [(WING_W - 219, 26)], 46)
RPM_INNER = rounded([(0, 374)] + RPM_POINTS[1:4] + [(0, 26)], 46)
TACH = RPM_PATH
TARGET_LABEL = target_label_box()


def rpm_wing():
    """The RPM wing frame (drawn under the tachometer images, which hold only the lit ticks): a dark steel-blue
    bezel band with a red outer rim and a strong red glow at the point, the indent at both ends with thin red lines
    fading out to the left, a light inner rim, and a thin dark-red inner line framing the digits."""
    red = (214, 46, 58)
    halo, hd = canvas(WING_W, WING_H)
    outer_edge = offset(RPM_BEZEL, BEZEL_OUT, True)
    hd.line(scaled(outer_edge), fill=red + (255,), width=9 * SS, joint="curve")
    halo = halo.filter(ImageFilter.GaussianBlur(13 * SS))
    halo.putalpha(halo.split()[3].point(lambda v: min(255, int(v * 1.9))))
    point_glow, pd = canvas(WING_W, WING_H)                # extra glow round the point, as the screenshot
    pd.line(scaled(offset_part(RPM_BEZEL, BEZEL_OUT - 2, True, 0.36, 0.64)), fill=(230, 40, 52, 255),
            width=12 * SS, joint="curve")
    point_glow = point_glow.filter(ImageFilter.GaussianBlur(12 * SS))
    point_glow.putalpha(point_glow.split()[3].point(lambda v: min(255, int(v * 1.6))))
    big, d = canvas(WING_W, WING_H)
    big.alpha_composite(halo)
    big.alpha_composite(point_glow)
    d = ImageDraw.Draw(big)
    # The tachometer's black track and its unlit ticks (the live tachometer images draw only the lit ones on top).
    track = [offset(TACH, a, True) for a in (-1, SPEED_TRACK)]
    d.polygon(scaled(track[0] + track[1][::-1]), fill=(7, 8, 10, 255))
    for k in range(TICKS):
        d.polygon(tick_polygon(TACH, k, TICKS, True), fill=UNLIT + (255,))
    inner_edge = offset(RPM_BEZEL, BEZEL_IN, True)
    d.polygon(scaled(inner_edge + outer_edge[::-1]), fill=(36, 48, 78, 255))
    d.line(scaled(offset(RPM_BEZEL, BEZEL_OUT + 4, True)), fill=(52, 70, 106, 255), width=4 * SS, joint="curve")
    d.line(scaled(outer_edge), fill=(206, 52, 64, 255), width=2 * SS, joint="curve")   # red outer rim
    d.line(scaled(inner_edge), fill=(128, 136, 154, 255), width=SS + 1, joint="curve")  # light inner rim

    # The indent at each end (mirror of the speed wing) and the thin red lines fading out to the left.
    step, x_end = 6, WING_W - 219
    top_out, bottom_out = 26 + BEZEL_OUT, 374 - BEZEL_OUT
    for y_out, y_line, inner_y in ((top_out, top_out + step, 26 + BEZEL_IN),
                                   (bottom_out, bottom_out - step, 374 - BEZEL_IN)):
        d.polygon(scaled([(x_end, inner_y), (x_end, y_out), (x_end - step, y_line), (x_end - step, inner_y)]),
                  fill=(36, 48, 78, 255))
        d.line(scaled([(x_end, y_out), (x_end - step, y_line)]), fill=red + (255,), width=2 * SS)
        x, fade_start = x_end - step, WING_W - 250
        while x > 0:
            alpha = 255 if x > fade_start else int(255 * (x / fade_start) ** 1.4)
            d.line(scaled([(x, y_line), (x - 1, y_line)]), fill=red + (alpha,), width=2 * SS)
            x -= 1

    inner_line = offset(RPM_INNER, SPEED_TRACK + 9, True, samples=600)   # thin dark-red line, fading to the left
    fade_start = WING_W - 250
    for i in range(len(inner_line) - 1):
        x = inner_line[i][0]
        alpha = 255 if x > fade_start else int(255 * max(0.0, x / fade_start) ** 1.4)
        if alpha:
            d.line(scaled([inner_line[i], inner_line[i + 1]]), fill=(126, 36, 46, alpha), width=SS)
    legend_x = RPM_DIGITS_X - RIGHT[0] + 2 * GLYPH_W
    d.text((legend_x * SS, (DIGITS_Y - LEFT[1] + GLYPH_H + 2) * SS), "RPM", font=font(20 * SS, False),
           fill=(176, 182, 190, 255), anchor="mt")
    return done(big, WING_W, WING_H)


def speed_scale(lit):
    """The live speed scale (model 58, 55951 + lit): ticks spread evenly along the speed path from the bottom end
    (0 mph) to the top end, a long major every 4. Lit ticks are white, the rest a dim grey."""
    big, d = canvas(WING_W, WING_H)
    total = length(SPEED_PATH)
    for k in range(SPEED_TICKS):
        q, dirn = at(SPEED_PATH, total * (0.012 + 0.948 * k / (SPEED_TICKS - 1)))
        n = inward(dirn, False)
        major = k % 4 == 0
        a = (q[0] + n[0] * 2, q[1] + n[1] * 2)
        b = (q[0] + n[0] * (SPEED_TRACK - 3 if major else 14), q[1] + n[1] * (SPEED_TRACK - 3 if major else 14))
        if k < lit:   # unlit ticks are drawn grey in the speed wing frame underneath
            colour = (238, 241, 245) if major else (212, 216, 222)
            d.line(scaled([a, b]), fill=colour + (255,), width=(4 if major else 2) * SS)
    return done(big, WING_W, WING_H)


def wing_frame(right):
    if not right:
        return speed_wing()
    return rpm_wing()
    """The bezel: a thick, muted band round the outside of the bracket (M red on the RPM wing; M blue fading to a
    dark red-violet at the bottom of the speed wing) with a soft glow and a brighter outer edge, a dark track for
    the ticks, and a fine inner outline. The speed wing has its scale on that track."""
    path = RIGHT_FRAME if right else LEFT_FRAME
    layer, d = canvas(WING_W, WING_H)
    band = offset(path, -9, right)
    edge = offset(path, -15, right)

    def tint(t):
        if right:
            return mix((92, 22, 32), (132, 28, 40), min(1.0, 0.3 + t))
        top = t   # the mirrored path runs from the bottom (t = 0) to the top (t = 1)
        return mix((96, 36, 66), (44, 88, 140), min(1.0, max(0.0, (top - 0.15) / 0.6)))

    def edge_colour(t):
        if right:
            return (200, 48, 60)
        top = t
        return mix((170, 56, 90), (96, 160, 230), min(1.0, max(0.0, (top - 0.15) / 0.6)))

    for i in range(len(edge) - 1):
        u = i / (len(edge) - 2)
        d.line(scaled([edge[i], edge[i + 1]]), fill=edge_colour(u) + (255,), width=2 * SS)
    big = with_glow(layer, 7, 1.1)
    d = ImageDraw.Draw(big)
    for i in range(len(band) - 1):
        u = i / (len(band) - 2)
        d.line(scaled([band[i], band[i + 1]]), fill=tint(u) + (255,), width=10 * SS)
    for i in range(len(edge) - 1):
        u = i / (len(edge) - 2)
        d.line(scaled([edge[i], edge[i + 1]]), fill=edge_colour(u) + (200,), width=SS)
    d.line(scaled(offset(path, -3, right)), fill=(24, 26, 30, 255), width=2 * SS, joint="curve")
    if not right:   # dark track for the speed scale (on the right wing it is part of the tachometer images,
        track = [offset(path, a, right) for a in (2, BAND + 6)]   # which are drawn under this frame)
        d.polygon(scaled(track[0] + track[1][::-1]), fill=(12, 13, 16, 255))
    d.line(scaled(offset(path, BAND + 14, right)), fill=(58, 84, 116, 255), width=SS, joint="curve")   # inner line
    if right:
        legend_x, legend = RPM_DIGITS_X - RIGHT[0] + 2 * GLYPH_W, "RPM"
    else:
        total = length(path)
        for k in range(41):   # the speed scale: a long major tick every 5
            p, dirn = at(path, total * (0.05 + 0.88 * k / 40))
            n = inward(dirn, False)
            major = k % 5 == 0
            a = (p[0] + n[0] * 5, p[1] + n[1] * 5)
            b = (p[0] + n[0] * (27 if major else 15), p[1] + n[1] * (27 if major else 15))
            d.line(scaled([a, b]), fill=(WHITE if major else (196, 200, 208)) + (255,),
                   width=(4 if major else 2) * SS)
        p, dirn = at(path, total * 0.975)   # grey end cap at the top end of the scale
        n = inward(dirn, False)
        d.line(scaled([(p[0] + n[0] * 5, p[1] + n[1] * 5), (p[0] + n[0] * 25, p[1] + n[1] * 25)]),
               fill=(120, 126, 136, 255), width=5 * SS)
        legend_x, legend = SPEED_DIGITS_X - LEFT[0] + 1.5 * GLYPH_W, "MPH"   # under the middle speed slot
    d.text((legend_x * SS, (DIGITS_Y - LEFT[1] + GLYPH_H + 2) * SS), legend, font=font(20 * SS, False),
           fill=DIM + (255,), anchor="mt")
    return done(big, WING_W, WING_H)


def tricolour(d, cx, y_top, y_bottom, w=60, slant=6):
    """The M stripes, light blue / dark blue / red bars leaning "/", filling the gap between the two tray lines."""
    third = w / 3
    x = cx - w / 2
    for i, c in enumerate(((96, 170, 236), (30, 70, 156), (214, 36, 52))):
        a, b = x + i * third, x + (i + 1) * third - 0.6
        d.polygon(scaled([(a + slant, y_top), (b + slant, y_top), (b, y_bottom), (a, y_bottom)]), fill=c + (255,))


def stroke(d, points, width, colour, alpha=lambda x, y: 1.0, samples=500):
    """A polyline drawn in short pieces so its colour and opacity can change along it."""
    total = length(points)
    dense = [at(points, total * j / samples)[0] for j in range(samples + 1)]
    for i in range(samples):
        (xa, ya), (xb, yb) = dense[i], dense[i + 1]
        mx, my = (xa + xb) / 2, (ya + yb) / 2
        a = max(0.0, min(1.0, alpha(mx, my)))
        if a > 0:
            d.line(scaled([(xa, ya), (xb, yb)]), fill=colour(mx, my) + (int(255 * a),), width=int(width * SS))


def centre_frame(top):
    """As the owner's screenshot. Under the lights (over SHIFT at the bottom) the tray line runs in from the corners
    on a diagonal and along, blue left of the M stripes and red right of them; just inside it a second, fainter line
    fades out at both ends, and the stripes fill exactly the gap between the two. Either side, a long pointed
    chevron (">" on the left, "<" on the right) fades in beside the tray's diagonal and points in at SHIFT, with a
    thin dim red line just inside its legs. The bottom half is the top half mirrored about y 234."""
    x0, y0, w, h = CENTRE_TOP if top else CENTRE_BOTTOM
    layer, d = canvas(w, h)
    cx, slope = 610, 0.62                          # slope: x per y of every diagonal

    def fy(y):                                     # page y for this half (the bottom mirrors the top)
        return y if top else 468 - y

    def page(points):                              # top-half page points -> this image's coordinates
        return [(x - x0, fy(y) - y0) for x, y in points]

    def both(points):                              # the left-hand path and its mirror on the right
        return [points, [(2 * cx - x, y) for x, y in points]]

    def split(colour_left, colour_right):
        return lambda x, y: colour_left if x + x0 <= cx else colour_right

    tray_y, inner_y = 118, 126
    blue, red = (104, 146, 198), (178, 58, 64)
    tray = rounded([(367, 47), (367 + 71 * slope, tray_y), (2 * cx - 367 - 71 * slope, tray_y), (2 * cx - 367, 47)], 12)
    stroke(d, page(tray), 2, split(blue, red))
    half = 142                                     # the fainter inner line, fading out over its outer 80 px
    stroke(d, page([(cx - half, inner_y), (cx + half, inner_y)]), 1.4, split((66, 96, 138), (132, 44, 52)),
           lambda x, y: (half - abs(x + x0 - cx)) / 80)

    vertex = (446, 204)
    chevron_top = vertex[1] - 108
    for i, path in enumerate(both([(vertex[0] - 108 * slope, chevron_top), vertex, (vertex[0], 234)])):
        stroke(d, page(rounded(path, 9)), 1.8, lambda x, y: blue,
               lambda x, y: (abs(fy(y + y0) - chevron_top)) / 34)       # fades in at its outer end
    red_top, red_bottom = 62, 192
    for path in both([(vertex[0] + 8 - (vertex[1] - red_top) * slope, red_top),
                      (vertex[0] + 8 - (vertex[1] - red_bottom) * slope, red_bottom)]):
        stroke(d, page(path), 1.4, lambda x, y: (150, 48, 56),
               lambda x, y: 0.35 + abs(fy(y + y0) - red_top) / 50)      # a little dimmer at its outer end
    big = with_glow(layer, 2, 0.6)
    ys = sorted((fy(tray_y), fy(inner_y)))
    tricolour(ImageDraw.Draw(big), cx - x0, ys[0] - y0, ys[1] - y0)
    return done(big, w, h)


def lights(step):
    """As the screenshot: ten softly rounded squares (4 green, 3 amber, 3 red) with a bright core and a wide soft
    glow when lit; unlit ones are dark tints of their colour. Each light's cell is pre-filled with its own colour at
    zero opacity so blurring spreads the colour, not black."""
    w, h = LIGHTS[2], LIGHTS[3]
    count, size, pitch = 10, 17, 37
    x0 = (w - ((count - 1) * pitch + size)) / 2
    y = (h - size) / 2
    lit = count if step == 13 else round(step * count / 12)
    colours = [(52, 222, 84)] * 4 + [(255, 182, 40)] * 3 + [(246, 36, 44)] * 3
    cells = [x0 + i * pitch for i in range(count)]

    def blurred(fill, inset, radius, strength):
        img, d = canvas(w, h)
        for i, x in enumerate(cells):
            if i < lit:
                c = fill(colours[i])
                d.rectangle([(x - pitch / 2) * SS, 0, (x + size + pitch / 2) * SS, h * SS], fill=c + (0,))
        for i, x in enumerate(cells):
            if i < lit:
                d.rounded_rectangle(scaled([(x + inset, y + inset), (x + size - inset, y + size - inset)]),
                                    max(1, 3 - inset / 3) * SS, fill=fill(colours[i]) + (255,))
        img = img.filter(ImageFilter.GaussianBlur(radius * SS))
        img.putalpha(img.split()[3].point(lambda v: min(255, int(v * strength))))
        return img

    big, _ = canvas(w, h)
    if lit:
        big.alpha_composite(blurred(lambda c: c, 0, 11, 2.8 if step == 13 else 2.4))
        big.alpha_composite(blurred(lambda c: c, 0, 4, 1.6))
    d = ImageDraw.Draw(big)
    for i, x in enumerate(cells):
        colour = colours[i] if i < lit else mix(colours[i], (14, 16, 20), 0.84)
        d.rounded_rectangle(scaled([(x, y), (x + size, y + size)]), 3 * SS, fill=colour + (255,))
    if lit:
        big.alpha_composite(blurred(lambda c: mix(c, (255, 255, 255), 0.4), 4, 2.5, 1.0))   # brighter centre
    return done(big, w, h)


def flag(on):
    w, h = FLAG[2], FLAG[3]
    big, d = canvas(w, h)
    if on:
        d.text((w / 2 * SS, h / 2 * SS), "SHIFT", font=font(46 * SS), fill=(255, 58, 70, 255), anchor="mm")
        big = with_glow(big, 8, 1.8)
    return done(big, w, h)


def glyph(c, colour, half=False):
    """One digit slot; half: drawn half a slot to the right (DIGIT_HALF)."""
    big, d = canvas(DIGIT_PIC_W, GLYPH_H)
    if c != " ":
        x = GLYPH_W / 2 + (GLYPH_W / 2 if half else 0)
        d.text((x * SS, GLYPH_H / 2 * SS), c, font=font(108 * SS), fill=colour + (255,), anchor="mm")
    return done(big, DIGIT_PIC_W, GLYPH_H)


def gear_picture(c, colour):
    """The gear readout (size A in the owner's mockup, 2026-11-29): the gear in Arial Narrow Bold 120 px with GEAR
    under it, like the MPH / RPM legends."""
    w, h = GEAR[2:]
    big, d = canvas(w, h)
    d.text((w / 2 * SS, 74 * SS), "–" if c == "-" else c, font=ImageFont.truetype(str(FONTS / "ARIALNB.TTF"), 120 * SS),
           fill=colour + (255,), anchor="mm")
    left, _, right, _ = big.getbbox()   # centre what is seen: 1 and R sit off-centre in the font
    big = ImageChops.offset(big, round((w * SS - left - right) / 2), 0)
    d = ImageDraw.Draw(big)
    d.text((w / 2 * SS, 150 * SS), "GEAR", font=font(22 * SS, False), fill=DIM + (255,), anchor="mm")
    return done(big, w, h)


def gear_pictures():
    """Every full-screen-only picture: image id -> picture (the pack's pictures=, and the screen test's reference)."""
    out = {}
    for g, c in enumerate(GEAR_CHARS):
        out[GEAR_BASE + g] = gear_picture(c, WHITE)
        out[GEAR_WARN + g] = gear_picture(c, (255, 66, 76))
    w, h = STATUS[2:]   # "S H I F T" as in the approved mockup: Arial Narrow Bold, as tall as the strip allows
    big, d = canvas(w, h)
    d.text((w / 2 * SS, h / 2 * SS), "S H I F T", font=ImageFont.truetype(str(FONTS / "ARIALNB.TTF"), 38 * SS),
           fill=(255, 58, 70, 255), anchor="mm")
    out[STATUS_SHIFT] = done(big, w, h)
    return out


def small_text(box, text, colour, size, bold=False):
    w, h = box
    big, d = canvas(w, h)
    d.text((w / 2 * SS, h / 2 * SS), text, font=font(size * SS, bold), fill=colour + (255,), anchor="mm")
    return done(big, w, h)


def status_part(rpm, number):
    """The status line "TARGET  6500  RPM" laid out exactly as the single text was (centred in the strip, regular
    17 px, DIM), but drawn as the fixed words (number=False) or only the number (number=True). Arial's digits all
    have the same width, so every 4-digit target lands in the same place."""
    w, h = STATUS[2:]
    big, d = canvas(w, h)
    f = font(17 * SS, False)
    prefix, num, full = "TARGET  ", str(rpm), f"TARGET  {rpm}  RPM"
    x0 = w / 2 * SS - d.textlength(full, font=f) / 2
    x_num = x0 + d.textlength(prefix, font=f)
    if number:
        d.text((x_num, h / 2 * SS), num, font=f, fill=DIM + (255,), anchor="lm")
    else:
        d.text((x0, h / 2 * SS), prefix.rstrip(), font=f, fill=DIM + (255,), anchor="lm")
        d.text((x_num + d.textlength(num + "  ", font=f), h / 2 * SS), "RPM", font=f, fill=DIM + (255,), anchor="lm")
    return done(big, w, h)


def build_images():
    images = {}
    for n in range(17):   # the tachometer's two halves (models 54 and 59): ticks 1-16 and 17-32
        images[55800 + n] = tachometer(n, 0, 16)
        images[55833 + n] = tachometer(n, 16, 16)
    for n in range(14):
        images[55866 + n] = lights(n)
    for i, rpm in enumerate(TARGETS):
        images[55701 + i] = small_text(TARGET_LABEL[2:], str(rpm), (240, 170, 170), 20)
        images[55721 + i] = target_marker(rpm)
        images[55741 + i] = status_part(rpm, True)
    images[55760] = status_part(TARGETS[10], False)
    images[55930] = small_text(STATUS[2:], "NO DATA", DIM, 17)
    images[55761], images[55762] = speed_legend("MPH"), speed_legend("KM/H")
    images[55763] = Image.new("RGBA", (1, 1), (0, 0, 0, 0))   # nothing (the status number with no data)
    for g, c in enumerate("0123456789- "):
        images[55890 + g] = glyph(c, WHITE)
        images[55902 + g] = glyph(c, (255, 66, 76))
        images[DIGIT_HALF + g] = glyph(c, WHITE, half=True)
    images[55914], images[55915] = flag(False), flag(True)
    for lit in range(SPEED_TICKS + 1):
        images[55951 + lit] = speed_scale(lit)
    images[55916], images[55917] = wing_frame(False), wing_frame(True)
    images[55918], images[55919] = centre_frame(True), centre_frame(False)
    return images


def write_zip(images):
    with zipfile.ZipFile(ZIP) as old:
        kept = {n: old.read(n) for n in old.namelist() if n == "55950.png"}
    tmp = ZIP.with_suffix(".tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as out:
        for name, data in kept.items():   # the list preview, also made small
            out.writestr(name, small_png(Image.open(io.BytesIO(data))))
        for image_id in sorted(images):
            out.writestr(f"{image_id}.png", small_png(images[image_id]))   # tools/png_small.py
    tmp.replace(ZIP)
    check_size(ZIP)


def set_geometry(block, x, y, w, h):
    for prop, val in ((20, x), (21, y), (9, w), (10, h)):
        block, n = re.subn(r'(<property id="%d" value=")[^"]*(")' % prop, r"\g<1>%d\g<2>" % val, block)
        assert n == 1, prop
    return block


def layout():
    """Positions on page 100 (component id = 200 + model - 54, as make_drive_apps.py numbers them)."""
    geo = {54: RIGHT + (WING_W, WING_H), 59: RIGHT + (WING_W, WING_H), 68: RIGHT + (WING_W, WING_H), 65: RIGHT + (WING_W, WING_H),
           64: LEFT + (WING_W, WING_H), 66: CENTRE_TOP, 67: CENTRE_BOTTOM, 55: LIGHTS, 57: FLAG,
           56: TARGET_LABEL, 69: STATUS, 58: LEFT + (WING_W, WING_H), 73: LEGEND, 74: STATUS}
    for i in range(4):
        geo[60 + i] = (RPM_DIGITS_X + i * GLYPH_W, DIGITS_Y, DIGIT_PIC_W, GLYPH_H)
    for i in range(3):
        geo[70 + i] = (SPEED_DIGITS_X + i * GLYPH_W, DIGITS_Y, DIGIT_PIC_W, GLYPH_H)
    design = plain_page.design_xml("MShift")   # the full page as designed (plugin/MShift.xml is the plain page)
    raw = design.read_bytes()
    crlf = b"\r\n" in raw
    t = raw.decode("utf-8").replace("\r\n", "\n")
    start = t.index('<hmiState id="100"')
    end = t.index("</hmiState>", start)
    page = t[start:end]
    if 'model="58"' not in page:   # the live speed scale, straight after the left wing frame so it draws over it
        m = re.search(r'\n( *)<image id="210" model="64">.*?</image>\n', page, re.S)
        indent = m.group(1)
        scale = (f'{indent}<image id="204" model="58">\n{indent}  <properties>\n'
                 f'{indent}    <property id="20" value="0" />\n{indent}    <property id="21" value="0" />\n'
                 f'{indent}    <property id="9" value="0" />\n{indent}    <property id="10" value="0" />\n'
                 f'{indent}    <property id="2" value="false" />\n{indent}    <property id="3" value="true" />\n'
                 f'{indent}  </properties>\n{indent}</image>\n')
        page = page[:m.end()] + scale + page[m.end():]
    if 'model="69"' not in page:   # the status line, last so it draws on top
        indent = re.search(r'\n( *)<image id="216"', page).group(1)
        strip = (f'{indent}<image id="215" model="69">\n{indent}  <properties>\n'
                 f'{indent}    <property id="20" value="0" />\n{indent}    <property id="21" value="0" />\n'
                 f'{indent}    <property id="9" value="0" />\n{indent}    <property id="10" value="0" />\n'
                 f'{indent}    <property id="2" value="false" />\n{indent}    <property id="3" value="true" />\n'
                 f'{indent}  </properties>\n{indent}</image>\n')
        close = page.rindex("</components>")
        line_start = page.rindex("\n", 0, close) + 1
        page = page[:line_start] + strip + page[line_start:]
    if 'model="59"' not in page:   # the tachometer's upper half, straight after the lower half (component 200)
        m = re.search(r'\n( *)<image id="200" model="54">.*?</image>', page, re.S)
        indent = m.group(1)
        half = (f'\n{indent}<image id="205" model="59">\n{indent}  <properties>\n'
                f'{indent}    <property id="20" value="0" />\n{indent}    <property id="21" value="0" />\n'
                f'{indent}    <property id="9" value="0" />\n{indent}    <property id="10" value="0" />\n'
                f'{indent}    <property id="2" value="false" />\n{indent}    <property id="3" value="true" />\n'
                f'{indent}  </properties>\n{indent}</image>')
        page = page[:m.end()] + half + page[m.end():]
    for model in (73, 74):   # the speed legend and the status line's number (2026-11-26), drawn last
        if f'model="{model}"' not in page:
            indent = re.search(r'\n( *)<image id="216"', page).group(1)
            block = (f'{indent}<image id="{200 + model - 54}" model="{model}">\n{indent}  <properties>\n'
                     f'{indent}    <property id="20" value="0" />\n{indent}    <property id="21" value="0" />\n'
                     f'{indent}    <property id="9" value="0" />\n{indent}    <property id="10" value="0" />\n'
                     f'{indent}    <property id="2" value="false" />\n{indent}    <property id="3" value="true" />\n'
                     f'{indent}  </properties>\n{indent}</image>\n')
            close = page.rindex("</components>")
            line_start = page.rindex("\n", 0, close) + 1
            page = page[:line_start] + block + page[line_start:]
    tach = re.search(r'\n *<image id="200" model="54">.*?</image>', page, re.S)
    upper = re.search(r'\n *<image id="205" model="59">.*?</image>', page, re.S)
    frame = re.search(r'\n *<image id="211" model="65">.*?</image>', page, re.S)
    if tach.start() < frame.start():   # lit ticks over the frame's unlit ones
        block = page[tach.start():upper.end()]
        page = page[:tach.start()] + page[upper.end():]
        frame = re.search(r'\n *<image id="211" model="65">.*?</image>', page, re.S)
        page = page[:frame.end()] + block + page[frame.end():]
    for model, box in geo.items():
        m = re.search(r'<image id="%d" model="%d">.*?</properties>' % (200 + model - 54 if model != 69 else 215, model),
                      page, re.S)
        assert m, model
        page = page[:m.start()] + set_geometry(m.group(0), *box) + page[m.end():]
    t = t[:start] + page + t[end:]
    for i, glyph_index in enumerate((10, 10, 11)):   # speed is centred: no data = "--" in the half-shifted set
        t = re.sub(r'<imageIdModel id="%d" imageId="\d+" ?/>' % (70 + i),
                   '<imageIdModel id="%d" imageId="%d" />' % (70 + i, DIGIT_HALF + glyph_index), t)
    if '<imageIdModel id="59"' not in t:
        m = re.search(r'\n( *)<imageIdModel id="54" imageId="\d+" ?/>', t)
        t = t[:m.end()] + f'\n{m.group(1)}<imageIdModel id="59" imageId="55833" />' + t[m.end():]
    if '<imageIdModel id="58"' not in t:
        m = re.search(r'\n( *)<imageIdModel id="57" imageId="\d+" ?/>', t)
        t = t[:m.end()] + f'\n{m.group(1)}<imageIdModel id="58" imageId="55951" />' + t[m.end():]
    if '<imageIdModel id="69"' not in t:
        m = re.search(r'\n( *)<imageIdModel id="68" imageId="\d+" ?/>', t)
        t = t[:m.end()] + f'\n{m.group(1)}<imageIdModel id="69" imageId="55930" />' + t[m.end():]
    for model, image in ((73, 55761), (74, 55763), (56, 55701 + DEFAULT_TARGET), (68, 55721 + DEFAULT_TARGET)):
        if f'<imageIdModel id="{model}"' in t:
            t = re.sub(r'<imageIdModel id="%d" imageId="\d+" ?/>' % model,
                       f'<imageIdModel id="{model}" imageId="{image}" />', t)
        else:
            m = re.search(r'\n( *)<imageIdModel id="72" imageId="\d+" ?/>', t)
            t = t[:m.end()] + f'\n{m.group(1)}<imageIdModel id="{model}" imageId="{image}" />' + t[m.end():]
    t = settings(t)
    if crlf:
        t = t.replace("\n", "\r\n")
    design.write_bytes(t.encode("utf-8"))


DEFAULT_TARGET = 10   # src/shift_assets.h kDefaultTarget (6,500 of 5,500-7,000)
TARGET_ACTION, MPH_ACTION, KMH_ACTION, UNITS_PAGE_ACTION = 80, 96, 97, 46
REAL_ACTION, DIAL_ACTION = 98, 99   # which speed is shown (src/mshift.cpp setDial)


def settings(t):
    """The settings (2026-11-26): OPTIONS > "Shift light setting" (page 101: 5,500-7,000 RPM, actions 80-95) and
    OPTIONS > "Speed units" (page 102: mph / km/h, actions 96 / 97). Labels: model 53 (shift light), 75 (units)."""
    actions = ['<hmiAction id="10" target="100" />', '<hmiAction id="40" target="101" />',
               f'<hmiAction id="{UNITS_PAGE_ACTION}" target="102" />']
    actions += [f'<raAction id="{TARGET_ACTION + i}" />' for i in range(len(TARGETS))]
    actions += [f'<raAction id="{a}" />' for a in (MPH_ACTION, KMH_ACTION, REAL_ACTION, DIAL_ACTION)]
    m = re.search(r'\n( *)<actions>.*?</actions>', t, re.S)
    ind = m.group(1)
    t = t[:m.start()] + f"\n{ind}<actions>\n" + "".join(f"{ind}  {a}\n" for a in actions) + f"{ind}</actions>" + t[m.end():]
    if '<raDataModel id="75"' not in t:
        m = re.search(r'\n( *)<raDataModel id="53" modelType="Richtext" ?/>', t)
        t = t[:m.end()] + f'\n{m.group(1)}<raDataModel id="75" modelType="Richtext" />' + t[m.end():]
    m = re.search(r'\n( *)<optionComponents>.*?</optionComponents>', t, re.S)
    ind = m.group(1)
    t = (t[:m.start()] + f'\n{ind}<optionComponents>\n{ind}  <button id="30" action="40" text="Shift light setting" />\n'
         f'{ind}  <button id="31" action="{UNITS_PAGE_ACTION}" text="Speed units" />\n{ind}</optionComponents>' + t[m.end():])
    m = re.search(r'\n( *)<hmiState id="101".*?</hmiState>(\n *<hmiState id="102".*?</hmiState>)?', t, re.S)
    ind = m.group(1)
    rows = [f'{ind}    <label id="300" model="53" />']
    rows += [f'{ind}    <button id="{301 + i}" action="{TARGET_ACTION + i}" text="{rpm:,} RPM" />'
             for i, rpm in enumerate(TARGETS)]
    units = [f'{ind}    <label id="320" model="75" />', f'{ind}    <button id="321" action="{MPH_ACTION}" text="mph" />',
             f'{ind}    <button id="322" action="{KMH_ACTION}" text="km/h" />',
             f'{ind}    <button id="323" action="{REAL_ACTION}" text="Real speed" />',
             f'{ind}    <button id="324" action="{DIAL_ACTION}" text="Speed like the dial" />']
    block = (f'\n{ind}<hmiState id="101" parentId="100" text="Shift light setting">\n{ind}  <components>\n' +
             "\n".join(rows) + f'\n{ind}  </components>\n{ind}</hmiState>\n'
             f'{ind}<hmiState id="102" parentId="100" text="Speed units">\n{ind}  <components>\n' +
             "\n".join(units) + f'\n{ind}  </components>\n{ind}</hmiState>')
    return t[:m.start()] + block + t[m.end():]


def write_assets_header():
    """src/shift_assets.h, the image IDs and targets src/mshift.cpp uses. Written here since 2026-11-26 (it was
    tools/make_drive_apps.py's), so it always matches the images this script makes."""
    values = (("kBarBase", 55800), ("kLightBase", 55866), ("kDigitBase", 55890), ("kDigitWarn", 55902),
              ("kShiftOff", 55914), ("kShiftOn", 55915), ("kTargetBase", 55701), ("kMarkBase", 55721),
              ("kStatusNumberBase", 55741), ("kStatusTarget", 55760), ("kStatusNoData", 55930),
              ("kStatusNumberNone", 55763), ("kLegendMph", 55761), ("kLegendKmh", 55762),
              ("kShiftTargetMin", TARGETS[0]), ("kShiftTargetStep", TARGETS[1] - TARGETS[0]),
              ("kShiftTargetCount", len(TARGETS)), ("kDefaultTarget", DEFAULT_TARGET),
              ("kGearModel", GEAR_MODEL), ("kGearBase", GEAR_BASE), ("kGearWarn", GEAR_WARN),
              ("kStatusShift", STATUS_SHIFT), ("kDigitHalf", DIGIT_HALF))
    text = "// Generated by tools/make_mshift_art.py.\n" + "".join(
        f"static const unsigned {name} = {value}u;\n" for name, value in values)
    (ROOT / "src" / "shift_assets.h").write_text(text, encoding="utf-8", newline="\n")


def range_pack():
    """Another rev range: the full-screen pack alone, with this range's shift points in place of the 8,000 ones."""
    imgs = build_images()
    ids = [b + i for b in (55701, 55721, 55741) for i in range(len(TARGETS))] + [55760]
    import fs_header
    import make_screen_pack
    extra = gear_pictures()
    gear_none = GEAR_BASE + GEAR_CHARS.index("-")
    return make_screen_pack.build(
        "MShift", 0x08090B, pictures={k: v for k, v in extra.items() if k != gear_none},
        extras=[fs_header.pack_extra("Shift"), (GEAR_MODEL, GEAR[0] + SCREEN_DX) + GEAR[1:] + (gear_none, extra[gear_none])],
        dx=SCREEN_DX, replace={i: Image.open(io.BytesIO(small_png(imgs[i]))) for i in ids}, suffix=f"_{TOP}")


if __name__ == "__main__":
    if TOP != 8000:
        pack, count, ncomp = range_pack()
        raise SystemExit(f"MShift art, 0-{TOP} RPM: {pack.name} {count} pictures")
    imgs = build_images()
    # The plain iDrive page (tools/plain_page.py): full-screen background + header, the only thing page 100 shows.
    imgs[plain_page.IMAGE_ID] = plain_page.picture("MShift", "Shift", 0x08090B)
    write_zip(imgs)
    layout()
    write_assets_header()
    import fs_header          # full-screen only: the M stripes + "Shift" top left (owner approved 2026-11-26)
    import make_screen_pack   # the full-screen picture pack is the same page: rebuilt with every art change
    extra = gear_pictures()
    gear_none = GEAR_BASE + GEAR_CHARS.index("-")   # the gear model's default: no gear yet
    pack, count, ncomp = make_screen_pack.build(
        "MShift", 0x08090B, pictures={k: v for k, v in extra.items() if k != gear_none},
        extras=[fs_header.pack_extra("Shift"), (GEAR_MODEL, GEAR[0] + SCREEN_DX) + GEAR[1:] + (gear_none, extra[gear_none])],
        dx=SCREEN_DX)
    plain_page.write_plugin_xml("MShift")   # installed XML: page 100 = the plain picture, after the pack is built
    print(f"MShift art: {len(imgs)} images, layout updated; target label at {TARGET_LABEL}; {pack.name} {count} pictures")
