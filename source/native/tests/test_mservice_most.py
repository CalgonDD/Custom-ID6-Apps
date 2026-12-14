"""MService service status and reset over the MOST UDS tunnel, with no OBD (build/mservice-most against the fake DSI,
tests/fake_most_mservice.c). The gateway port is closed, so every request must go through MOST.

Usage (from native/): python tests/test_mservice_most.py"""
from pathlib import Path
import os
import shutil
import socket
import subprocess
import tempfile
import time
import unittest

BUILD = Path(__file__).resolve().parents[1] / "build"
WORKER = BUILD / "mservice-most"
if not WORKER.exists() and WORKER.with_suffix(".exe").exists():
    WORKER = WORKER.with_suffix(".exe")


def closed_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class MostTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        (self.dir / "state" / "MServiceData").mkdir(parents=True)

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def run_worker(self, mode, *args, timeout=60):
        env = dict(os.environ, ID6_FAKE_MOST=mode)
        started = time.monotonic()
        p = subprocess.run([str(WORKER), "--host", "127.0.0.1", "--port", str(closed_port()), *args], cwd=self.dir,
                           env=env, capture_output=True, text=True, timeout=timeout)
        self.elapsed = time.monotonic() - started
        lines = p.stdout.splitlines()
        self.assertTrue(lines and lines[-1] == "DONE", p.stdout + p.stderr)
        self.counts = {l.split()[1]: int(l.split()[2]) for l in p.stderr.splitlines() if l.startswith("FAKE-COUNT ")}
        return lines

    def test_most_list_mixed_car(self):
        lines = self.run_worker("mixed", "--cbs-list")
        for v in ("V 60 0F163A 6", "V 12 0F2428 6", "V 29 0F1860 5"):
            self.assertIn(v, lines)
        t = {l.split()[1]: l.split()[2] for l in lines if l.startswith("T ")}
        self.assertTrue(t["01"].endswith("0F3FFF00"))
        self.assertTrue(t["02"].endswith("FFFFFF00"))
        self.assertNotIn("20", t)
        self.assertEqual(self.counts["60/2E"] + self.counts["12/2E"] + self.counts["29/2E"], 0)

    def test_most_reset_ok(self):
        lines = self.run_worker("mixed", "--cbs-reset", "01")
        self.assertIn("Q ok 01", lines)
        self.assertEqual(self.counts["12/2E"], 1)
        self.assertEqual(self.counts["12/010D"], 1)
        self.assertEqual(self.counts["60/2E"] + self.counts["29/2E"], 0)

    def test_most_reset_pads_on_cbs5_dsc(self):
        lines = self.run_worker("mixed", "--cbs-reset", "02")
        self.assertIn("Q ok 02", lines)
        self.assertEqual(self.counts["29/2E"], 1)

    def test_most_refusal_reads_reason(self):
        lines = self.run_worker("refuse", "--cbs-reset", "03")
        self.assertIn("Q refused 03 22 5", lines)
        self.assertEqual(self.counts["60/2E"], 1)
        self.assertEqual(self.counts["60/221002"], 1)

    def test_most_timeout_during_readback_ends(self):
        lines = self.run_worker("stall", "--cbs-reset", "01")
        self.assertLess(self.elapsed, 30)
        self.assertEqual(self.counts["12/2E"], 1)
        self.assertTrue("Q unchanged 01" in lines or [l for l in lines if l.startswith("E ")], "\n".join(lines))
        self.assertTrue([l for l in lines if l.startswith("E No answer from the") and l.endswith("(via MOST)")])

    def test_no_most_and_no_obd_says_so(self):
        lines = self.run_worker("off", "--cbs-list")
        self.assertTrue([l for l in lines if l.startswith("E Could not reach the car's modules")])


if __name__ == "__main__":
    unittest.main(verbosity=1)
