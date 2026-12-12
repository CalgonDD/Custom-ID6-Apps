"""MService service status and reset (mservice-qnx --cbs-list / --cbs-reset ID) against a fake car over HSFZ.

The fake answers as the cluster (0x60), the engine (0x12) and the DSC (0x29), each with its 22 F1 50 index and its own
22 10 01 item list (design docs/superpowers/specs/2026-12-12-mservice-service-reset-design.md). Item bytes are made
up; the layout is the research's (12 bytes per item, no count byte).

Usage (from native/): python tests/test_mservice_cbs.py [path to worker] [TestClass ...]"""
import glob
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
ARGS = [a for a in sys.argv[1:] if not a[0].isupper()]
WORKER = Path(ARGS[0]).resolve() if ARGS else NATIVE / "build" / "mservice-host"
if not WORKER.exists() and WORKER.with_suffix(".exe").exists():
    WORKER = WORKER.with_suffix(".exe")

KOMB_G11, KOMBRDCT, KOMB25 = "0F2270", "0F163A", "0F1630"
DME8FF, DME_BX8 = "0F2428", "0F1D20"
DSC_G11, DSC_25, DSC_25B = "0F2100", "0F1860", "0F1620"
NAMES = {0x60: "cluster", 0x12: "engine", 0x29: "DSC"}


def item(iid, value=300, unit=1, status=0, count=1, avail=0x50, month=0x0F, year=0x3F):
    return bytes([iid, value >> 8, value & 0xFF, (status << 4) | unit, count, avail, 0xFF, month, year, 0xFF, 0, 0])


def items(*ids):
    return b"".join(item(i) for i in ids)


class Module:
    """One module: its index, its item list, and what a 2E 10 01 does (took: the next read shows 100 %)."""

    def __init__(self, index, listing=b"", answers_list=True, reset="took", refuse_nrc=0x22):
        self.index, self.listing, self.answers_list = index, listing, answers_list
        self.reset, self.refuse_nrc = reset, refuse_nrc
        self.extra = {}           # request hex -> reply bytes (None = silent)

    def respond(self, req):
        h = req.hex().upper()
        if h in self.extra:
            return self.extra[h]
        if h == "22F150":
            return None if self.index is None else bytes.fromhex("62F150" + self.index)
        if h == "221001":
            return bytes.fromhex("621001") + self.listing if self.answers_list else None
        if h.startswith("2E1001"):
            if self.reset == "hold":
                time.sleep(0.8)
                self.reset = "took"
            if self.reset == "refuse":
                return bytes([0x7F, 0x2E, self.refuse_nrc])
            if self.reset in ("took", "hold"):
                iid, out = req[4], b""
                for k in range(0, len(self.listing) - len(self.listing) % 12, 12):
                    one = bytearray(self.listing[k:k + 12])
                    if one[0] == iid:
                        one[5] = 0x64
                    out += bytes(one)
                self.listing = out + self.listing[len(self.listing) - len(self.listing) % 12:]
            return bytes([0x6E, 0x10, 0x01])
        return None


class FakeCar:
    def __init__(self, modules, speed=0):
        self.modules = modules      # {ecu: Module}
        self.speed = speed          # km/h for OBD 01 0D at 0x12; None = no answer
        self.requests = []          # (ecu, bytes)
        self.sock = socket.socket()
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(4)
        self.port = self.sock.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            threading.Thread(target=self.session, args=(conn,), daemon=True).start()

    def session(self, conn):
        def read(n):
            b = b""
            while len(b) < n:
                part = conn.recv(n - len(b))
                if not part:
                    raise ConnectionError
                b += part
            return b

        try:
            while True:
                length, ctrl = struct.unpack(">IH", read(6))
                body = read(length)
                if ctrl != 1 or len(body) < 3:
                    continue
                ecu, req = body[1], body[2:]
                self.requests.append((ecu, req))
                answer = None
                if ecu == 0x12 and req == bytes([0x01, 0x0D]):
                    answer = None if self.speed is None else bytes([0x41, 0x0D, self.speed])
                elif ecu in self.modules:
                    answer = self.modules[ecu].respond(req)
                if answer is not None:
                    payload = bytes([ecu, 0xF4]) + answer
                    conn.sendall(struct.pack(">IH", len(payload), 1) + payload)
        except (ConnectionError, OSError):
            return

    def sent(self, ecu=None, prefix=""):
        return [r.hex().upper() for e, r in self.requests if (ecu is None or e == ecu) and r.hex().upper().startswith(prefix)]

    def close(self):
        self.sock.close()


def car(cluster=KOMBRDCT, dme=DME8FF, dsc=DSC_25, listing=None, **kw):
    listing = items(0x01, 0x02, 0x03, 0x06, 0x11, 0x20) if listing is None else listing
    mods = {0x60: Module(cluster, listing), 0x12: Module(dme, items(0x01, 0x0D)), 0x29: Module(dsc, items(0x02, 0x06))}
    return FakeCar(mods, **kw)


class Base(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        (self.dir / "state" / "MServiceData").mkdir(parents=True)
        self.car = None

    def tearDown(self):
        if self.car:
            self.car.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    def run_worker(self, *args, timeout=60):
        cmd = [str(WORKER), "--host", "127.0.0.1", "--port", str(self.car.port), *args]
        p = subprocess.run(cmd, cwd=self.dir, capture_output=True, text=True, timeout=timeout)
        lines = p.stdout.splitlines()
        self.assertTrue(lines and lines[-1] == "DONE", p.stdout + p.stderr)
        return lines

    @staticmethod
    def starting(lines, letter):
        return [l for l in lines if l.startswith(letter + " ")]

    def item_line(self, lines, iid):
        found = [l.split() for l in self.starting(lines, "I") if l.split()[1] == "%02X" % iid]
        self.assertTrue(found, "\n".join(lines))
        return found[0]

    def t_line(self, lines, iid):
        found = [l.split()[2] for l in self.starting(lines, "T") if l.split()[1] == "%02X" % iid]
        return found[0] if found else None


class CbsListTest(Base):
    def test_cbs6_car_lists_and_offers(self):
        self.car = car(KOMB_G11, DME8FF, DSC_G11, items(0x01, 0x02, 0x03, 0x20))
        lines = self.run_worker("--cbs-list")
        for v in ("V 60 0F2270 6", "V 12 0F2428 6", "V 29 0F2100 6"):
            self.assertIn(v, lines)
        for iid in (0x01, 0x02, 0x03):
            self.assertEqual(self.item_line(lines, iid)[-1], "1")
        self.assertEqual(self.item_line(lines, 0x20)[-1], "0")
        self.assertEqual(self.t_line(lines, 0x01), "2E10010101641F80000FFF0F3FFF00")
        self.assertIsNone(self.t_line(lines, 0x20))

    def test_item_line_fields(self):
        self.car = car(KOMB_G11, DME8FF, DSC_G11, item(0x01, value=1234, unit=1, status=0, count=3, month=6, year=28))
        f = self.item_line(self.run_worker("--cbs-list"), 0x01)
        self.assertEqual(f, ["I", "01", "12340", "km", "0", "6", "2028", "3", "12", "1"])

    def test_cbs5_car_uses_ff_ff(self):
        self.car = car(KOMB25, DME_BX8, DSC_25B)
        lines = self.run_worker("--cbs-list")
        self.assertTrue(self.t_line(lines, 0x03).endswith("FFFFFF00"))
        self.assertTrue(self.t_line(lines, 0x01).endswith("FFFFFF00"))

    def test_owner_mixed_car(self):
        self.car = car(KOMBRDCT, DME8FF, DSC_25)
        lines = self.run_worker("--cbs-list")
        self.assertIn("V 29 0F1860 5", lines)
        self.assertTrue(self.t_line(lines, 0x02).endswith("FFFFFF00"))
        self.assertTrue(self.t_line(lines, 0x01).endswith("0F3FFF00"))
        self.assertTrue(self.t_line(lines, 0x03).endswith("0F3FFF00"))

    def test_unknown_index_read_only(self):
        self.car = car(dme="0F9999")
        lines = self.run_worker("--cbs-list")
        self.assertIn("V 12 0F9999 ?", lines)
        self.assertEqual(self.item_line(lines, 0x01)[-1], "0")
        self.assertIsNone(self.t_line(lines, 0x01))

    def test_silent_module_is_reported_not_fatal(self):
        self.car = car(dsc=None)
        lines = self.run_worker("--cbs-list")
        self.assertIn("V 29 none ?", lines)
        self.assertIn("E No answer from the DSC", lines)
        self.assertEqual(self.item_line(lines, 0x02)[-1], "0")
        self.assertEqual(self.item_line(lines, 0x03)[-1], "1")

    def test_cbs_owner_silent_on_read_not_offered(self):
        self.car = car()
        self.car.modules[0x29].answers_list = False
        lines = self.run_worker("--cbs-list")
        self.assertIn("E No answer from the DSC", lines)
        self.assertEqual(self.item_line(lines, 0x02)[-1], "0")
        self.assertEqual(self.item_line(lines, 0x06)[-1], "0")
        self.assertEqual(self.item_line(lines, 0x11)[-1], "1")

    def test_cbs_list_ignores_a_ragged_tail(self):
        self.car = car(listing=items(0x03, 0x11) + bytes(7))
        lines = self.run_worker("--cbs-list")
        self.assertEqual(len(self.starting(lines, "I")), 2)

    def test_cbs_list_sends_no_write(self):
        self.car = car()
        self.run_worker("--cbs-list")
        self.assertFalse([r for r in self.car.sent() if r.startswith("2E") or r.startswith("31")])

    def test_no_car_still_ends(self):
        self.car = car()
        self.car.close()
        p = subprocess.run([str(WORKER), "--host", "127.0.0.1", "--port", str(self.car.port), "--cbs-list"],
                           cwd=self.dir, capture_output=True, text=True, timeout=60)
        lines = p.stdout.splitlines()
        self.assertEqual(lines[-1], "DONE")
        self.assertTrue(self.starting(lines, "E"))


class CbsResetTest(Base):
    OIL6 = "2E10010101641F80000FFF0F3FFF00"

    def test_reset_oil_cbs6_ok(self):
        self.car = car()
        lines = self.run_worker("--cbs-reset", "01")
        self.assertEqual(self.car.sent(0x12, "2E"), [self.OIL6])
        self.assertEqual(self.car.sent(prefix="2E"), [self.OIL6])
        self.assertIn("Q ok 01", lines)
        self.assertTrue(glob.glob(str(self.dir / "state" / "MServiceData" / "cbs-before-*.txt")))
        # the list is printed again after the result
        self.assertGreater(lines.index("Q ok 01"), 0)
        self.assertTrue([l for l in lines[lines.index("Q ok 01"):] if l.startswith("I ")])

    def test_speed_checked_before_the_write(self):
        self.car = car()
        self.run_worker("--cbs-reset", "01")
        order = [r.hex().upper() for e, r in self.car.requests if e == 0x12]
        self.assertLess(order.index("010D"), order.index(self.OIL6))

    def test_reset_pads_cbs5_reads_f101_first(self):
        self.car = car(dsc=DSC_25)
        self.car.modules[0x29].extra["22F101"] = bytes.fromhex("62F10101")
        lines = self.run_worker("--cbs-reset", "02")
        dsc = self.car.sent(0x29)
        self.assertIn("22F101", dsc)
        writes = [r for r in dsc if r.startswith("2E")]
        self.assertEqual(len(writes), 1)
        self.assertTrue(writes[0].endswith("FFFFFF00"))
        self.assertLess(dsc.index("22F101"), dsc.index(writes[0]))
        self.assertIn("Q ok 02", lines)

    def test_refusal_reads_reason(self):
        self.car = car()
        self.car.modules[0x60].reset = "refuse"
        self.car.modules[0x60].extra["221002"] = bytes.fromhex("62100205")
        lines = self.run_worker("--cbs-reset", "03")
        self.assertIn("Q refused 03 22 5", lines)
        self.assertEqual(len(self.car.sent(prefix="2E")), 1)

    def test_refusal_on_cbs5_cluster_has_no_reason(self):
        self.car = car(KOMB25, DME_BX8, DSC_25B)
        self.car.modules[0x60].reset = "refuse"
        lines = self.run_worker("--cbs-reset", "03")
        self.assertIn("Q refused 03 22 -", lines)
        self.assertNotIn("221002", self.car.sent(0x60))

    def test_positive_but_unchanged(self):
        self.car = car()
        self.car.modules[0x12].reset = "nochange"
        lines = self.run_worker("--cbs-reset", "01")
        self.assertIn("Q unchanged 01", lines)
        self.assertEqual(len(self.car.sent(prefix="2E")), 1)

    def test_moving_car_sends_nothing(self):
        self.car = car(speed=30)
        lines = self.run_worker("--cbs-reset", "01")
        self.assertIn("E Could not confirm the car is stopped", lines)
        self.assertEqual(self.car.sent(prefix="2E"), [])

    def test_no_speed_answer_sends_nothing(self):
        self.car = car(speed=None)
        lines = self.run_worker("--cbs-reset", "01")
        self.assertIn("E Could not confirm the car is stopped", lines)
        self.assertEqual(self.car.sent(prefix="2E"), [])

    def test_cbs_reset_rejects_bad_and_not_offered_ids(self):
        for bad in ("20", "ZZ", "1FF", "FF", ""):
            with self.subTest(bad=bad):
                self.car = car()
                lines = self.run_worker("--cbs-reset", bad)
                self.assertIn("E Reset not offered for this item", lines)
                self.assertEqual(self.car.sent(prefix="2E"), [])
                self.car.close()

    def test_unknown_version_never_written(self):
        self.car = car(dme="0F9999")
        lines = self.run_worker("--cbs-reset", "01")
        self.assertIn("E Reset not offered for this item", lines)
        self.assertEqual(self.car.sent(prefix="2E"), [])

    def test_cbs_duplicate_item_listed_twice_reset_once(self):
        self.car = car(listing=items(0x03, 0x03, 0x11))
        lines = self.run_worker("--cbs-reset", "03")
        self.assertEqual(len([l for l in self.starting(lines, "I") if l.split()[1] == "03"]), 4)   # before + after
        self.assertEqual(len(self.car.sent(0x60, "2E")), 1)

    def test_only_one_job_at_a_time_includes_reset(self):
        self.car = car()
        self.car.modules[0x60].reset = "hold"
        cmd = [str(WORKER), "--host", "127.0.0.1", "--port", str(self.car.port), "--cbs-reset", "03"]
        first = subprocess.Popen(cmd, cwd=self.dir, stdout=subprocess.PIPE, text=True)
        time.sleep(0.3)
        second = subprocess.run(cmd, cwd=self.dir, capture_output=True, text=True, timeout=60)
        first.communicate(timeout=60)
        self.assertEqual(len(self.car.sent(prefix="2E")), 1)
        self.assertIn("E another MService job is running; nothing changed", second.stdout.splitlines())


if __name__ == "__main__":
    names = [a for a in sys.argv[1:] if a[0].isupper()]
    unittest.main(argv=[sys.argv[0], *names], verbosity=1)
