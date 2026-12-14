"""MBoost's collector with the OBD gateway unreachable, on a simulated MOST tunnel (tests/fake_most_mboost.c).

Since 2026-11-18 MBoost also reads the gearbox (EGS 0x18, transmission temperature DA12) over MOST, because the
owner's car answered there. The fake stamps every reply as the DME's, so here the gearbox never answers - the
case of a car whose tunnel does not reach the EGS. Then the gearbox read must be paused (30 s), not retried every
cycle, and the DME reads after it in the list must keep going.
"""
from pathlib import Path
import os
import re
import socket
import subprocess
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


if __name__ == "__main__":
    unittest.main()
