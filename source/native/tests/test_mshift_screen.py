"""MShift full-screen program (src/mshift_screen.c), host build with the Screen / LayerManagerControl stand-ins
(src/screen_fake.h). Checks, over the real loopback ports:
  - "show" brings the layer up (status UP to the plugin port) and the frame is the approved page, matching a
    reference composed here with PIL straight from plugin/MShift.xml and MShift_ALL_Images.zip;
  - RPM in 10 RPM steps, speed and its legend in mph and km/h, the target from "show";
  - the gear readout from "show"'s optional gear (CDS driving.gear: 5-12 = 1st-8th, 3 P, 2 R, 1 N, others "-"), red
    at the shift point, with "S H I F T" in the status line instead of the centre flag (2026-11-29);
  - "hide" takes it down at once with a see-through frame; no "show" for 1 s also takes it down;
  - "quit" ends it with our surface out of the render order and hidden.
Usage: python -E -s tests/test_mshift_screen.py   (needs build/mshift-screen and plugin/MShift_screen.pak)"""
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

from PIL import Image, ImageChops

NATIVE = Path(__file__).resolve().parents[1]
BINARY = NATIVE / "build" / ("mshift-screen.exe" if os.name == "nt" else "mshift-screen")
PACK = NATIVE / "plugin" / "MShift_screen.pak"
FRAME_PORT, CONTROL_PORT, DRIVE_PORT = 42923, 42924, 42921
ASSETS = {line.split()[3]: int(line.split()[5].rstrip("u;")) for line in
          (NATIVE / "src" / "shift_assets.h").read_text().splitlines() if line.startswith("static")}


GEAR_INDEX = {**{raw: raw - 5 for raw in range(5, 13)}, 3: 8, 2: 9, 1: 10}


def centred(model, width, text, base):
    """sv_digits (2026-12-09): centred; an odd number of free slots uses the half-slot-shifted set."""
    start = (width - len(text)) // 2
    if (width - len(text)) % 2:
        base = ASSETS["kDigitHalf"]
    return {model + i: base + (11 if not start <= i < start + len(text) else 10 if text[i - start] == "-"
                               else int(text[i - start])) for i in range(width)}


def reference(rpm, kph, target, unit, gear=-1):
    """The page as the iDrive would draw it for these models (sv_models' rules), composed with PIL."""
    app = ET.parse(next(p for p in (NATIVE / "tools" / "layouts" / "MShift.xml", NATIVE / "plugin" / "MShift.xml") if p.exists())).getroot().find("pluginApp")
    models = {int(m.get("id")): int(m.get("imageId")) for m in app.find("models") if m.tag == "imageIdModel"}
    target_rpm = ASSETS["kShiftTargetMin"] + target * ASSETS["kShiftTargetStep"]
    shift = rpm >= target_rpm
    models[57] = ASSETS["kShiftOff"]   # SHIFT is in the status line; the centre holds the gear
    models[56], models[68] = ASSETS["kTargetBase"] + target, ASSETS["kMarkBase"] + target
    bars = min(32, (rpm + 125) // 250)
    models[54], models[59] = 55800 + min(bars, 16), 55833 + max(0, bars - 16)
    approach = rpm - (target_rpm - 2000)
    models[55] = ASSETS["kLightBase"] + (13 if shift else approach * 12 // 2000 if approach > 0 else 0)
    speed = kph if unit == 1 else (kph * 621371 + 500000) // 1000000
    models.update(centred(60, 4, str((rpm + 5) // 10 * 10), ASSETS["kDigitWarn"] if shift else ASSETS["kDigitBase"]))
    models.update(centred(70, 3, str(speed), ASSETS["kDigitBase"]))
    top = 260 if unit == 1 else 160
    models[58] = 55951 + min(45, (speed * 45 * 4 // top + 2) // 4)
    models[69], models[74] = ASSETS["kStatusTarget"], ASSETS["kStatusNumberBase"] + target
    if shift:
        models[69], models[74] = ASSETS["kStatusShift"], ASSETS["kStatusNumberNone"]
    sys.path.insert(0, str(NATIVE / "tools"))
    import make_mshift_art   # the full-screen-only pictures (gear readout, SHIFT strip), as the pack has them
    extra = make_mshift_art.gear_pictures()
    gear_image = (ASSETS["kGearWarn"] if shift else ASSETS["kGearBase"]) + GEAR_INDEX.get(gear, 11)
    models[73] = ASSETS["kLegendKmh"] if unit == 1 else ASSETS["kLegendMph"]
    images = zipfile.ZipFile(NATIVE / "plugin" / "MShift_ALL_Images.zip")
    page = next(s for s in app.find("hmiStates") if s.get("id") == "100")
    canvas = Image.new("RGBA", (1280, 480), (8, 9, 11, 255))
    for c in page.find("components"):
        if c.tag != "image":
            continue
        p = {int(x.get("id")): int(x.get("value")) for x in c.iter("property") if x.get("value").isdigit()}
        image_id = models[int(c.get('model'))]
        pic = extra[image_id] if image_id in extra else Image.open(io.BytesIO(images.read(f"{image_id}.png"))).convert("RGBA")
        if pic.size == (1, 1):
            continue
        canvas.alpha_composite(pic, (p[20] + 30, p[21]))   # the page's middle (610) on the screen's (640)
    sys.path.insert(0, str(NATIVE / "tools"))
    import fs_header   # full-screen only: the M stripes + "Shift" top left, drawn last
    canvas.alpha_composite(fs_header.header("Shift"), (0, 0))
    x, y = make_mshift_art.GEAR[:2]
    canvas.alpha_composite(extra[gear_image], (x + 30, y))
    return canvas.convert("RGB")


class MShiftScreenTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="mshift_screen_")
        env = dict(os.environ, SCREEN_FAKE_DIR=self.dir)
        self.status = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.status.bind(("127.0.0.1", DRIVE_PORT))
        self.status.settimeout(0.05)
        self.send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.proc = subprocess.Popen([str(BINARY), "--pack", str(PACK)], env=env)
        time.sleep(0.3)

    def tearDown(self):
        self.control("quit")
        try:
            self.proc.wait(5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        self.status.close()
        self.send.close()

    def control(self, text):
        self.send.sendto(text.encode(), ("127.0.0.1", CONTROL_PORT))

    def frame(self, rpm, kph):   # the host build stamps frames itself (SCREEN_FAKE_DIR)
        self.send.sendto(struct.pack("<Qii", 1, rpm, kph), ("127.0.0.1", FRAME_PORT))

    def states(self):
        out = []
        while True:
            try:
                data = self.status.recv(64)
            except (socket.timeout, BlockingIOError):
                return out
            magic, state, seq = struct.unpack("<III", data)
            self.assertEqual(magic, 0x4D534352)
            out.append((state, seq))

    def run_for(self, seconds, rpm, kph, show=None):
        seen = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.frame(rpm, kph)
            if show:
                self.control(show)
            time.sleep(0.05)
            seen += self.states()
        time.sleep(0.15)
        return seen + self.states()

    def posts(self):
        n, kind = (Path(self.dir) / "posts.txt").read_text().split()
        return int(n), kind

    def frame_image(self):
        return Image.open(Path(self.dir) / "frame.ppm").convert("RGB")

    def assertMatches(self, rpm, kph, target, unit, gear=-1):
        got, want = self.frame_image(), reference(rpm, kph, target, unit, gear)
        diff = ImageChops.difference(got, want)
        worst = max(hi for _, hi in diff.getextrema())
        mean = sum(sum(i * n for i, n in enumerate(diff.getchannel(c).histogram())) for c in range(3)) / (1280 * 480 * 3)
        self.assertLessEqual(worst, 4, "frame differs from the approved page")
        self.assertLess(mean, 0.05)

    def test_show_frame_hide_and_timeout(self):
        seen = self.run_for(1.0, 5234, 169, "show 10 0 1")
        self.assertIn((1, 1), seen)                             # UP
        self.assertEqual(self.posts()[1], "picture")
        self.assertMatches(5234, 169, 10, 0)                    # 5230 RPM (10 RPM steps), 105 MPH, target 6500
        # km/h and another target while shown: the next frame follows the new "show".
        self.run_for(0.6, 6418, 132, "show 9 1 2")
        self.assertMatches(6418, 132, 9, 1)                     # SHIFT at 6420 (target 6400), 132 KM/H
        # Idle (2026-12-09, centred digits): 900 RPM (3 digits, shifted), 8 MPH (1 digit, middle slot).
        self.run_for(0.6, 900, 13, "show 10 0 2")
        self.assertMatches(900, 13, 10, 0)
        # Lost connection (owner 2026-12-21): the last values stay for 2 s, then "--".
        end = time.monotonic() + 1.2
        while time.monotonic() < end:
            self.control("show 10 0 2")
            time.sleep(0.05)
        self.assertMatches(900, 13, 10, 0)
        end = time.monotonic() + 1.3
        while time.monotonic() < end:
            self.control("show 10 0 2")
            time.sleep(0.05)
        self.assertRaises(AssertionError, self.assertMatches, 900, 13, 10, 0)
        # "hide": down at once, the last frame see-through.
        self.control("hide 3")
        time.sleep(0.25)
        self.assertIn((0, 3), self.states())
        self.assertEqual(self.posts()[1], "clear")
        # Shown again, then the plugin goes quiet: down within about 1 s by itself.
        self.assertIn((1, 4), self.run_for(0.5, 3000, 50, "show 10 0 4"))
        seen = self.run_for(1.6, 3000, 50)
        self.assertIn((0, 4), seen)
        self.assertEqual(self.posts()[1], "clear")

    def test_page_is_in_the_middle_of_the_screen(self):
        self.run_for(0.6, 3000, 50, "show 10 0 1 7")
        row = self.frame_image().crop((0, 60, 1280, 420)).convert("L").point(lambda v: 255 if v > 60 else 0).getbbox()
        self.assertLessEqual(abs(row[0] - (1280 - row[2])), 4, row)   # as much black left as right

    def test_gear_readout(self):
        # No gear in "show" (an older plugin): "-". Then 3rd (7), P (3), and 2nd (6) at the shift point in red with
        # "S H I F T" in the status line. 8th (12) is the top gear; 4 and 13 were never seen: "-".
        self.run_for(0.6, 3000, 50, "show 10 0 1")
        self.assertMatches(3000, 50, 10, 0)
        self.run_for(0.6, 3000, 50, "show 10 0 2 7")
        self.assertMatches(3000, 50, 10, 0, 7)
        self.run_for(0.6, 1000, 5, "show 10 0 3 3")
        self.assertMatches(1000, 5, 10, 0, 3)
        self.run_for(0.6, 6512, 80, "show 10 0 4 6")
        self.assertMatches(6512, 80, 10, 0, 6)
        for raw in (12, 4, 13):
            self.run_for(0.6, 3000, 50, f"show 10 0 5 {raw}")
            self.assertMatches(3000, 50, 10, 0, raw)

    def test_quit_restores_render_order(self):
        self.run_for(0.6, 3000, 50, "show 10 0 1")
        self.control("quit")
        self.proc.wait(5)
        log = (Path(self.dir) / "lmc.log").read_text()
        self.assertIn("render order 0x515,0x100", log)          # ours first while shown, iDrive's kept
        self.assertTrue(log.rstrip().splitlines()[-1].endswith("set surface 1301 visibility 0 2>&1"))
        self.assertIn("render order 0x100", log.split("render order 0x515,0x100")[-1])   # ours taken out again


class GearCentre(unittest.TestCase):
    def test_gear_is_in_the_middle_of_the_centre_panel(self):
        sys.path.insert(0, str(NATIVE / "tools"))
        import make_mshift_art as art
        middle = art.FLAG[0] + art.FLAG[2] / 2   # the lights, the flag and the target line share this middle
        self.assertEqual(middle, art.STATUS[0] + art.STATUS[2] / 2)
        for image, picture in art.gear_pictures().items():
            if image == art.STATUS_SHIFT:
                continue
            for part in ((0, 0, 160, 132), (0, 132, 160, 170)):   # the gear, the word GEAR
                box = picture.getchannel("A").crop(part).point(lambda v: 255 if v > 100 else 0).getbbox()
                self.assertLessEqual(abs(art.GEAR[0] + (box[0] + box[2]) / 2 - middle), 1, (image, part))


if __name__ == "__main__":
    unittest.main()
