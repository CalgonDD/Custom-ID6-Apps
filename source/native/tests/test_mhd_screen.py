"""MHDLive full-screen program (src/mhd_screen.c), host build with the Screen / LayerManagerControl stand-ins
(src/screen_fake.h). Checks, over the real loopback ports:
  - "show" brings the layer up (status UP to the plugin's port) and the frame is the approved design: the same
    picture as tools/preview_fs_mhd.py draws (2026-11-26 previews), with the knob ring, the "Active" tiles and the
    status line from "show";
  - a new knob position, DME state or status line is drawn at once;
  - "hide" takes it down at once with a see-through frame; no "show" for 1 s also takes it down;
  - "quit" ends it with our surface (1302) out of the render order and hidden.
Usage: python -E -s tests/test_mhd_screen.py   (needs build/mhd-screen and plugin/MHDLive_screen.pak)"""
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

from PIL import Image, ImageChops

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
import preview_fs_mhd as design  # noqa: E402

BINARY = NATIVE / "build" / ("mhd-screen.exe" if os.name == "nt" else "mhd-screen")
# The pack the build ships: the private one (MHD Tuning's logo, native/private/, not published) when it
# is there - the reference then draws the logo too - else the public one in plugin/.
PACK = next(p for p in (NATIVE / "private" / "plugin" / "MHDLive_screen.pak", NATIVE / "plugin" / "MHDLive_screen.pak")
            if p.is_file())
CONTROL_PORT, STATUS_PORT = 42925, 42926
REST = "Last accepted by DME: Map 1  |  Exhaust OEM  |  Max Cooling Off"


def differences(got, want, box=None):
    if box:
        got, want = got.crop(box), want.crop(box)
    diff = ImageChops.difference(got, want)
    worst = max(hi for _, hi in diff.getextrema())
    n = got.width * got.height * 3
    mean = sum(sum(i * k for i, k in enumerate(diff.getchannel(c).histogram())) for c in range(3)) / n
    return worst, mean


class MHDScreenTest(unittest.TestCase):
    # test name -> a map names file given with --names (2026-12-27: the V2 look draws the user's names); False = a
    # path with no file
    NAMES = {"test_classic_ignores_names": b"Street\n\nRACE GAS 1\n"}

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="mhd_screen_")
        env = dict(os.environ, SCREEN_FAKE_DIR=self.dir)
        names = self.NAMES.get(self._testMethodName)
        self.args = [] if names is None else ["--names", str(Path(self.dir) / "names")]
        if names:
            (Path(self.dir) / "names").write_bytes(names)
        self.status = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.status.bind(("127.0.0.1", STATUS_PORT))
        self.status.settimeout(0.05)
        self.send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.proc = subprocess.Popen([str(BINARY), "--pack", str(PACK)] + self.args, env=env)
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

    def run_for(self, seconds, show=None):
        seen = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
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

    def assertDesign(self, focus, active, status):
        """The tiles, ring, header and captions exactly as the approved preview; the status line close to it
        (drawn letter by letter, as the program does, instead of PIL's whole-line layout)."""
        got = self.frame_image()
        want = design.frame(focus, active, status)
        worst, mean = differences(got, want, (0, 0, 1280, 430))
        self.assertLessEqual(worst, 6, "tiles / ring / header differ from the approved preview")
        self.assertLess(mean, 0.05)
        worst, mean = differences(got, want, (0, 430, 1280, 480))
        self.assertLess(mean, 0.3, "status line differs from the approved preview")

    def test_show_knob_state_hide_and_timeout(self):
        seen = self.run_for(0.8, "show 1 1 1 1 1 " + REST)
        self.assertIn((1, 1), seen)                                   # UP
        self.assertEqual(self.posts()[1], "picture")
        self.assertDesign(1, {"map": 0, "exhaust": 0, "cooling": 1}, REST)          # preview 1: knob on Map 2
        posts = self.posts()[0]
        self.run_for(0.5, "show 1 1 1 1 2 " + REST)
        self.assertEqual(self.posts()[0], posts, "nothing changed: nothing posted")
        self.run_for(0.5, "show 5 1 1 1 3 " + REST)
        self.assertDesign(5, {"map": 0, "exhaust": 0, "cooling": 1}, REST)          # preview 2: Force Open
        self.run_for(0.5, "show 5 1 2 1 4 Accepted by DME: Exhaust Force Open")
        self.assertDesign(5, {"map": 0, "exhaust": 1, "cooling": 1}, "Accepted by DME: Exhaust Force Open")  # 3
        # Nothing known yet, no knob position: no Active tile, no ring.
        self.run_for(0.5, "show 9 0 0 0 5 Waiting for the DME")
        self.assertDesign(None, {}, "Waiting for the DME")
        # "hide": down at once, the last frame see-through.
        self.control("hide 6")
        time.sleep(0.25)
        self.assertIn((0, 6), self.states())
        self.assertEqual(self.posts()[1], "clear")
        # Shown again, then the plugin goes quiet: down within about 1 s by itself.
        self.assertIn((1, 7), self.run_for(0.5, "show 0 2 1 2 7 " + REST))
        seen = self.run_for(1.6)
        self.assertIn((0, 7), seen)
        self.assertEqual(self.posts()[1], "clear")

    def test_classic_ignores_names(self):
        # Map names are for the V2 look only: Classic's page is the same with a names file beside it.
        self.run_for(0.8, "show 1 1 1 1 1 " + REST)
        self.assertDesign(1, {"map": 0, "exhaust": 0, "cooling": 1}, REST)
        self.run_for(0.5, "show 2 3 1 1 2 " + REST)
        self.assertDesign(2, {"map": 2, "exhaust": 0, "cooling": 1}, REST)

    def test_quit_restores_render_order(self):
        self.run_for(0.6, "show 0 1 1 1 1 " + REST)
        self.control("quit")
        self.proc.wait(5)
        log = (Path(self.dir) / "lmc.log").read_text()
        self.assertIn("render order 0x516,0x100", log)          # ours first while shown, iDrive's kept
        self.assertTrue(log.rstrip().splitlines()[-1].endswith("set surface 1302 visibility 0 2>&1"))
        self.assertIn("render order 0x100", log.split("render order 0x516,0x100")[-1])   # ours taken out again


if __name__ == "__main__":
    unittest.main()
