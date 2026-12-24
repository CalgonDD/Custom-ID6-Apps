"""MBoost's collector with the OBD gateway unreachable, on a simulated MOST tunnel (tests/fake_most_mboost.c).

Since 2026-11-18 MBoost also reads the gearbox (EGS 0x18, transmission temperature DA12) over MOST, because the
owner's car answered there. The fake stamps every reply as the DME's, so here the gearbox never answers - the
case of a car whose tunnel does not reach the EGS. Then the gearbox read must be paused (30 s), not retried every
cycle, and the DME reads after it in the list must keep going.
"""
from pathlib import Path
import os
import re
import shutil
import socket
import struct
import subprocess
import threading
import time
import unittest

BUILD = Path(__file__).resolve().parents[1] / "build"


def closed_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class MBoostMostTest(unittest.TestCase):
    def test_silent_gearbox_is_paused_and_the_dme_reads_keep_going(self):
        env = dict(os.environ, ID6_FAKE_MOST="up")
        (BUILD / "state").mkdir(parents=True, exist_ok=True)
        result = subprocess.run(
            [str(BUILD / "mboost-most"), "--host", "127.0.0.1", "--port", str(closed_port()), "--cycles", "80"],
            capture_output=True, text=True, timeout=120, env=env)
        counts = {k: int(v) for k, v in re.findall(r"FAKE-COUNT (\w+) (\d+)", result.stderr)}
        self.assertTrue(counts, result.stderr[-2000:])
        self.assertEqual(counts["22DA12"], 1, counts)          # asked once, then paused for 30 s
        self.assertGreaterEqual(counts["224300"], 2, counts)   # the DME read after it still runs
        self.assertGreaterEqual(counts["22580F"], 2, counts)


    def test_a_busy_link_ends_the_round_instead_of_failing_every_value(self):
        """Issue 87: while another app has the link, MBoost asked all its values anyway, each waiting 300 ms and then
        pausing 2 s. Now the round ends at the first busy answer and nothing is paused."""
        env = dict(os.environ, ID6_FAKE_MOST="up")
        state = BUILD / "state"
        state.mkdir(parents=True, exist_ok=True)
        events = state / "MOST-events.txt"
        events.unlink(missing_ok=True)
        lease = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

        def other_app():   # takes the link for 3 s once MBoost is reading over MOST
            for _ in range(600):
                if events.exists() and "transport: MOST" in events.read_text():
                    break
                time.sleep(0.05)
            time.sleep(0.5)
            while True:
                try:
                    lease.bind(("127.0.0.1", 42861))
                    break
                except OSError:
                    time.sleep(0.01)
            time.sleep(3)
            lease.close()
        threading.Thread(target=other_app, daemon=True).start()
        result = subprocess.run(
            [str(BUILD / "mboost-most"), "--host", "127.0.0.1", "--port", str(closed_port()), "--cycles", "80"],
            capture_output=True, text=True, timeout=120, env=env)
        busy = events.read_text().count("link busy")
        self.assertGreaterEqual(busy, 1, result.stderr[-2000:])
        self.assertLessEqual(busy, 6, events.read_text()[-3000:])

    def test_a_car_that_needed_most_goes_there_after_one_failed_connect_next_time(self):
        """GitHub issue 44: MTemps took 4-9 s to reopen because every new worker tried the unreachable OBD gateway 5
        times first. The first run remembers that MOST worked; the next tries OBD once; a working OBD link forgets."""
        state = BUILD / "state"
        state.mkdir(parents=True, exist_ok=True)
        marker, events = state / "HSFZ-unreachable", state / "MOST-events.txt"
        marker.unlink(missing_ok=True)
        env = dict(os.environ, ID6_FAKE_MOST="up")

        def run(port):
            events.unlink(missing_ok=True)
            subprocess.run([str(BUILD / "mboost-most"), "--host", "127.0.0.1", "--port", str(port), "--cycles", "10"],
                           capture_output=True, text=True, timeout=120, env=env)
            return events.read_text() if events.exists() else ""

        self.assertIn("after 5 failed HSFZ connects", run(closed_port()))
        self.assertTrue(marker.exists())
        self.assertIn("after 1 failed HSFZ connects", run(closed_port()))
        with socket.socket() as gateway:   # OBD plugged in: the connect works, the marker goes
            gateway.bind(("127.0.0.1", 0))
            gateway.listen(4)
            run(gateway.getsockname()[1])
        self.assertFalse(marker.exists())

    def test_diesel_over_most(self):
        """GitHub issue 26 (G30 530d) over the MOST tunnel: the diesel engine computer is recognised once and only its
        own DIDs are asked; no petrol DID (4201 is battery voltage on a DDE) and no OBD oil 5C (the DDE's 4517)."""
        env = dict(os.environ, ID6_FAKE_MOST="dde8")
        (BUILD / "state").mkdir(parents=True, exist_ok=True)
        mask = (1 << 8) - 1 | (1 << 9)
        result = subprocess.run(
            [str(BUILD / "mboost-most"), "--host", "127.0.0.1", "--port", str(closed_port()), "--cycles", "60",
             "--signals", str(mask)],
            capture_output=True, text=True, timeout=120, env=env)
        counts = {k: int(v) for k, v in re.findall(r"FAKE-COUNT (\w+) (\d+)", result.stderr)}
        self.assertTrue(counts, result.stderr[-2000:])
        for petrol in ("224201", "225889", "22580F", "2256D7", "224300", "015C"):
            self.assertEqual(counts[petrol], 0, counts)
        self.assertEqual(counts["224CF0"] >= 2 and counts["224841"] >= 2 and counts["224517"] >= 1, True, counts)

    def test_coolant_from_obd_never_blinks(self):
        """Owner 2026-12-09 (a friend's car): MBoost's coolant flashed. On MOST every new value goes to the page at
        once; the coolant DID's valid bit was cleared before its read, so when the car refuses that DID the page got
        "no coolant" frames (the OBD oil read in between) until the OBD coolant fallback refilled it, every 2 s."""
        coolant, oil = 7, 9
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as rx:
            rx.bind(("127.0.0.1", 0))
            rx.settimeout(0.2)
            (BUILD / "state").mkdir(parents=True, exist_ok=True)
            proc = subprocess.Popen(
                [str(BUILD / "mboost-most"), "--host", "127.0.0.1", "--port", str(closed_port()), "--cycles", "60",
                 "--signals", str((1 << coolant) | (1 << oil)), "--udp-port", str(rx.getsockname()[1])],
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, env=dict(os.environ, ID6_FAKE_MOST="coolant-obd"))
            masks = []
            try:
                while proc.poll() is None:
                    try:
                        data = rx.recv(4096).decode()
                    except socket.timeout:
                        continue
                    masks.append(int(data.split()[3]))
            finally:
                proc.kill()
                err = proc.communicate()[1]
        seen = [m for m in masks if m & (1 << coolant)]
        self.assertTrue(seen, err[-2000:])
        after = masks[masks.index(seen[0]):]
        self.assertEqual([m for m in after if not m & (1 << coolant)], [], f"{len(after)} frames after coolant appeared")

    def test_ethanol_over_most(self):
        """Owner 2026-12-11 (GitHub issue 19): the active ethanol must read over MOST too, not only over the cable."""
        ethanol = 8   # BD_ETHANOL
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as rx:
            rx.bind(("127.0.0.1", 0))
            rx.settimeout(0.2)
            (BUILD / "state").mkdir(parents=True, exist_ok=True)
            proc = subprocess.Popen(
                [str(BUILD / "mboost-most"), "--host", "127.0.0.1", "--port", str(closed_port()), "--cycles", "40",
                 "--signals", str(1 << ethanol), "--udp-port", str(rx.getsockname()[1])],
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, env=dict(os.environ, ID6_FAKE_MOST="ethanol"))
            values = []
            try:
                while proc.poll() is None:
                    try:
                        p = rx.recv(4096).decode().split()
                    except socket.timeout:
                        continue
                    if int(p[3]) & (1 << ethanol):
                        values.append(float(p[5 + 2 * ethanol]))
            finally:
                proc.kill()
                err = proc.communicate()[1]
        self.assertTrue(values, err[-2000:])
        self.assertEqual(values[0], 42.0)


class MShiftMostTest(unittest.TestCase):
    """GitHub issue 48: without a cable MShift showed -- as soon as another app had the link. A missed reading now keeps
    the last value for DRIVE_HOLD_MS (2 s); MLaunch's timer (--speed-only) must still hear about it at once."""

    def frames(self, mode, busy_s, seconds, *extra):
        """[(seconds since the first full frame, rpm, kph)] with the link taken by another app busy_s long after 1 s."""
        (BUILD / "state").mkdir(parents=True, exist_ok=True)
        lease = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

        def other_app():
            time.sleep(1)
            while True:
                try:
                    lease.bind(("127.0.0.1", 42861))
                    break
                except OSError:
                    time.sleep(0.003)
            time.sleep(busy_s)
            lease.close()
        got, start = [], None
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as rx:
            rx.bind(("127.0.0.1", 0))
            rx.settimeout(20)
            # through sh: the worker leaves when its parent is gone, and a Windows Python is no parent to it
            command = " ".join(["./build/mshift-most", "--host 127.0.0.1", "--port", str(closed_port()), "--udp-port",
                                str(rx.getsockname()[1]), "--cycles 300", *extra, "; true"])
            proc = subprocess.Popen([shutil.which("sh"), "-c", command], cwd=BUILD.parent, stdout=subprocess.DEVNULL,
                                    stderr=subprocess.DEVNULL, env=dict(os.environ, ID6_FAKE_MOST=mode))
            other = None
            try:
                while start is None or time.monotonic() - start < seconds:
                    _, rpm, kph = struct.unpack("<Qii", rx.recv(64)[:16])
                    if start is None:
                        if max(rpm, kph) < 0:
                            continue
                        start = time.monotonic()
                        if busy_s:
                            other = threading.Thread(target=other_app, daemon=True)
                            other.start()
                    got.append((time.monotonic() - start, rpm, kph))
            finally:
                proc.kill()
                proc.wait()
                if other:
                    other.join()
                lease.close()
        return got

    def test_a_short_busy_link_keeps_the_last_values(self):
        got = self.frames("mshift", 1.0, 3.5)
        self.assertEqual({(rpm, kph) for _, rpm, kph in got}, {(3000, 80)}, got)
        self.assertGreater(got[-1][0], 2.5)   # and it carries on afterwards

    def test_a_long_busy_link_still_ends_in_no_value(self):
        got = self.frames("mshift", 4.0, 6.5)
        self.assertIn(-1, [rpm for _, rpm, _ in got], got)
        self.assertGreater(min(t for t, rpm, _ in got if rpm < 0), 2.5, got)
        self.assertEqual(got[-1][1:], (3000, 80))

    def test_a_car_without_road_speed_still_shows_the_engine_speed(self):
        got = self.frames("mshift-no-speed", 0, 2.0)
        self.assertEqual({(rpm, kph) for _, rpm, kph in got}, {(3000, -1)}, got)

    def test_mlaunch_hears_about_a_missed_speed_at_once(self):
        got = self.frames("mshift", 1.0, 3.0, "--speed-only")
        self.assertLess(min([t for t, _, kph in got if kph < 0], default=9), 2.2, got)


if __name__ == "__main__":
    unittest.main()
