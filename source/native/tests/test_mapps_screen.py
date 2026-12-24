"""M Apps v2's one full-screen window (src/mapps_screen.c, owner-approved MAPPS_V2_DESIGN_2026-12-07.md), host build
with the Screen / LayerManagerControl stand-ins (src/screen_fake.h) and the real M Apps packs (plugin/MApps_*.pak):
  - a switch keeps the window up: the plugin's "active K" (strip press) draws app K at once, the old page's soft hide
    is ignored, no see-through frame and no "visibility 0" until a real hide; the old app is told DOWN, the new UP;
  - every app's picture is the one its own program draws today (dash-screen / mshift-screen, same pack, same input);
  - a soft hide from the app in front waits for the next page, then hides ("no page took over");
  - a plain hide from any app (reverse, park distance control ...) takes the window down at once;
  - not enough free memory: packs are read on switch and the one replaced is let go;
  - "quit" restores the render order; a second copy refuses to start.
Usage: python -E -s tests/test_mapps_screen.py   (needs build/mapps-screen, build/dash-screen, build/mshift-screen)"""
import os
import socket
import struct
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""
BINARY = NATIVE / "build" / f"mapps-screen{EXE}"
DASH = NATIVE / "build" / f"dash-screen{EXE}"
SHIFT = NATIVE / "build" / f"mshift-screen{EXE}"
MAGIC = 0x48534144
HOST = 42903
APPS = ["MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"]
CONTROL = {"MShift": 42924, "MBoost": 42883, "MTemps": 42881, "MLaunch": 42885, "MStrobe": 42889}
STATUS = {"MShift": 42921, "MBoost": 42884, "MTemps": 42882, "MLaunch": 42886, "MStrobe": 42890}
SURFACE = {"MBoost": 1304, "MTemps": 1303, "MLaunch": 1305, "MStrobe": 1308}


def packet(command, seq, models=None, texts=None, last=0):
    words = [MAGIC, command, seq, last]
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
    if command == 1:
        words[3] = n
    return struct.pack(f"<{len(words)}I", *words)


def ring(k):   # the strip's knob ring layers, as the plugin sends them (src/dash_ctl.h)
    return {7990 + i: 60001 if i == k else 60000 for i in range(5)}


# Inputs per app: what its page shows (dash packets) or MShift's "show" text.
INPUT = {
    "MShift": "show 10 0 1 3 0",
    "MBoost": ({**ring(1), 320: 55000 + 3 * 16 + 9, 321: 55000 + 3 * 16 + 12}, {}),
    "MTemps": (ring(2), {53: "All up to temperature"}),
    "MLaunch": (ring(3), {}),
    "MStrobe": (ring(4), {}),
}


class Window:
    """One mapps-screen run with status listeners on every app's status port."""

    def __init__(self, env=None, folder=None):
        self.dir = tempfile.mkdtemp(prefix="mapps_screen_")
        self.log = open(Path(self.dir) / "trace.txt", "wb")
        self.status = {}
        for app, port in STATUS.items():
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.bind(("127.0.0.1", port))
            s.settimeout(0.02)
            self.status[app] = s
        self.send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        e = dict(os.environ, SCREEN_FAKE_DIR=self.dir, MAPPS_SCREEN_STDERR="1")
        e.update(env or {})
        self.proc = subprocess.Popen([str(BINARY), "--dir", str(folder or NATIVE / "plugin") + "/"], env=e, stderr=self.log)
        time.sleep(0.8)

    def close(self):
        self.host("quit")
        try:
            self.proc.wait(5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(5)
        for s in self.status.values():
            s.close()
        self.send.close()
        self.log.close()

    def host(self, text):
        self.send.sendto(text.encode(), ("127.0.0.1", HOST))

    def to(self, app, data):
        self.send.sendto(data if isinstance(data, bytes) else data.encode(), ("127.0.0.1", CONTROL[app]))

    def show(self, app, seconds, seq=1):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if app == "MShift":
                self.to(app, INPUT[app])
            else:
                models, texts = INPUT[app]
                self.to(app, packet(1, seq, models, texts))
            time.sleep(0.05)
        time.sleep(0.15)

    def states(self, app):
        out = []
        while True:
            try:
                data = self.status[app].recv(64)
            except (socket.timeout, BlockingIOError, ConnectionResetError):
                return out
            if len(data) == 12:
                out.append(struct.unpack("<III", data)[1])

    def posts(self):
        n, kind = (Path(self.dir) / "posts.txt").read_text().split()
        return int(n), kind

    def frame(self):
        return (Path(self.dir) / "frame.ppm").read_bytes()

    def lmc(self):
        p = Path(self.dir) / "lmc.log"
        return p.read_text() if p.exists() else ""

    def trace(self):
        self.log.flush()
        return (Path(self.dir) / "trace.txt").read_text(errors="replace")


def separate_frame(app):
    """The same input through the app's own program today, with the same M Apps pack."""
    d = tempfile.mkdtemp(prefix="mapps_own_")
    env = dict(os.environ, SCREEN_FAKE_DIR=d)
    send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    pack = str(NATIVE / "plugin" / f"MApps_{app}_screen.pak")
    if app == "MShift":
        proc = subprocess.Popen([str(SHIFT), "--pack", pack], env=env)
    else:
        proc = subprocess.Popen([str(DASH), "--app", app, "--pack", pack, "--port", str(CONTROL[app]), "--status",
                                 str(STATUS[app] + 20), "--surface", str(SURFACE[app])], env=env)
    time.sleep(0.6)
    end = time.monotonic() + 0.8
    while time.monotonic() < end:
        if app == "MShift":
            send.sendto(INPUT[app].encode(), ("127.0.0.1", CONTROL[app]))
        else:
            models, texts = INPUT[app]
            send.sendto(packet(1, 1, models, texts), ("127.0.0.1", CONTROL[app]))
        time.sleep(0.05)
    time.sleep(0.2)
    frame = (Path(d) / "frame.ppm").read_bytes()
    send.sendto(b"quit" if app == "MShift" else packet(3, 0), ("127.0.0.1", CONTROL[app]))
    try:
        proc.wait(5)
    except subprocess.TimeoutExpired:
        proc.kill()
    send.close()
    return frame


class MAppsScreenTest(unittest.TestCase):
    def tearDown(self):
        if getattr(self, "w", None):
            self.w.close()

    def test_history_graphs_are_drawn_with_the_page(self):
        """2026-12-22: a look's "last 8 seconds" graph (src/dash_view.h), fitted beside the strip with its page
        (tools/make_mapps.py), is drawn while its page is in front: the newest sample at the box's right edge."""
        import shutil
        import sys
        sys.path.insert(0, str(NATIVE / "tools"))
        import fs_pack
        import make_mapps
        from PIL import Image
        d = Path(tempfile.mkdtemp(prefix="mapps_graph_"))
        for p in (NATIVE / "plugin").glob("MApps_*_screen.pak"):
            shutil.copy(p, d)
        fs_pack._HEADER.clear()
        fs_pack.write_pack(d / "own.pak", 0x05070B, [(60, 0, 0, 1280, 480)], {60: 58100}, {58100: None}, [60, 53], [], {},
                           graphs=[(53, 1, 0, 0, 0, 700, 300, 400, 100, 0xFF40E080, 0)])
        t, _ = make_mapps.mapps_pack("MTemps", d / "own.pak", d / "MApps_MTemps_screen.pak", box=(0, 0, 1280, 480))
        self.w = w = Window(folder=d)
        w.host("active 2")
        end = time.monotonic() + 1.8
        while time.monotonic() < end:
            w.to("MTemps", packet(1, 1, ring(2), {53: "-12.5"}))
            time.sleep(0.05)
        time.sleep(0.15)
        px = Image.open(Path(w.dir) / "frame.ppm").convert("RGB").load()
        line = [(x, y) for y in range(480) for x in range(1280) if px[x, y] == (0x40, 0xE0, 0x80)]
        x0, y0, bw, bh = t.x(700), t.y(300), t.size(400), t.size(100)
        self.assertTrue(line and all(x0 <= x < x0 + bw and y0 <= y < y0 + bh for x, y in line), (line[:3], x0, y0, bw, bh))
        self.assertGreaterEqual(max(x for x, _ in line), x0 + bw - 5)
        self.assertGreater(min(x for x, _ in line), x0 + bw // 2)

    def test_switch_keeps_the_window_up(self):
        self.w = w = Window()
        w.show("MShift", 0.8)
        self.assertEqual(w.posts()[1], "picture")
        self.assertIn(1, w.states("MShift"))
        shift_frame = w.frame()
        n0 = w.posts()[0]
        # strip press to MTemps: the plugin names it first, then the old page's own (soft) hide
        w.host("active 2")
        w.to("MShift", "hide 7 soft")
        time.sleep(0.4)
        n1, kind = w.posts()
        self.assertEqual(kind, "picture", "the window must not go see-through on a switch")
        self.assertGreater(n1, n0)
        self.assertNotEqual(w.frame(), shift_frame, "MTemps drawn at once")
        self.assertIn(0, w.states("MShift"))
        self.assertIn(1, w.states("MTemps"))
        w.show("MTemps", 0.6)
        self.assertEqual(w.posts()[1], "picture")
        self.assertNotIn("visibility 0", w.lmc(), "no hide during the switch")
        # and on to MStrobe the same way, then back to MShift
        w.host("active 4")
        w.to("MTemps", packet(2, 9, last=1))
        w.show("MStrobe", 0.5)
        w.host("active 0")
        w.to("MStrobe", packet(2, 9, last=1))
        w.show("MShift", 0.5)
        self.assertEqual(w.posts()[1], "picture")
        self.assertEqual(w.frame(), shift_frame, "MShift as before")
        self.assertNotIn("visibility 0", w.lmc())
        # a real hide from the app in front: down at once
        w.to("MShift", "hide 8")
        time.sleep(0.2)
        self.assertEqual(w.posts()[1], "clear")
        self.assertIn("visibility 0", w.lmc())
        self.assertIn("switch from=MShift to=MTemps why=page_opened", w.trace())

    def test_pictures_match_each_apps_own_program(self):
        frames = {}
        self.w = w = Window()
        for k, app in enumerate(APPS):
            w.host(f"active {k}")
            w.show(app, 0.8)
            self.assertEqual(w.posts()[1], "picture", app)
            frames[app] = w.frame()
        w.close()
        self.w = None
        for app in APPS:
            self.assertEqual(frames[app], separate_frame(app), f"{app}: not the picture its own program draws")

    def test_soft_hide_from_the_front_app_waits_then_hides(self):
        self.w = w = Window()
        w.show("MShift", 0.6)
        w.to("MShift", "hide 3 soft")
        time.sleep(0.3)
        self.assertEqual(w.posts()[1], "picture")
        time.sleep(0.6)
        self.assertEqual(w.posts()[1], "clear")
        self.assertIn("reason=no_page_took_over", w.trace())

    def test_plain_hide_from_any_app_takes_it_down(self):
        self.w = w = Window()
        w.show("MTemps", 0.8)
        self.assertEqual(w.posts()[1], "picture")
        w.to("MShift", "hide 4")   # reverse seen by the old page first
        time.sleep(0.2)
        self.assertEqual(w.posts()[1], "clear")
        # and it stays down until the front app says "show" again
        time.sleep(0.3)
        self.assertEqual(w.posts()[1], "clear")
        w.show("MTemps", 0.5)
        self.assertEqual(w.posts()[1], "picture")

    def test_dash_hide_from_any_app_takes_it_down(self):
        self.w = w = Window()
        w.show("MShift", 0.6)
        w.to("MBoost", packet(2, 5))   # a plain dash hide (park distance control)
        time.sleep(0.2)
        self.assertEqual(w.posts()[1], "clear")

    def test_little_memory_reads_packs_on_switch(self):
        self.w = w = Window({"MAPPS_FREE_BYTES": "0"})
        self.assertIn("packs mode=on_switch", w.trace())
        w.show("MShift", 0.5)
        w.host("active 3")
        w.show("MLaunch", 0.8)
        self.assertEqual(w.posts()[1], "picture")
        self.assertIn("pack_ready app=MLaunch", w.trace())
        launch = w.frame()
        w.host("active 2")
        w.show("MTemps", 0.8)
        self.assertIn("pack_dropped app=MLaunch", w.trace())
        self.assertNotEqual(w.frame(), launch)
        self.assertNotIn("visibility 0", w.lmc())

    def test_enough_memory_preloads(self):
        self.w = w = Window()
        time.sleep(0.5)
        t = w.trace()
        self.assertIn("packs mode=preload", t)
        for app in APPS:
            self.assertIn(f"pack_ready app={app}", t)

    def test_quit_restores_and_second_copy_refuses(self):
        self.w = w = Window()
        second = subprocess.run([str(BINARY), "--dir", str(NATIVE / "plugin") + "/"],
                                env=dict(os.environ, SCREEN_FAKE_DIR=w.dir), timeout=10)
        self.assertEqual(second.returncode, 3)
        w.show("MStrobe", 0.6)
        w.host("quit")
        self.assertEqual(w.proc.wait(5), 0)
        log = w.lmc()
        self.assertIn("render order 0x515,0x100", log)
        self.assertTrue(log.rstrip().splitlines()[-1].endswith("set surface 1301 visibility 0 2>&1"))


if __name__ == "__main__":
    unittest.main()
