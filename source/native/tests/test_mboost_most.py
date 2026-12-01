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


if __name__ == "__main__":
    unittest.main()
