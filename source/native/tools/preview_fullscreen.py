"""Design previews for the full-screen dashboards and the new settings (2026-11-26, not built).

Builds the pictures from the approved art code itself (make_mshift_art.py, make_mtemps_art.py), changing only
what a setting changes: the speed legend (MPH / KM/H), the shift-light target, the temperature unit and its
targets. Pages are composed the way the page renderers do, from plugin/*.xml. Full-screen frames differ from
today's page only in what the screen shows around them (no iDrive title bar or side strip) and in finer live
values (RPM in 10 RPM steps).

Usage: python tools/preview_fullscreen.py <output folder>"""
import io
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image

TOOLS = Path(__file__).resolve().parent
NATIVE = TOOLS.parent
OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TOOLS))


def load(name, subs):
    """The art script with a few literal substitutions, run as a module (its __main__ block does not run)."""
    src = (TOOLS / name).read_text(encoding="utf-8")
    for old, new in subs:
        assert old in src, (name, old)
        src = src.replace(old, new)
    ns = {"__name__": "preview_" + name, "__file__": str(TOOLS / name)}
    exec(compile(src, name, "exec"), ns)
    return ns


def page(xml_name):
    design = NATIVE / "tools" / "layouts" / xml_name   # full-screen apps: the page as designed (plain_page.py)
    app = ET.parse(design if design.exists() else NATIVE / "plugin" / xml_name).getroot().find("pluginApp")
    defaults = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
    state = next(s for s in app.find("hmiStates") if s.get("id") == "100")
    return defaults, state


def compose(state, models, images, background, skip=(), extra=()):
    canvas = Image.new("RGBA", (1280, 480), background)
    for c in state.find("components"):
        if c.tag != "image" or int(c.get("model")) in skip:
            continue
        p = {int(x.get("id")): x.get("value") for x in c.iter("property")}
        x, y, w, h = int(p.get(20, 0)), int(p.get(21, 0)), int(p.get(9, 0)), int(p.get(10, 0))
        pic = images[models[int(c.get("model"))]].convert("RGBA")
        if pic.size not in ((w, h), (1, 1)):
            pic = pic.resize((w, h))
        canvas.alpha_composite(pic, (x, y))
    for pic, at in extra:
        canvas.alpha_composite(pic.convert("RGBA"), at)
    return canvas.convert("RGB")


# ---------------- MShift ----------------
SHIFT_DEFAULTS, SHIFT_PAGE = page("MShift.xml")
_shift_art = {}


def shift_images(unit, target):
    key = (unit, target)
    if key not in _shift_art:
        subs = [("TARGETS = (5800, 6000, 6250, 6500, 6700)", f"TARGETS = ({target},)")]
        if unit == "kmh":
            subs.append(('2.0 * GLYPH_W, "MPH"', '2.0 * GLYPH_W, "KM/H"'))
            subs.append(('"MPH", font=font(20 * SS, False)', '"KM/H", font=font(20 * SS, False)'))
        _shift_art[key] = load("make_mshift_art.py", subs)["build_images"]()
    return _shift_art[key]


def digits(models, first, width, text, base, centre):
    offset = 0 if len(text) >= width else (width - len(text)) if centre == "right" else (width - len(text)) // 2
    for i in range(width):
        c = text[i - offset] if offset <= i < offset + len(text) else " "
        models[first + i] = base + (11 if c == " " else 10 if c == "-" else int(c))


def mshift(rpm, kph, unit="mph", target=6500):
    """One full-screen MShift frame: as src/mshift.cpp, but RPM shown in 10 RPM steps and speed in the unit."""
    images = shift_images(unit, target)
    models = dict(SHIFT_DEFAULTS)
    shift = rpm >= target
    models[57] = 55915 if shift else 55914
    models[56], models[68], models[69] = 55880, 55920, 55925
    bars = min(32, (rpm + 125) // 250) if rpm > 0 else 0
    models[54], models[59] = 55800 + min(bars, 16), 55833 + max(0, bars - 16)
    approach = rpm - (target - 2000)
    models[55] = 55866 + (13 if shift else approach * 12 // 2000 if approach > 0 else 0)
    digits(models, 60, 4, str(min(9999, (rpm + 5) // 10 * 10)), 55902 if shift else 55890, True)
    speed = kph if unit == "kmh" else round(kph * 0.621371)
    digits(models, 70, 3, str(speed), 55890, "right")
    top = 260 if unit == "kmh" else 160   # the speed scale's full sweep in the chosen unit
    models[58] = 55951 + min(45, round(speed * 45 / top))
    return compose(SHIFT_PAGE, models, images, (8, 9, 11, 255))


# ---------------- MTemps ----------------
TEMPS_DEFAULTS, TEMPS_PAGE = page("MTemps.xml")
_temps_art = {}
C_TARGET, C_WARN = (85, 75, 40), (130, 110, 115)


def temps_images(unit):
    """The app's pictures; since 2026-12-09 one set serves both units (the unit is a cell picture, src/mtemps.cpp)."""
    if not _temps_art:
        _temps_art["all"] = load("make_mtemps_art.py", [])["build_images"]()
    return _temps_art["all"]


def bar_step(i, c):
    if c <= 0:
        return 0
    if c < C_TARGET[i]:
        return int(c * 14 / C_TARGET[i])
    if c < C_WARN[i]:
        return min(19, 15 + int((c - C_TARGET[i]) * 5 / (C_WARN[i] - C_TARGET[i])))
    return 20


def mtemps(celsius, unit="C", guide=58162):
    images = temps_images(unit)
    models = dict(TEMPS_DEFAULTS)
    extra = []
    for i, c in enumerate(celsius):
        shown = round(c * 9 / 5 + 32) if unit == "F" else round(c)
        models.update(temps_cells(i, str(shown), unit))
        models[60 + i] = 58100 + bar_step(i, c)
    models[54] = guide
    if unit == "F":   # the Fahrenheit page and target labels (as src/mtemps.cpp writes them)
        models[65] = 58151
        for k, t in enumerate(C_TARGET):
            models[88 + k] = 58760 + (t - 30) // 5
    return compose(TEMPS_PAGE, models, images, (0, 0, 0, 255), (), extra)


def temps_cells(i, text, unit):
    """src/mtemps.cpp's four centred cells (2026-12-09): the digits and the unit; odd counts in the half-shifted set."""
    glyphs = [10 if ch == "-" else int(ch) for ch in text[:3]] + [13 if unit == "F" else 12]
    start, base = (4 - len(glyphs)) // 2, 58720 if len(glyphs) % 2 else 58700
    cells = (70 + 3 * i, 71 + 3 * i, 72 + 3 * i, 79 + 3 * i)
    return {m: base + (glyphs[k - start] if start <= k < start + len(glyphs) else 11) for k, m in enumerate(cells)}


if __name__ == "__main__":
    mshift(5230, 105, "mph", 6500).save(OUT / "MShift_fullscreen_mph.png")
    mshift(5230, 105, "kmh", 6500).save(OUT / "MShift_fullscreen_kmh.png")
    mshift(6420, 132, "kmh", 6400).save(OUT / "MShift_fullscreen_target_6400_shift.png")
    mtemps((64, 72, 38), "C").save(OUT / "MTemps_fullscreen_celsius.png")
    mtemps((64, 72, 38), "F").save(OUT / "MTemps_fullscreen_fahrenheit.png")
    # A 3 s sweep, 25 frames a second, to show the 10 RPM readout moving (scaled down for size).
    frames = []
    for f in range(75):
        rpm = 1500 + f * 73
        frames.append(mshift(rpm, 40 + f, "mph", 6500).resize((960, 360), Image.LANCZOS)
                      .quantize(colors=128, method=Image.Quantize.MEDIANCUT))
    frames[0].save(OUT / "MShift_fullscreen_sweep.gif", save_all=True, append_images=frames[1:], duration=40, loop=0)
    print("ok")
