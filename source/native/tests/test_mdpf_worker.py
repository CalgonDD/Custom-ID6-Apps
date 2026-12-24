"""MDPF's worker (src/mdpf_worker.c) against fake DDE7 and DDE8 diesels, over HSFZ and the simulated MOST tunnel
(docs/superpowers/specs/2026-12-16-mdpf-design.md): the exact bytes of both commands, and nothing sent after any missing
or wrong check, nor twice."""
from pathlib import Path
import os
import subprocess
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mstrobe import Gateway  # noqa: E402

BUILD = Path(__file__).resolve().parents[1] / "build"
WORKER = str(BUILD / "mdpf-host")
SAVED = BUILD / "state" / "MDPF-saved.txt"
UNDO = BUILD / "state" / "MDPF-cancel.txt"
LOG = BUILD / "state" / "MDPF-log.txt"
H = bytes.fromhex
DDE, SCR = 0x12, 0x0B
DDE7 = "0F1740 0F18A0 0F1920 0F10A0 0F17B0 0F17B4 0F17B8 0F17BC 0F1EF0 0F1F70 0F1F80 0F1F90 0F1FA0".split()
DDE8 = "0F1FE8 0F1FF0 0F1FF4 0F1FF8 0F2670 0F2674 0F2678 0F267C".split()
BLOCK = bytes(range(1, 98))                       # the 97 bytes after 62 5F B4
START7 = H("2E5FB4040605") + bytes(42) + H("4E20") + bytes(50)
FILTER7 = H("2E5FB40403") + bytes(95)
FILTER8 = H("3101F57103") + bytes(95)
# BMW's own job, run offline on this block (DPF_COMMANDS_2026-12-15.md): 46-47 = 4E 20, 62-65 = 0.
START8 = H("2E5FB4") + bytes({46: 0x4E, 47: 0x20, 62: 0, 63: 0, 64: 0, 65: 0}.get(i + 3, b) for i, b in enumerate(BLOCK))
START, FILTER = {7: START7, 8: START8}, {7: FILTER7, 8: FILTER8}
# Cancel puts back 50.00 l (13 88) and the block's own "time left on the request" (block bytes 12-15 / 11-14), as BMW's job writes them.
CANCEL7 = [H("2E5FB4040605") + bytes(42) + H("1388") + bytes(50), H("2E5FB4040607") + bytes(10) + BLOCK[12:16] + bytes(80)]
CANCEL8 = [START8[:46] + H("1388") + START8[48:]]
CANCEL = {7: CANCEL7, 8: CANCEL8}
ACK = {START7: H("6E5FB4"), START8: H("6E5FB4"), FILTER7: H("6E5FB4"), FILTER8: H("7101F571"),
       **{c: H("6E5FB4") for c in CANCEL7 + CANCEL8}}


class Car:
    """A warm diesel with 20 l, soot 18.3 g, ash 30.5 g, 612 km since the last regeneration. values: {did: hex, None =
    refused}. slot: plain reads are refused, as some DDEs do. over: {(ecu, request): reply}. ack: the write's answer."""

    def __init__(self, index="0F1740", rpm=0x0A60, speed=0, slot=False, over=None, ack="good", values=None, scr=None, drops=True):
        self.index, self.rpm, self.speed, self.slot, self.over = index, rpm, speed, slot, over or {}
        self.ack, self.scr, self.defined, self.drops = ack, scr, None, drops
        self.values = {0x44BE: "04B0", 0x44BD: "07D0", 0x44EF: "2710", 0x44BF: "000956A0", 0x4458: "28F8", 0x467E: "00000001",
                       0x44BB: "00", 0x44C2: "00", 0x44BC: "1388", 0x4DFF: "0000", 0x5FB4: BLOCK.hex(), **(values or {})}

    def __call__(self, ecu, req):
        if (ecu, req) in self.over:
            return self.over[ecu, req]
        if ecu == SCR:
            return self.scr
        assert ecu == DDE, hex(ecu)
        if len(req) > 8:
            assert req in ACK, req.hex()
            if self.ack == "good" and self.drops and req in (CANCEL7[1], CANCEL8[0]):
                self.values.update({0x44BB: "00", 0x44BC: "1388"})
            return ACK[req] if self.ack == "good" else self.ack
        if req == H("22F150"):
            return H("62F150" + self.index)
        if req == H("010C"):
            return H("410C") + self.rpm.to_bytes(2, "big")
        if req == H("010D"):
            return H("410D") + bytes((self.speed,))
        if req == H("2C03F303"):
            self.defined = None
            return H("6C03F303")
        if req[:4] == H("2C01F303"):
            did, at, size = int.from_bytes(req[4:6], "big"), req[6], req[7]
            v = self.values.get(did)
            if v is None or at != 1 or size != len(H(v)):
                return H("7F2C31")
            self.defined = H(v)
            return H("6C01F303")
        if req == H("22F303"):
            return H("62F303") + self.defined
        assert req[0] == 0x22 and len(req) == 3, req.hex()
        did = int.from_bytes(req[1:], "big")
        v = self.values[did]
        if v is None or (self.slot and did != 0x5FB4):
            return H("7F2231")
        return b"\x62" + req[1:] + H(v)


class MdpfWorkerTest(unittest.TestCase):
    def setUp(self):
        SAVED.parent.mkdir(parents=True, exist_ok=True)
        if SAVED.is_dir():
            SAVED.rmdir()
        SAVED.unlink(missing_ok=True)
        UNDO.unlink(missing_ok=True)

    def run_worker(self, car, *args):
        gw = Gateway(car)
        try:
            result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), *args], capture_output=True,
                                    timeout=90)
        finally:
            gw.close()
        self.assertFalse([e for e in gw.errors if not isinstance(e, OSError)], gw.errors)
        self.requests = gw.requests
        self.writes = [(e, r) for e, r in gw.requests if r[0] not in (0x22, 0x01, 0x2C)]
        return result.stdout.decode().strip().splitlines()

    def refused(self, job, why, **car):
        lines = self.run_worker(Car(**car), job)
        self.assertEqual(self.writes, [], car)
        self.assertTrue(lines[-1].startswith("REFUSED ") or lines[-1] == "ERROR no reply", lines)
        self.assertIn(why, lines[-1])

    def test_the_expected_commands_are_bmws(self):
        self.assertEqual([len(x) for x in (START7, START8, FILTER7, FILTER8)], [100] * 4)
        self.assertEqual(START7[48:50], H("4E20"))

    def test_status(self):
        want = ["V soot 183", "V ash 305", "V temp 263", "V dist 612000", "V fuel 200", "V run 0", "V due 0", "V lock 0",
                "V engine 1", "V cancel 0", "OK"]
        for index, family in [(i, 7) for i in DDE7] + [(i, 8) for i in DDE8]:
            self.assertEqual(self.run_worker(Car(index), "--status"), [f"I dde {index}", f"I family {family}"] + want)
            self.assertEqual(self.writes, [])
        self.assertEqual(self.run_worker(Car(slot=True), "--status")[2:], want)       # only through F303
        self.assertEqual(self.writes, [])

    def test_status_shows_what_cannot_be_read_as_unknown(self):
        for v in (None, "FFFF", "04"):
            self.assertIn("V soot -", self.run_worker(Car(values={0x44BE: v}), "--status"))
        lines = self.run_worker(Car(values={0x467E: "00000002", 0x44BB: "05", 0x44C2: "03"}, rpm=0), "--status")
        self.assertEqual(lines[-6:], ["V run 1", "V due 1", "V lock 1", "V engine 0", "V cancel 0", "OK"])

    def test_a_late_slot_answer_is_never_taken_for_another_value(self):
        """The reply to 22 F303 doesn't say which value it is, so after one that never came no other slot read follows."""
        lines = self.run_worker(Car(slot=True, over={(DDE, H("22F303")): None}), "--status")
        self.assertIn("V soot -", lines)
        self.assertEqual(sum(r == H("22F303") for _, r in self.requests), 1)

    def test_start_sends_bmws_bytes_once(self):
        for index, family in [(i, 7) for i in DDE7] + [(i, 8) for i in DDE8]:
            lines = self.run_worker(Car(index), "--start")
            self.assertEqual((lines[-1], self.writes), ("OK start", [(DDE, START[family])]))
        self.assertEqual(self.run_worker(Car(slot=True), "--start")[-1], "OK start")
        i = self.requests.index((DDE, START7))
        self.assertEqual(self.requests[i - 1], (DDE, H("010C")))                       # the engine is the last thing checked

    def test_start_checks(self):
        for bad in (dict(rpm=0), dict(over={(DDE, H("010C")): None})):
            self.refused("--start", "engine", **bad)
        for did, values, why in ((0x4458, ("147A", None, "FFFF"), "fuel"), (0x44C2, ("01", None), "lock"),
                                 (0x467E, ("00000002", None), ""), (0x44BB, ("04", "05", "06", None), "")):
            for v in values:
                for index in ("0F1740", "0F2670"):
                    self.refused("--start", why, index=index, values={did: v})
        self.assertEqual(self.run_worker(Car(values={0x4458: "147B"}), "--start")[-1], "OK start")     # 10.0 l
        for block in (None, BLOCK[:60].hex(), BLOCK.hex() + "00" * 30):                # DDE8 only writes back a whole block
            self.refused("--start", "", index="0F2670", values={0x5FB4: block})

    def test_other_engine_computers_get_nothing(self):
        for index in ("0F2C80", "0F19E0", "0F1741", "000000"):
            for job in ("--status", "--start", "--cancel", "--filter"):
                self.refused(job, "not supported", index=index)
                self.assertEqual(self.requests, [(DDE, H("22F150"))])
        self.refused("--start", "no reply", over={(DDE, H("22F150")): None})

    def test_a_refused_start_is_not_repeated(self):
        for nrc in ("13", "22", "31", "33"):
            lines = self.run_worker(Car(ack=H("7F2E" + nrc)), "--start")
            self.assertTrue(lines[-1].startswith("REFUSED ") and f"NRC {nrc}" in lines[-1], lines)
            self.assertEqual(len(self.writes), 1)

    def test_no_answer_to_start_is_settled_by_the_block(self):
        for index, at in (("0F1740", 48), ("0F2670", 46)):
            lines = self.run_worker(Car(index, ack=None), "--start")
            self.assertTrue(lines[-1].startswith("WARN Not confirmed"), lines)
            self.assertEqual(len(self.writes), 1)
            block = BLOCK[:at - 3] + H("4E20") + BLOCK[at - 1:]
            self.assertEqual(self.run_worker(Car(index, ack=None, values={0x5FB4: block.hex()}), "--start")[-1], "OK start")
            self.assertEqual(len(self.writes), 1)

    # ---- cancel: only our own request, only before it runs, only the saved figures ----
    DUE = {0x44BB: "05", 0x44BC: "4E25", 0x44BF: "000956B0"}                          # 200.05 l, 16 m further

    def asked(self, index="0F1740", **car):
        lines = self.run_worker(Car(index, **car), "--start")
        self.assertEqual(lines[-2:], ["V cancel 1", "OK start"])

    def test_cancel_puts_the_saved_figures_back(self):
        for index, family in [(i, 7) for i in DDE7] + [(i, 8) for i in DDE8]:
            self.asked(index)
            self.assertIn("V cancel 1", self.run_worker(Car(index, values=self.DUE), "--status"))
            for rpm in (0x0A60, 0):
                if not UNDO.exists():
                    self.asked(index)
                lines = self.run_worker(Car(index, values=self.DUE, rpm=rpm), "--cancel")
                self.assertEqual((lines[-1], self.writes), ("OK cancel", [(DDE, c) for c in CANCEL[family]]))
                self.assertFalse(UNDO.exists())
        self.refused("--cancel", "no request")                                        # done: not twice

    def test_cancel_only_before_it_starts(self):
        self.refused("--cancel", "no request", values=self.DUE)                       # the car's own request stays
        for index in ("0F1740", "0F2670"):
            self.asked(index)
            self.refused("--cancel", "could not be read", index=index, values={**self.DUE, 0x467E: None})
            self.refused("--cancel", "only be cancelled before it starts", index=index, values={**self.DUE, 0x467E: "00000002"})
            self.refused("--cancel", "no request", index=index, values=self.DUE)      # it ran: gone for good
            self.asked(index)
            self.assertIn("V cancel 0", self.run_worker(Car(index, values={**self.DUE, 0x467E: "00000002"}), "--status"))
            self.refused("--cancel", "no request", index=index, values=self.DUE)
            self.asked(index)                                                         # finished unseen: the distance restarted
            self.refused("--cancel", "no request", index=index, values={**self.DUE, 0x44BF: "00000010"})
            self.asked(index)
            self.refused("--cancel", "no request", index="0F18A0", values=self.DUE)   # another engine computer
            self.refused("--cancel", "no request", index=index, values={**self.DUE, 0x44BF: None})
        self.refused("--cancel", "could not be read", index="0F2670", values={**self.DUE, 0x5FB4: None})
        for junk in ("", "dde 0F2670 dist 5 qfl 99999 tlrg 0 end\n", "dde 0F2670 dist 5 qfl 50", "x" * 500):
            UNDO.write_text(junk)
            self.refused("--cancel", "no request", index="0F2670", values=self.DUE)

    def test_cancel_is_only_confirmed_by_the_car(self):
        for index, family in (("0F1740", 7), ("0F2670", 8)):
            self.asked(index)
            lines = self.run_worker(Car(index, values=self.DUE, drops=False), "--cancel")
            self.assertTrue(lines[-1].startswith("WARN ") and "still" in lines[-1], lines)
            self.assertEqual(len(self.writes), len(CANCEL[family]))
            self.assertTrue(UNDO.exists())                                            # may be tried again
            for flags in ({0x44BB: "05"}, {0x44BB: None}, {0x467E: "00000002"}):       # the figure is back, the request isn't gone
                car = Car(index, drops=False, values={**self.DUE, 0x44BB: "00", 0x44BC: "1388", **flags})
                if 0x467E in flags:                                                   # it starts just after the last check
                    del car.values[0x467E]
                    states = iter(["00000001"])
                    car.values = type("V", (dict,), {"__getitem__": lambda d, k: next(states, "00000002") if k == 0x467E
                                                     else dict.__getitem__(d, k)})(car.values)
                lines = self.run_worker(car, "--cancel")
                self.assertTrue(lines[-1].startswith("WARN The car still"), (flags, lines))
            for ack, word in ((H("7F2E22"), "NRC 22"), (None, "WARN Not confirmed")):
                lines = self.run_worker(Car(index, values=self.DUE, ack=ack), "--cancel")
                self.assertIn(word, lines[-1])
                self.assertEqual(len(self.writes), 1)
            self.assertTrue(UNDO.exists())

    def test_start_without_a_way_back_says_so(self):
        for values in ({0x44BC: None}, {0x44BF: None}, {0x5FB4: None}, {0x44BC: "4E20"}):
            lines = self.run_worker(Car(values=values), "--start")
            self.assertEqual((lines[-2:], self.writes), (["V cancel 0", "OK start"], [(DDE, START7)]))
            self.assertFalse(UNDO.exists())

    def test_the_saved_figures_survive_a_second_start_and_go_with_a_refused_one(self):
        self.run_worker(Car(ack=None), "--start")
        self.assertIn("qfl 5000 ", UNDO.read_text())
        self.asked(values={0x44BC: "4E25"})                                           # already 200 l: never saved as "old"
        self.assertIn("qfl 5000 ", UNDO.read_text())
        UNDO.unlink()
        self.run_worker(Car(ack=H("7F2E22")), "--start")
        self.assertFalse(UNDO.exists())
        self.asked()
        self.run_worker(Car(rpm=0), "--filter")
        self.assertFalse(UNDO.exists())

    def test_a_start_that_was_not_sent_leaves_nothing_to_cancel(self):
        for rpm in (0, None):       # the engine stopped, or gave no speed, between the figures being saved and the request
            car = Car(rpm=rpm or 0, over={} if rpm == 0 else {(DDE, H("010C")): None})
            self.assertTrue(self.run_worker(car, "--start")[-1].startswith("REFUSED "))
            self.assertEqual(self.writes, [])
            self.assertFalse(UNDO.exists(), rpm)
            self.assertIn("V cancel 0", self.run_worker(Car(), "--status"))

    def test_new_filter(self):
        for index, family in [(i, 7) for i in DDE7] + [(i, 8) for i in DDE8]:
            SAVED.unlink(missing_ok=True)
            lines = self.run_worker(Car(index, rpm=0), "--filter")
            self.assertEqual((lines[-1], self.writes), ("OK filter", [(DDE, FILTER[family])]))
            text = SAVED.read_text()
            for part in (index, BLOCK.hex().upper(), "soot 183", "ash 305", "dist 612000"):
                self.assertIn(part, text)
        self.run_worker(Car(rpm=0), "--filter")
        self.assertEqual(SAVED.read_text().count("soot 183"), 2)                       # added to, never replaced

    def test_new_filter_checks(self):
        f = dict(rpm=0)
        self.refused("--filter", "engine", rpm=0x0A60)
        self.refused("--filter", "engine", rpm=0, speed=3)
        for r in ("010C", "010D"):
            self.refused("--filter", "engine", over={(DDE, H(r)): None}, **f)
        for scr in (H("62F1500F2940"), H("7F2231"), H("7F2278")[:2] + b"\x11"):        # anything at all from the AdBlue unit
            self.refused("--filter", "AdBlue", scr=scr, **f)
            self.refused("--filter", "AdBlue", index="0F10A0", scr=scr, **f)
        for v in ("0001", "FFFF", None):
            self.refused("--filter", "AdBlue", values={0x4DFF: v}, **f)
        self.refused("--filter", "old values", values={0x5FB4: None}, **f)
        self.assertFalse(SAVED.exists())
        self.assertEqual(self.run_worker(Car("0F10A0", rpm=0, values={0x4DFF: None}), "--filter")[-1], "OK filter")

    def test_no_saved_file_no_reset(self):
        SAVED.unlink(missing_ok=True)
        SAVED.mkdir()
        self.refused("--filter", "old values", rpm=0)

    def test_new_filter_answers(self):
        for index, sid in (("0F1740", "2E"), ("0F2670", "31")):
            lines = self.run_worker(Car(index, rpm=0, ack=H("7F" + sid + "22")), "--filter")
            self.assertIn("NRC 22", lines[-1])
            lines = self.run_worker(Car(index, rpm=0, ack=None), "--filter")
            self.assertTrue(lines[-1].startswith("WARN Not confirmed"), lines)
            self.assertEqual(len(self.writes), 1)

    def test_bad_arguments(self):
        for args in ([], ["--start", "--filter"], ["--start", "--cancel"], ["--start", "1"], ["--status", "--status"], ["--host"]):
            self.assertEqual(subprocess.run([WORKER, *args], capture_output=True, timeout=10).returncode, 2, args)

    # Over MOST (tests/fake_most_mdpf.c)
    def run_most(self, mode, *args):
        LOG.unlink(missing_ok=True)
        result = subprocess.run([str(BUILD / "mdpf-most"), *args], capture_output=True, text=True, timeout=90,
                                env=dict(os.environ, ID6_FAKE_MOST=mode))
        return result.stdout.splitlines(), LOG.read_text(errors="replace")

    def test_over_most(self):
        for mode, sent in (("dde7", START7), ("dde8", START8)):
            lines, log = self.run_most(mode, "--most", "--status")
            self.assertEqual((lines[2], lines[-1]), ("V soot 183", "OK"), log)
            lines, log = self.run_most(mode, "--start")                               # the fake answers only these exact bytes
            self.assertEqual(lines[-1], "OK start", log)
            self.assertEqual(log.count("> " + sent.hex().upper()), 1)


if __name__ == "__main__":
    unittest.main()
