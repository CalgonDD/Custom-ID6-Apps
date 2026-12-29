"""The BM3 worker (src/bm3_worker.c) against a fake bootmod3 DME behind a local HSFZ gateway.

Covers the tune-question gate, the marker read order (plain read first, F301 cleared right after a define), the ROM
row rules, map and burble writes with read-back, the flap and Active Sound requests, MOST and no-reply handling."""
from pathlib import Path
import os
import socket
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_mstrobe import Gateway  # noqa: E402  (the HSFZ simulator)

BUILD = Path(__file__).resolve().parents[1] / "build"
WORKER = str(BUILD / "bm3-host")
ADDRS = [bytes.fromhex(a) for a in ("807FFE50", "0977FE4C", "801FFDAC", "8005FE1E")]
R4 = dict(map=bytes.fromhex("60038006"), enable=bytes.fromhex("60038099"), timing=bytes.fromhex("60038100"))


def binary_marker(token):
    m = bytearray(b"\xff" * 255)
    m[0:4] = b"BM3_"
    for i in range(64):
        v = (0x11 + i * 7) & 0xFF
        m[4 + i] = 0x24 if v == 0x23 else v
    at = 68
    m[at:at + 3] = b"~|~"
    at += 3
    m[at:at + 30] = b"_" * 30
    at += 30
    m[at] = ord("#")
    m[at + 1:at + 1 + len(token)] = token.encode()
    m[at + 1 + len(token)] = 0
    return bytes(m)


def text_marker(text):
    m = bytearray(255)
    m[2:2 + len(text)] = text.encode()
    return bytes(m)


class Dme:
    """A bootmod3 DME. marker_at: which address holds the marker (None: none). plain: how the plain 23 14 read
    of that address answers ('ok' or an NRC); define_nrc / f301_nrc: refuse those. Memory writes land in mem and
    read back from it (unless readback is given). flap_nrc / write_nrc refuse those requests."""

    def __init__(self, marker=binary_marker("R4C9H5V02OKLX0"), marker_at=0, plain="ok", define_nrc=None,
                 f301_nrc=None, flap_nrc=None, write_nrc=None, readback=None, silent=False):
        self.marker, self.marker_at, self.plain = marker, marker_at, plain
        self.define_nrc, self.f301_nrc, self.flap_nrc, self.write_nrc = define_nrc, f301_nrc, flap_nrc, write_nrc
        self.readback, self.silent, self.defined = readback, silent, None
        self.mem = {R4["map"]: bytes([1, 1]), R4["enable"]: b"\x00", R4["timing"]: bytes(24)}

    def contents(self, addr):
        if self.marker_at is not None and addr == ADDRS[self.marker_at]:
            return self.marker
        return bytes(255)

    def __call__(self, ecu, req):
        if self.silent or ecu != 0x12:
            return None
        nrc = lambda code: bytes((0x7F, req[0], code))  # noqa: E731
        if req[:2] == b"\x23\x14" and len(req) == 7:
            addr, n = req[2:6], req[6]
            if n == 0xFF and addr in ADDRS:
                if self.plain != "ok":
                    return nrc(self.plain)
                return b"\x63" + self.contents(addr)
            if self.readback is not None and addr == R4["map"]:
                return b"\x63" + self.readback
            data = self.mem.get(addr, bytes(n))
            return b"\x63" + data[:n].ljust(n, b"\x00")
        if req[:4] == bytes.fromhex("2c02f301"):
            if self.define_nrc:
                return nrc(self.define_nrc)
            self.defined = req[5:9]
            return bytes.fromhex("6c02f301")
        if req == bytes.fromhex("22f301"):
            if self.f301_nrc or self.defined is None:
                return nrc(self.f301_nrc or 0x31)
            return bytes.fromhex("62f301") + self.contents(self.defined)
        if req == bytes.fromhex("2c03f301"):
            self.defined = None
            return bytes.fromhex("6c03f301")
        if req[:1] in (b"\x3d", b"\x3e") and req[1] == 0x14:
            if self.write_nrc:
                return nrc(self.write_nrc)
            addr, n = req[2:6], req[6]
            self.mem[addr] = req[7:7 + n]
            return b"\x7e\x3d" if req[0] == 0x3E else b"\x7d"
        if req[:3] == bytes.fromhex("2f60fd"):
            if self.flap_nrc:
                return nrc(self.flap_nrc)
            return bytes.fromhex("6f60fd") + req[3:4]
        if req[:3] == bytes.fromhex("2e5ffd"):
            return bytes.fromhex("6e5ffd")
        return nrc(0x11)


S55_KNOWN = bytes.fromhex("08000040011E0001")
S55_OTHER = bytes.fromhex("0800004001220005")
S55_MAP = bytes.fromhex("D0016006")


def s55_marker(rom=b""):
    m = bytearray(255)
    m[9:40] = b"#MEVD17.2.G________#C1#DST#BM3_"
    m[104:116] = b"~|~________#"
    m[116:116 + len(rom)] = rom
    m[124:133] = b"#500_S55_"
    return bytes(m)


class S55Dme(Dme):
    """GitHub issue 71: every marker address reads FF; the marker comes from 31 01 02 05 + a software module of 22 F101.
    The flap takes four bytes only (else NRC 13)."""

    def __init__(self, software=S55_KNOWN, marker=s55_marker(), engine="0F1EA0"):
        super().__init__(marker_at=None)
        self.software, self.s55, self.engine = software, marker, bytes.fromhex(engine)
        self.mem[S55_MAP] = b"\x02\x01"

    def contents(self, addr):
        return b"\xff" * 255

    def __call__(self, ecu, req):
        if ecu == 0x12 and req == bytes.fromhex("22f150"):
            return bytes.fromhex("62f150") + self.engine
        if ecu == 0x12 and req == bytes.fromhex("22f101"):
            return bytes.fromhex("62f10101010002181014") + bytes(5) + bytes.fromhex("0600001234010203") + self.software
        if ecu == 0x12 and req[:4] == bytes.fromhex("31010205"):
            if req[4:] != self.software:
                return bytes((0x7F, 0x31, 0x31))
            return bytes.fromhex("71010205ff") + self.s55
        if ecu == 0x12 and req[:4] == bytes.fromhex("2f60fd03") and len(req) != 8:
            return bytes((0x7F, 0x2F, 0x13))
        return super().__call__(ecu, req)


class N55M2Dme(S55Dme):
    """The F87 M2 N55 of 2026-12-24 (bootmod3 shows ROM 011000): its own replies to 22 F101 and to the routine."""

    LIST = bytes.fromhex("62F101010100051711308F04D20100001000000001000019DE0113010600001B913C0001080000C0001E0001080000D0011E00010500000B0A007302")
    FIRST = bytes.fromhex("7101020525010600001B913C0001234D45564431372E322E4723433123505354232337355A3947304542")
    CAL = bytes.fromhex("080000D0011E0001")
    MARKER = bytes.fromhex("71010205FF01080000C0001E0001234D45564431372E322E475F5F5F5F5F5F5F5F2343312344535423424D335FD3A752F783B8C43CCC197ED0B166923B2B6EDC63E28FB0527F60AAD32D9157D88C3EE0DFB267C39AC3FE02E6C949E0ADEA760A0AC785290DF48D2BB0C2C7B7557E7C7E5F5F5F5F5F5F5F5F2337355A3947304542233439305F4E35355F463038375F4555365F444B475F30333800000000000000000000000000005F0000000000000000000000000000000000000000000000000000000000000000000000000000005F0000000000000000000000000000000000000000000000000000000000000000000000000000005F000000C3C3C3C3C3C3C3C3")

    def __init__(self):
        super().__init__(engine="0F1910")

    def __call__(self, ecu, req):
        if ecu == 0x12 and req == bytes.fromhex("22f101"):
            return self.LIST
        if ecu == 0x12 and req[:4] == bytes.fromhex("31010205"):
            return self.MARKER if req[4:] == self.CAL else self.FIRST
        return super().__call__(ecu, req)


class Bm3WorkerTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.confirmed = os.path.join(self.dir.name, "BM3-confirmed")
        with open(self.confirmed, "w", newline="\n") as f:
            f.write("yes\n")

    def tearDown(self):
        self.dir.cleanup()

    def run_worker(self, dme, *args, confirmed=None):
        gw = Gateway(dme)
        try:
            result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(gw.port), "--confirmed",
                                     confirmed or self.confirmed, *args], capture_output=True, timeout=60)
        finally:
            gw.close()
        # closing the listener while it still waits for a connection is expected when nothing connects
        self.assertFalse([e for e in gw.errors if not isinstance(e, OSError)], gw.errors)
        lines = result.stdout.decode().strip().splitlines()
        return (lines[-1] if lines else ""), [r for _, r in gw.requests]

    def no_writes(self, reqs):
        for r in reqs:
            self.assertNotIn(r[:1], (b"\x2e", b"\x2f", b"\x3d", b"\x3e"), r.hex())

    def test_unconfirmed_sends_nothing(self):
        bad = os.path.join(self.dir.name, "nope")
        with open(bad, "w", newline="\n") as f:
            f.write("yes")  # no newline: not exactly yes\n
        for path in (bad, os.path.join(self.dir.name, "missing")):
            line, reqs = self.run_worker(Dme(), "--identify", confirmed=path)
            self.assertEqual(line, "REFUSED Not confirmed")
            self.assertEqual(reqs, [])

    def test_plain_read_first(self):
        line, reqs = self.run_worker(Dme(), "--identify")
        self.assertEqual(reqs[0], bytes.fromhex("2314807FFE50FF"))
        self.assertFalse([r for r in reqs if r[:1] == b"\x2c"])
        self.assertEqual(line, "OK rom=R4C9H5V02 map=2 burbles=0")
        self.no_writes(reqs)

    def test_define_path_clears_f301(self):
        line, reqs = self.run_worker(Dme(plain=0x31), "--identify")
        self.assertEqual(line, "OK rom=R4C9H5V02 map=2 burbles=0")
        i = reqs.index(bytes.fromhex("2C02F30124807FFE5000FF"))
        self.assertEqual(reqs[i + 1], bytes.fromhex("22F301"))
        self.assertEqual(reqs[i + 2], bytes.fromhex("2C03F301"))

    def test_plain_read_refused_with_72_tries_the_define_path(self):
        # GitHub issue 41 (2026-12-13, FEM car): the DME answered the first plain read with NRC 72 and the app stopped
        # with "Marker read refused"; 72 now moves on like 31 does (reads only).
        line, reqs = self.run_worker(Dme(plain=0x72), "--identify")
        self.assertEqual(line, "OK rom=R4C9H5V02 map=2 burbles=0")
        self.no_writes(reqs)

    def test_all_addresses_refused_clears_f301(self):
        line, reqs = self.run_worker(Dme(plain=0x31, f301_nrc=0x31), "--identify")
        self.assertEqual(line, "NOMARKER")
        self.assertEqual(reqs.count(bytes.fromhex("2C03F301")), 4)
        for i, r in enumerate(reqs):  # every define is followed (after its F301 read) by a clear
            if r[:2] == bytes.fromhex("2c02"):
                self.assertEqual(reqs[i + 2], bytes.fromhex("2C03F301"))
        self.no_writes(reqs)

    def test_no_marker_anywhere(self):
        line, reqs = self.run_worker(Dme(marker_at=None), "--map", "2")
        self.assertEqual(line, "NOMARKER")
        self.no_writes(reqs)

    def test_unknown_rom_no_map_write(self):
        line, reqs = self.run_worker(Dme(marker=binary_marker("UNKNOWN12OKLX0")), "--map", "2")
        self.assertEqual(line, "UNSUPPORTED rom=?")
        self.no_writes(reqs)

    def test_two_rows_refused(self):
        line, reqs = self.run_worker(Dme(marker=text_marker("BM3_REV #011000 #R4C9H5V02")), "--burbles", "1")
        self.assertEqual(line, "UNSUPPORTED rom=?")
        self.no_writes(reqs)

    def test_requests_are_logged(self):
        """The plugin starts the worker with stderr on /dev/null, so the trace goes to <data>/BM3-log.txt."""
        state = BUILD / "state"
        state.mkdir(exist_ok=True)
        log = state / "BM3-log.txt"
        log.unlink(missing_ok=True)
        self.run_worker(Dme(), "--map", "3")
        text = log.read_text()
        self.assertIn("--map 3", text)
        self.assertIn("S > 3E14600380060202", text)

    def test_map_verified(self):
        line, reqs = self.run_worker(Dme(), "--map", "3")
        self.assertEqual(line, "OK map=3 verified")
        self.assertIn(bytes.fromhex("3E14600380060202 01".replace(" ", "")), reqs)

    def test_map_readback_mismatch_warns(self):
        line, _ = self.run_worker(Dme(readback=b"\x00"), "--map", "3")
        self.assertTrue(line.startswith("WARN "), line)

    def test_burbles_order_on_and_off(self):
        on = bytes.fromhex("3E1460038099 01 01".replace(" ", ""))
        off = bytes.fromhex("3E1460038099 01 00".replace(" ", ""))
        line, reqs = self.run_worker(Dme(), "--burbles", "2")
        self.assertEqual(line, "OK burbles=2 verified")
        timing = [i for i, r in enumerate(reqs) if r[:6] == bytes.fromhex("3E1460038100")]
        self.assertEqual(len(timing), 1)
        self.assertEqual(reqs[timing[0]][7:], b"\xf0" * 24)
        self.assertLess(timing[0], reqs.index(on))
        self.assertIn(bytes.fromhex("231460038100") + b"\x18", reqs)
        self.assertIn(bytes.fromhex("23146003809901"), reqs)
        line, reqs = self.run_worker(Dme(), "--burbles", "0")
        self.assertEqual(line, "OK burbles=0 verified")
        timing = [i for i, r in enumerate(reqs) if r[:6] == bytes.fromhex("3E1460038100")]
        self.assertLess(reqs.index(off), timing[0])

    def test_burbles_refused_on_most(self):
        line, reqs = self.run_worker(Dme(), "--most", "--burbles", "1")
        self.assertEqual(line, "REFUSED Burbles need the network connection")
        self.assertEqual(reqs, [])

    def test_flap_sent(self):
        line, reqs = self.run_worker(Dme(marker=binary_marker("UNKNOWN12OKLX0")), "--flap", "1")
        self.assertEqual(line, "OK flap=1 sent")  # a marker is enough, no ROM row needed
        self.assertIn(bytes.fromhex("2F60FD0314FE"), reqs)

    def test_flap_repeat_skips_identification(self):
        """Full review S6: the 1 s repeat of a forced flap sends only the flap, no marker / software reads."""
        line, reqs = self.run_worker(Dme(marker=binary_marker("UNKNOWN12OKLX0")), "--flap", "1", "--repeat")
        self.assertEqual(line, "OK flap=1 sent")
        self.assertEqual([r for r in reqs if r[:1] != b"\x2f"], [])
        self.assertIn(bytes.fromhex("2F60FD0314FE"), reqs)

    def test_repeat_is_only_for_the_flap(self):
        line, reqs = self.run_worker(Dme(), "--map", "2", "--repeat")
        self.assertEqual(reqs, [])

    def test_flap_nrc31_no_fallback(self):
        line, reqs = self.run_worker(Dme(flap_nrc=0x31), "--flap", "2")
        self.assertEqual(line, "REFUSED Flap not supported on this engine yet - send diagnostics")
        self.assertEqual([r for r in reqs if r[:1] == b"\x2f"], [bytes.fromhex("2F60FD032328")])

    def test_s55_identified(self):
        line, reqs = self.run_worker(S55Dme(), "--identify")
        self.assertEqual(line, "OK rom=020000 map=3 burbles=0")
        self.assertIn(bytes.fromhex("31010205") + S55_KNOWN, reqs)
        self.no_writes(reqs)

    def test_s55_map(self):
        line, reqs = self.run_worker(S55Dme(), "--map", "2")
        self.assertEqual(line, "OK map=2 verified")
        self.assertIn(bytes.fromhex("3D14D0016006020101"), reqs)

    def test_s55_other_software_gets_the_020000_map(self):
        """2026-12-18: an S55 on software 08000040051E0001 (bootmod3 shows ROM 020000) said UNSUPPORTED rom=?."""
        line, reqs = self.run_worker(S55Dme(software=S55_OTHER), "--map", "2")
        self.assertEqual(line, "OK map=2 verified")
        self.assertIn(bytes.fromhex("3D14D0016006020101"), reqs)
        line, reqs = self.run_worker(S55Dme(software=S55_OTHER), "--flap", "1")
        self.assertEqual(line, "OK flap=1 sent")

    def test_s55_without_bootmod3(self):
        line, reqs = self.run_worker(S55Dme(marker=bytes(255)), "--flap", "1")
        self.assertEqual(line, "NOMARKER")
        self.no_writes(reqs)

    def test_n55_m2_is_asked_the_routine_too(self):
        """2026-12-18 F87 M2 N55 (22 F150 = 0F1910, MEVD17.2): all four addresses blank, like the S55. It is sent the
        same read-only routine so its reply lands in BM3-log.txt; an unknown marker still says NOMARKER."""
        line, reqs = self.run_worker(S55Dme(engine="0F1910", marker=bytes(255)), "--identify")
        self.assertEqual(line, "NOMARKER")
        self.assertIn(bytes.fromhex("31010205") + S55_KNOWN, reqs)
        self.no_writes(reqs)

    def test_n55_m2_marker_is_found_and_its_rom_is_011000(self):
        line, reqs = self.run_worker(N55M2Dme(), "--identify")
        self.assertTrue(line.startswith("OK rom=011000 "), line)
        self.no_writes(reqs)
        line, reqs = self.run_worker(N55M2Dme(), "--flap", "1")
        self.assertEqual(line, "OK flap=1 sent")

    def test_an_n55_on_other_software_has_its_map_places_read_for_the_log(self):
        """Its ROM is not known: nothing is written, but the map byte at the N55 rows' two places is read once at
        identify so a diagnostics zip shows which row it is."""
        class Other(N55M2Dme):
            CAL = bytes.fromhex("080000D0021E0001")
            LIST = N55M2Dme.LIST.replace(N55M2Dme.CAL, CAL)
        line, reqs = self.run_worker(Other(), "--identify")
        self.assertEqual(line, "UNSUPPORTED rom=?")
        self.assertIn(bytes.fromhex("2314D001D00601"), reqs)
        self.assertIn(bytes.fromhex("2314D001A00601"), reqs)
        self.no_writes(reqs)
        line, reqs = self.run_worker(Other(), "--flap", "1")
        self.assertEqual(line, "OK flap=1 sent")
        self.assertNotIn(bytes.fromhex("2314D001D00601"), reqs)
        line, reqs = self.run_worker(N55M2Dme(), "--identify")   # the known car: no extra reads of the other place
        self.assertNotIn(bytes.fromhex("2314D001A00601"), reqs)

    def test_other_engines_are_not_asked_the_s55_routine(self):
        line, reqs = self.run_worker(S55Dme(engine="0F2428"), "--identify")
        self.assertEqual(line, "NOMARKER")
        self.assertFalse([r for r in reqs if r[:1] == b"\x31"])

    def test_s55_flap_format_after_nrc_13(self):
        line, reqs = self.run_worker(S55Dme(), "--flap", "2")
        self.assertEqual(line, "OK flap=2 sent")
        self.assertEqual([r.hex() for r in reqs if r[:1] == b"\x2f"], ["2f60fd032328", "2f60fd03eb85faff"])

    def test_sound(self):
        line, reqs = self.run_worker(Dme(), "--sound", "0")
        self.assertEqual(line, "OK sound=0 sent")
        self.assertIn(bytes.fromhex("2E5FFD01"), reqs)

    def test_no_reply(self):
        line, reqs = self.run_worker(Dme(silent=True), "--identify")
        self.assertEqual(line, "ERROR no reply")
        self.assertEqual(len(reqs), 1)

    def test_no_gateway(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
            result = subprocess.run([WORKER, "--host", "127.0.0.1", "--port", str(port), "--confirmed",
                                     self.confirmed, "--identify"], capture_output=True, timeout=60)
        self.assertEqual(result.stdout.decode().strip().splitlines()[-1], "ERROR no reply")


if __name__ == "__main__":
    unittest.main()
