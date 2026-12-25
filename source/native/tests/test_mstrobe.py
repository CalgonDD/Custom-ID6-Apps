"""Exercise the real MStrobe worker (src/mstrobe_worker.c) against a local HSFZ simulator.

Covers the safety gates (identity, Park, zero speed), the session handling, the reported byte stream,
SIGTERM mid-pattern, and the bounded connect retry (CONNECT_ATTEMPTS x CONNECT_RETRY_MS)."""
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import threading
import time
import unittest

from test_transport import exact, frame

BUILD = Path(__file__).resolve().parents[1] / "build"
# The shipped build has no Park/speed gate (MSTROBE_GATES=0, owner request for a track test); the gate
# logic is still tested on build/mstrobe-gated (MSTROBE_GATES=1), which most tests below use.
WORKER = str(BUILD / "mstrobe-gated")
UNGATED = str(BUILD / "mstrobe")
# Same requests, every wait / 20: the all-pattern sweeps use it (2026-12-13: they took 12 of the suite's 42 minutes at real speed).
FAST = str(BUILD / "mstrobe-fast")


def car(park=True, moving=False, identity="62f1500f16b0", hb_nrc=None, silent=(), rear="2f", refuse=(), ff=()):
    """Replies of a parked, supported car; arguments break one gate each. silent: addresses with no module
    (the gateway sends nothing back)."""
    def respond(ecu, req):
        if ecu in silent:
            return None
        if ecu == 0x72:   # the rear module (REM); rear: which 0x4501 service it accepts ("2f", "2e", "none")
            if req == bytes.fromhex("22f150"):
                return bytes.fromhex("62f1500f16c0")
            if req == bytes.fromhex("224500"):
                return bytes.fromhex("624500") + bytes([1, 1] + [0] * 12 + [1, 0])
            if req[:1] == b"\x10":
                return bytes((0x50, req[1]))
            if req[:3] in (bytes.fromhex("2f4501"), bytes.fromhex("2e4501")) and req[:1].hex() == rear:
                return bytes((req[0] + 0x40,)) + req[1:3]
        if ecu == 0x40 and req == bytes.fromhex("22f150"):
            return bytes.fromhex(identity)
        if ecu == 0x41 and req == bytes.fromhex("22f150"):   # a rear module answering the probe
            return bytes.fromhex("62f150aabbcc")
        if ecu == 0x41 and req == bytes.fromhex("224500"):
            return bytes.fromhex("624500") + bytes([0xFF] * 20 + [0, 0, 0, 0, 1, 1])
        if ecu == 0x40 and req == bytes.fromhex("224500"):   # lamp output states (34 bytes)
            states = [0xFF, 1, 1, 1, 1, 0, 0, 0] + [0] * 7 + [0xFF] + [0] * 4 + [0xFF] * 14
            for output in ff:   # outputs that read FF (not fitted)
                states[output] = 0xFF
            return bytes.fromhex("624500") + bytes(states)
        if ecu == 0x40 and req == bytes.fromhex("22d542"):
            return bytes.fromhex("62d54200")
        if ecu == 0x40 and req[:1] == b"\x10":
            return bytes((0x50, req[1]))
        if ecu == 0x40 and req[:3] == bytes.fromhex("2e4501"):   # 0x4501 is not writable: what the car said
            return bytes.fromhex("7f2e31")
        if ecu == 0x40 and req[:4] == bytes.fromhex("2f450103") and len(req) == 6 and req[4] in refuse and req[5]:
            return bytes.fromhex("7f2f31")   # refuse: outputs this car does not have (NRC 31 on "on")
        if ecu == 0x40 and req[:3] == bytes.fromhex("2f4501"):   # per-output IO control (high beam test)
            return (bytes.fromhex("6f4501") + req[3:]) if hb_nrc is None else bytes((0x7F, 0x2F, hb_nrc))
        if ecu == 0x40 and req[:3] == bytes.fromhex("2ed542"):
            return bytes.fromhex("6ed542")
        if ecu == 0x18 and req == bytes.fromhex("22da2e"):
            return bytes.fromhex("62da2e0006" if park else "62da2e0001")
        if ecu == 0x12 and req == bytes.fromhex("010d"):
            return bytes.fromhex("410d14" if moving else "410d00")
        return bytes.fromhex("7f" + req[:1].hex() + "31")
    return respond


def flm02(ecu, req, types):
    """An FLM02 LED headlight module at 0x43 / 0x44; types: its 22 F150 index left, right (None: it answers no F150)."""
    if req == bytes.fromhex("22d7a7"):
        return bytes.fromhex("62d7a7") + bytes(24)
    if req == bytes.fromhex("22f150") and types:
        return bytes.fromhex("62f150" + types[ecu - 0x43])
    if req[:1] == b"\x10":
        return bytes((0x50, req[1]))
    if req == bytes.fromhex("3e00"):
        return bytes.fromhex("7e00")
    if req[:3] == bytes.fromhex("2ed6dc"):
        return bytes.fromhex("6ed6dc")
    return bytes.fromhex("7f" + req[:1].hex() + "31")


def led_module(channels, refuse=None):
    """An older LED headlight at 0x43 / 0x44 (BMW's fle / fle02 / flm01 / lhm2 files, owner's zip 2026-12-15).
    channels: what each LED channel is (22 D63A, the module's own numbering), or "lhm2" (no such list).
    Returns respond(ecu, req); refuse: the NRC it answers to "on"."""
    tail = {7: 12, 10: 14, 12: 14}
    def respond(ecu, req):
        if req[:1] == b"\x10":
            return bytes((0x50, req[1]))
        if req == bytes.fromhex("3e00"):
            return bytes.fromhex("7e00")
        if channels == "lhm2":
            if req == bytes.fromhex("226060"):
                return bytes.fromhex("626060" + "ff800000000000" + "46230000000000")   # dipped beam on, a DRL dimmed
            if req[:3] == bytes.fromhex("2e6060") and len(req) == 17:
                return bytes.fromhex("6e6060") if not refuse else bytes((0x7F, 0x2E, refuse))
        else:
            if req == bytes.fromhex("22d63a"):
                return bytes.fromhex("62d63a") + bytes(channels) + bytes(tail.get(len(channels), 3))
            if req[:4] == bytes.fromhex("31013000"):
                if len(req) != 4 + 2 * len(channels):
                    return bytes.fromhex("7f3113")
                return bytes.fromhex("71013000") if not refuse else bytes((0x7F, 0x31, refuse))
            if req == bytes.fromhex("31023000"):
                return bytes.fromhex("71023000")
        return bytes.fromhex("7f" + req[:1].hex() + "31")
    return respond


def led_module_car(module):
    """A BDC car (its per-side high beam outputs are accepted) with that headlight on both sides."""
    base = bdc_car()
    return lambda ecu, req: module(ecu, req) if ecu in (0x43, 0x44) else base(ecu, req)


JOSH = ("0f2200", "0f2210")    # the 750Li of issue 20 (module scan 2026-12-14)
SLOW = ("0f26c0", "0f26d0")    # logs faults when flashed fast (owner's document 2026-12-15): 500 ms per step


def bdc_car(led=False, ff=(), flm=False, tms=False, refuse=(), types=JOSH):
    """Family B (multi-car, 2026-12-09): one BDC at 0x40 for front and rear, nothing at 0x72. 22 4500: byte N =
    output id N. led: LED headlights - no bi-xenon flaps (BIX 0x12/0x13 read FF), high beam on FL 0x07/0x08."""
    states = [0xFF, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0, 0, 0, 0] + [0] * 16
    if led:
        states[0x12] = states[0x13] = 0xFF
    for output in ff:   # outputs that read FF (not fitted)
        states[output] = 0xFF

    def respond(ecu, req):
        if flm and ecu in (0x43, 0x44):
            return flm02(ecu, req, types)
        if tms and ecu in (0x41, 0x42):   # LED headlight modules
            if req == bytes.fromhex("22df0b"):
                return bytes.fromhex("62df0b01")
            if req[:1] == b"\x10":
                return bytes((0x50, req[1]))
            if req == bytes.fromhex("3e00"):
                return bytes.fromhex("7e00")
            if req[:3] == bytes.fromhex("2edf0b"):
                return bytes((0x6e,)) + req[1:3]
            return bytes.fromhex("7f" + req[:1].hex() + "31")
        if ecu == 0x40:
            if req == bytes.fromhex("22f150"):
                return bytes.fromhex("62f1500a0b0c")
            if req == bytes.fromhex("22d542"):
                return bytes.fromhex("62d54200")
            if req == bytes.fromhex("224500"):
                return bytes.fromhex("624500") + bytes(states)
            if req[:1] == b"\x10":
                return bytes((0x50, req[1]))
            if req[:4] == bytes.fromhex("2f450103") and len(req) == 6 and req[5] and (refuse == "all" or req[4] in refuse):
                return bytes.fromhex("7f2f31")
            if req[:3] == bytes.fromhex("2f4501"):
                return bytes.fromhex("6f4501") + req[3:]
            if req[:3] == bytes.fromhex("2ed542"):
                return bytes.fromhex("6ed542")
            return bytes.fromhex("7f" + req[:1].hex() + "31")
        return None   # 0x72 and everything else: nothing there
    return respond


def frm_car(levelling=None, refuse=()):
    """Family D (multi-car): an FRM3 at 0x72 (22 D530 answers), nothing at 0x40. levelling: its 22 D57E bytes (none,
    manual, automatic, dynamic coded); refuse: outputs it answers with NRC 31."""
    def respond(ecu, req):
        if ecu == 0x72:
            if req == bytes.fromhex("22d530"):
                return bytes.fromhex("62d530") + bytes(12)
            if req == bytes.fromhex("22d57e") and levelling:
                return bytes.fromhex("62d57e" + levelling)
            if req[:2] == bytes.fromhex("2f01") and req[2] in refuse:
                return bytes.fromhex("7f2f31")
            if req[:1] == b"\x10":
                return bytes((0x50, req[1]))
            if req[:3] == bytes.fromhex("2ed542"):
                return bytes.fromhex("6ed542")
            if req[:2] == bytes.fromhex("2f01"):   # per-output IO control (2F 01 <id> 03 64 / 00, 2F 01 <id> 00)
                return bytes.fromhex("6f01") + req[2:]
            return bytes.fromhex("7f" + req[:1].hex() + "31")
        return None
    return respond


def g05_car(form=1, ff=(), refuse=(), flm=False, d542=True):
    """Family G (2026-12-15): the BDC_G05 type (early G20, G29, Supra with ID6). 22 E3B9 answers; outputs through
    2F E3B5, of which a car takes one form only (the others: NRC 13, wrong length)."""
    states = [0xFF] + [0] * 0x35
    for output in ff:
        states[output] = 0xFF

    def respond(ecu, req):
        if flm and ecu in (0x43, 0x44):
            return flm02(ecu, req, JOSH)
        if ecu != 0x40:
            return None
        if req == bytes.fromhex("22f150"):
            return bytes.fromhex("62f1500f2740")
        if not d542 and req[1:3] == bytes.fromhex("d542"):
            return bytes.fromhex("7f" + req[:1].hex() + "31")
        if req == bytes.fromhex("22d542"):
            return bytes.fromhex("62d54200")
        if req == bytes.fromhex("22e3b9"):
            return bytes.fromhex("62e3b9") + bytes(states)
        if req[:1] == b"\x10":
            return bytes((0x50, req[1]))
        if req == bytes.fromhex("3e00"):
            return bytes.fromhex("7e00")
        if req[:3] == bytes.fromhex("2ed542"):
            return bytes.fromhex("6ed542")
        if req == bytes.fromhex("2fe3b500fe"):
            return bytes.fromhex("6fe3b500fe") if form != 3 else bytes.fromhex("7f2f13")
        if req[:3] == bytes.fromhex("2fe3b5"):
            kind = 3 if len(req) == 5 else 1 if len(req) == 6 else 2
            if kind != form:
                return bytes.fromhex("7f2f13")
            if req[3 if form == 3 else 4] in refuse:
                return bytes.fromhex("7f2f31")
            return bytes.fromhex("6f") + req[1:]
        return bytes.fromhex("7f" + req[:1].hex() + "31")
    return respond


def family_file():
    return (BUILD / "state" / "MStrobe-light-family").read_text().strip()


class Gateway:
    """HSFZ simulator; listen_after delays listen() so the first connects are refused."""
    def __init__(self, respond, listen_after=0.0):
        self.respond, self.requests, self.errors = respond, [], []
        self.times = []   # time.monotonic() of each request, beside self.requests
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        self.thread = threading.Thread(target=self.run, args=(listen_after,), daemon=True)
        self.thread.start()

    def run(self, listen_after):
        try:
            time.sleep(listen_after)
            self.listener.listen()
            self.listener.settimeout(15)
            conn, _ = self.listener.accept()
            with conn:
                conn.settimeout(15)
                while True:
                    try:
                        size, _control = struct.unpack(">IH", exact(conn, 6))
                    except (EOFError, ConnectionError, socket.timeout):
                        return
                    data = exact(conn, size)
                    ecu, request = data[1], data[2:]
                    self.requests.append((ecu, request))
                    self.times.append(time.monotonic())
                    answer = self.respond(ecu, request)
                    if answer is not None:
                        conn.sendall(frame(1, bytes((ecu, 0xF4)) + answer))
        except Exception as exc:  # surfaced by the test
            self.errors.append(exc)

    def close(self):
        self.listener.close()


def run_worker(port, pattern="0", timeout=30, extra=(), worker=None):
    started = time.monotonic()
    args = [worker or WORKER, "--host", "127.0.0.1", "--port", str(port), *extra] + ([pattern] if pattern else [])
    result = subprocess.run(args, capture_output=True, timeout=timeout)
    return result, time.monotonic() - started


class MStrobeTest(unittest.TestCase):
    def test_front_pattern_pulses_in_extended_session_and_restores_default(self):
        gw = Gateway(car())
        result, _ = run_worker(gw.port, "0")
        gw.close()
        self.assertEqual(result.returncode, 0)
        out = result.stdout
        # S, then lit/off per step of Front {FOG, HIGH, 0, FOG, HIGH, 0}, then D (done).
        self.assertEqual(out, bytes([ord("S"), 1, 0, 2, 0, 0, 0, 1, 0, 2, 0, 0, 0, ord("D")]))
        reqs = [r for e, r in gw.requests if e == 0x40]
        writes = [i for i, r in enumerate(reqs) if r[:3] == bytes.fromhex("2ed542")]
        self.assertEqual(len(writes), 4)
        self.assertLess(reqs.index(bytes.fromhex("1003")), writes[0])
        self.assertEqual(reqs[-1], bytes.fromhex("1001"))
        # Park and speed are re-checked before every one of the 6 steps (+ once before starting).
        self.assertEqual(sum(1 for e, r in gw.requests if e == 0x18), 7)

    def test_not_in_park_changes_nothing(self):
        gw = Gateway(car(park=False))
        result, _ = run_worker(gw.port, "3")
        gw.close()
        self.assertEqual(result.stdout, b"P")
        self.assertFalse([r for e, r in gw.requests if e == 0x40 and r[:1] in (b"\x10", b"\x2e")])

    def test_moving_changes_nothing(self):
        gw = Gateway(car(moving=True))
        result, _ = run_worker(gw.port, "2")
        gw.close()
        self.assertEqual(result.stdout, b"M")
        self.assertFalse([r for e, r in gw.requests if e == 0x40 and r[:1] in (b"\x10", b"\x2e")])

    def test_unknown_lighting_module_changes_nothing(self):
        # Multi-car (2026-12-09): no FEM/BDC at 0x40 and no FRM3 at 0x72 = nothing this app knows.
        gw = Gateway(car(silent=(0x40, 0x72)))
        result, _ = run_worker(gw.port, "0")
        gw.close()
        self.assertEqual(result.stdout, b"U")
        self.assertFalse([r for e, r in gw.requests if r[:1] in (b"\x10", b"\x2e", b"\x2f")])

    def test_late_gateway_is_retried(self):
        # Refused for ~1.2 s, then up: one of the later attempts connects (Park gate answers 'P').
        gw = Gateway(car(park=False), listen_after=1.2)
        result, elapsed = run_worker(gw.port, "0")
        gw.close()
        self.assertEqual(result.stdout, b"P")
        self.assertGreaterEqual(elapsed, 1.0)

    def test_missing_gateway_gives_up_after_bounded_retries(self):
        with socket.socket() as s:   # a port nothing listens on
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
            result, elapsed = run_worker(port, "0")
        self.assertEqual(result.stdout, b"G")
        self.assertGreaterEqual(elapsed, 1.5)    # 3 pauses of 500 ms between 4 attempts
        self.assertLess(elapsed, 10.0)           # each attempt bounded (1 s connect timeout)

    def test_shipped_build_plays_with_no_park_or_speed_check(self):
        # Not in Park and moving: the shipped (ungated) build plays anyway, reversing lights included,
        # and never asks the gearbox or the DME.
        gw = Gateway(car(park=False, moving=True))
        result, _ = run_worker(gw.port, "1", worker=UNGATED)   # Rear: position + reverse
        gw.close()
        self.assertEqual(result.stdout, bytes([ord("S"), 4, 0, 8, 0, 0, 0, 4, 0, 8, 0, 0, 0, ord("D")]))
        pulses = [r for e, r in gw.requests if e == 0x40 and r[:3] == bytes.fromhex("2ed542")]
        self.assertEqual([r[4] for r in pulses], [0x01, 0x0F, 0x01, 0x0F])
        self.assertFalse([1 for e, _ in gw.requests if e in (0x18, 0x12)])
        # The FEM identity check and the session handling stay.
        reqs = [r for e, r in gw.requests if e == 0x40]
        self.assertEqual(reqs[0], bytes.fromhex("22f150"))
        self.assertEqual(reqs[-1], bytes.fromhex("1001"))

    def test_shipped_build_still_refuses_an_unknown_lighting_module(self):
        gw = Gateway(car(silent=(0x40, 0x72)))
        result, _ = run_worker(gw.port, "0", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout, b"U")
        self.assertFalse([r for _, r in gw.requests if r[:1] in (b"\x10", b"\x2e", b"\x2f")])
        self.assertEqual(family_file(), "none (no supported lighting module answered)")

    def test_another_fem_software_version_is_family_a(self):
        # Multi-car: any FEM that answers is used (the old build only took the owner's F22 version 0F16B0).
        gw = Gateway(car(identity="62f1500f16b1"))
        result, _ = run_worker(gw.port, "0", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertTrue(family_file().startswith("A FEM 0x40 + REM 0x72"))

    @staticmethod
    def outputs(gw):
        """(output, on) for every 0x4501 short-term IO control, in order."""
        return [(r[4], r[5]) for e, r in gw.requests if e == 0x40 and r[:4] == bytes.fromhex("2f450103")]

    @staticmethod
    def gave_back(gw):
        return [r for e, r in gw.requests if e == 0x40 and r == bytes.fromhex("2f450100")]

    def test_high_beam_test_alternates_sides_and_switches_every_one_off(self):
        gw = Gateway(car(park=False, moving=True))
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--high-beam-test"])
        gw.close()
        self.assertEqual(result.stdout[:3], b"H#\x00")             # started, step 1 announced
        self.assertEqual(result.stdout[-1:], b"D")
        writes = self.outputs(gw)
        # BMW table ids (car-proven): FL 07/08, BIX 12/13, FRA_V 0D/0E; two rounds; then all off.
        ids = [0x07, 0x08, 0x12, 0x13, 0x0D, 0x0E]
        step = [(e, on) for e in ids for on in (1, 0)]
        self.assertEqual(writes, step * 2 + [(e, 0) for e in ids])
        self.assertEqual([result.stdout[i + 1] for i in range(len(result.stdout) - 1)
                          if result.stdout[i] == ord("#")], list(range(6)) * 2)   # each step named
        reqs = [r for e, r in gw.requests if e == 0x40]
        self.assertLess(reqs.index(bytes.fromhex("1003")), reqs.index(bytes.fromhex("2f4501030701")))
        self.assertEqual(len(self.gave_back(gw)), 1)                        # control handed back once
        self.assertFalse([r for r in reqs if r[:3] == bytes.fromhex("2e4501")])   # never the wrong service
        self.assertEqual(reqs[-1], bytes.fromhex("1001"))
        self.assertFalse([r for e, r in gw.requests if r[:3] == bytes.fromhex("2ed542")])   # no D542 here

    def test_high_beam_test_on_a_bdc_uses_the_timed_high_beam_function(self):
        # Issue 20 (G11/750Li): the BDC accepts the per-side 2F 45 01 03 high beam outputs but nothing lights;
        # its D542 high beam function (0x05) does, both sides at once.
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--high-beam-test"])
        gw.close()
        self.assertEqual(result.stdout[:3], b"H#\x06")             # started, "both sides" step announced
        self.assertEqual(result.stdout[-1:], b"D")
        pulses = [r for e, r in gw.requests if e == 0x40 and r[:3] == bytes.fromhex("2ed542")]
        self.assertEqual(len(pulses), 2)
        self.assertTrue(all(r[4] == 0x05 and r[6] == 100 for r in pulses))   # high beam, 1 s
        self.assertFalse([w for w in self.outputs(gw) if w[1]])              # no per-side output switched on
        reqs = [r for e, r in gw.requests if e == 0x40]
        self.assertEqual(reqs[-1], bytes.fromhex("1001"))

    def test_refused_high_beam_test_reports_the_code_and_switches_both_off(self):
        gw = Gateway(car(hb_nrc=0x7F))   # e.g. "not supported in this session"
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--high-beam-test"])
        gw.close()
        self.assertEqual(result.stdout, b"H#\x00!\x7f")
        self.assertEqual(self.outputs(gw), [(7, 1), (7, 0), (8, 0), (0x12, 0), (0x13, 0), (0x0D, 0), (0x0E, 0)])
        self.assertEqual(len(self.gave_back(gw)), 1)                    # and control handed back
        self.assertEqual([r for e, r in gw.requests if e == 0x40][-1], bytes.fromhex("1001"))

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_mid_high_beam_test_leaves_nothing_on(self):
        gw = Gateway(car())
        script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} --high-beam-test & pid=$!; '
                  'sleep 1.3; kill -TERM $pid; wait $pid')
        result = subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
        gw.close()
        writes = self.outputs(gw)
        self.assertLess(len(writes), 2 * 12 + 6)           # stopped early
        state = {}
        for output, on in writes:
            state[output] = on
        self.assertEqual(state, {0x07: 0, 0x08: 0, 0x12: 0, 0x13: 0, 0x0D: 0, 0x0E: 0})   # every output ends off
        self.assertEqual(len(self.gave_back(gw)), 1)        # control handed back to the FEM
        self.assertEqual([r for e, r in gw.requests if e == 0x40][-1], bytes.fromhex("1001"))
        self.assertNotIn(b"D", result.stdout)

    def run_most(self, fake):
        import os
        env = dict(os.environ)
        env.pop("ID6_FAKE_MOST", None)
        if fake:
            env["ID6_FAKE_MOST"] = fake
        return subprocess.run([str(BUILD / "mstrobe-most"), "--most", "--identify"], capture_output=True,
                              timeout=60, env=env)

    def test_most_identify_dme_answers_fem_silent(self):
        # The fake DSI stamps every reply as the DME's, like the only module seen answering on other cars:
        # the control (DME) answers, the lighting module does not. Reads only.
        result = self.run_most("up")
        out = result.stdout.decode()
        self.assertEqual(result.returncode, 0, out)
        self.assertIn("MOST ID 12 F150 OK 62F1500A1B2C", out)
        self.assertIn("MOST ID 12 F101 ", out)       # the DME's software list: which tune an S55 can carry (issue 71)
        self.assertIn("MOST ID 40 F150 NONE", out)
        self.assertIn("MOST ID 40 D542 NONE", out)
        self.assertIn("MOST ID 18 DA12 NONE", out)   # the gearbox, for MBoost's transmission gauge

    def test_most_identify_without_the_dsi_library_says_so(self):
        result = self.run_most(None)
        self.assertIn("MOST tunnel could not be opened", result.stdout.decode())

    def test_no_obd_pattern_falls_back_to_most_and_says_so(self):
        # No gateway (closed port) and the fake tunnel up: the run reports "O" (via MOST) and goes on to the
        # FEM identity check. The fake answers only as the DME, so the FEM looks silent here: "U".
        import os
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        env = dict(os.environ, ID6_FAKE_MOST="up")
        result = subprocess.run([str(BUILD / "mstrobe-most"), "--host", "127.0.0.1", "--port", str(port), "0"],
                                capture_output=True, timeout=60, env=env)
        self.assertEqual(result.stdout, b"OU", result.stderr[-1500:])

    def test_obd_identify_stays_obd_only(self):
        # The OBD report must never quietly answer from MOST: no gateway = no OBD answer.
        import os
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        env = dict(os.environ, ID6_FAKE_MOST="up")
        result = subprocess.run([str(BUILD / "mstrobe-most"), "--host", "127.0.0.1", "--port", str(port), "--identify"],
                                capture_output=True, timeout=60, env=env)
        self.assertEqual(result.stdout, b"G")

    def test_most_only_with_identify_and_without_a_gateway(self):
        for args in (["--most", "0"], ["--most", "--high-beam-test"], ["--most", "--identify", "--host", "1.2.3.4"]):
            with self.subTest(args=args):
                result = subprocess.run([UNGATED, *args], capture_output=True, timeout=10)
                self.assertEqual(result.returncode, 2)

    SIDE_ALL_OFF = [(0x12, 0), (0x13, 0), (0x0D, 0), (0x0E, 0), (0x10, 0), (0x11, 0)]

    def test_wigwag_alternates_the_high_beams_and_switches_everything_off(self):
        gw = Gateway(car(park=False, moving=True))
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[:1], b"S")
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertEqual(self.outputs(gw), [(0x12, 1), (0x12, 0), (0x13, 1), (0x13, 0)] * 8 + self.SIDE_ALL_OFF)
        self.assertEqual(len(self.gave_back(gw)), 1)
        self.assertFalse([r for e, r in gw.requests if r[:3] == bytes.fromhex("2ed542")])   # no D542 pulses

    def test_side_chase_and_police_use_the_right_pairs(self):
        for pattern, first, second, repeats in (("5", [0x0D, 0x10], [0x0E, 0x11], 6), ("6", [0x12, 0x0E], [0x13, 0x0D], 10)):
            with self.subTest(pattern=pattern):
                gw = Gateway(car())
                result, _ = run_worker(gw.port, pattern, worker=UNGATED)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                one = [(e, 1) for e in first] + [(e, 0) for e in first] + [(e, 1) for e in second] + [(e, 0) for e in second]
                self.assertEqual(self.outputs(gw), one * repeats + self.SIDE_ALL_OFF)

    def test_uk_covert_x_runs_the_owners_steps(self):
        gw = Gateway(car())
        result, took = run_worker(gw.port, "7", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        def flash(*outs):
            return [(e, 1) for e in outs] + [(e, 0) for e in outs]
        one = (flash(0x12) + flash(0x12) + flash(0x0D, 0x11) +
               flash(0x13) + flash(0x13) + flash(0x0E, 0x10))
        self.assertEqual(self.outputs(gw), one * 10 + self.SIDE_ALL_OFF)
        # 10 x (6 x 120 ms on + 4 x 50 + 2 x 60 ms gaps) = 10.4 s of timing, plus the requests.
        self.assertGreater(took, 10.4)

    @staticmethod
    def rear_writes(gw):
        """(service, output, on) for every rear-module 0x4501 request, in order."""
        out = []
        for e, r in gw.requests:
            if e == 0x72 and r[:4] == bytes.fromhex("2f450103"):
                out.append((0x2F, r[4], r[5]))
            elif e == 0x72 and r[:3] == bytes.fromhex("2e4501"):
                out.append((0x2E, r[3], r[4]))
        return out

    REAR_IDS = [0x18, 0x19, 0x20, 0x21, 0x1E, 0x1F]

    def test_rear_test_uses_2f_on_the_rear_module_and_switches_everything_off(self):
        gw = Gateway(car())
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--rear-test"])
        gw.close()
        self.assertEqual(result.stdout[:3], b"R#\x00")
        self.assertEqual(result.stdout[-1:], b"D")
        step = [(0x2F, e, on) for e in self.REAR_IDS for on in (1, 0)]
        self.assertEqual(self.rear_writes(gw), step * 2 + [(0x2F, e, 0) for e in self.REAR_IDS])
        rem = [r for e, r in gw.requests if e == 0x72]
        self.assertEqual(rem.count(bytes.fromhex("2f450100")), 1)              # control handed back once
        self.assertLess(rem.index(bytes.fromhex("1003")), rem.index(bytes.fromhex("2f4501031801")))
        self.assertEqual(rem[-1], bytes.fromhex("1001"))
        fem = [r for e, r in gw.requests if e == 0x40]
        self.assertFalse([r for r in fem if r[:1] in (b"\x10", b"\x2e", b"\x2f")])   # the FEM is not touched

    def test_rear_test_falls_back_to_2e_when_the_rear_module_refuses_2f(self):
        gw = Gateway(car(rear="2e"))
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--rear-test"])
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        writes = self.rear_writes(gw)
        self.assertEqual(writes[:2], [(0x2F, 0x18, 1), (0x2E, 0x18, 1)])     # 2F refused once, then 2E
        self.assertEqual({w[0] for w in writes[2:]}, {0x2E})
        state = {}
        for _, e, on in writes:
            state[e] = on
        self.assertEqual(state, {e: 0 for e in self.REAR_IDS})
        self.assertNotIn(bytes.fromhex("2f450100"), [r for e, r in gw.requests if e == 0x72])

    def test_rear_test_refused_by_both_reports_the_code_and_changes_nothing(self):
        gw = Gateway(car(rear="none"))
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--rear-test"])
        gw.close()
        self.assertEqual(result.stdout, b"R#\x00!\x31")
        self.assertEqual(self.rear_writes(gw), [(0x2F, 0x18, 1), (0x2E, 0x18, 1)])
        self.assertEqual([r for e, r in gw.requests if e == 0x72][-1], bytes.fromhex("1001"))

    def test_rear_test_on_a_bdc_car_uses_the_one_module(self):
        # Multi-car: no rear module at 0x72 = a BDC car (family B): the rear lamps are in the module at 0x40.
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--rear-test"])
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertFalse([r for e, r in gw.requests if e == 0x72 and r[:1] != b"\x22"])
        writes = [(r[4], r[5]) for e, r in gw.requests if e == 0x40 and r[:4] == bytes.fromhex("2f450103")]
        state = {}
        for o, on in writes:
            state[o] = on
        self.assertEqual(set(state), {0x18, 0x19, 0x20, 0x21, 0x1E, 0x1F})
        self.assertFalse([o for o, on in state.items() if on])
        reqs = [r for e, r in gw.requests if e == 0x40]
        self.assertEqual(reqs[-2:], [bytes.fromhex("2f450100"), bytes.fromhex("1001")])

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_mid_rear_test_leaves_nothing_on(self):
        gw = Gateway(car())
        script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} --rear-test & pid=$!; '
                  'sleep 1.3; kill -TERM $pid; wait $pid')
        result = subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
        gw.close()
        writes = self.rear_writes(gw)
        self.assertLess(len(writes), 2 * 12 + 6)
        state = {}
        for _, e, on in writes:
            state[e] = on
        self.assertEqual(state, {e: 0 for e in self.REAR_IDS})
        self.assertEqual([r for e, r in gw.requests if e == 0x72][-1], bytes.fromhex("1001"))
        self.assertNotIn(b"D", result.stdout)

    REAR_ALL_OFF = [(0x2E, e, 0) for e in (0x18, 0x19, 0x20, 0x21, 0x1E, 0x1F)]

    def test_rear_wigwag_uses_2e_on_the_rear_module_and_switches_everything_off(self):
        gw = Gateway(car(rear="2e"))
        result, _ = run_worker(gw.port, "8", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        one = [(0x2E, 0x18, 1), (0x2E, 0x18, 0), (0x2E, 0x19, 1), (0x2E, 0x19, 0)]
        self.assertEqual(self.rear_writes(gw), one * 8 + self.REAR_ALL_OFF)
        rem = [r for e, r in gw.requests if e == 0x72 and r[:1] != b"\x22"]   # reads: the family check, 4500
        self.assertEqual(rem[0], bytes.fromhex("1003"))                  # extended session before any lamp
        self.assertEqual(rem[-1], bytes.fromhex("1001"))                 # and back to default at the end
        self.assertEqual(self.outputs(gw), self.SIDE_ALL_OFF)            # front outputs only switched off
        self.assertEqual(len(self.gave_back(gw)), 1)

    def test_refused_rear_lamp_reports_the_code_and_switches_everything_off(self):
        gw = Gateway(car(rear="2f"))                                     # this REM refuses 2E
        result, _ = run_worker(gw.port, "8", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout, b"S\x00!\x31")
        self.assertEqual(self.rear_writes(gw), [(0x2E, 0x18, 1), (0x2E, 0x18, 0)] + self.REAR_ALL_OFF)
        self.assertEqual([r for e, r in gw.requests if e == 0x72][-1], bytes.fromhex("1001"))

    def test_front_only_patterns_never_talk_to_the_rear_module(self):
        gw = Gateway(car(rear="2e"))
        result, _ = run_worker(gw.port, "7", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        # only the family check reads it (22 4500): no session, no lamp
        self.assertEqual([r for e, r in gw.requests if e == 0x72], [bytes.fromhex("224500")])

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_mid_rear_pattern_leaves_nothing_on(self):
        gw = Gateway(car(rear="2e"))
        script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} 8 & pid=$!; '
                  'sleep 0.9; kill -TERM $pid; wait $pid')
        result = subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
        gw.close()
        state = {}
        for _, e, on in self.rear_writes(gw):
            state[e] = on
        self.assertEqual(state, {e: 0 for e in (0x18, 0x19, 0x20, 0x21, 0x1E, 0x1F)})
        self.assertEqual([r for e, r in gw.requests if e == 0x72][-1], bytes.fromhex("1001"))
        self.assertNotIn(b"D", result.stdout)

    @staticmethod
    def layers(stdout):
        """The 16-bit layer masks the worker reported ('Y' + low + high), in order."""
        out, i = [], 0
        while i < len(stdout):
            if stdout[i] == ord("Y") and i + 2 < len(stdout):
                out.append(stdout[i + 1] | stdout[i + 2] << 8)
                i += 3
            else:
                i += 1
        return out

    def test_screen_layers_match_each_lamp(self):
        L = lambda *n: sum(1 << (k - 1) for k in n)   # layer numbers -> mask
        cases = (
            ("4", None, [L(1), L(2)] * 8),                          # wig-wag: high beam L, R
            ("5", None, [L(3, 5), L(4, 6)] * 6),                    # side chase: front + mirror indicators
            ("6", None, [L(1, 4), L(2, 3)] * 10),                   # police
            ("7", None, [L(1), L(1), L(3, 6), L(2), L(2), L(4, 5)] * 10),   # UK Covert X
            ("8", "2e", [L(9), L(10)] * 8),                         # rear wig-wag: brake L, R
        )
        for pattern, rear, expected in cases:
            with self.subTest(pattern=pattern):
                gw = Gateway(car(rear=rear) if rear else car())
                result, _ = run_worker(gw.port, pattern, worker=UNGATED)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertEqual(self.layers(result.stdout), expected)

    def test_test_modes_report_their_layers(self):
        L = lambda *n: sum(1 << (k - 1) for k in n)
        gw = Gateway(car())
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--high-beam-test"])
        gw.close()
        self.assertEqual(self.layers(result.stdout), [L(1), L(2), L(1), L(2), L(3), L(4)] * 2)
        gw = Gateway(car(rear="2e"))
        result, _ = run_worker(gw.port, None, worker=UNGATED, extra=["--rear-test"])
        gw.close()
        self.assertEqual(self.layers(result.stdout), [L(9), L(10), L(11), L(12), L(13), L(14)] * 2)

    def test_custom_runs_wigwag_and_side_chase_together_front_and_rear(self):
        gw = Gateway(car(rear="2e"))
        result, took = run_worker(gw.port, "9", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        writes = self.outputs(gw)
        body, tail = writes[:-6], writes[-6:]
        self.assertEqual(tail, self.SIDE_ALL_OFF)                    # all off at the end, then handed back
        self.assertEqual(len(self.gave_back(gw)), 1)
        ons = {o: sum(1 for x, on in body if x == o and on) for o in (0x12, 0x13, 0x0D, 0x0E, 0x10, 0x11)}
        self.assertEqual(ons, {0x12: 8, 0x13: 8, 0x0D: 6, 0x0E: 6, 0x10: 6, 0x11: 6})   # every step of both
        state = {}
        for o, on in body:                                           # never switched on twice in a row
            self.assertNotEqual(state.get(o), on, (o, on))
            state[o] = on
        self.assertFalse([o for o, on in state.items() if on])        # each on got its own off
        rear = self.rear_writes(gw)
        rbody, rtail = rear[:-6], rear[-6:]
        self.assertEqual(rtail, self.REAR_ALL_OFF)                   # every rear lamp off at the end
        rons = {o: sum(1 for sv, x, on in rbody if x == o and on) for o in (0x18, 0x19, 0x20, 0x21)}
        self.assertEqual(rons, {0x18: 8, 0x19: 8, 0x20: 6, 0x21: 6})   # brake follows high beam, rear ind. the front
        self.assertFalse([x for sv, x, on in rbody if x in (0x1E, 0x1F)])   # reverse not used
        rstate = {}
        for sv, o, on in rbody:
            self.assertNotEqual(rstate.get(o), on, (o, on))
            rstate[o] = on
        self.assertFalse([o for o, on in rstate.items() if on])
        rem = [r for e, r in gw.requests if e == 0x72 and r[:1] != b"\x22"]   # reads: the family check, 4500
        self.assertEqual(rem[0], bytes.fromhex("1003"))
        self.assertEqual(rem[-1], bytes.fromhex("1001"))
        L = lambda *n: sum(1 << (k - 1) for k in n)
        layers = self.layers(result.stdout)
        self.assertEqual(layers[0], L(1, 3, 5, 9, 11))               # all start together: left front and rear
        self.assertIn(L(2, 3, 5, 10, 11), layers)                    # right high beam + brake, left indicators
        self.assertIn(L(1, 4, 6, 9, 12), layers)                     # and the other way round
        self.assertGreater(took, 6.4)                                # Side chase sets the length: 6 x 1100 ms

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_mid_custom_leaves_nothing_on(self):
        gw = Gateway(car(rear="2e"))
        script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} 9 & pid=$!; '
                  'sleep 1.0; kill -TERM $pid; wait $pid')
        result = subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
        gw.close()
        state = {}
        for o, on in self.outputs(gw):
            state[o] = on
        self.assertEqual(state, {o: 0 for o in (0x12, 0x13, 0x0D, 0x0E, 0x10, 0x11)})
        rstate = {}
        for sv, o, on in self.rear_writes(gw):
            rstate[o] = on
        self.assertEqual(rstate, {o: 0 for o in self.REAR_IDS})          # rear lamps all off after Stop too
        self.assertEqual([r for e, r in gw.requests if e == 0x72][-1], bytes.fromhex("1001"))
        self.assertEqual(len(self.gave_back(gw)), 1)
        self.assertNotIn(b"D", result.stdout)

    def test_refused_side_lamp_switches_everything_off(self):
        gw = Gateway(car(hb_nrc=0x22))
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout, b"S\x00!\x22")
        self.assertEqual(self.outputs(gw), [(0x12, 1), (0x12, 0)] + self.SIDE_ALL_OFF)
        self.assertEqual(len(self.gave_back(gw)), 1)

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_mid_side_pattern_leaves_nothing_on(self):
        gw = Gateway(car())
        script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} 5 & pid=$!; '
                  'sleep 1.5; kill -TERM $pid; wait $pid')
        subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
        gw.close()
        state = {}
        for output, on in self.outputs(gw):
            state[output] = on
        self.assertTrue(set(state) >= {0x0D, 0x10})
        self.assertFalse([o for o, on in state.items() if on])        # nothing left on
        self.assertEqual(len(self.gave_back(gw)), 1)

    def test_identify_only_reads_and_reports_every_did(self):
        gw = Gateway(car(identity="62f1500f16b1"))   # another FEM variant: reported, not rejected
        result, _ = run_worker(gw.port, None, extra=["--identify"])
        gw.close()
        self.assertEqual(result.returncode, 0)
        out = result.stdout.decode()
        for did in ("40 F150 OK 62F1500F16B1", "40 F101 NRC 31", "40 D542 OK 62D54200", "18 DA2E OK 62DA2E0006"):
            self.assertIn("ID " + did, out)
        self.assertIn("ID family A FEM 0x40 + REM 0x72", out)
        self.assertIn("ID OUTPUTS ID00=FF AL_L=1 AL_R=1 TFL_L=1 TFL_R=1 SML_L=0", out)   # byte N = output id N
        self.assertIn("ID0F=FF FRA_Z_L=0", out)
        self.assertIn("ID21=FF", out)
        self.assertEqual({r[:1] for _, r in gw.requests}, {b"\x22"})   # reads only: no session, no write
        self.assertNotIn(bytes.fromhex("22f190"), [r for _, r in gw.requests])   # never the VIN

    def test_scan_reads_every_address_and_lists_the_silent_ones(self):
        gw = Gateway(car(silent=(0x05, 0x06, 0x07)))
        result, took = run_worker(gw.port, None, extra=["--scan"])
        gw.close()
        self.assertEqual(result.returncode, 0)
        out = result.stdout.decode()
        self.assertIn("SCAN 41 F150 OK 62F150AABBCC  4500 " + "FF" * 20 + "000000000101", out)   # rear module
        self.assertIn("SCAN 40 F150 OK 62F1500F16B0  4500 FF01010101", out)                        # the FEM
        self.assertIn("SCAN 42 F150 NRC 31  4500 NRC 31", out)          # a refusal still means "a module"
        self.assertIn("SCAN silent: 05 06 07\n", out)
        self.assertIn("SCAN done: 124 answered", out)
        self.assertEqual({e for e, _ in gw.requests}, set(range(0x01, 0x80)))   # every address asked
        self.assertEqual({r for _, r in gw.requests}, {bytes.fromhex("22f150"), bytes.fromhex("224500")})
        self.assertFalse([e for e, r in gw.requests if e in (5, 6, 7) and r != bytes.fromhex("22f150")])
        self.assertLess(took, 10)                                     # 3 silent x 200 ms, the rest quick

    def test_scan_takes_no_other_mode(self):
        for extra in (["--scan", "--identify"], ["--scan", "--most"], ["--scan", "--high-beam-test"]):
            with self.subTest(extra=extra):
                result, _ = run_worker(1, None, extra=extra)
                self.assertEqual(result.returncode, 2)
        result, _ = run_worker(1, "4", extra=["--scan"])
        self.assertEqual(result.returncode, 2)

    def test_stopped_check_reads_speed_only(self):
        for moving, answer in ((False, b"Z"), (True, b"M")):
            with self.subTest(moving=moving):
                gw = Gateway(car(moving=moving))
                result, _ = run_worker(gw.port, None, extra=["--stopped"])
                gw.close()
                self.assertEqual(result.stdout, answer)
                self.assertEqual(gw.requests, [(0x12, bytes.fromhex("010d"))])

    def test_track_mode_plays_while_moving_without_reversing_lights(self):
        gw = Gateway(car(park=False, moving=True))
        result, _ = run_worker(gw.port, "1", extra=["--track"])   # Rear: position + reverse
        gw.close()
        self.assertEqual(result.stdout[:1], b"S")
        self.assertEqual(result.stdout[-1:], b"D")
        pulses = [r for e, r in gw.requests if e == 0x40 and r[:3] == bytes.fromhex("2ed542")]
        self.assertTrue(pulses)
        self.assertNotIn(0x0F, {r[4] for r in pulses})          # 0x0F = reversing lights: never pulsed
        self.assertFalse([1 for e, _ in gw.requests if e == 0x18])   # no Park gate in Track mode
        self.assertNotIn(8, set(result.stdout[1:-1]))             # the reverse bit is never shown lit

    def test_track_needs_a_pattern_and_modes_are_exclusive(self):
        for extra, pattern in ((["--track"], None), (["--track", "--stopped"], None), (["--identify"], "0")):
            with self.subTest(extra=extra):
                result, _ = run_worker(9, pattern, extra=extra)
                self.assertEqual(result.returncode, 2)

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_sigterm_mid_pattern_restores_default_session(self):
        gw = Gateway(car())
        script = f'"{WORKER}" --host 127.0.0.1 --port {gw.port} 3 & pid=$!; sleep 2; kill -TERM $pid; wait $pid'
        result = subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
        gw.close()
        self.assertTrue(result.stdout.startswith(b"S"))
        self.assertNotIn(result.stdout[-1:], (b"D", b"K", b"N"))   # no result once cancelled
        reqs = [r for e, r in gw.requests if e == 0x40]
        self.assertEqual(reqs[-1], bytes.fromhex("1001"))
        self.assertLess(len([r for r in reqs if r[:1] == b"\x2e"]), 30)   # Insane has 30 pulses: stopped early


class MultiCarTest(unittest.TestCase):
    """Multi-car (owner 2026-12-09, like MCodes): the lighting family is found by reads, and each family gets its own
    commands. Only family A is car-proven; B and D follow the owner's lighting pack (BMW description files)."""

    def writes(self, gw, ecu):
        return [(r[4], r[5]) for e, r in gw.requests if e == ecu and r[:4] == bytes.fromhex("2f450103")]

    def test_family_a_is_found_and_remembered(self):
        gw = Gateway(car())
        result, _ = run_worker(gw.port, "0", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertEqual(family_file(), "A FEM 0x40 + REM 0x72 (car-proven on the owner's F22)")
        # the detection only reads, before the session
        reqs = [(e, r) for e, r in gw.requests]
        first_write = next(i for i, (_, r) in enumerate(reqs) if r[:1] != b"\x22")
        self.assertEqual(reqs[first_write], (0x40, bytes.fromhex("1003")))

    def test_bdc_front_pattern_uses_the_fem_codes_at_0x40(self):
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, "1", worker=UNGATED)   # Rear: position + reverse (timed D542)
        gw.close()
        self.assertEqual(result.stdout, bytes([ord("S"), 4, 0, 8, 0, 0, 0, 4, 0, 8, 0, 0, 0, ord("D")]))
        pulses = [r for e, r in gw.requests if e == 0x40 and r[:3] == bytes.fromhex("2ed542")]
        self.assertEqual([r.hex() for r in pulses[:2]], ["2ed54200010010", "2ed542000f0010"])
        self.assertTrue(family_file().startswith("B BDC 0x40"))
        self.assertFalse([r for e, r in gw.requests if e == 0x72 and r[:1] != b"\x22"])

    def test_every_job_logs_how_it_ended(self):
        # GitHub #20 (Josh, 2026-12-13): button patterns 4-9 started and left no line, so his log could not say
        # whether they played.
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, "4", worker=FAST)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertIn(b"mstrobe ended: D", result.stderr)

    def test_bdc_rear_wigwag_goes_through_the_one_module(self):
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, "8", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        w = self.writes(gw, 0x40)
        one = [(0x18, 1), (0x18, 0), (0x19, 1), (0x19, 0)]
        self.assertEqual(w[:32], one * 8)
        # every front and rear output off, then control handed back once, then the default session
        self.assertEqual(sorted(set(w[32:])), sorted({(o, 0) for o in (0x12, 0x13, 0x0D, 0x0E, 0x10, 0x11, 0x18, 0x19,
                                                                      0x20, 0x21, 0x1E, 0x1F)}))
        reqs = [r for e, r in gw.requests if e == 0x40]
        self.assertEqual(reqs[-2:], [bytes.fromhex("2f450100"), bytes.fromhex("1001")])
        self.assertEqual(sum(1 for r in reqs if r == bytes.fromhex("2f450100")), 1)
        self.assertFalse([r for e, r in gw.requests if e == 0x72 and r[:1] != b"\x22"])   # no REM writes

    def test_led_car_wigwag_uses_the_high_beam_outputs(self):
        gw = Gateway(bdc_car(led=True))
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        w = self.writes(gw, 0x40)
        self.assertEqual(w[:4], [(0x07, 1), (0x07, 0), (0x08, 1), (0x08, 0)])
        self.assertFalse([1 for o, on in w if o in (0x12, 0x13) and on])   # no flap: never switched on
        self.assertIn((0x07, 0), w[-8:])
        self.assertIn((0x08, 0), w[-8:])
        # the screen still shows the high beam layers (1 and 2)
        self.assertIn(b"Y\x01\x00", result.stdout)
        self.assertIn(b"Y\x02\x00", result.stdout)

    def test_bdc_wigwag_switches_flap_and_led_high_beam_together(self):
        # GitHub issue 20 (G11, 2026-12-11): its BDC reports the bi-xenon flaps as present (0, not FF), but its LED
        # lights only answer the FL outputs, so only the indicators flashed. On a BDC both go on and off together.
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        w = self.writes(gw, 0x40)
        self.assertEqual(w[:4], [(0x12, 1), (0x07, 1), (0x12, 0), (0x07, 0)])
        self.assertIn((0x07, 0), w[-10:])
        self.assertIn((0x08, 0), w[-10:])

    def test_one_lost_answer_does_not_end_the_pattern(self):
        # GitHub issue 59 (750Li): one late answer in Police ended the whole pattern after 2 s. The "on" is asked once
        # more; a module that stays silent still ends it with 'N', everything switched off.
        for pattern in ("6", "9"):
            for lost, result_byte in ((1, b"D"), (10 ** 6, b"N")):
                with self.subTest(pattern=pattern, lost=lost):
                    answer, seen = bdc_car(), [0, 0]
                    def respond(ecu, req):
                        if req[:4] == bytes.fromhex("2f450103") and req[5:6] == b"\x01":
                            seen[0] += 1
                            if seen[0] > 5 and seen[1] < lost:
                                seen[1] += 1
                                return None
                        return answer(ecu, req)
                    gw = Gateway(respond)
                    result, _ = run_worker(gw.port, pattern, worker=UNGATED)
                    gw.close()
                    self.assertEqual(result.stdout[-1:], result_byte)
                    if lost > 1: self.assertEqual(seen[1], 2)
                    last = {}
                    for out, on in self.writes(gw, 0x40): last[out] = on
                    self.assertFalse([o for o, on in last.items() if on])

    def test_a_lamp_the_car_does_not_have_is_skipped(self):
        gw = Gateway(bdc_car())
        result, _ = run_worker(gw.port, "5", worker=UNGATED)   # Side chase: front + mirror indicators
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")

        # FEM: an FF byte means not fitted, so the mirrors are skipped (their fallback, the front indicators, is lit)
        gw = Gateway(car(ff=(0x10, 0x11)))
        result, _ = run_worker(gw.port, "5", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertFalse([1 for o, on in self.writes(gw, 0x40) if o in (0x10, 0x11) and on])
        self.assertTrue([1 for o, on in self.writes(gw, 0x40) if o == 0x0D and on])
        # BDC: bytes from 0x10 up are not trusted (the G11 order differs), so the mirrors are still tried
        gw = Gateway(bdc_car(ff=(0x10, 0x11)))
        result, _ = run_worker(gw.port, "5", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertTrue([1 for o, on in self.writes(gw, 0x40) if o == 0x10 and on])

    def test_frm3_pulses_its_own_codes_at_0x72(self):
        gw = Gateway(frm_car())
        result, _ = run_worker(gw.port, "0", worker=UNGATED)   # Front: fog, high beam
        gw.close()
        self.assertEqual(result.stdout, bytes([ord("S"), 1, 0, 2, 0, 0, 0, 1, 0, 2, 0, 0, 0, ord("D")]))
        pulses = [r.hex() for e, r in gw.requests if e == 0x72 and r[:3] == bytes.fromhex("2ed542")]
        self.assertEqual(pulses, ["2ed54200040002", "2ed54200030002"] * 2)   # fog 04, high 03, 100 ms steps
        rem = [r for e, r in gw.requests if e == 0x72 and r[:1] == b"\x10"]
        self.assertEqual(rem, [bytes.fromhex("1003"), bytes.fromhex("1001")])
        self.assertFalse([r for e, r in gw.requests if e == 0x40 and r[:1] != b"\x22"])
        self.assertTrue(family_file().startswith("D FRM3 0x72"))

    def test_frm3_tests_stay_unsupported_but_side_patterns_play(self):
        for extra in (["--high-beam-test"], ["--rear-test"]):
            with self.subTest(extra=extra):
                gw = Gateway(frm_car())
                result, _ = run_worker(gw.port, None, worker=UNGATED, extra=extra)
                gw.close()
                self.assertEqual(result.stdout, b"X")
                self.assertFalse([r for _, r in gw.requests if r[:1] != b"\x22"])   # nothing but reads
        for pattern in "489":   # per-side, through FRM3's own outputs (spec "FRM3 per-side"; not car-tested)
            with self.subTest(pattern=pattern):
                gw = Gateway(frm_car())
                result, _ = run_worker(gw.port, pattern, worker=UNGATED)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertTrue([r for e, r in gw.requests if e == 0x72 and r[:2] == b"\x2f\x01"])

GOLDEN_DIR = Path(__file__).resolve().parent / "golden" / "mstrobe"
GOLDEN_CARS = {"fem": lambda: car(), "fem_rear2e": lambda: car(rear="2e"), "bdc": lambda: bdc_car(),
               "led": lambda: bdc_car(led=True), "frm3": lambda: frm_car()}


def golden(pattern, car_kind):
    """The gateway's requests for one pattern on one car kind, one "ecu request" hex line each (the shipped build)."""
    gw = Gateway(GOLDEN_CARS[car_kind]())
    run_worker(gw.port, pattern, worker=FAST, timeout=120)
    gw.close()
    return [f"{e:02x} {r.hex()}" for e, r in gw.requests]


class GoldenTest(unittest.TestCase):
    """Today's requests for patterns 0-9 on every car kind (2026-12-12), pinned before the role engine and the new
    patterns. GOLDEN=write regenerates the files. Only the BDC hand-back lines may change (plan Task 2, ledgered)."""

    def test_patterns_match_golden(self):
        import os
        got = {(p, k): golden(p, k) for p in "0123456789" for k in GOLDEN_CARS}   # one worker at a time (its lock)
        GOLDEN_DIR.mkdir(parents=True, exist_ok=True)
        for (pattern, kind), lines in got.items():
            path = GOLDEN_DIR / f"{pattern}_{kind}.txt"
            if os.environ.get("GOLDEN") == "write":
                path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
                continue
            with self.subTest(pattern=pattern, car=kind):
                # FRM3's tester present runs on a 2 s wall-clock timer: one near a pattern's end comes and goes with
                # machine speed, so those lines are not pinned (review fix 2026-12-12)
                timer = lambda ls: [line for line in ls if line != "72 3e00"]
                self.assertEqual(timer(lines), timer(path.read_text(encoding="utf-8").splitlines()))



class RoleTest(unittest.TestCase):
    """The lamp-role engine (plan 2026-12-12-mstrobe-patterns Task 2)."""

    def test_family_a_patterns_still_match_golden(self):
        for kind in ("fem", "fem_rear2e"):
            for pattern in "456789":
                with self.subTest(car=kind, pattern=pattern):
                    want = (GOLDEN_DIR / f"{pattern}_{kind}.txt").read_text(encoding="utf-8").splitlines()
                    self.assertEqual(golden(pattern, kind), want)

    def test_bdc_hands_back_per_output_then_all(self):
        for pattern in "456789":
            with self.subTest(pattern=pattern):
                old = (GOLDEN_DIR / f"{pattern}_bdc.txt").read_text(encoding="utf-8").splitlines()
                used = []
                for line in old:   # every output switched on, in the order first used
                    ecu, req = line.split()
                    if ecu == "40" and req.startswith("2f450103") and req.endswith("01") and req[8:10] not in used:
                        used.append(req[8:10])
                # the goldens were regenerated with the hand-backs (Task 2/5): each used output's, then the whole
                got = golden(pattern, "bdc")
                self.assertEqual(got, old)
                last = len(got) - 1 - got[::-1].index("40 2f450100")
                backs = [line[-4:-2] for line in got[:last] if line.startswith("40 2f450100") and len(line) == 15]
                self.assertEqual(sorted(backs), sorted(used))

    def test_frm3_keeps_its_session_alive(self):
        # the golden logs leave tester present out (a 2 s wall-clock timer): here its timing is checked instead -
        # from 10 03 to 10 01 the FRM3 never goes more than 3 s without one (the worker aims for 2 s)
        for pattern in "4679":
            with self.subTest(pattern=pattern):
                gw = Gateway(frm_car())
                run_worker(gw.port, pattern, worker=UNGATED)
                gw.close()
                frm = [(t, r.hex()) for (e, r), t in zip(gw.requests, gw.times) if e == 0x72]
                start = next(t for t, r in frm if r == "1003")
                end = max(t for t, r in frm if r == "1001")
                beats = [start] + [t for t, r in frm if r == "3e00" and start < t < end] + [end]
                self.assertGreater(end - start, 3.0)   # long enough that keep-alives are needed
                self.assertLessEqual(max(b - a for a, b in zip(beats, beats[1:])), 3.0)

    def test_frm3_wigwag_uses_2f01_and_session(self):
        gw = Gateway(frm_car())
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        reqs = [r.hex() for e, r in gw.requests if e == 0x72 and r[:1] not in (b"\x22", b"\x3e")]
        self.assertEqual(reqs[0], "1003")
        self.assertEqual(reqs[1:5], ["2f010b0364", "2f010b0300", "2f010c0364", "2f010c0300"])
        self.assertEqual(reqs[-3:], ["2f010b00", "2f010c00", "1001"])
        self.assertFalse([r for r in reqs if r.startswith(("2f0104", "2f0105"))])

    def test_frm3_timed_patterns_unchanged(self):
        for pattern in "0123":
            with self.subTest(pattern=pattern):
                want = (GOLDEN_DIR / f"{pattern}_frm3.txt").read_text(encoding="utf-8").splitlines()
                got = golden(pattern, "frm3")
                self.assertEqual(got, want)
                self.assertFalse([l for l in got if l.split()[1].startswith("2f01")])

    def test_refused_optional_lamp_falls_back(self):
        gw = Gateway(car(refuse=(0x12,)))   # no bi-xenon flap left: NRC 31, then the LED high beam FL_L 07
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        reqs = [r.hex() for e, r in gw.requests if e == 0x40 and r[:4] == bytes.fromhex("2f450103")]
        self.assertEqual(reqs[:3], ["2f4501031201", "2f4501030701", "2f4501030700"])
        self.assertEqual(sum(1 for r in reqs if r == "2f4501031201"), 1)   # not asked again this run

    def test_other_refusal_still_ends_cleanly(self):
        gw = Gateway(car(hb_nrc=0x22))
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-2:], b"!\x22")
        reqs = [r.hex() for e, r in gw.requests if e == 0x40]
        self.assertIn("2f450100", reqs)
        self.assertEqual(reqs[-1], "1001")

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_before_first_step_hands_back(self):
        for respond, ecu in ((car(), 0x40), (bdc_car(), 0x40), (frm_car(), 0x72)):
            gw = Gateway(respond)
            script = f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} 4 & pid=$!; sleep 0.05; kill -TERM $pid; wait $pid'
            result = subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
            gw.close()
            reqs = [r.hex() for e, r in gw.requests if e == ecu]
            with self.subTest(ecu=ecu, family=family_file()[:1]):
                self.assertNotIn(result.stdout[-1:], (b"D", b"K", b"N"))
                for i, r in enumerate(reqs):   # every "on" has its "off" after it
                    if r.startswith("2f450103") and r.endswith("01"):
                        self.assertIn(r[:-2] + "00", reqs[i + 1:])
                    if r.startswith("2f01") and r.endswith("0364"):
                        self.assertIn(r[:-2] + "00", reqs[i + 1:])
                if "1003" in reqs:
                    self.assertEqual(reqs[-1], "1001")
                if any(r.startswith(("2f450103", "2f01")) for r in reqs):
                    self.assertTrue(any(r in ("2f450100",) or (r.startswith("2f01") and len(r) == 8) for r in reqs))

class G05Test(unittest.TestCase):
    """Family G: the BDC_G05 type body module in the last ID6 cars (owner's document 2026-12-15; not car-tested)."""
    FORMS = {1: ("2fe3b503%02x01", "2fe3b503%02x00"), 2: ("2fe3b503%02x01ff", "2fe3b503%02x00ff"),
             3: ("2fe3b5%02x01", "2fe3b5%02x00")}

    def test_wigwag_one_side_at_a_time_in_every_form(self):
        for form, (on, off) in self.FORMS.items():
            with self.subTest(form=form):
                gw = Gateway(g05_car(form=form))
                result, _ = run_worker(gw.port, "4", worker=FAST)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertEqual(family_file()[:1], "G")
                reqs = [r.hex() for e, r in gw.requests if e == 0x40]
                start = reqs.index(on % 7)
                self.assertEqual(reqs[start:start + 4], [on % 7, off % 7, on % 8, off % 8])
                self.assertFalse([r for r in reqs if r.startswith(("2f4501", "224500"))])
                self.assertIn("2fe3b500fe", reqs)
                self.assertEqual(reqs[-1], "1001")

    def test_body_module_without_d542_is_still_found(self):
        gw = Gateway(g05_car(d542=False))
        result, _ = run_worker(gw.port, "4", worker=FAST)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertEqual(family_file()[:1], "G")
        self.assertIn("2fe3b5030701", [r.hex() for _, r in gw.requests])

    def test_missing_lamp_uses_its_fallback(self):
        gw = Gateway(g05_car(refuse=(0x10,), ff=(0x0D,)))
        result, _ = run_worker(gw.port, "5", worker=FAST)   # Side chase: front + mirror indicators
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertNotIn("2fe3b5030d01", [r.hex() for _, r in gw.requests])

    def test_led_headlight_modules_are_used_when_safe(self):
        gw = Gateway(g05_car(flm=True))
        run_worker(gw.port, "4", worker=FAST)
        gw.close()
        self.assertIn((0x43, "2ed6dc000f01"), [(e, r.hex()) for e, r in gw.requests])

    def test_every_pattern_switches_everything_off(self):
        for pattern in range(40):
            with self.subTest(pattern=pattern):
                gw = Gateway(g05_car())
                result, _ = run_worker(gw.port, str(pattern), worker=FAST, timeout=120)
                gw.close()
                self.assertIn(result.stdout[-1:], (b"D", b"K"))
                reqs = [r.hex() for e, r in gw.requests if e == 0x40]
                for i, r in enumerate(reqs):
                    if r.startswith("2fe3b503") and r.endswith("01"):
                        self.assertNotIn(int(r[8:10], 16), (0x01, 0x02, 0xFE, 0x32, 0x33, 0x34, 0x35))
                        self.assertIn(r[:-2] + "00", reqs[i + 1:])

    def test_rear_and_high_beam_tests(self):
        for flag in ("--rear-test", "--high-beam-test"):
            with self.subTest(flag=flag):
                gw = Gateway(g05_car())
                result, _ = run_worker(gw.port, flag, worker=UNGATED, timeout=60)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertFalse([r for _, r in gw.requests if r.hex().startswith(("2f4501", "2e4501"))])


class XenonTest(unittest.TestCase):
    """Per-side high beam on FRM3 cars with xenons (owner, 2026-12-15; not car-tested): one shutter (0D) for both
    sides, so it opens while one bulb (04 / 05) is lit."""

    def outputs(self, gw):
        return [(t, r.hex()) for t, (e, r) in zip(gw.times, gw.requests) if e == 0x72 and r[:2] == b"\x2f\x01"]

    def test_one_side_at_a_time_and_slow(self):
        for levelling in ("00000100", "00000001"):
            for pattern in "47":   # Wig-wag, UK Covert X (the same side twice running)
                with self.subTest(levelling=levelling, pattern=pattern):
                    gw = Gateway(frm_car(levelling))
                    result, _ = run_worker(gw.port, pattern, worker=UNGATED, timeout=200)
                    gw.close()
                    self.assertEqual(result.stdout[-1:], b"D")
                    lit, changed, flashes = {4: None, 5: None, 13: None}, {}, 0
                    for t, r in self.outputs(gw):
                        lamp, on = int(r[4:6], 16), r[6:] == "0364"
                        self.assertNotIn((lamp, on), ((0x0B, True), (0x0C, True)))   # the cornering lights on these cars
                        if lamp not in lit or len(r) == 8:
                            continue
                        if lamp != 13 and lit[lamp] is not None and on != lit[lamp]:
                            if lamp in changed:
                                self.assertGreaterEqual(t - changed[lamp], 0.98)
                            changed[lamp] = t
                        flashes += on and lamp != 13
                        lit[lamp] = on
                        self.assertFalse(lit[4] and lit[5])
                        if on and lamp != 13:
                            self.assertTrue(lit[13])                      # high, not dipped
                            self.assertIs(lit[9 - lamp], False)           # the other side is held dark
                    self.assertGreaterEqual(flashes, 16)
                    released = [r for _, r in self.outputs(gw) if len(r) == 8]
                    self.assertTrue({"2f010400", "2f010500", "2f010d00"} <= set(released), released)
                    self.assertEqual([r.hex() for e, r in gw.requests if e == 0x72][-1], "1001")

    def test_every_pattern_gives_the_bulbs_back(self):
        for pattern in range(40):
            with self.subTest(pattern=pattern):
                gw = Gateway(frm_car("00000100"))
                result, _ = run_worker(gw.port, str(pattern), worker=FAST, timeout=200)
                gw.close()
                self.assertIn(result.stdout[-1:], (b"D", b"K"))
                check_pattern_requests(self, [(e, r.hex()) for e, r in gw.requests], "D")
                sent = [r for _, r in self.outputs(gw)]
                for lamp in {r[:6] for r in sent}:
                    self.assertEqual([r for r in sent if r[:6] == lamp][-1], lamp + "00")

    def test_other_cars_keep_the_lamp_outputs(self):
        for name, respond in (("halogen", frm_car("00010000")), ("no levelling", frm_car("01000000")), ("no answer", frm_car()),
                              ("shutter refused", frm_car("00000100", refuse=(0x0D,)))):
            with self.subTest(car=name):
                gw = Gateway(respond)
                result, _ = run_worker(gw.port, "4", worker=FAST)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                sent = [r for _, r in self.outputs(gw)]
                self.assertIn("2f010b0364", sent)
                self.assertFalse([r for r in sent if r in ("2f01040364", "2f01050364")])

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_gives_the_bulbs_back(self):
        for wait in ("0.8", "1.6"):
            with self.subTest(wait=wait):
                gw = Gateway(frm_car("00000100"))
                script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} 4 & pid=$!; '
                          f'sleep {wait}; kill -TERM $pid; wait $pid')
                subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
                gw.close()
                sent = [r for _, r in self.outputs(gw)]
                self.assertIn("2f01040364", sent)
                for lamp in ("2f0104", "2f0105", "2f010d"):
                    self.assertEqual([r for r in sent if r[:6] == lamp][-1], lamp + "00")


class LedModuleTest(unittest.TestCase):
    """LED headlight modules as role fallbacks (plan Task 3; not car-tested)."""

    def test_led_car_without_fl_outputs_uses_flm02_high_beam(self):
        gw = Gateway(bdc_car(ff=(0x07, 0x08, 0x12, 0x13), flm=True))
        result, _ = run_worker(gw.port, "4", worker=UNGATED)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        led = [(e, r.hex()) for e, r in gw.requests if e in (0x43, 0x44) and r[:1] != b"\x22"]
        self.assertEqual(led[:6], [(0x43, "1003"), (0x43, "2ed6dc000f01"), (0x43, "2ed6dc000f00"),
                                   (0x44, "1003"), (0x44, "2ed6dc000f01"), (0x44, "2ed6dc000f00")])
        self.assertEqual(sorted(led[-2:]), [(0x43, "1001"), (0x44, "1001")])
        self.assertEqual(sum(1 for _, r in led if r == "2ed6dc000f01"), 16)   # 8 rounds x 2 sides
    
    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_mid_side_pattern_switches_led_outputs_off(self):
        # review 2026-12-12: Stop in a side pattern's on-time left an LED-module fallback output on
        for pattern, wait, types in (("9", "1.0", JOSH), ("9", "2.3", JOSH), ("5", "1.1", JOSH), ("9", "1.0", SLOW)):
            with self.subTest(pattern=pattern, wait=wait, types=types):
                gw = Gateway(bdc_car(ff=(0x07, 0x08, 0x12, 0x13, 0x0D, 0x0E), flm=True, types=types))
                script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} {pattern} & pid=$!; '
                          f'sleep {wait}; kill -TERM $pid; wait $pid')
                subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
                gw.close()
                led = [(e, r.hex()) for e, r in gw.requests if e in (0x41, 0x42, 0x43, 0x44)]
                self.assertTrue([r for _, r in led if r.startswith("2ed6dc00")], "no LED output used")
                state = {}
                for e, r in led:
                    if r.startswith("2ed6dc00"):
                        state[(e, r[8:10])] = r[10:]
                self.assertEqual({k: v for k, v in state.items() if v != "00"}, {})

    def high(self, gw):
        return [(e, r.hex()) for e, r in gw.requests if e in (0x43, 0x44) and r[:3] == bytes.fromhex("2ed6dc")]

    def test_bdc_led_headlights_flash_one_high_beam_at_a_time(self):
        # GitHub #20 (Josh, 750Li): the BDC accepts its per-side high beam outputs but nothing lights. His headlight
        # modules (0F2200 / 0F2210) have their own high beam function, one module per side.
        for led in (False, True):
            with self.subTest(led=led):
                gw = Gateway(bdc_car(led=led, flm=True))
                result, _ = run_worker(gw.port, "4", worker=UNGATED)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                once = [(0x43, "2ed6dc000f01"), (0x43, "2ed6dc000f00"), (0x44, "2ed6dc000f01"), (0x44, "2ed6dc000f00")]
                self.assertEqual(self.high(gw)[:32], once * 8)
                body = [r.hex() for e, r in gw.requests if e == 0x40]
                self.assertFalse([r for r in body if r in ("2f4501030701", "2f4501030801", "2f4501031201", "2f4501031301")])
                self.assertFalse([r for r in body if r.startswith("2ed5420005")])   # never both sides at once
                self.assertIn(b"Y\x01\x00", result.stdout)
                self.assertIn(b"Y\x02\x00", result.stdout)
                for ecu in (0x40, 0x43, 0x44):   # sessions are kept alive through a pattern that skips a module
                    self.assertIn((ecu, "3e00"), [(e, r.hex()) for e, r in gw.requests])

    def test_fault_prone_or_unknown_led_headlights_are_flashed_slowly(self):
        # Owner 2026-12-15: use them, with the 500 ms minimum other apps keep, instead of leaving them out.
        for types in (SLOW, ("0f26c8", "0f26d8"), None):
            for pattern in "479":   # Wig-wag, UK Covert X (double flashes), Custom (its own timeline)
                with self.subTest(types=types, pattern=pattern):
                    gw = Gateway(bdc_car(flm=True, types=types))
                    result, _ = run_worker(gw.port, pattern, worker=UNGATED, timeout=90)
                    gw.close()
                    self.assertEqual(result.stdout[-1:], b"D")
                    timed = [(t, e, r.hex()) for t, (e, r) in zip(gw.times, gw.requests)]
                    for ecu in (0x43, 0x44):
                        lamp = [(t, r[10:] != "00") for t, e, r in timed if e == ecu and r.startswith("2ed6dc000f")]
                        self.assertGreaterEqual(sum(on for _, on in lamp), 8)
                        for (t0, was), (t1, now) in zip(lamp, lamp[1:]):
                            if was or now:   # the clean-up's second "off" changes nothing
                                self.assertGreaterEqual(t1 - t0, 0.48)
                                self.assertLess(t1 - t0, 1.9 if was else 99)   # the module ends it itself at 2 s
                    self.assertFalse([r for _, _, r in timed if r.startswith(("2ed6dc0005", "2f45010307", "2f45010308"))
                                      and not r.endswith("00")])
                    # the other lamps keep a visible flash: waiting for a headlight must not bunch up their on and off
                    for lamp_id in ("0d", "0e"):
                        turns = [(t, r) for t, e, r in timed if e == 0x40 and r.startswith("2f450103" + lamp_id)]
                        for (t0, a), (t1, _) in zip(turns, turns[1:]):
                            if a.endswith("01"):
                                self.assertGreaterEqual(t1 - t0, 0.1)

    def sides(self, gw, on, off):
        """Each side's ons and offs, in order, with their times."""
        out = {0x43: [], 0x44: []}
        for t, (e, r) in zip(gw.times, gw.requests):
            if e in out and r.hex() in (on, off):
                out[e].append((t, r.hex() == on))
        return out

    def check_one_side_at_a_time(self, gw, on, off):
        sides = self.sides(gw, on, off)
        for ecu, turns in sides.items():
            self.assertGreaterEqual(sum(o for _, o in turns), 8, hex(ecu))
            for (t0, was), (t1, now) in zip(turns, turns[1:]):
                if was or now:
                    self.assertGreaterEqual(t1 - t0, 0.48)
                self.assertFalse(was and now)
            self.assertFalse(turns[-1][1])
        lit = set()
        for _, o, ecu in sorted((t, o, ecu) for ecu, turns in sides.items() for t, o in turns):
            (lit.add if o else lit.discard)(ecu)
            self.assertLessEqual(len(lit), 1)
        for ecu in (0x43, 0x44):
            mine = [r.hex() for e, r in gw.requests if e == ecu and r[:1] != b"\x22"]
            self.assertEqual((mine[0], mine[-1]), ("1003", "1001"))
        self.assertFalse([r for e, r in gw.requests if e == 0x40 and r.hex() in ("2f4501030701", "2f4501030801",
                                                                                "2f4501031201", "2f4501031301")])

    def test_older_led_headlights_flash_their_own_high_beam_channels(self):
        # The same number means another light on each type: 04 is high beam on an FLE / FLE02, dipped on an FLM01.
        for name, channels, on in (
                ("fle", (1, 2, 3, 4, 6, 18, 0), "0000" "0000" "3264" "3264" "0000" "0000" "0000"),
                ("fle02", (1, 2, 3, 4, 5, 7, 16, 0, 0, 0), "0000" * 3 + "3264" * 2 + "0000" * 5),
                ("flm01", (1, 2, 3, 4, 5, 6, 8, 18, 20, 17, 0, 0), "0000" * 4 + "3264" * 2 + "0000" * 6),
                # no high beam channel of its own: the dipped beam's (owner 2026-12-15: that rule is gone)
                ("shared", (1, 2, 6, 18, 0, 0, 0), "3264" * 2 + "0000" * 5)):
            with self.subTest(module=name):
                gw = Gateway(led_module_car(led_module(channels)))
                result, _ = run_worker(gw.port, "4", worker=UNGATED, timeout=60)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertEqual({r.hex() for e, r in gw.requests if r[:4] == bytes.fromhex("31013000")}, {"31013000" + on})
                self.check_one_side_at_a_time(gw, "31013000" + on, "31023000")

    def test_lhm2_headlight_flashes_whole_and_goes_back_to_what_it_showed(self):
        gw = Gateway(led_module_car(led_module("lhm2")))
        result, _ = run_worker(gw.port, "4", worker=UNGATED, timeout=60)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        off = "2e6060" + "fa800000000000" + "ff" * 7   # 250 is its full brightness; FF = its own coded current
        self.check_one_side_at_a_time(gw, "2e6060" + "fa" * 7 + "ff" * 7, off)

    def test_older_led_headlight_that_cannot_be_used_leaves_the_body_outputs(self):
        for name, module in (("refused", led_module((1, 2, 3, 4, 6, 18, 0), refuse=0x22)),
                             ("lhm2 refused", led_module("lhm2", refuse=0x33)),
                             ("unknown list", led_module((1, 2, 3, 4, 5))),
                             ("laser only", led_module((18, 18, 0, 0, 0, 0, 0)))):
            with self.subTest(module=name):
                gw = Gateway(led_module_car(module))
                result, _ = run_worker(gw.port, "4", worker=FAST)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertIn("2f4501030701", [r.hex() for e, r in gw.requests if e == 0x40])
                if "refused" not in name:
                    self.assertFalse([r for e, r in gw.requests if e in (0x43, 0x44) and r[:1] != b"\x22"])

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_stop_switches_older_led_headlights_off(self):
        for module, on, off in ((led_module((1, 2, 3, 4, 6, 18, 0)), "31013000", "31023000"),
                                (led_module("lhm2"), "2e6060" + "fa" * 7, "2e6060fa80")):
            for wait in ("1.0", "1.6"):
                with self.subTest(on=on, wait=wait):
                    gw = Gateway(led_module_car(module))
                    script = (f'"{UNGATED}" --host 127.0.0.1 --port {gw.port} 4 & pid=$!; '
                              f'sleep {wait}; kill -TERM $pid; wait $pid')
                    subprocess.run([shutil.which("sh"), "-c", script], capture_output=True, timeout=30)
                    gw.close()
                    used = {e for e, r in gw.requests if e in (0x43, 0x44) and r.hex().startswith(on)}
                    self.assertTrue(used)
                    for ecu in used:
                        mine = [r.hex() for e, r in gw.requests if e == ecu and r[:1] not in (b"\x22", b"\x3e")]
                        self.assertTrue(mine[-2].startswith(off), mine[-3:])
                        self.assertEqual(mine[-1], "1001")

    def test_refused_led_high_beam_falls_back_to_the_body_outputs(self):
        base = bdc_car(flm=True)
        gw = Gateway(lambda ecu, req: bytes.fromhex("7f2e31") if req[:3] == bytes.fromhex("2ed6dc") else base(ecu, req))
        result, _ = run_worker(gw.port, "4", worker=FAST)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        self.assertIn("2f4501030701", [r.hex() for e, r in gw.requests if e == 0x40])

    def test_fem_and_frm3_led_headlights(self):
        # F30 / F80 LED (0F1E28) read no bi-xenon flap; F10 LED (0F1B20) sits behind an FRM3.
        types = ("0f1e28", "0f1e38")
        fem, frm = car(), frm_car()

        def led_fem(ecu, req):
            if ecu in (0x43, 0x44):
                return flm02(ecu, req, types)
            reply = fem(ecu, req)
            if ecu == 0x40 and req == bytes.fromhex("224500"):
                reply = bytearray(reply)
                reply[3 + 0x12] = reply[3 + 0x13] = 0xFF
            return bytes(reply) if reply else reply
        led_frm = lambda ecu, req: flm02(ecu, req, ("0f1b20", "0f1b30")) if ecu in (0x43, 0x44) else frm(ecu, req)
        for name, respond in (("fem", led_fem), ("frm3", led_frm)):
            with self.subTest(car=name):
                gw = Gateway(respond)
                result, _ = run_worker(gw.port, "4", worker=FAST)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertEqual(self.high(gw)[:2], [(0x43, "2ed6dc000f01"), (0x43, "2ed6dc000f00")])
                self.assertFalse([r for _, r in gw.requests if r.hex() in ("2f010b0364", "2f010c0364")])

    def test_no_led_module_no_led_requests(self):
        for pattern in "456789":
            with self.subTest(pattern=pattern):
                gw = Gateway(car())
                run_worker(gw.port, pattern, worker=UNGATED)
                gw.close()
                self.assertFalse([e for e, _ in gw.requests if e in (0x41, 0x42, 0x43, 0x44)])



FRONT_IDS = {0x12, 0x13, 0x07, 0x08, 0x0D, 0x0E, 0x10, 0x11, 0x03, 0x04, 0x30, 0x31, 0x05, 0x06, 0x32, 0x33, 0x34, 0x35,
             0x09, 0x0A, 0x0B, 0x0C}
REAR_IDS = set(range(0x14, 0x24))
FRM_IDS = {0x0B, 0x0C, 0x1C, 0x1D, 0x13, 0x14, 0x17, 0x18, 0x11, 0x12, 0x00, 0x01, 0x02, 0x03, 0x06, 0x08, 0x07, 0x0F,
           0x10, 0x15, 0x16, 0x1A, 0x1B, 0x0E, 0x04, 0x05, 0x0D}


def check_pattern_requests(test, reqs, fam):
    """Every id sent is in the family's map, every on has its off, control is handed back."""
    import types
    for i, (e, r) in enumerate(reqs):
        if fam != "D" and e == 0x40 and r.startswith("2f450103"):
            test.assertIn(int(r[8:10], 16), FRONT_IDS | REAR_IDS, r)
        if fam == "A" and e == 0x72 and r.startswith("2e4501"):
            test.assertIn(int(r[6:8], 16), REAR_IDS, r)
        if fam == "D" and r.startswith("2f01"):
            test.assertIn(int(r[4:6], 16), FRM_IDS, r)
        on = (r.startswith("2f450103") and r.endswith("01")) or (r.startswith("2e4501") and r.endswith("01")) \
            or (r.startswith("2f01") and r.endswith("0364")) or (r.startswith("2ed6dc00") and r.endswith("01"))
        if on:
            test.assertIn((e, r[:-2] + "00"), reqs[i + 1:], r)
    if fam == "D" and [r for _, r in reqs if r.startswith("2f01") and r.endswith("0364")]:
        test.assertTrue([r for _, r in reqs if r.startswith("2f01") and len(r) == 8])
    if fam != "D" and [r for e, r in reqs if e == 0x40 and r.startswith("2f450103")]:
        test.assertIn((0x40, "2f450100"), reqs)


class NewPatternTest(unittest.TestCase):
    """Patterns 10-39 (plan Task 4) on build/mstrobe-fast (every wait / 20, the same requests)."""

    def setUp(self):
        import os
        os.environ["MSTROBE_SEED"] = "7"
        self.badge = BUILD / "MStrobe-badge"   # next to the worker, like gateway-ip.txt (Task 7: the installer writes it)
        if self.badge.exists():
            self.badge.unlink()

    def tearDown(self):
        import os
        os.environ.pop("MSTROBE_SEED", None)
        if self.badge.exists():
            self.badge.unlink()

    def test_every_new_pattern_every_family(self):
        cars = {"fem_rear2e": (car(rear="2e"), "A"), "bdc": (bdc_car(), "B"), "led": (bdc_car(led=True), "B"),
                "frm3": (frm_car(), "D")}
        for kind, (respond, fam) in cars.items():
            for pattern in range(10, 40):
                with self.subTest(car=kind, pattern=pattern):
                    gw = Gateway(respond)
                    result, _ = run_worker(gw.port, str(pattern), worker=FAST)
                    gw.close()
                    self.assertIn(result.stdout[-1:], (b"D", b"K"), result.stdout[-20:])
                    reqs = [(e, r.hex()) for e, r in gw.requests]
                    self.assertTrue([r for _, r in reqs if r.endswith("01") or r.endswith("0364")])   # something lit
                    check_pattern_requests(self, reqs, fam)

    def test_pattern_with_no_usable_lamp_ends_L(self):
        gw = Gateway(bdc_car(ff=tuple(range(36)), refuse="all"))
        result, took = run_worker(gw.port, "25", worker=FAST)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"L")
        self.assertLess(took, 2.0)

    def test_badge_file_variants(self):
        # id 37 plays the badge in Morse on high beams and brakes, repeated to 6 s: M2 = 7 parts x 2, M = 2 parts x 3
        for text, flashes in (("m2\n", 14), ("M2", 14), ("M 2", 14), ("TOOLONG7", 6), ("", 6)):
            with self.subTest(badge=text):
                (BUILD / "state").mkdir(exist_ok=True)
                self.badge.write_text(text)
                gw = Gateway(car(rear="2e"))   # family A side patterns switch the REM with 2E
                result, _ = run_worker(gw.port, "37", worker=FAST)
                gw.close()
                self.assertEqual(result.stdout[-1:], b"D")
                self.assertEqual(sum(1 for e, r in gw.requests if e == 0x40 and r.hex() == "2f4501031201"), flashes)

    def test_pattern_id_bounds(self):
        for pattern in ("40", "07", "4a", "-1", "100"):
            with self.subTest(pattern=pattern):
                gw = Gateway(car())
                result, _ = run_worker(gw.port, pattern, worker=FAST)
                gw.close()
                self.assertEqual(result.returncode, 2)
                self.assertEqual(gw.requests, [])

    def test_refused_optional_lamp_falls_back(self):
        gw = Gateway(bdc_car(refuse=(0x30,)))   # no angel eye left: NRC 31, then the left DRL
        result, _ = run_worker(gw.port, "30", worker=FAST)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        reqs = [r.hex() for e, r in gw.requests if e == 0x40]
        self.assertEqual(sum(1 for r in reqs if r == "2f4501033001"), 1)
        self.assertIn("2f4501030301", reqs)

    def test_tms_side_marker_fallback(self):
        gw = Gateway(bdc_car(refuse=(0x32, 0x33), tms=True))   # Task 3: side markers through the TMS
        result, _ = run_worker(gw.port, "25", worker=FAST)
        gw.close()
        self.assertEqual(result.stdout[-1:], b"D")
        tms = [(e, r.hex()) for e, r in gw.requests if e in (0x41, 0x42) and r[:1] != b"\x22"]
        self.assertTrue({(0x41, "2edf0b0601"), (0x42, "2edf0b0601")} & set(tms), tms)
        for e in {e for e, _ in tms}:
            mine = [r for m, r in tms if m == e]
            self.assertEqual((mine[0], mine[-1]), ("1003", "1001"))
            # every on has a later off; Stop's close switches every used output off once more (review 2026-12-12)
            for i, r in enumerate(mine):
                if r.endswith("01") and r.startswith("2edf0b"):
                    self.assertIn(r[:-2] + "00", mine[i + 1:])



class MostPatternTest(unittest.TestCase):
    """Every pattern with no OBD gateway, over the fake MOST (plan Task 5); build/mstrobe-most waits / 20."""

    def run_most(self, mode, pattern):
        import os
        import tempfile
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]   # closed: no gateway
        fd, name = tempfile.mkstemp(suffix=".log")
        os.close(fd)
        log = Path(name)
        env = dict(os.environ, ID6_FAKE_MOST=mode, ID6_FAKE_MOST_LOG=str(log), MSTROBE_SEED="7")
        started = time.monotonic()
        result = subprocess.run([str(BUILD / "mstrobe-most"), "--host", "127.0.0.1", "--port", str(port), str(pattern)],
                                capture_output=True, timeout=120, env=env)
        took = time.monotonic() - started
        lines = log.read_text().split() if log.exists() else []
        log.unlink(missing_ok=True)
        reqs = [(int(x[:2], 16), x[3:].lower()) for x in lines]
        return result, reqs, took

    def check(self, mode, fam, patterns):
        for pattern in patterns:
            with self.subTest(car=mode, pattern=pattern):
                result, reqs, _ = self.run_most(mode, pattern)
                self.assertEqual(result.stdout[:1], b"O", result.stderr[-600:])
                self.assertIn(result.stdout[-1:], (b"D", b"K"), (result.stdout[-20:], result.stderr[-600:]))
                check_pattern_requests(self, reqs, fam)

    def test_every_pattern_over_most(self):
        self.check("fem", "A", range(40))
        self.check("bdc", "B", range(40))

    def test_a_pattern_longer_than_the_safety_timer_still_finishes(self):
        """The 60 s SIGALRM that bounds a hung MOST send was restarted only by the gauge loops, so a long pattern
        (or a slow service reset) over MOST was killed mid-run. Here the timer is 2 s and the pattern takes over 4 s."""
        import os
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        started = time.monotonic()
        result = subprocess.run([str(BUILD / "mstrobe-most-watchdog"), "--host", "127.0.0.1", "--port", str(port), "12"],
                                capture_output=True, timeout=120, env=dict(os.environ, ID6_FAKE_MOST="fem", MSTROBE_SEED="7"))
        self.assertGreater(time.monotonic() - started, 2.5)
        self.assertEqual((result.returncode, result.stdout[-1:]), (0, b"D"), result.stderr[-400:])

    def test_frm3_and_led_over_most(self):
        self.check("frm3", "D", (4, 18, 24))
        self.check("led", "B", (4, 18, 24))

    def test_flm01_high_beam_over_most(self):
        result, reqs, _ = self.run_most("flm01", 4)
        self.assertEqual(result.stdout[-1:], b"D", result.stderr[-600:])
        on = "31013000" + "0000" * 4 + "3264" * 2 + "0000" * 6
        for ecu in (0x43, 0x44):
            self.assertEqual(sum(1 for r in reqs if r == (ecu, on)), 8, reqs[:30])

    def test_most_stall_mid_pattern_ends(self):
        result, reqs, took = self.run_most("fem_stall", 6)
        self.assertLess(took, 30)
        self.assertEqual(result.stdout[:1], b"O")
        self.assertIn(result.stdout[-1:], (b"N", b"G"), result.stdout[-20:])


if __name__ == "__main__":
    unittest.main()
