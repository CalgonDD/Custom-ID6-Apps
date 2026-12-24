"""MDrive's Engine Health helper (src/mdrive_health_worker.c) against a fake petrol engine over HSFZ
(docs/superpowers/specs/2026-12-19-mdrive-engine-health-design.md): only 22 reads of the listed ids, BMW's maths, "-"
for anything not answered, and only "ERROR no reply" when the engine says nothing at all."""
from pathlib import Path
import subprocess
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mstrobe import Gateway  # noqa: E402

WORKER = str(Path(__file__).resolve().parents[1] / "build" / "mdrive-health-host")
H = bytes.fromhex
DME, DME2 = 0x12, 0x13
MISFIRES = [0x4B23, 0x4B24, 0x4B25, 0x4B30, 0x4B31, 0x4B32, 0x4B33, 0x4B34, 0x4B35, 0x4B40, 0x4B41, 0x4B42]  # 1-12
CYLINDERS = 0x4502   # the cylinder count (DME8 / Bx8 / the newer V8 computer only)
BANDS = {"coolant": [0x4AEB, 0x4AEC, 0x4AED, 0x4AEE, 0x4AEF], "oil": [0x4AF0, 0x4AF1, 0x4AF2, 0x4AF3],
         "gearbox": [0x4AF5, 0x4AF6, 0x4AF7, 0x4AF8, 0x4AF9]}
REST = [0x4AB3] + [d for g in BANDS.values() for d in g]


def reads(ecu, dids):
    return [(ecu, b"\x22" + d.to_bytes(2, "big")) for d in dids]


class Engine:
    """values: {did: hex}; None or missing = refused (NRC 31). second: the second engine computer's {did: hex}
    (None: there is none, it never answers). silent: no answer to anything. Default: an older six (no count)."""

    def __init__(self, values=None, silent=False, second=None):
        self.silent, self.second = silent, second
        self.values = {d: "0000" for d in MISFIRES[:6]}
        self.values.update({0x4B24: "0002", 0x4AB3: "000004D2",
                            0x4AEB: "E8F6", 0x4AEC: "1460", 0x4AED: "0290", 0x4AEE: "0000", 0x4AEF: "0000",
                            0x4AF0: "2E14", 0x4AF1: "CA3D", 0x4AF2: "07AE", 0x4AF3: "0000",
                            0x4AF5: "4000", 0x4AF6: "BD71", 0x4AF7: "028F", 0x4AF8: "0000", 0x4AF9: "0000"})
        self.values.update(values or {})

    def __call__(self, ecu, req):
        if self.silent:
            return None
        assert ecu in (DME, DME2) and req[0] == 0x22 and len(req) == 3, (ecu, req.hex())
        if ecu == DME2 and self.second is None:
            return None
        v = (self.values if ecu == DME else self.second).get(int.from_bytes(req[1:], "big"))
        return H("7F2231") if v is None else b"\x62" + req[1:] + H(v)


class HealthWorkerTest(unittest.TestCase):
    def run_worker(self, engine):
        gw = Gateway(engine)
        try:
            out = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port)], capture_output=True, timeout=120)
        finally:
            gw.close()
        self.assertFalse([e for e in gw.errors if not isinstance(e, OSError)], gw.errors)
        self.requests = gw.requests
        return out.stdout.decode().strip().splitlines()

    def test_reads_every_value_with_bmws_maths(self):
        lines = self.run_worker(Engine())
        want = ([f"V misfire {c} {2 if c == 2 else 0}" for c in range(1, 7)] + ["V mil 12.34"] +
                ["V band coolant 0 91.0", "V band coolant 1 8.0", "V band coolant 2 1.0", "V band coolant 3 0.0",
                 "V band coolant 4 0.0", "V band oil 0 18.0", "V band oil 1 79.0", "V band oil 2 3.0", "V band oil 3 0.0",
                 "V band gearbox 0 25.0", "V band gearbox 1 74.0", "V band gearbox 2 1.0", "V band gearbox 3 0.0",
                 "V band gearbox 4 0.0", "OK"])
        self.assertEqual(lines, want)
        # an older six: no count, so every cylinder is asked, and once whether a second computer is there
        self.assertEqual(self.requests, reads(DME, [CYLINDERS] + MISFIRES) + reads(DME2, MISFIRES[:1]) + reads(DME, REST))
        self.assertNotIn(0x4AF4, REST)

    def misfires(self, lines):
        return [l for l in lines if l.startswith("V misfire ")]

    def test_the_engine_computer_says_how_many_cylinders(self):
        twelve = {d: "0000" for d in MISFIRES}
        for count in (3, 4, 6):
            lines = self.run_worker(Engine({**twelve, CYLINDERS: f"{count:02X}"}))
            self.assertEqual(self.misfires(lines), [f"V misfire {c} 0" for c in range(1, count + 1)])
            self.assertEqual(self.requests[:1 + count], reads(DME, [CYLINDERS] + MISFIRES[:count]))
            self.assertNotIn(DME2, [e for e, _ in self.requests])                 # six or fewer: one computer
        lines = self.run_worker(Engine({**twelve, CYLINDERS: "08", 0x4B24: "0002"}, second={**twelve, 0x4B24: "0005"}))
        self.assertEqual(self.misfires(lines), [f"V misfire {c} {5 if c == 2 else 0}" for c in range(1, 9)])
        self.assertEqual(self.requests[9:17], reads(DME2, MISFIRES[:8]))      # both computers, the higher count

    def test_an_older_v8_or_v12_is_told_by_its_second_computer(self):
        ten = {d: "0000" for d in MISFIRES[:10]}                                # N63TU / S63TU list cylinders 1-10
        lines = self.run_worker(Engine({**ten, 0x4B33: "0001"}, second={**ten, 0x4B25: "0003"}))
        self.assertEqual(self.misfires(lines), [f"V misfire {c} {3 if c == 3 else 1 if c == 7 else 0}" for c in range(1, 9)])
        twelve = {d: "0000" for d in MISFIRES}
        lines = self.run_worker(Engine(twelve, second={**twelve, 0x4B41: "0004"}))   # N74: misfires on cylinder 11
        self.assertEqual(len(self.misfires(lines)), 12)
        self.assertIn("V misfire 11 4", lines)

    def test_refused_odd_or_empty_is_a_dash(self):
        lines = self.run_worker(Engine({0x4B30: None, 0x4AEE: "FFFF", 0x4AF2: "02", 0x4AB3: "FFFFFFFF"}))
        for line in ("V misfire 4 -", "V band coolant 3 -", "V band oil 2 -", "V mil -"):
            self.assertIn(line, lines)
        self.assertEqual(lines[-1], "OK")

    def test_nothing_answered_is_no_reply(self):
        self.assertEqual(self.run_worker(Engine(silent=True)), ["ERROR no reply"])


if __name__ == "__main__":
    unittest.main()
