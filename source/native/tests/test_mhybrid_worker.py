"""The MHybrid worker (src/mhybrid_worker.c) against a fake gateway holding a battery unit (ECU 07) and a DME (12).

Covers: reads only, frame values, the poll file, the DD68 fallback, the silent-battery back-off, --probe and MOST.
The host build keeps its files under build/state relative to its working directory, so each test runs it in a
temporary directory."""
from pathlib import Path
import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mstrobe import Gateway  # noqa: E402

BUILD = Path(__file__).resolve().parents[1] / "build"
WORKER = str(BUILD / "mhybrid-host")
MOST = str(BUILD / "mhybrid-most")
FRAME_PORT = 42916
COUNT = 17   # HYB_COUNT
FRAME = struct.Struct("<I17I17dii12s")
CHARGE, REAL_CHARGE, HEALTH, VOLT, CURRENT, BATT_COOL, ENG_COOL, V12 = range(8)
CELL_MIN, CELL_MAX, CELL_AVG, CONTACTORS, HVIL, INSULATION, CHG_LIMIT, DIS_LIMIT, POWER = range(8, 17)


class Car:
    """07 answers the Task 1 vectors (refuse: 07 answers every request 7F 22 31 instead); 12 answers OBD."""

    def __init__(self, sgbd="0F22C8", refuse=False, dd68=False):
        self.sgbd, self.refuse, self.dd68, self.battery_on = sgbd, refuse, dd68, not refuse
        self.log = []   # (monotonic time, ecu, request hex)
        self.answers = {"22F150": sgbd, "22DDBC": "030C00000000", "22DDC4": "1EA201", "226335": "00000060",
                        "22DDB4": "89A8", "22DD69": "FFFFFB31", "22DD6C": "096A", "22DDC0": "08D409BA094C01",
                        "22DD60": "01", "22DD64": "01", "22DD6A": "0010200800050001 00".replace(" ", ""),
                        "22DD7D": "0384076C", "22DD68": "89A8"}

    def __call__(self, ecu, req):
        h = req.hex().upper()
        self.log.append((time.monotonic(), ecu, h.lower()))
        if ecu == 0x12:
            return {"0105": bytes.fromhex("410580"), "0142": bytes.fromhex("41423714")}.get(h, bytes.fromhex("7F0131"))
        if ecu != 0x07:
            return None
        if not self.battery_on or (self.dd68 and h == "22DDB4"):
            return bytes.fromhex("7F2231")
        data = self.answers.get(h)
        return bytes.fromhex("62" + h[2:] + data) if data else bytes.fromhex("7F2231")


class Frames:
    def __init__(self):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", FRAME_PORT))
        self.sock.settimeout(0.2)
        self.frames, self.stop = [], False
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def run(self):
        while not self.stop:
            try:
                data = self.sock.recv(1024)
            except socket.timeout:
                continue
            except OSError:
                return
            f = FRAME.unpack(data[:FRAME.size])
            self.frames.append({"cycle": f[0], "sample": f[1:18], "value": f[18:35], "via_most": f[35],
                                "silent": f[36], "sgbd": f[37].split(b"\0")[0].decode(), "t": time.monotonic()})

    def close(self):
        self.stop = True
        self.thread.join()
        self.sock.close()


class MHybridWorkerTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.state = Path(self.dir.name) / "build" / "state"
        self.state.mkdir(parents=True)

    def tearDown(self):
        self.dir.cleanup()

    def poll(self, text):
        (self.state / "MHybrid-poll").write_text(text, newline="\n")

    def start(self, car, *args):
        gw = Gateway(car)
        frames = Frames()
        proc = subprocess.Popen([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), *args], cwd=self.dir.name,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        return gw, frames, proc

    def finish(self, gw, frames, proc, timeout=90):
        out, _ = proc.communicate(timeout=timeout)
        frames.close()
        gw.close()
        self.assertFalse([e for e in gw.errors if not isinstance(e, OSError)], gw.errors)
        return out.decode()

    def run_cycles(self, car, cycles, poll=None):
        if poll is not None:
            self.poll(poll)
        gw, frames, proc = self.start(car, "--cycles", str(cycles))
        self.finish(gw, frames, proc)
        return gw.requests, frames.frames

    def test_only_reads(self):
        reqs, _ = self.run_cycles(Car(), 5, " ".join(str(i) for i in range(16)) + "\n")
        self.assertTrue(reqs)
        for ecu, r in reqs:
            if ecu == 0x07:
                self.assertEqual((r[0], len(r)), (0x22, 3), r.hex())
            else:
                self.assertEqual(ecu, 0x12)
                self.assertIn(r.hex(), ("0105", "0142"))

    def test_frame_values(self):
        _, frames = self.run_cycles(Car(), 3)
        f = frames[-1]
        self.assertEqual(f["sgbd"], "SME_F15")
        self.assertEqual(f["silent"], 0)
        self.assertEqual(f["via_most"], 0)
        self.assertAlmostEqual(f["value"][CHARGE], 78.0)
        self.assertAlmostEqual(f["value"][CURRENT], -12.31)
        self.assertAlmostEqual(f["value"][ENG_COOL], 88.0)
        self.assertAlmostEqual(f["value"][POWER], 352.40 * -12.31 / 1000)
        for i in (CHARGE, HEALTH, VOLT, CURRENT, BATT_COOL, ENG_COOL, V12, CELL_MAX, POWER):
            self.assertEqual(f["sample"][i], f["cycle"], i)
        self.assertEqual(f["sample"][REAL_CHARGE], 0)   # not on the default poll list

    def test_poll_file_followed(self):
        car = Car()
        self.poll("1 8 9 10 11 12 13 14 15\n")
        gw, frames, proc = self.start(car, "--cycles", "6")
        time.sleep(2.5)
        switched = time.monotonic()
        self.poll("0\n")
        self.finish(gw, frames, proc)
        before = [r for t, _, r in car.log if t < switched]
        after = [r for t, _, r in car.log if t > switched + 1.5]
        self.assertNotIn("22ddbc", before)
        self.assertIn("22ddc0", before)
        self.assertIn("22ddbc", after)
        self.assertNotIn("22ddc0", after)

    def test_bad_poll_file_defaults(self):
        reqs, _ = self.run_cycles(Car(), 2, "99 x\n")
        sent = {r.hex() for _, r in reqs}
        self.assertEqual(sent, {"22f150", "22ddbc", "226335", "22ddb4", "22dd69", "22dd6c", "0105", "0142", "22ddc0"})

    def test_dd68_fallback(self):
        reqs, frames = self.run_cycles(Car(sgbd="0F1A00", dd68=True), 3)
        sent = [r.hex() for _, r in reqs]
        self.assertIn("22dd68", sent)
        self.assertLess(sent.index("22ddb4"), sent.index("22dd68"))
        self.assertAlmostEqual(frames[-1]["value"][VOLT], 352.40)
        reqs, _ = self.run_cycles(Car(dd68=True), 3)
        self.assertNotIn("22dd68", [r.hex() for _, r in reqs])

    def test_silent_battery_backs_off(self):
        """3 cycles without a positive 07 reply -> silent; then 07 is left alone, asked only DD BC 10 s later; the DME
        carries on every cycle; the first 07 answer brings the full list back."""
        car = Car(refuse=True)
        gw, frames, proc = self.start(car, "--cycles", "18")
        time.sleep(8)
        car.battery_on = True
        self.finish(gw, frames, proc)
        f = frames.frames
        self.assertEqual(f[1]["silent"], 0)
        self.assertEqual(f[2]["silent"], 1)
        self.assertEqual(f[4]["sample"][ENG_COOL], f[4]["cycle"])
        quiet = [r for t, ecu, r in car.log if ecu == 0x07 and f[2]["t"] < t < f[2]["t"] + 9.5]
        self.assertEqual(quiet, [])
        tries = [(t, r) for t, ecu, r in car.log if ecu == 0x07 and f[2]["t"] + 9.5 <= t]
        self.assertEqual(tries[0][1], "22ddbc")
        self.assertEqual(f[-1]["silent"], 0)
        self.assertEqual(f[-1]["sample"][CHARGE], f[-1]["cycle"])

    def test_silent_battery_retried_from_detail_view(self):
        """Review: the detail view never polls Charge, yet a silent battery unit must still be retried and recover."""
        car = Car(refuse=True)
        self.poll("1 8 9 10 11 12 13 14 15\n")
        gw, frames, proc = self.start(car, "--cycles", "18")
        time.sleep(8)
        car.battery_on = True
        self.finish(gw, frames, proc)
        f = frames.frames
        self.assertEqual(f[2]["silent"], 1)
        self.assertEqual(f[-1]["silent"], 0)
        self.assertEqual(f[-1]["sample"][REAL_CHARGE], f[-1]["cycle"])

    def test_probe_lines(self):
        gw = Gateway(Car())
        result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), "--probe"], cwd=self.dir.name,
                                capture_output=True, timeout=60)
        gw.close()
        self.assertEqual(result.returncode, 0)
        lines = result.stdout.decode().splitlines()
        self.assertEqual(lines[0], "07 22F150 -> 0F22C8 = SME_F15")
        self.assertIn("07 22DDBC -> 030C00000000 = 78.0", lines)
        self.assertIn("12 0105 -> 80 = 88.0", lines)
        self.assertIn("07 22DDC0 -> 08D409BA094C01 = 22.6 24.9 23.8", lines)
        self.assertEqual(lines[-1], "ROUTE hsfz")
        for ecu, r in gw.requests:
            self.assertTrue((ecu == 0x07 and r[0] == 0x22) or (ecu == 0x12 and r[0] == 0x01), r.hex())

    def test_probe_refused_and_timeout_lines(self):
        car = Car(refuse=True)
        gw = Gateway(car)
        result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), "--probe"], cwd=self.dir.name,
                                capture_output=True, timeout=60)
        gw.close()
        self.assertIn("07 22DDBC -> NRC 31", result.stdout.decode().splitlines())

    def test_most(self):
        """The fake tunnel stamps every reply as the DME's: the DME readings arrive, the battery unit's replies are
        discarded as another module's (never decoded), and the frame says MOST."""
        frames = Frames()
        result = subprocess.run([MOST, "--most", "--cycles", "2"], cwd=self.dir.name, capture_output=True,
                                timeout=90, env=dict(os.environ, ID6_FAKE_MOST="up"))
        frames.close()
        self.assertEqual(result.returncode, 0, result.stderr.decode()[-500:])
        f = frames.frames[-1]
        self.assertEqual(f["via_most"], 1)
        self.assertAlmostEqual(f["value"][ENG_COOL], 88.0)
        self.assertAlmostEqual(f["value"][V12], 14.1)
        self.assertEqual(f["sample"][CHARGE], 0)

    def test_no_gateway_uses_most(self):
        """Review: the plugin passes --host "" when there is no saved gateway; the worker must go to MOST, not exit."""
        frames = Frames()
        result = subprocess.run([MOST, "--host", "", "--cycles", "2"], cwd=self.dir.name, capture_output=True,
                                timeout=90, env=dict(os.environ, ID6_FAKE_MOST="up"))
        frames.close()
        self.assertEqual(result.returncode, 0, result.stderr.decode()[-500:])
        self.assertEqual(frames.frames[-1]["via_most"], 1)
        self.assertAlmostEqual(frames.frames[-1]["value"][ENG_COOL], 88.0)


if __name__ == "__main__":
    unittest.main()
