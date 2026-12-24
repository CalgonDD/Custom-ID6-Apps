"""Exercise the actual MCodes worker against a local HSFZ simulator."""
from pathlib import Path
import socket
import struct
import subprocess
import threading
import unittest

from test_transport import exact, frame

BUILD = Path(__file__).resolve().parents[1] / "build"


class MCodesTest(unittest.TestCase):
    def run_scan(self, modules, respond, args=None):
        errors, requests = [], []
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            listener.settimeout(10)

            def gateway():
                try:
                    while True:
                        conn, _ = listener.accept()
                        with conn:
                            conn.settimeout(8)
                            while True:
                                try:
                                    size, control = struct.unpack(">IH", exact(conn, 6))
                                except (EOFError, ConnectionError):
                                    return
                                self.assertEqual(control, 1)
                                data = exact(conn, size)
                                ecu, request = data[1], data[2:]
                                requests.append((ecu, request))
                                if modules is not None and ecu == 0x10 and request == bytes.fromhex("223f07"):
                                    replies = [bytes.fromhex("623f07") + len(modules).to_bytes(2, "big") + bytes(modules)]
                                else:
                                    replies = respond(ecu, request)
                                if replies is None:
                                    conn.sendall(b"\x00\x00\x00\x09")
                                    break  # Deliberately leave a partial header, then reconnect.
                                for reply in replies:
                                    conn.sendall(frame(1, bytes((ecu, 0xF4)) + reply))
                except Exception as exc:
                    errors.append(exc)

            thread = threading.Thread(target=gateway, daemon=True)
            thread.start()
            result = subprocess.run([str(BUILD / "mcodes"), "--host", "127.0.0.1", "--port", str(listener.getsockname()[1]), *(args or ["--scan"])], capture_output=True, text=True, timeout=20)
            thread.join(2)
            self.assertFalse(thread.is_alive())
            if errors:
                raise errors[0]
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(result.stdout.endswith("DONE\n"), result.stdout)
            return result.stdout, requests

    def test_unavailable_info_does_not_discard_valid_faults(self):
        def reply(_, req):
            return [bytes.fromhex("5902ff13810427" if req[0] == 0x19 else "7f2231")]
        out, _ = self.run_scan([0x12], reply)
        self.assertIn("F 12 138104 27 -1\n", out)
        self.assertIn("M 12 1 -1\n", out)
        self.assertIn("R 1 1 1\n", out)

    def test_unrelated_did_reply_is_ignored(self):
        def reply(_, req):
            if req[0] == 0x19:
                return [bytes.fromhex("5902ff")]
            return [bytes.fromhex("62200112345627"), bytes.fromhex("622000")]
        out, _ = self.run_scan([0x12], reply)
        self.assertIn("M 12 0 -1\n", out)
        self.assertNotIn("I 12", out)

    def test_non_fault_status_bits_do_not_become_faults(self):
        def reply(_, req):
            return [bytes.fromhex("5902ff123456107654324000000000" if req[0] == 0x19 else "622000")]
        out, _ = self.run_scan([0x12], reply)
        self.assertIn("M 12 0 -1\n", out)
        self.assertNotIn("F 12", out)

    def test_malformed_or_refused_read_is_not_confirmed_clean(self):
        for response in ("5902ff123456", "7f1931"):
            with self.subTest(response=response):
                out, _ = self.run_scan([0x12], lambda *_: [bytes.fromhex(response)])
                self.assertIn("X 12\n", out)
                self.assertIn("R 1 0 1\nT\n", out)
                self.assertNotIn("M 12 0", out)

    def test_scan_reads_the_engine_only(self):
        # Even with the gateway listing many modules, only the DME is asked - and the list is never fetched.
        # A car with one DME stays silent at 0x13, which is only asked whether it is there.
        def reply(ecu, req):
            if (ecu, req) == (0x13, b"\x3e\x00"):
                return []
            self.assertEqual(ecu, 0x12, "a module other than the DME was addressed")
            return [bytes.fromhex("5902ff1f054927" if req[0] == 0x19 else "622000")]
        out, requests = self.run_scan([0x10, 0x12, 0x18, 0x40, 0x63, 0x78], reply)
        self.assertEqual({ecu for ecu, _ in requests}, {0x12, 0x13})
        self.assertNotIn((0x10, bytes.fromhex("223f07")), requests)
        self.assertIn("F 12 1F0549 27 -1\n", out)
        self.assertIn("R 1 1 1\n", out)
        self.assertNotIn("\nT\n", out)

    def test_scan_all_reads_each_listed_module_once_and_writes_nothing(self):
        def reply(ecu, req):
            self.assertEqual(req, bytes.fromhex("19020c"), "anything but a fault read")
            if ecu == 0x29:
                return [bytes.fromhex("7f1931")]       # refuses: not read, never "no codes"
            return [bytes.fromhex("5902ff" + ("cd048728" if ecu == 0x10 else ""))]
        # Tester/broadcast addresses, 00 and repeats in the list are never asked.
        out, requests = self.run_scan([0x10, 0x12, 0x29, 0x78, 0x78, 0x00, 0xDF, 0xF4], reply, ["--scan-all"])
        self.assertEqual(requests[0], (0x10, bytes.fromhex("223f07")))
        self.assertEqual([ecu for ecu, _ in requests[1:]], [0x12, 0x10, 0x29, 0x78])
        self.assertIn("F 10 CD0487 28 -1\nM 10 1 -1\n", out)
        self.assertIn("M 12 0 -1\n", out)
        self.assertIn("X 29\n", out)
        self.assertIn("R 4 3 1\n", out)
        self.assertNotIn("\nT\n", out)              # every module was asked: complete, one just refused

    def test_scan_all_without_a_module_list_asks_the_usual_addresses(self):
        for listing in ("7f2231", "623f07000512"):    # refused; a count that does not match its list
            with self.subTest(listing=listing):
                def reply(ecu, req):
                    return [bytes.fromhex("5902ff")]
                asked = []
                def respond(ecu, req):
                    asked.append((ecu, req))
                    return [bytes.fromhex(listing)] if req[0] == 0x22 else reply(ecu, req)
                out, _ = self.run_scan(None, respond, ["--scan-all"])
                ecus = [ecu for ecu, req in asked if req[0] == 0x19]
                self.assertEqual(len(ecus), len(set(ecus)))
                self.assertTrue({0x12, 0x13, 0x10, 0x18, 0x29, 0x60, 0x63, 0x78} <= set(ecus))
                self.assertEqual({req[0] for _, req in asked}, {0x19, 0x22})
                self.assertIn(f"R {len(ecus)} {len(ecus)} 0\n", out)

    def test_clear_erases_the_engine_only_then_reads_it_again(self):
        def reply(ecu, req):
            if (ecu, req) == (0x13, b"\x3e\x00"):
                return []
            self.assertEqual(ecu, 0x12, "clear reached a module other than the DME (or every module at once)")
            if req[0] == 0x14:
                return [bytes.fromhex("54")]
            if req[0] == 0x31:
                return [bytes.fromhex("71010f06")]
            return [bytes.fromhex("5902ff" if req[0] == 0x19 else "622000")]
        out, requests = self.run_scan([0x10, 0x12, 0x78], reply, ["--clear"])
        self.assertEqual(requests[:2], [(0x12, bytes.fromhex("14ffffff")), (0x12, bytes.fromhex("31010f06"))])
        self.assertNotIn(0xDF, {ecu for ecu, _ in requests})
        self.assertIn("C 1 1\n", out)
        self.assertIn("M 12 0 -1\nR 1 1 1\n", out)

    def test_v8_both_engine_computers_are_read_and_cleared(self):
        # Issue 40: a V8/V12 keeps the other bank's codes in a second DME at 0x13.
        seen = BUILD / "state/MCodes-flap-dme2"
        self.addCleanup(seen.unlink, missing_ok=True)
        codes = {0x12: "1f054927", 0x13: "10021309"}
        def reply(ecu, req):
            if req == b"\x3e\x00":
                return [b"\x7e\x00"]
            if req[0] == 0x14:
                codes[ecu] = ""
                return [b"\x54"]
            if req[0] == 0x31:
                return [bytes.fromhex("71010f06")]
            return [bytes.fromhex("5902ff" + codes[ecu] if req[0] == 0x19 else "622000")]
        out, _ = self.run_scan([], reply)
        self.assertIn("F 12 1F0549 27 -1\n", out)
        self.assertIn("F 13 100213 09 -1\n", out)
        self.assertIn("R 2 2 1\nDONE", out)
        out, requests = self.run_scan([], reply, ["--clear"])
        self.assertEqual([ecu for ecu, r in requests if r[0] == 0x14], [0x12, 0x13])
        self.assertEqual(out, "C 1 1\nM 12 0 -1\nC 1 1\nM 13 0 -1\nR 2 2 1\nDONE\n")
        # Seen before but silent now: missing, never "clean".
        self.assertEqual(seen.read_text().strip(), "1")
        out, _ = self.run_scan([], lambda ecu, req: reply(ecu, req) if ecu == 0x12 else [])
        self.assertIn("X 13\nR 2 1 1\nT\n", out)

    def test_v8_second_engine_computer_refusing_the_clear_is_reported(self):
        self.addCleanup((BUILD / "state/MCodes-flap-dme2").unlink, missing_ok=True)
        def reply(ecu, req):
            if req[0] in (0x10, 0x3E):
                return [bytes((req[0] + 0x40, req[1]))]
            if req[0] in (0x04, 0x14):
                return [b"\x54" if ecu == 0x12 else bytes((0x7F, req[0], 0x22))]
            if req[0] == 0x31:
                return [bytes.fromhex("71010f06")]
            return [bytes.fromhex("5902ff" if req[0] == 0x19 else "622000")]
        out, requests = self.run_scan([], reply, ["--clear"])
        self.assertIn("E Clear refused by the second DME (NRC 22).\n", out)
        self.assertTrue(out.endswith("R 2 2 1\nT\nDONE\n"), out)
        self.assertIn((0x13, bytes.fromhex("1001")), requests)

    def test_clear_busy_is_retried_once(self):
        # NRC 21 (busy): one retry; it then succeeds.
        clears = []
        def reply(ecu, req):
            if req[0] == 0x14:
                clears.append(req)
                return [bytes.fromhex("7f1421" if len(clears) == 1 else "54")]
            if req[0] == 0x31:
                return [bytes.fromhex("71010f06")]
            return [bytes.fromhex("5902ff" if req[0] == 0x19 else "622000")]
        out, requests = self.run_scan([0x12], reply, ["--clear"])
        self.assertEqual(len(clears), 2)
        self.assertIn("C 1 1\n", out)
        self.assertNotIn("\nE ", out)

    def test_clear_refused_falls_back_to_the_extended_session_and_restores_it(self):
        # NRC 22 in the default session: 10 03, the clear again, the read-back, then 10 01 - in that order.
        state = {"extended": False}
        def reply(ecu, req):
            if ecu == 0x13:
                return []
            if req == bytes.fromhex("1003"):
                state["extended"] = True
                return [bytes.fromhex("5003")]
            if req == bytes.fromhex("1001"):
                state["extended"] = False
                return [bytes.fromhex("5001")]
            if req[0] == 0x14:
                return [bytes.fromhex("54" if state["extended"] else "7f1422")]
            if req[0] == 0x31:
                return [bytes.fromhex("71010f06")]
            return [bytes.fromhex("5902ff" if req[0] == 0x19 else "622000")]
        out, requests = self.run_scan([0x12], reply, ["--clear"])
        order = [r.hex() for ecu, r in requests if ecu == 0x12]
        self.assertEqual(order[:4], ["14ffffff", "1003", "14ffffff", "31010f06"])
        self.assertLess(order.index("19020c"), order.index("1001"))   # read back inside the extended session
        self.assertEqual(order[-1], "1001")
        self.assertIn("C 1 1\n", out)

    def test_clear_refused_twice_is_reported_and_still_read_back(self):
        def reply(ecu, req):
            if req == bytes.fromhex("1003"):
                return [bytes.fromhex("5003")]
            if req == bytes.fromhex("1001"):
                return [bytes.fromhex("5001")]
            if req[0] in (0x04, 0x14):
                return [bytes((0x7F, req[0], 0x22))]
            return [bytes.fromhex("5902ff" if req[0] == 0x19 else "622000")]
        out, requests = self.run_scan([0x12], reply, ["--clear"])
        self.assertEqual(sum(1 for _, r in requests if r[0] == 0x14), 2)      # default + extended, no more
        order = [r.hex() for ecu, r in requests if ecu == 0x12]
        self.assertEqual(order[:5], ["14ffffff", "1003", "14ffffff", "1001", "04"])   # the OBD clear last, once
        self.assertNotIn(bytes.fromhex("31010f06"), [r for _, r in requests])  # no info erase after a refusal
        self.assertIn("E Clear refused (NRC 22). Ignition fully on, engine off, in P.\n", out)
        self.assertIn("C 0 0\n", out)
        self.assertIn("M 12 0 -1\n", out)

    def test_display_limit_is_reported_instead_of_silently_truncated(self):
        records = b"".join(i.to_bytes(3, "big") + b"\x08" for i in range(170))
        def reply(_, req):
            return [b"\x59\x02\xff" + records if req[0] == 0x19 else bytes.fromhex("622000")]
        out, _ = self.run_scan([0x12], reply)
        self.assertEqual(sum(line.startswith("F ") for line in out.splitlines()), 160)
        self.assertIn("M 12 170 -1\n", out)
        self.assertIn("\nT\n", out)

    def test_unverified_info_payload_is_not_invented_as_fault_codes(self):
        def reply(_, req):
            return [bytes.fromhex("5902ff" if req[0] == 0x19 else "6220008040802780402900")]
        out, _ = self.run_scan([0x12], reply)
        self.assertIn("M 12 0 -1\n", out)
        self.assertNotIn("I 12", out)
        self.assertNotIn("F 12", out)

    def test_flap_ownership_is_saved_before_force_and_cleared_after_release(self):
        state = BUILD / "state/MCodes-flap-mode"
        (BUILD / "state/MHDLive-exhaust").write_text("1\n")
        (BUILD / "state/MCodes-flap-dme2").write_text("2\n")   # single DME (this fake answers at any address)
        self.addCleanup((BUILD / "state/MCodes-flap-dme2").unlink, missing_ok=True)
        state.write_text("0\n")
        def reply(_, req):
            self.assertEqual(req[:3], bytes.fromhex("2f60fd"))
            if req[3] == 3:
                self.assertEqual(state.read_text(), "1\n")
            return [bytes((req[0] + 0x40,)) + req[1:4]]
        out, requests = self.run_scan([], reply, ["--flap", "1"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(len(requests), 2)
        self.assertEqual(state.read_text(), "1\n")
        out, _ = self.run_scan([], reply, ["--release"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(state.read_text(), "0\n")

    def test_mhd_ownership_blocks_flap_force_inside_worker(self):
        state = BUILD / "state/MHDLive-exhaust"
        state.write_text("2\n")
        try:
            out, requests = self.run_scan([], lambda *_: self.fail("A blocked force must send no diagnostic command"), ["--flap", "1"])
            self.assertIn("E MHDLive is forcing the exhaust\n", out)
            self.assertEqual(requests, [])
        finally:
            state.write_text("1\n")


def flap_dme(family, twin=False):
    """A DME's answers to the flap requests (2F <id> 00 release, 2F <id> 03 <data> force), per BMW family.
    b58: 60FD x100 2 bytes (proven on the owner's car); n55: 60FD 3 bytes, a 2-byte value gets NRC 13;
    s55: 60FD 4 bytes, shorter ones get NRC 13 (ISTA's own request, captured on an F87 by iDriveDeck's PR 182);
    s58: 60FD force refused (NRC 22), regulated 611E works; s58_only: no 60FD at all; vacuum: 60C1 only;
    none: no flap identifier at all. twin: a second DME at 0x13 (V8/V12, issue 40) answers the same way; otherwise
    0x13 is silent, as on a single-DME car."""
    ok = lambda req: [bytes((req[0] + 0x40,)) + req[1:4]]
    nrc = lambda code: [bytes((0x7F, 0x2F, code))]
    def reply(ecu, req):
        assert ecu in (0x12, 0x13) and req[0] == 0x2F, req.hex()
        if ecu == 0x13 and not twin:
            return None   # no second DME: no answer, so the worker reconnects (as after a real timeout)
        did, data = req[1:3].hex(), req[3:]
        release = data == b"\x00"
        if did == "60fd":
            if family in ("b58", "n55", "s55", "s58"):
                if release:
                    return ok(req)
                if family == "b58":
                    return ok(req) if len(data) == 3 else nrc(0x13)
                if family in ("n55", "s55"):
                    return ok(req) if len(data) == (4 if family == "n55" else 5) else nrc(0x13)
                return nrc(0x22)
            return nrc(0x31)
        if did == "611e":
            return ok(req) if family in ("s58", "s58_only") and len(data) in (1, 3) else nrc(0x31)
        if did == "60c1":
            return ok(req) if family == "vacuum" else nrc(0x31)
        return nrc(0x31)
    return reply


class FlapEnginesTest(unittest.TestCase):
    """The exhaust flap on each engine family: the exact bytes sent to force open, force closed, re-send and release."""
    STATE = BUILD / "state"
    run_scan = MCodesTest.run_scan

    def setUp(self):
        (self.STATE / "MHDLive-exhaust").write_text("1\n")
        (self.STATE / "MCodes-flap-mode").write_text("0\n")
        (self.STATE / "MCodes-flap-variant").unlink(missing_ok=True)
        (self.STATE / "MCodes-flap-dme2").write_text("2\n")   # a single-DME car, already asked once

    tearDown = setUp

    def flap(self, family, *args, twin=False, ecu=0x12):
        out, requests = self.run_scan([], flap_dme(family, twin), list(args))
        return out, [r.hex() for e, r in requests if e == ecu]

    def test_engine_speed_is_read_only_when_asked_for(self):
        # A car whose iDrive gives no engine speed: --engine tells the page whether the engine still runs (issue 99).
        for rpm, line in ((b"\x0b\xb8", "Y 1\n"), (b"\0\0", "Y 0\n")):
            dme = flap_dme("b58")
            reply = lambda ecu, req: [b"\x41\x0c" + rpm] if req == b"\x01\x0c" else dme(ecu, req)
            out, requests = self.run_scan([], reply, ["--flap", "1", "--engine"])
            self.assertIn("P E OK\n", out)
            self.assertIn(line, out)
            self.assertEqual(requests[-1][1], b"\x01\x0c")
        out, sent = self.flap("b58", "--flap", "1")
        self.assertNotIn("Y ", out)
        self.assertNotIn("010c", sent)

    def test_v8_second_dme_gets_every_flap_command_too(self):
        # Issue 40 (G11 750i): two DMEs, one flap each; only the first one opened.
        (self.STATE / "MCodes-flap-dme2").unlink()
        out, sent = self.flap("b58", "--flap", "1", twin=True, ecu=0x13)
        self.assertEqual(sent, ["2f60fd00", "2f60fd0303e8"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(self.saved("MCodes-flap-dme2"), "1")
        out, sent = self.flap("b58", "--flap", "2", twin=True, ecu=0x13)
        self.assertEqual(sent, ["2f60fd032328"])
        out, sent = self.flap("b58", "--flap", "0", twin=True, ecu=0x13)
        self.assertEqual(sent, ["2f60fd00"])

    def test_single_dme_is_asked_about_a_second_dme_once(self):
        (self.STATE / "MCodes-flap-dme2").unlink()
        out, sent = self.flap("b58", "--flap", "1", ecu=0x13)
        self.assertEqual(sent, ["2f60fd00"])                 # the one probe, unanswered
        self.assertIn("P E OK\n", out)
        self.assertEqual(self.saved("MCodes-flap-dme2"), "2")
        out, sent = self.flap("b58", "--flap", "2", ecu=0x13)
        self.assertEqual(sent, [])
        out, sent = self.flap("b58", "--flap", "0", ecu=0x13)
        self.assertEqual(sent, [])

    def saved(self, name):
        return (self.STATE / name).read_text().strip()

    def test_b58_bytes_are_unchanged(self):
        # The owner's car: exactly what earlier builds sent, probe then the 2-byte value.
        out, sent = self.flap("b58", "--flap", "1")
        self.assertEqual(sent, ["2f60fd00", "2f60fd0303e8"])
        self.assertIn("P E OK\n", out)
        self.assertEqual((self.saved("MCodes-flap-mode"), self.saved("MCodes-flap-variant")), ("1", "1"))
        out, sent = self.flap("b58", "--flap", "2")         # open -> closed: no probe
        self.assertEqual(sent, ["2f60fd032328"])
        out, sent = self.flap("b58", "--flap", "2")         # the 15 s re-send: the same, no probe
        self.assertEqual(sent, ["2f60fd032328"])
        out, sent = self.flap("b58", "--flap", "0")
        self.assertEqual(sent, ["2f60fd00"])
        self.assertIn("P E OK\n", out)
        self.assertEqual((self.saved("MCodes-flap-mode"), self.saved("MCodes-flap-variant")), ("0", "0"))

    def test_s55_second_nrc_13_gets_the_four_byte_format(self):
        out, sent = self.flap("s55", "--flap", "1")
        self.assertEqual(sent, ["2f60fd00", "2f60fd0303e8", "2f60fd031999ff", "2f60fd0319990aff"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(self.saved("MCodes-flap-variant"), "4")
        out, sent = self.flap("s55", "--flap", "2")
        self.assertEqual(sent, ["2f60fd03e6660aff"])
        out, sent = self.flap("s55", "--flap", "0")
        self.assertEqual(sent, ["2f60fd00"])
        self.assertIn("P E OK\n", out)

    def test_nrc_13_gets_the_three_byte_format(self):
        out, sent = self.flap("n55", "--flap", "1")
        self.assertEqual(sent, ["2f60fd00", "2f60fd0303e8", "2f60fd031999ff"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(self.saved("MCodes-flap-variant"), "2")
        out, sent = self.flap("n55", "--flap", "2")
        self.assertEqual(sent, ["2f60fd03e666ff"])
        out, sent = self.flap("n55", "--flap", "0")
        self.assertEqual(sent, ["2f60fd00"])
        self.assertIn("P E OK\n", out)

    def test_s58_refusal_gets_the_regulated_flap(self):
        out, sent = self.flap("s58", "--flap", "1")
        self.assertEqual(sent, ["2f60fd00", "2f60fd0303e8", "2f611e030333"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(self.saved("MCodes-flap-variant"), "3")
        out, sent = self.flap("s58", "--flap", "2")
        self.assertEqual(sent, ["2f611e031ccd"])
        out, sent = self.flap("s58", "--flap", "0")          # released where it was forced
        self.assertEqual(sent, ["2f611e00"])
        self.assertIn("P E OK\n", out)
        self.assertEqual(self.saved("MCodes-flap-variant"), "0")

    def test_regulated_flap_without_60fd(self):
        out, sent = self.flap("s58_only", "--flap", "2")
        self.assertEqual(sent, ["2f60fd00", "2f611e00", "2f611e031ccd"])
        self.assertIn("P E OK\n", out)
        out, sent = self.flap("s58_only", "--flap", "0")
        self.assertEqual(sent, ["2f611e00"])

    def test_vacuum_flap_bytes_are_unchanged(self):
        out, sent = self.flap("vacuum", "--flap", "1")
        self.assertEqual(sent, ["2f60fd00", "2f611e00", "2f60c100", "2f60c103ff00feff"])
        self.assertIn("P P OK\n", out)
        out, sent = self.flap("vacuum", "--flap", "0")
        self.assertEqual(sent, ["2f60fd00", "2f611e00", "2f60c100"])
        self.assertIn("P P OK\n", out)

    def test_no_flap_identifier(self):
        out, sent = self.flap("none", "--flap", "1")
        self.assertEqual(sent, ["2f60fd00", "2f611e00", "2f60c100"])
        self.assertIn("P - NONE 31\n", out)
        self.assertEqual(self.saved("MCodes-flap-mode"), "0")

    def test_other_refusals_are_reported_without_another_format(self):
        def reply(ecu, req):
            if req[3:] == b"\x00":
                return [bytes((0x6F,)) + req[1:4]]
            return [bytes.fromhex("7f2f33")]                   # security access denied
        out, requests = self.run_scan([], reply, ["--flap", "1"])
        self.assertEqual([r.hex() for _, r in requests], ["2f60fd00", "2f60fd0303e8"])
        self.assertIn("P E NRC 33\n", out)
        # Full review S4: a definite refusal leaves nothing forced, so the flap is not "held" for BM3 or re-sent.
        self.assertEqual(self.saved("MCodes-flap-mode"), "0")

    def test_60fd_refusal_without_regulated_flap_reports_the_60fd_nrc(self):
        def reply(ecu, req):
            did = req[1:3].hex()
            if did == "60fd":
                return [bytes((0x6F,)) + req[1:4]] if req[3:] == b"\x00" else [bytes.fromhex("7f2f22")]
            return [bytes.fromhex("7f2f31")]
        out, requests = self.run_scan([], reply, ["--flap", "1"])
        self.assertEqual([r.hex() for _, r in requests], ["2f60fd00", "2f60fd0303e8", "2f611e030333"])
        self.assertIn("P E NRC 22\n", out)
        # The variant says 611E, which this DME doesn't have (NRC 31): the release falls back to 60FD.
        out, requests = self.run_scan([], reply, ["--flap", "0"])
        self.assertEqual([r.hex() for _, r in requests], ["2f611e00", "2f60fd00"])
        self.assertIn("P E OK\n", out)

    def test_wheel_options_need_no_gateway_and_check_their_key(self):
        # No DSI library on a PC: the learner reports nothing heard, without a gateway or any request.
        result = subprocess.run([str(BUILD / "mcodes"), "--wheel-learn"], capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, 1)
        self.assertIn("WHEEL no DSI library", result.stdout)
        self.assertTrue(result.stdout.endswith("NOTHING\n"), result.stdout)
        for bad in (["--wheel", "15 02"], ["--wheel", "15 02 516 C 9 00"], ["--wheel"], ["--wheel-probe", "x"]):
            self.assertEqual(subprocess.run([str(BUILD / "mcodes"), *bad], capture_output=True, timeout=20).returncode, 2)


if __name__ == "__main__":
    unittest.main()
