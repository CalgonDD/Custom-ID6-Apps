"""The MGFlasher worker (src/mgf_worker.c) against a fake MG Flasher Custom Code 7.3 DME behind a local HSFZ gateway.

Covers the profile gate, read-before-write, the NRC 21 retry, NRC 69 refused, the active-DID echo (9696 / 6969), MOST,
read-back verification, Gen 1 radiator, MOST refused and no reply."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mstrobe import Gateway  # noqa: E402

BUILD = Path(__file__).resolve().parents[1] / "build"
WORKER = str(BUILD / "mgf-host")
GEN2 = {"map": ("60107F32", 2), "burbles": ("60107F67", 1), "cooling": ("60107F98", 1), "antilag": ("60107F1A", 2),
        "exhaust": ("60107F6F", 1), "valet": ("60107FC7", 1), "ethanol-enable": ("60107F8B", 1),
        "ethanol-value": ("60107F26", 2), "radiator": ("B0007345", 1), "ethanol-content": ("60107F28", 2)}
DIDS = {0x6945: "map", 0x6946: "burbles", 0x6947: "cooling", 0x6948: "antilag", 0x6949: "exhaust", 0x694A: "valet",
        0x694B: "ethanol-enable", 0x694C: "ethanol-value", 0x694E: "radiator"}
MULT = {"antilag": 200, "ethanol-value": 200}
ECHO2 = bytes.fromhex("60107F14")


class Dme:
    """Gen 2 memory (little-endian). busy: answer the first n writes 7F 2E 21. nrc: refuse writes with it.
    echo: force the active-DID echo value. stale: a write is acknowledged but memory keeps the old value."""

    def __init__(self, values=None, busy=0, nrc=None, echo=None, stale=False, silent=False):
        self.raw = {"map": 1, "burbles": 0, "cooling": 0, "antilag": 5000, "exhaust": 0, "valet": 0,
                    "ethanol-enable": 0, "ethanol-value": 16000, "radiator": 0, "ethanol-content": 32}
        self.raw.update(values or {})
        self.busy, self.nrc, self.echo, self.stale, self.silent = busy, nrc, echo, stale, silent
        self.last_did, self.write_times = 0, []

    def __call__(self, ecu, req):
        if self.silent or ecu != 0x12:
            return None
        if req[:2] == b"\x23\x14":
            addr = req[2:6]
            if addr == ECHO2:
                v = self.echo if self.echo is not None else self.last_did
                return b"\x63" + bytes((v & 0xFF, v >> 8))
            for name, (a, size) in GEN2.items():
                if addr == bytes.fromhex(a):
                    v = self.raw[name]
                    return b"\x63" + (bytes((v,)) if size == 1 else bytes((v & 0xFF, v >> 8)))
            return bytes.fromhex("7f2331")
        if req[:1] == b"\x2e":
            self.write_times.append(time.monotonic())
            if self.busy:
                self.busy -= 1
                return bytes.fromhex("7f2e21")
            if self.nrc:
                return bytes((0x7F, 0x2E, self.nrc))
            did = (req[1] << 8) | req[2]
            self.last_did = did
            if not self.stale:
                name = DIDS[did]
                self.raw[name] = req[3] * MULT.get(name, 1)
            return b"\x6e" + req[1:3]
        return bytes.fromhex("7f" + req[:1].hex() + "11")


class MgfWorkerTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.profile = self.make_profile("MGF73 GEN2\n")

    def tearDown(self):
        self.dir.cleanup()

    def make_profile(self, text, name="MGFlasher-profile"):
        path = os.path.join(self.dir.name, name)
        with open(path, "w", newline="\n") as f:
            f.write(text)
        return path

    def run_worker(self, dme, *args, profile=None, extra=()):
        gw = Gateway(dme)
        try:
            result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), "--profile",
                                     profile or self.profile, *extra, *args], capture_output=True, timeout=60)
        finally:
            gw.close()
        self.assertFalse([e for e in gw.errors if not isinstance(e, OSError)], gw.errors)
        return result.stdout.decode().strip().splitlines(), [r for _, r in gw.requests]

    def writes(self, reqs):
        return [r for r in reqs if r[:1] == b"\x2e"]

    def test_damaged_profile_sends_nothing(self):
        for text in ("MGF73 GEN2", "disabled\n", "MGF73 GEN3\n"):
            lines, reqs = self.run_worker(Dme(), "--cooling", "1", profile=self.make_profile(text, "p"))
            self.assertEqual(lines[-1], "REFUSED Choose the DME generation first")
            self.assertEqual(reqs, [])

    def test_out_of_range_read_sends_nothing(self):
        lines, reqs = self.run_worker(Dme({"map": 7}), "--map", "2")
        self.assertEqual(lines[-1], "REFUSED Cannot read a valid current setting. Nothing sent.")
        self.assertEqual(self.writes(reqs), [])

    def test_verified(self):
        lines, reqs = self.run_worker(Dme(), "--cooling", "1")
        self.assertEqual(lines[-1], "OK cooling=1 verified")
        self.assertEqual(self.writes(reqs), [bytes.fromhex("2E694701B1")])
        self.assertLess(reqs.index(bytes.fromhex("231460107F9801")), reqs.index(bytes.fromhex("2E694701B1")))

    def test_requests_are_logged(self):
        """The plugin starts the worker with stderr on /dev/null, so the trace goes to <data>/MGFlasher-log.txt."""
        state = Path(WORKER).parent / "state"
        state.mkdir(exist_ok=True)
        log = state / "MGFlasher-log.txt"
        log.unlink(missing_ok=True)
        self.run_worker(Dme(), "--cooling", "1")
        text = log.read_text()
        self.assertIn("--cooling 1", text)
        self.assertIn("S > 2E694701B1", text)

    def test_antilag_and_ethanol(self):
        lines, reqs = self.run_worker(Dme(), "--antilag", "30")
        self.assertEqual(lines[-1], "OK antilag=30 verified")
        self.assertIn(bytes.fromhex("2E69481ECF"), reqs)
        lines, _ = self.run_worker(Dme(), "--ethanol-value", "85")
        self.assertEqual(lines[-1], "OK ethanol-value=85 verified")

    def test_nrc21_retries_then_ok(self):
        dme = Dme(busy=3)
        lines, reqs = self.run_worker(dme, "--valet", "1")
        self.assertEqual(lines[-1], "OK valet=1 verified")
        self.assertEqual(len(self.writes(reqs)), 4)
        gaps = [b - a for a, b in zip(dme.write_times, dme.write_times[1:])]
        for g in gaps:
            self.assertGreater(g, 0.15)
            self.assertLess(g, 0.6)

    def test_nrc69_is_refused(self):
        lines, reqs = self.run_worker(Dme(nrc=0x69), "--exhaust", "2")
        self.assertEqual(lines[-1], "REFUSED MG Flasher refused the setting (NRC 69)")
        self.assertEqual(len(self.writes(reqs)), 1)

    def test_echo_9696(self):
        lines, _ = self.run_worker(Dme(echo=0x9696), "--map", "3")
        self.assertEqual(lines[-1], "REFUSED The DME rejected the checksum")

    def test_echo_6969(self):
        lines, _ = self.run_worker(Dme(echo=0x6969), "--map", "3")
        self.assertEqual(lines[-1], "REFUSED The DME rejected the setting")

    def test_not_confirmed_warns(self):
        lines, _ = self.run_worker(Dme(stale=True), "--map", "3")
        self.assertTrue(lines[-1].startswith("WARN "), lines)

    def test_gen1_radiator_refused(self):
        lines, reqs = self.run_worker(Dme(), "--radiator", "1", profile=self.make_profile("MGF73 GEN1\n", "g1"))
        self.assertEqual(lines[-1], "REFUSED The radiator flap is Gen 2 only")
        self.assertEqual(reqs, [])

    # MOST (2026-12-09, owner "Yes"): MGFlasher uses the MOST tunnel like BM3 (tests/fake_most_mgf.c, a Gen 2 DME
    # on map 2). --most, and no network address at all, both go through the tunnel.
    def run_most(self, *args):
        (BUILD / "state").mkdir(parents=True, exist_ok=True)
        profile = self.make_profile("MGF73 GEN2\n", "most")
        result = subprocess.run([str(BUILD / "mgf-most"), *args, "--profile", profile], capture_output=True, text=True,
                                timeout=60, env=dict(os.environ, ID6_FAKE_MOST="up"))
        return result.stdout.splitlines(), result.stderr

    def test_status_over_most(self):
        lines, err = self.run_most("--most", "--status")
        self.assertIn("V map 2", lines, err[-1500:])
        self.assertEqual(lines[-1], "OK", err[-1500:])

    def test_write_over_most_without_a_network_address(self):
        lines, err = self.run_most("--map", "2")
        self.assertEqual(lines[-1], "OK map=2 verified", err[-1500:])
        log = (BUILD / "state" / "MGFlasher-log.txt").read_text(errors="replace")   # the worker logs requests here
        self.assertIn("S > 2E694502B0", log.split("--profile")[-1])

    def test_status(self):
        lines, reqs = self.run_worker(Dme({"map": 2, "antilag": 6001}), "--status")
        self.assertIn("V map 2", lines)
        self.assertIn("V antilag -", lines)   # odd: not a valid antilag reading
        self.assertIn("V ethanol-content 32", lines)
        self.assertIn("V ethanol-value 16000", lines)
        self.assertEqual(lines[-1], "OK")
        self.assertEqual(self.writes(reqs), [])

    def test_no_reply(self):
        lines, reqs = self.run_worker(Dme(silent=True), "--cooling", "1")
        self.assertEqual(lines[-1], "ERROR no reply")
        self.assertEqual(self.writes(reqs), [])


if __name__ == "__main__":
    unittest.main()
