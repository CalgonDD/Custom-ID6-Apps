"""MxDrive's worker (src/mxdrive_worker.c) against a fake F-series xDrive car (DSC_25 0F1860, transfer case 0F1480) behind
a local HSFZ gateway, and over the simulated MOST tunnel. The point of most tests: no write goes out after any missing,
wrong or slow check (docs/superpowers/specs/2026-12-15-mxdrive-design.md)."""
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
WORKER = str(BUILD / "mxdrive-host")
H = bytes.fromhex
DSC, LMV, EGS, DME = 0x29, 0x19, 0x18, 0x12
REAR, XDRIVE = H("2EDBE100"), H("2EDBE101")


class Car:
    """Engine running, in Park, xDrive on. over: {(ecu, request): reply, None = silent, or a list used one by one}.
    ack: the answer to the write (None = none). stuck: the transfer case never changes. delay: seconds per check."""

    def __init__(self, over=None, ack=H("6EDBE1"), stuck=False, delay=0, mode=0x20, rear=0x28, active=None):
        self.over, self.ack, self.stuck, self.delay, self.mode, self.rear = over or {}, ack, stuck, delay, mode, rear
        # the brake module's own setting (22 DBE1): off when the car starts in rear-wheel drive
        self.active = active if active is not None else int(mode not in (0x28, 0x70))

    def __call__(self, ecu, req):
        if (ecu, req) in self.over:
            return self.over[ecu, req]
        if req[:1] == b"\x2e":
            assert ecu == DSC and req in (REAR, XDRIVE), (ecu, req.hex())
            if not self.stuck and not (self.ack and self.ack[0] == 0x7F):
                self.mode = self.rear if req == REAR else 0x20
                self.active = int(req == XDRIVE)
            return self.ack
        if (ecu, req) in ((EGS, H("22DA2E")), (DME, H("010C")), (DME, H("010D"))):
            time.sleep(self.delay)
        return {(DSC, H("22F150")): H("62F1500F1860"), (LMV, H("22F150")): H("62F1500F1480"),
                (DSC, H("22DBE1")): H("62DBE1") + bytes((self.active,)), (LMV, H("224002")): H("6240020000") + bytes((self.mode, 0, 0)),
                (EGS, H("22DA2E")): H("62DA2E0001"), (DME, H("010C")): H("410C0A60"),
                (DME, H("010D")): H("410D00")}.get((ecu, req))


class MxDriveWorkerTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.accepted = self.make("RWD RISK ACCEPTED\n")

    def tearDown(self):
        self.dir.cleanup()

    def make(self, text, name="accepted"):
        path = os.path.join(self.dir.name, name)
        with open(path, "w", newline="\n") as f:
            f.write(text)
        return path

    def run_worker(self, car, *args, accepted=None):
        gw = Gateway(car)
        log = BUILD / "state" / "MxDrive-log.txt"     # the worker's stderr goes there
        log.unlink(missing_ok=True)
        try:
            result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), "--accepted",
                                     accepted or self.accepted, *args], capture_output=True, timeout=60)
        finally:
            gw.close()
        self.assertFalse([e for e in gw.errors if not isinstance(e, OSError)], gw.errors)
        self.writes = [(e, r) for e, r in gw.requests if r[:1] not in (b"\x22", b"\x01", b"\x19")]
        self.log = log.read_text(errors="replace") if log.exists() else ""
        return result.stdout.decode().strip().splitlines(), gw.requests

    def refused(self, over, *args, **car):
        lines, _ = self.run_worker(Car(over, **car), *(args or ("--rear",)))
        self.assertTrue(lines[-1].startswith("REFUSED ") or lines == ["ERROR no reply"], lines)
        self.assertEqual(self.writes, [], over)
        return lines[-1]

    def test_status_only_reads(self):
        lines, _ = self.run_worker(Car(), "--status")
        self.assertEqual(lines, ["I dsc 0F1860", "I lmv 0F1480", "V mode 1", "V engine 1", "V ready 1", "OK"])
        self.assertEqual(self.writes, [])

    def test_status_reads_every_mode(self):
        for raw, mode in ((0x20, "1"), (0x28, "0"), (0x70, "0"), (0x60, "-"), (0x61, "-"), (0x80, "-"), (0xE0, "-"),
                          (0xFF, "-"), (0x21, "-"), (0x00, "-")):
            lines, _ = self.run_worker(Car(mode=raw), "--status")
            self.assertIn(f"V mode {mode}", lines, hex(raw))

    def test_clutch_opened_while_xdrive_is_set_is_still_xdrive(self):
        """Tester 2026-12-25: driving in xDrive the page flipped to rear-wheel drive now and then. 28 = "open the
        clutch fast", which the car also orders for a moment by itself; rear-wheel drive only counts with the brake
        module's own setting (22 DBE1) off."""
        for raw in (0x28, 0x70):
            lines, _ = self.run_worker(Car(mode=raw, active=1), "--status")
            self.assertIn("V mode 1", lines, hex(raw))

    def test_status_engine_off_is_not_ready(self):
        lines, _ = self.run_worker(Car({(DME, H("010C")): H("410C0000"), (EGS, H("22DA2E")): H("62DA2E0006")}, mode=0x60),
                                   "--status")
        self.assertEqual(lines[2:], ["V mode -", "V engine 0", "V ready 0", "OK"])

    def test_switches_to_rear_once(self):
        for rear in (0x28, 0x70):
            lines, reqs = self.run_worker(Car(rear=rear), "--rear")
            self.assertEqual(lines[-1], "OK rear")
            self.assertEqual(self.writes, [(DSC, REAR)])
            # Park, engine and speed are the last things read before the write, speed the very last.
            i = reqs.index((DSC, REAR))
            self.assertEqual(reqs[i - 3:i], [(EGS, H("22DA2E")), (DME, H("010C")), (DME, H("010D"))])

    def test_the_brake_modules_fault_memory_is_logged_after_a_switch_and_a_status(self):
        # A tester's video (24 Dec): after rear-wheel drive the dash shows a stability control warning. The log must
        # say which faults the brake module holds. Read only, after the result line, and a silent module changes nothing.
        faults = {(DSC, H("19020C")): H("5902FF5E20F52C")}
        for args, last in (("--rear",), "OK rear"), (("--status",), "OK"):
            lines, reqs = self.run_worker(Car(faults), *args)
            self.assertEqual(lines[-1], last)
            self.assertEqual(reqs[-1], (DSC, H("19020C")))
            self.assertIn("S 29 > 19020C\nS 29 < 5902FF5E20F52C\n", self.log.replace("\r", ""))
        lines, _ = self.run_worker(Car(), "--rear")
        self.assertEqual(lines[-1], "OK rear")
        self.assertIn("S 29 > 19020C\nS 29 < none\n", self.log.replace("\r", ""))
        self.refused({(LMV, H("22F150")): H("62F1500F1481")})
        self.assertNotIn("1902", self.log)     # a car that is not supported is not asked this either

    def test_switches_back(self):
        lines, _ = self.run_worker(Car(mode=0x28), "--xdrive", accepted=self.make("", "none"))
        self.assertEqual(lines[-1], "OK xdrive")      # going back to xDrive needs no accepted warning
        self.assertEqual(self.writes, [(DSC, XDRIVE)])

    def test_rear_needs_the_accepted_warning(self):
        for text in ("", "RWD RISK ACCEPTED", "declined\n", "RWD RISK ACCEPTED\nx"):
            lines, reqs = self.run_worker(Car(), "--rear", accepted=self.make(text, "bad"))
            self.assertEqual(lines[-1], "REFUSED Read and accept the warning first")
            self.assertEqual(reqs, [])
        lines, reqs = self.run_worker(Car(), "--rear", accepted=os.path.join(self.dir.name, "missing"))
        self.assertEqual((lines[-1], reqs), ("REFUSED Read and accept the warning first", []))

    def test_other_cars_are_never_written(self):
        for index in ("0F2510", "0F2850", "0F1BD0", "0F2100", "0F2500"):
            for job in ("--rear", "--xdrive", "--status"):
                text = self.refused({(DSC, H("22F150")): H("62F150" + index)}, job)
                self.assertIn("not supported", text)
        self.refused({(LMV, H("22F150")): H("62F1500F1481")})
        self.refused({(DSC, H("22F150")): H("62F150010F1860")})     # an unknown identification format

    def test_rear_wheel_drive_car(self):
        """The owner's car: the same brake module, nothing at 0x19."""
        text = self.refused({(LMV, H("22F150")): None}, "--status")
        self.assertIn("No xDrive transfer case", text)
        self.refused({(LMV, H("22F150")): None})

    def test_nothing_is_sent_after_a_missing_or_wrong_check(self):
        refusal = lambda q: bytes((0x7F, q[0], 0x31))  # noqa: E731
        cases = [(DSC, H("22F150"), None), (DSC, H("22DBE1"), None), (LMV, H("224002"), None), (LMV, H("224002"), H("6240020000")),
                 (LMV, H("224002"), H("62400200006000")),
                 (EGS, H("22DA2E"), None), (EGS, H("22DA2E"), H("62DA2E0006")), (EGS, H("22DA2E"), H("62DA2E000A")),
                 (EGS, H("22DA2E"), H("62DA2E0005")), (EGS, H("22DA2E"), H("62DA2E0101")), (EGS, H("22DA2E"), H("62DA2E00")),
                 (EGS, H("22DA2E"), H("62DA2E000100")),
                 (DME, H("010C"), None), (DME, H("010C"), H("410C0000")), (DME, H("010C"), H("410C0A")),
                 (DME, H("010D"), None), (DME, H("010D"), H("410D01")), (DME, H("010D"), H("410D0000"))]
        cases += [(e, q, refusal(q)) for e, q in {(e, q) for e, q, _ in cases}]
        for ecu, req, reply in cases:
            for job in ("--rear", "--xdrive"):
                with self.subTest(ecu=hex(ecu), req=req.hex(), reply=reply and reply.hex(), job=job):
                    self.refused({(ecu, req): reply}, job)

    def test_slow_checks_are_too_old(self):
        self.assertIn("too slow", self.refused({}, delay=0.6))

    def test_refused_write_is_not_retried(self):
        for nrc in ("21", "22", "33", "7F"):
            lines, _ = self.run_worker(Car(ack=H("7F2E" + nrc)), "--rear")
            self.assertEqual(lines[-1], f"REFUSED The brake module refused (NRC {nrc}). Not changed.")
            self.assertEqual(self.writes, [(DSC, REAR)])

    def test_no_acknowledgement_is_settled_by_the_transfer_case(self):
        lines, _ = self.run_worker(Car(ack=None), "--rear")
        self.assertEqual((lines[-1], self.writes), ("OK rear", [(DSC, REAR)]))

    def test_never_says_on_without_the_transfer_case(self):
        for ack in (H("6EDBE1"), None):
            lines, _ = self.run_worker(Car(ack=ack, stuck=True), "--rear")
            self.assertTrue(lines[-1].startswith("WARN Not confirmed"), lines)
            self.assertEqual(self.writes, [(DSC, REAR)])

    def test_bad_arguments(self):
        for args in ([], ["--rear", "--xdrive"], ["--rear", "1"], ["--status", "--status"], ["--host"]):
            self.assertEqual(subprocess.run([WORKER, *args], capture_output=True, timeout=10).returncode, 2, args)

    # Over MOST (tests/fake_most_mxdrive.c): an xDrive car already reading "clutch open".
    def run_most(self, mode, *args):
        (BUILD / "state").mkdir(parents=True, exist_ok=True)
        log = BUILD / "state" / "MxDrive-log.txt"
        log.unlink(missing_ok=True)
        result = subprocess.run([str(BUILD / "mxdrive-most"), "--accepted", self.accepted, *args], capture_output=True,
                                text=True, timeout=60, env=dict(os.environ, ID6_FAKE_MOST=mode))
        return result.stdout.splitlines(), log.read_text(errors="replace")

    def test_over_most(self):
        lines, log = self.run_most("up", "--most", "--status")
        self.assertEqual(lines, ["I dsc 0F1860", "I lmv 0F1480", "V mode 0", "V engine 1", "V ready 1", "OK"], log)
        self.assertNotIn("2EDBE1", log)
        lines, log = self.run_most("up", "--rear")       # no network address: MOST only
        self.assertEqual(lines[-1], "OK rear", log)
        self.assertEqual(log.count("> 2EDBE100"), 1)

    def test_over_most_a_silent_transfer_case_means_no_write(self):
        lines, log = self.run_most("nolmv", "--rear")
        self.assertTrue(lines[-1].startswith("REFUSED No xDrive transfer case"), log)
        self.assertNotIn("2EDBE1", log)


if __name__ == "__main__":
    unittest.main()
