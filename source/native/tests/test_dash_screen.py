"""The full-screen MTemps, MBoost and MLaunch program (src/dash_screen.c), host build with the Screen /
LayerManagerControl stand-ins. For each app it sends the page's values the way the plugin will, and compares the
frame with the approved look: the page as the page renderers draw it from tools/layouts/<App>.xml, with the
full-screen header, MBoost and MLaunch scaled under the band (tools/preview_fs_header.py with_header). Also: hide is
immediate and see-through, quit restores the render order, no "show" for 1 s hides.
Usage: python -E -s tests/test_dash_screen.py   (needs build/dash-screen and plugin/<App>_screen.pak)"""
import io
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageChops, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
import make_dash_pack  # noqa: E402
import preview_fs_header  # noqa: E402

BINARY = NATIVE / "build" / ("dash-screen.exe" if os.name == "nt" else "dash-screen")
MAGIC = 0x48534144
PORTS = {"MTemps": (42881, 42882, 1303), "MBoost": (42883, 42884, 1304), "MLaunch": (42885, 42886, 1305)}


def page(app):
    root = ET.parse(NATIVE / "tools" / "layouts" / f"{app}.xml").getroot().find("pluginApp")
    defaults = {int(m.get("id")): int(m.get("imageId")) for m in root.find("models") if m.tag == "imageIdModel"}
    state = next(s for s in root.find("hmiStates") if s.get("id") == "100")
    return defaults, list(state.find("components"))


def reference(app, models, texts):
    """The page as the renderers draw it (images in order, then the labels), then the full-screen header."""
    defaults, comps = page(app)
    m = dict(defaults)
    m.update(models)
    images = zipfile.ZipFile(NATIVE / "plugin" / f"{app}_ALL_Images.zip")
    cfg = make_dash_pack.APPS[app]
    bg = cfg["background"]
    canvas = Image.new("RGBA", (1280, 480), ((bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 255))
    draw = ImageDraw.Draw(canvas)
    for c in comps:
        if c.tag != "image":
            continue
        p = {int(x.get("id")): int(x.get("value")) for x in c.iter("property") if x.get("value").lstrip("-").isdigit()}
        pic = Image.open(io.BytesIO(images.read(f"{m[int(c.get('model'))]}.png"))).convert("RGBA")
        if pic.size == (1, 1):
            continue
        canvas.alpha_composite(pic, (p.get(20, 0), p.get(21, 0)))
    alert = cfg.get("alert")
    for c in comps:
        if c.tag != "label" or int(c.get("model")) not in cfg["labels"] or not texts.get(int(c.get("model"))):
            continue
        p = {int(x.get("id")): int(x.get("value")) for x in c.iter("property") if x.get("value").lstrip("-").isdigit()}
        x, y, w, h = p.get(20, 0), p.get(21, 0), p.get(9, 0), p.get(10, 0)
        size, bold, colour, anchor, align, alert_colour = cfg["labels"][int(c.get("model"))]
        if alert_colour and alert and m.get(alert[0]) == alert[1]:
            colour = alert_colour
        font = ImageFont.truetype(str(make_dash_pack.FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)
        text = texts[int(c.get("model"))]
        if anchor == "la":
            tx = x + (w - draw.textlength(text, font=font)) / 2 if align == 1 else x
            draw.text((tx, y + (h - size) / 2 - 2), text, font=font, fill=colour)
        else:
            draw.text((x, y + h / 2), text, font=font, fill=colour, anchor="lm")
    out = preview_fs_header.with_header(canvas, cfg["name"], cfg["room"]).convert("RGB")
    if app == "MBoost":   # the page under the band 28 px to the right: as much black left as right
        rows = out.crop((0, 44, 1252, 480))
        out.paste((bg >> 16 & 255, bg >> 8 & 255, bg & 255), (0, 44, 1280, 480))
        out.paste(rows, (28, 44))
    return out


def mlaunch_reference(models, texts):
    """Split Stealth MLaunch as the layout tool draws it: the pack's components in order with their pictures, the
    texts in Arial at their places and alignment, then the header."""
    import make_mlaunch_fullscreen as ml
    import fs_header
    images = {ml.P_PAGE: ml.page_picture(), ml.P_ABORT_TIME: ml.abort_time_picture(), ml.P_RING: ml.fs_tiles.ring(*ml.TILES[0][2:]),
              ml.P_UNIT_MPH: ml.unit_picture("MPH"), ml.P_UNIT_KMH: ml.unit_picture("KM/H")}
    for i, c in enumerate(ml.STATE_COLOURS):
        images[ml.P_STATE_BAR0 + i] = Image.new("RGBA", (1280, 3), c + (255,))
    for i, lit in enumerate(ml.TREE):
        images[ml.P_TREE0 + i] = ml.tree_picture(lit)
    for i, name in enumerate(ml.MODE_NAMES):
        images[ml.P_MODE0 + i] = ml.label_picture(ml.MODE_BOX, name, ml.DIM, "lm")
    for i, (word, colour) in enumerate(ml.WORDS):
        images[ml.P_WORD0 + i] = ml.label_picture(ml.WORD_BOX, word, colour, "rm")
    for s, modes in enumerate(ml.SETS):
        for k, mode in enumerate(modes):
            for chosen in (0, 1):
                images[ml.P_TILE0 + 8 * s + 2 * k + chosen] = ml.tile_picture(ml.MODE_NAMES[mode], chosen)
    for c, colour in enumerate(ml.BAR_COLOURS):
        for steps in range(ml.BAR_STEPS + 1):
            images[ml.P_BAR0 + 32 * c + steps] = ml.bar_picture(colour, steps)
    p = ml.fs_tiles.RING_PAD
    comps = [(ml.M_PAGE, 0, 0), (ml.M_STATE_BAR, 0, ml.BAND), (ml.M_TREE,) + ml.TREE_BOX[:2], (ml.M_BAR,) + ml.BAR_BOX[:2],
             (ml.M_UNIT,) + ml.UNIT_BOX[:2], (ml.M_MODE,) + ml.MODE_BOX[:2], (ml.M_WORD,) + ml.WORD_BOX[:2],
             (ml.M_ABORT_TIME,) + ml.TIME_BOX[:2]]
    comps += [(ml.M_TILE0 + k, x, y) for k, (x, y, _, _) in enumerate(ml.TILES)]
    comps += [(ml.M_RING0 + k, x - p, y - p) for k, (x, y, _, _) in enumerate(ml.TILES)]
    shown = {ml.M_PAGE: ml.P_PAGE, ml.M_STATE_BAR: ml.P_BLANK, ml.M_TREE: ml.P_TREE0, ml.M_BAR: ml.P_BAR0,
             ml.M_UNIT: ml.P_UNIT_MPH, ml.M_MODE: ml.P_MODE0, ml.M_WORD: ml.P_WORD0 + 6, ml.M_ABORT_TIME: ml.P_BLANK}
    shown.update({ml.M_TILE0 + k: ml.P_TILE0 + 2 * k for k in range(4)})
    shown.update({ml.M_RING0 + k: ml.P_BLANK for k in range(4)})
    shown.update(models)
    bg = ml.BG
    canvas = Image.new("RGBA", (1280, 480), ((bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 255))
    for model, x, y in comps:
        pic = images.get(shown[model])
        if pic is not None:
            canvas.alpha_composite(pic.convert("RGBA"), (x, y))
    draw = ImageDraw.Draw(canvas)
    places = {ml.T_TIME: (290, 190, 560, ml.STYLE_TIME, 2), ml.T_TIME_GOLD: (290, 190, 560, ml.STYLE_TIME_GOLD, 2),
              ml.T_SPEED: (960, 132, 190, ml.STYLE_SPEED, 2), ml.T_BEST: (1040, ml.RECORD_Y[0], 200, ml.STYLE_RECORD_GOLD, 2),
              ml.T_LAST: (1040, ml.RECORD_Y[1], 200, ml.STYLE_RECORD, 2), ml.T_PREV: (1040, ml.RECORD_Y[2], 200, ml.STYLE_RECORD, 2),
              ml.T_THIRD: (1040, ml.RECORD_Y[3], 200, ml.STYLE_RECORD, 2), ml.T_SPLIT: (290, 345, 220, ml.STYLE_RESULT, 1),
              ml.T_PEAK: (490, 345, 220, ml.STYLE_RESULT, 1), ml.T_GAP_GOOD: (690, 345, 220, ml.STYLE_GOOD, 1),
              ml.T_GAP_BAD: (690, 345, 220, ml.STYLE_BAD, 1)}
    for model, text in texts.items():
        x, y, w, (size, bold, colour, _), align = places[model]
        font = ImageFont.truetype(str(make_dash_pack.FONTS / ("arialbd.ttf" if bold else "arial.ttf")), size)
        width = sum(round(font.getlength(ch)) for ch in text)   # the program advances glyph by glyph
        tx = x + (w - width if align == 2 else (w - width) / 2 if align == 1 else 0)
        for ch in text:
            draw.text((tx, y), ch, font=font, fill=colour, anchor="lm")
            tx += round(font.getlength(ch))
    canvas.alpha_composite(fs_header.header_for("MLaunch", "Launch").convert("RGBA"), (0, 0))
    return canvas.convert("RGB")


def packet(command, seq, models=None, texts=None):
    words = [MAGIC, command, seq, 0]
    n = 0
    for model, image in (models or {}).items():
        words += [model, 0, image]
        n += 1
    for model, text in (texts or {}).items():
        raw = text.encode("latin-1")
        words += [model, 1, len(raw)]
        raw += b"\0" * (-len(raw) % 4)
        words += list(struct.unpack(f"<{len(raw) // 4}I", raw))
        n += 1
    words[3] = n
    return struct.pack(f"<{len(words)}I", *words)


def differences(got, want):
    diff = ImageChops.difference(got, want)
    worst = max(hi for _, hi in diff.getextrema())
    mean = sum(sum(i * k for i, k in enumerate(diff.getchannel(c).histogram())) for c in range(3)) / (1280 * 480 * 3)
    return worst, mean


class DashScreenTest(unittest.TestCase):
    def start(self, app, layer=None, buttons=None, pack=None, extra=()):
        control, status, surface = PORTS[app]
        self.dir = tempfile.mkdtemp(prefix="dash_screen_")
        self.status = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.status.bind(("127.0.0.1", status))
        self.status.settimeout(0.05)
        self.send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.control = control
        self.proc = subprocess.Popen([str(BINARY), "--app", app, "--pack", str(pack or NATIVE / "plugin" / f"{app}_screen.pak"),
                                      "--port", str(control), "--status", str(status), "--surface", str(surface), *extra],
                                     env=dict(os.environ, SCREEN_FAKE_DIR=self.dir,
                                              **({"SCREEN_FAKE_LAYER": layer} if layer else {}),
                                              **({"ID6_FAKE_BUTTONS": str(buttons)} if buttons else {})))
        time.sleep(0.5)

    def tearDown(self):
        self.send.sendto(packet(3, 0), ("127.0.0.1", self.control))
        try:
            self.proc.wait(5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        self.status.close()
        self.send.close()

    def show(self, seconds, seq, models=None, texts=None):
        seen = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.send.sendto(packet(1, seq, models, texts), ("127.0.0.1", self.control))
            time.sleep(0.05)
            seen += self.states()
        time.sleep(0.15)
        return seen + self.states()

    def states(self):
        out = []
        while True:
            try:
                data = self.status.recv(64)
            except (socket.timeout, BlockingIOError):
                return out
            out.append(struct.unpack("<III", data)[1:])

    def frame(self):
        return Image.open(Path(self.dir) / "frame.ppm").convert("RGB")

    def check(self, app, models, texts, worst_max, mean_max):
        got, want = self.frame(), reference(app, models, texts)
        worst, mean = differences(got, want)
        self.assertLess(mean, mean_max, f"{app}: mean {mean:.2f} worst {worst}")
        self.assertLessEqual(worst, worst_max, f"{app}: mean {mean:.2f} worst {worst}")

    def test_mlaunch(self):
        """Split Stealth (owner-approved 2026-11-30): a new best in 0-60 mph, drawn by the program from the pack
        against the layout tool's own pictures and Arial text (tools/make_mlaunch_fullscreen.py)."""
        import make_mlaunch_fullscreen as ml
        self.start("MLaunch")
        m = {ml.M_WORD: ml.P_WORD0 + 4, ml.M_STATE_BAR: ml.P_STATE_BAR0 + 3, ml.M_TREE: ml.P_TREE0 + 3,
             ml.M_BAR: ml.P_BAR0 + 32 * 2 + ml.BAR_STEPS, ml.M_MODE: ml.P_MODE0, ml.M_UNIT: ml.P_UNIT_MPH,
             ml.M_ABORT_TIME: ml.P_BLANK, ml.M_RING0: ml.P_RING, ml.M_TILE0: ml.P_TILE0 + 1}
        texts = {ml.T_TIME_GOLD: "4.62", ml.T_SPEED: "63", ml.T_BEST: "4.62 s", ml.T_LAST: "4.62 s",
                 ml.T_PREV: "4.81 s", ml.T_THIRD: "4.88 s", ml.T_SPLIT: "0-30 1.92 s", ml.T_PEAK: "PEAK 63 MPH",
                 ml.T_GAP_GOOD: "-0.12 s"}
        self.assertIn((1, 1), self.show(0.8, 1, m, texts))
        got, want = self.frame(), mlaunch_reference(m, texts)
        got.save(Path(tempfile.gettempdir()) / "mlaunch_split_stealth_got.png")
        worst, mean = differences(got, want)
        self.assertLess(mean, 1.0, f"MLaunch: mean {mean:.2f} worst {worst}")   # glyph-by-glyph text vs PIL's
        self.send.sendto(packet(2, 2), ("127.0.0.1", self.control))
        time.sleep(0.25)
        self.assertIn((0, 2), self.states())
        self.assertEqual((Path(self.dir) / "posts.txt").read_text().split()[1], "clear")

    def test_mboost(self):
        self.start("MBoost")
        texts = {119: "OK - ALL SYSTEMS NORMAL"}
        captions = ["OIL TEMP", "COOLANT", "TRANS TEMP", "INTAKE AIR", "OIL PRESS.", "RAIL PRESS.", "TIMING", "AFR", "BOOST"]
        values = ["102 \xb0C", "94 \xb0C", "88 \xb0C", "34 \xb0C", "61.0 psi", "2611 psi", "12.5 deg", "14.7", "22.5"]
        for i in range(9):
            texts[370 + i] = captions[i]
            texts[300 + i] = values[i]
        m = {320: 55000 + 3 * 16 + 9, 321: 55000 + 3 * 16 + 12}
        self.assertIn((1, 1), self.show(0.8, 1, m, texts))
        self.check("MBoost", m, texts, 255, 3.6)   # text drawn sharp at the scaled size, not shrunk
        frame = Image.open(Path(self.dir) / "frame.ppm").convert("L").crop((0, 60, 1280, 480))
        box = frame.point(lambda v: 255 if v > 45 else 0).getbbox()
        self.assertLessEqual(abs(box[0] - (1280 - box[2])), 4, box)   # as much black left as right (owner 2026-12-21)
        # The alert: banner text in light red while model 68 shows the alert strip.
        m2 = dict(m)
        m2[68] = 58399
        t2 = dict(texts)
        t2[119] = "COOLANT HOT"
        self.show(0.5, 2, m2, t2)
        self.check("MBoost", m2, t2, 255, 3.6)

    def test_mtemps(self):
        self.start("MTemps")
        texts = {53: "Waiting for data"}
        self.assertIn((1, 1), self.show(0.8, 1, {}, texts))
        self.check("MTemps", {}, texts, 255, 0.5)
        # No "show" for 1 s: down by itself, the last frame see-through.
        seen = []
        end = time.monotonic() + 1.6
        while time.monotonic() < end:
            time.sleep(0.1)
            seen += self.states()
        self.assertIn((0, 1), seen)

    def test_fits_every_installer_size(self):
        """GitHub issue 6 (2019 750Li, 1440x540, picture drawn in the top-left corner). The 1280x480 picture is fitted
        to the iDrive layer like the installer fits the pages (display.go scaleLayout): as large as fits, never
        stretched, centred (2026-12-09). 2026-12-10 (same car, v1.7.0 photo): that unit ignores a destination region
        larger than the window, so the window and its buffers are the layer's own size (as MTools' snow, which fills
        that screen) and the picture is scaled into the fitted place by the program; outside it, see-through."""
        self.start("MLaunch")
        try:
            self.show(0.6, 1, {})
            plain = self.frame()
        finally:
            self.tearDown()
        for layer, want in [("1280x480", (0, 0, 1280, 480)), ("1440x540", (0, 0, 1440, 540)),
                            ("800x480", (0, 90, 800, 300)), ("1920x720", (0, 0, 1920, 720)),
                            ("1920x640", (107, 0, 1706, 640)), ("960x576", (0, 108, 960, 360)),
                            (None, (0, 0, 1280, 480))]:
            with self.subTest(layer=layer):
                self.start("MLaunch", layer=layer)
                try:
                    self.show(0.6, 1, {})
                    lw, lh = map(int, (layer or "1280x480").split("x"))
                    log = (Path(self.dir) / "lmc.log").read_text()
                    self.assertIn(f"set surface 1305 source region 0 0 {lw} {lh}", log)
                    self.assertIn(f"set surface 1305 destination region 0 0 {lw} {lh}", log)
                    got = self.frame()
                    self.assertEqual(got.size, (lw, lh))
                    x, y, w, h = want
                    outside = Image.new("RGB", (lw, lh))
                    outside.paste(got, (0, 0))
                    outside.paste((0, 0, 0), (x, y, x + w, y + h))
                    self.assertIsNone(outside.getbbox(), "drawn outside the fitted place")
                    placed = got.crop((x, y, x + w, y + h)).resize((1280, 480), Image.BILINEAR)
                    worst, mean = differences(placed, plain)
                    self.assertLess(mean, 6.0, f"{layer}: fitted picture is not the 1280x480 one (mean {mean:.2f})")
                finally:
                    self.tearDown()
        self.start("MLaunch")   # for the class tearDown

    def test_wide_screen_is_smooth(self):
        """GitHub issue 28 (G30 10.25" 1440x540, "text and graphics kinda blurry"): the 1280x480 picture was
        stretched by repeating every 8th pixel. It is blended like a bilinear resize instead (2026-12-12)."""
        self.start("MLaunch")
        try:
            self.show(0.6, 1, {})
            plain = self.frame()
        finally:
            self.tearDown()
        self.start("MLaunch", layer="1440x540")
        try:
            self.show(0.6, 1, {})
            got = self.frame()
        finally:
            self.tearDown()
        want = plain.resize((1440, 540), Image.BILINEAR)
        mean = sum(sum(i * k for i, k in enumerate(ImageChops.difference(got, want).getchannel(c).histogram()))
                   for c in range(3)) / (1440 * 540 * 3)
        nearest = plain.resize((1440, 540), Image.NEAREST)
        floor = sum(sum(i * k for i, k in enumerate(ImageChops.difference(nearest, want).getchannel(c).histogram()))
                    for c in range(3)) / (1440 * 540 * 3)
        self.assertLess(mean, floor / 3, f"1440x540 picture is not a smooth stretch (mean {mean:.3f}, nearest {floor:.3f})")
        self.start("MLaunch")   # for the class tearDown

    def test_hide_leaves_render_order(self):
        """Hidden but still running: our surface is out of iDrive's layer, so upstream iDriveDeck's full-screen apps
        (which wait for the order to be exactly 0x100) can show (2026-12-09). Shown again: back in front."""
        self.start("MLaunch")
        self.show(0.6, 1, {})
        self.send.sendto(packet(2, 2), ("127.0.0.1", self.control))
        time.sleep(0.4)
        self.assertIsNone(self.proc.poll())
        last = [l for l in (Path(self.dir) / "lmc.log").read_text().splitlines() if "render order" in l][-1]
        self.assertIn("render order 0x100", last)
        self.assertNotIn("0x519", last)
        self.show(0.6, 3, {})
        last = [l for l in (Path(self.dir) / "lmc.log").read_text().splitlines() if "render order" in l][-1]
        self.assertIn("render order 0x519,0x100", last)

    def test_steps_aside_for_the_memory_buttons(self):
        """Issue 49: iDrive shows what a memory button does while a finger rests on it, under our picture. The picture
        steps aside for the touch and is back soon after the finger is gone."""
        buttons = Path(tempfile.mkdtemp(prefix="buttons_")) / "state"
        buttons.write_text("0000000000000000")
        self.start("MLaunch", buttons=buttons)
        self.assertEqual(self.show(1.2, 1, {})[-1][0], 1)
        buttons.write_text("0001000000000000")                       # a finger on button 2
        self.assertEqual(self.show(0.8, 1, {})[-1][0], 0)
        self.assertEqual(self.show(2.0, 1, {}), [])                  # stays aside while the finger rests there
        buttons.write_text("0002000000000000")                       # pressed
        self.assertEqual(self.show(0.6, 1, {}), [])
        buttons.write_text("0303030303030303")                       # 3 = no value
        self.assertEqual(self.show(2.5, 1, {})[-1][0], 1)
        log = Path(str(buttons) + ".log")
        sent = [line for line in log.read_text().splitlines() if not line.startswith("request")]
        self.assertEqual(set(sent), {"15.0C.C02.1"})                 # only ever a Get
        self.send.sendto(packet(2, 2), ("127.0.0.1", self.control))  # hidden: no more questions
        time.sleep(0.5)
        size = log.stat().st_size
        time.sleep(0.8)
        self.assertEqual(log.stat().st_size, size)

    def test_quit_restores_render_order(self):
        self.start("MLaunch")
        self.show(0.6, 1, {})
        self.send.sendto(packet(3, 0), ("127.0.0.1", self.control))
        self.proc.wait(5)
        log = (Path(self.dir) / "lmc.log").read_text()
        self.assertIn("render order 0x519,0x100", log)
        self.assertTrue(log.rstrip().splitlines()[-1].endswith("set surface 1305 visibility 0 2>&1"))

    # History graphs (2026-12-22, src/dash_view.h): a pack written by tools/fs_pack.py with a graph on a picture's
    # steps (box 100,300 400x100) and one on a text's number (box 700,300 400x100), drawn by the program.
    def graphs(self, extra=()):
        import fs_pack
        pack = Path(tempfile.mkdtemp(prefix="graph_pack_")) / "MTemps_screen.pak"
        fs_pack._HEADER.clear()
        fs_pack.write_pack(pack, 0x05070B, [(60, 0, 0, 1280, 480)], {60: 58100}, {58100: None, 58110: None}, [60, 53], [], {},
                           graphs=[(60, 0, 58100, 21, 21, 100, 300, 400, 100, 0xFF40E080, 0x40103820),
                                   (53, 1, 0, 0, 0, 700, 300, 400, 100, 0xFF40E080, 0)])
        self.start("MTemps", pack=pack, extra=extra)
        self.assertIn((1, 1), self.show(1.8, 1, {60: 58110}, {53: "-12.5"}))
        px = self.frame().load()
        line = [(x, y) for y in range(480) for x in range(1280) if px[x, y] == (0x40, 0xE0, 0x80)]
        self.assertTrue(all(300 <= y < 400 and (100 <= x < 500 or 700 <= x < 1100) for x, y in line), "drawn outside a box")
        return [x for x, _ in line if x < 500], [x for x, _ in line if x >= 700]

    def test_history_graphs_fill_from_the_right(self):
        steps, number = self.graphs()
        for xs, x0 in ((steps, 100), (number, 700)):   # under 2 s of the 8: the newest at the right edge, the left empty
            self.assertGreaterEqual(max(xs), x0 + 396)
            self.assertGreater(min(xs), x0 + 250)
            self.assertLess(min(xs), x0 + 380)

    def test_demo_history_fills_the_graphs_for_still_previews(self):
        steps, number = self.graphs(("--demo-history",))
        for xs, x0 in ((steps, 100), (number, 700)):
            self.assertLessEqual(min(xs), x0 + 3)
            self.assertGreaterEqual(max(xs), x0 + 396)


if __name__ == "__main__":
    unittest.main()
