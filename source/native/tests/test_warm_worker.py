"""MTemps' worker (src/warm_worker.c) against a loopback HSFZ gateway and the fake MOST tunnel; no car needed.

GitHub issue 26 (G30 530d, 2026-12-12): a diesel DDE refuses OBD oil temperature (01 5C), so on a diesel the worker
reads the DDE's own DID (engine_family.h): 22 4517 on DDE7/DDE8, 22 4A07 on DDE9. Petrol cars keep 01 5C."""
import os
import socket
import struct
import subprocess
import threading
import time
import unittest
import unittest.mock
from pathlib import Path

BUILD = Path(__file__).resolve().parents[1] / "build"
WARM_PORT = 42943
DDE8 = {0x4CF0: "8000", 0x4841: "3333", 0x4517: "4e20"}            # 1000 hPa, 2000 hPa, oil 100 C
DDE9 = {0x42AF: "03e8", 0x4210: "07d0", 0x4A07: "0e93"}            # the same, DDE9 (oil 99.96 C)
OBD = {0x05: "82", 0x5C: "8c"}                                     # coolant 90 C, petrol oil 100 C


def frame(ctrl, body):
    return struct.pack(">IH", len(body), ctrl) + body


def exact(conn, n):
    out = b""
    while len(out) < n:
        data = conn.recv(n - len(out))
        if not data:
            raise EOFError
        out += data
    return out


def closed_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class WarmWorkerTest(unittest.TestCase):
    def receive(self, args, env=None, cycles=3):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as rx:
            rx.bind(("127.0.0.1", WARM_PORT))
            rx.settimeout(15)
            proc = subprocess.run(args + ["--cycles", str(cycles)], capture_output=True, text=True, timeout=120, env=env)
            frames = []
            rx.settimeout(0.5)
            try:
                while True:
                    frames.append(struct.unpack("<3Q3d3i4x", rx.recv(256)))
            except socket.timeout:
                pass
        self.assertTrue(frames, proc.stderr[-2000:])
        self.frames = frames
        return frames[-1], proc

    def hsfz(self, dids, obd_ok, gearbox=True):
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        server.settimeout(5)
        asked = []

        def gateway():
            try:
                conn, _ = server.accept()
                with conn:
                    conn.settimeout(4)
                    while True:
                        head = conn.recv(1)
                        if not head:
                            return
                        length, _ = struct.unpack(">IH", head + exact(conn, 5))
                        req = exact(conn, length)
                        ecu, uds = req[1], req[2:]
                        asked.append(uds.hex())
                        conn.sendall(frame(2, req))
                        if uds[0] == 0x01 and obd_ok and uds[1] in OBD:
                            reply = bytes([0x41, uds[1]]) + bytes.fromhex(OBD[uds[1]])
                        elif uds[0] == 0x22 and ecu == 0x12 and int.from_bytes(uds[1:3], "big") in dids:
                            reply = bytes([0x62]) + uds[1:3] + bytes.fromhex(dids[int.from_bytes(uds[1:3], "big")])
                        elif gearbox and uds[0] == 0x22 and ecu == 0x18 and uds[1:3] == b"\xda\x12":
                            reply = bytes.fromhex("62da12008e")
                        else:
                            reply = bytes([0x7F, uds[0], 0x31])
                        conn.sendall(frame(1, bytes([ecu, 0xF4]) + reply))
            except (OSError, EOFError):
                pass

        t = threading.Thread(target=gateway, daemon=True)
        t.start()
        try:
            last, _ = self.receive([str(BUILD / "mtemp"), "--host", "127.0.0.1", "--port", str(server.getsockname()[1])])
        finally:
            server.close()
        return last, asked

    def third_dial(self, gearbox_silent, differential, cycles, refuses=False, dids={}, extra=()):
        """A petrol car over HSFZ. gearbox_silent: how many gearbox reads get no answer at all (a missing unit);
        differential: the data of 22 DC47 at 0x0F, None = no such unit. Returns the last frame and what was asked."""
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.bind(("127.0.0.1", 0))
        server.listen(4)
        asked = []

        def serve(conn):
            with conn:
                while True:
                    length, _ = struct.unpack(">IH", exact(conn, 6))
                    req = exact(conn, length)
                    ecu, uds = req[1], req[2:]
                    asked.append((ecu, uds.hex()))
                    conn.sendall(frame(2, req))
                    if ecu == 0x18 and sum(1 for e, _ in asked if e == 0x18) <= gearbox_silent:
                        continue
                    if ecu == 0x0F and differential is None:
                        continue
                    if ecu == 0x12 and uds[0] == 0x01 and uds[1] in OBD:
                        reply = bytes([0x41, uds[1]]) + bytes.fromhex(OBD[uds[1]])
                    elif ecu == 0x12 and uds[0] == 0x22 and int.from_bytes(uds[1:3], "big") in dids:
                        reply = bytes([0x62]) + uds[1:3] + bytes.fromhex(dids[int.from_bytes(uds[1:3], "big")])
                    elif ecu == 0x18 and uds == b"\x22\xda\x12" and not refuses:
                        reply = bytes.fromhex("62da12008e")
                    elif ecu == 0x0F and uds == b"\x22\xdc\x47":
                        reply = bytes.fromhex("62dc47" + differential)
                    else:
                        reply = bytes([0x7F, uds[0], 0x31])
                    conn.sendall(frame(1, bytes([ecu, 0xF4]) + reply))

        def gateway():   # the worker drops the connection after a read with no answer, and comes back
            while True:
                try:
                    conn, _ = server.accept()
                except OSError:
                    return
                try:
                    serve(conn)
                except (OSError, EOFError):
                    pass

        threading.Thread(target=gateway, daemon=True).start()
        try:
            last, _ = self.receive([str(BUILD / "mtemp"), "--host", "127.0.0.1", "--port",
                                    str(server.getsockname()[1])] + list(extra), cycles=cycles)
        finally:
            server.close()
        self.assertAlmostEqual(last[3], 100)   # oil and coolant carry on whatever the third dial does
        self.assertAlmostEqual(last[4], 90)
        return last, asked

    def test_first_values_are_sent_as_they_are_read(self):
        """2026-12-21: the dials came up only after all three first reads; the slow gearbox held the engine's back."""
        seen = []
        receive = self.receive

        def keep(*args, **kwargs):
            last, proc = receive(*args, **kwargs)
            seen.extend(self.frames)
            return last, proc
        self.receive = keep
        self.third_dial(0, "0055", 1)
        self.assertEqual([tuple(bool(s) for s in f[:3]) for f in seen],
                         [(True, False, False), (True, True, False), (True, True, True)])

    def test_manual_m_car_shows_the_differential(self):
        """GitHub issue 52: no gearbox unit on a manual; the M differential (0x0F) has an oil temperature, 22 DC47."""
        last, asked = self.third_dial(99, "0055", 10)
        self.assertEqual((last[5], last[7]), (85, 1))
        after = [e for e, _ in asked[[e for e, _ in asked].index(0x0F):]]
        self.assertNotIn(0x18, after)          # found: the missing gearbox is left alone
        self.assertGreater(last[2], 0)

    def test_refused_gearbox_reads_show_the_differential_at_once(self):
        last, asked = self.third_dial(0, "0055", 4, refuses=True)
        self.assertEqual((last[5], last[7]), (85, 1))

    def test_differential_below_zero(self):
        self.assertEqual(self.third_dial(99, "fff6", 8)[0][5], -10)

    def test_automatic_never_asks_the_differential(self):
        last, asked = self.third_dial(0, "0055", 6)
        self.assertEqual((last[5], last[7]), (94, 0))
        self.assertNotIn(0x0F, [e for e, _ in asked])

    def test_gearbox_slow_to_answer_stays_the_gearbox(self):
        last, asked = self.third_dial(2, "0055", 8)
        self.assertEqual((last[5], last[7]), (94, 0))
        self.assertNotIn(0x0F, [e for e, _ in asked])

    def test_manual_without_m_differential_is_asked_rarely(self):
        last, asked = self.third_dial(99, None, 14)
        self.assertEqual((last[2], last[7]), (0, 0))
        self.assertEqual([e for e, _ in asked if e != 0x12], [0x18, 0x18, 0x18, 0x0F])   # then a 30 s pause

    def test_differential_chosen_in_options_on_an_automatic(self):
        """Issue 52, M2 DKG: the owner picks the differential in MTemps' OPTIONS; the gearbox answers but is not asked."""
        last, asked = self.third_dial(0, "0055", 6, extra=["--third", "differential"])
        self.assertEqual((last[5], last[7]), (85, 1))
        self.assertNotIn(0x18, [e for e, _ in asked])

    def test_differential_chosen_but_not_answering_shows_differential_unavailable(self):
        last, asked = self.third_dial(0, None, 6, extra=["--third", "differential"])
        self.assertEqual((last[2], last[7]), (0, 1))
        self.assertNotIn(0x18, [e for e, _ in asked])

    def test_differential_chosen_says_so_before_the_car_answers(self):
        """Emulator v4: no car, so no engine family; the page must still name the third dial DIFFERENTIAL."""
        last, proc = self.receive([str(BUILD / "mtemp"), "--host", "127.0.0.1", "--port", str(closed_port()),
                                   "--third", "differential"], cycles=2)
        self.assertEqual((last[2], last[7]), (0, 1), proc.stderr[-2000:])

    def test_gearbox_chosen_is_the_automatic_choice(self):
        last, asked = self.third_dial(0, "0055", 6, extra=["--third", "gearbox"])
        self.assertEqual((last[5], last[7]), (94, 0))

    def test_asks_the_car_every_three_seconds(self):
        """Owner 2026-12-17 (a B48 logged CDB404): three reads every 3 s, not every second, once the dials have values."""
        last, asked = self.third_dial(0, "0055", 8)
        self.assertEqual([u for _, u in asked].count("0105"), 3)     # at 0, 3 and 6 s
        self.assertEqual((last[5], last[7]), (94, 0))

    def test_mboost_answers_the_alive_check_between_slow_reads(self):
        """Issue 87: with only slow gauges (gearbox, every 2 s) MBoost answered at its next read, up to 2 s late."""
        def run(port):
            with subprocess.Popen([str(BUILD / "mboost-collector"), "--host", "127.0.0.1", "--port", str(port),
                                   "--signals", "16"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as p:
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()
        self.alive_answer(run)

    def test_alive_check_is_answered_between_reads(self):
        self.alive_answer(lambda port: self.receive([str(BUILD / "mtemp"), "--host", "127.0.0.1", "--port", str(port)], cycles=5))

    def alive_answer(self, run):
        """Issue 87 / BM3 drops on v2.0.1: with reads every 3 s the held link went quiet. When another tester connects,
        the gateway asks every connection whether it is alive (0x12); an answer seconds late loses a connection."""
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        server.settimeout(5)
        answered = []

        def gateway():
            import time
            try:
                conn, _ = server.accept()
                with conn:
                    conn.settimeout(6)
                    asked_at = None
                    while True:
                        head = conn.recv(1)
                        if not head:
                            return
                        length, ctrl = struct.unpack(">IH", head + exact(conn, 5))
                        req = exact(conn, length)
                        if ctrl == 0x13:
                            answered.append(time.monotonic() - asked_at)
                            continue
                        ecu, uds = req[1], req[2:]
                        conn.sendall(frame(2, req))
                        if uds[0] == 0x01 and uds[1] in OBD:
                            reply = bytes([0x41, uds[1]]) + bytes.fromhex(OBD[uds[1]])
                        elif ecu == 0x18 and uds[1:3] == b"\xda\x12":
                            reply = bytes.fromhex("62da12008e")
                        else:
                            reply = bytes([0x7F, uds[0], 0x31])
                        conn.sendall(frame(1, bytes([ecu, 0xF4]) + reply))
                        if ecu == 0x18 and asked_at is None:   # the round is done and the dials are full: next read in 3 s
                            time.sleep(0.3)
                            asked_at = time.monotonic()
                            conn.sendall(frame(0x12, b""))
            except (OSError, EOFError):
                pass

        t = threading.Thread(target=gateway, daemon=True)
        t.start()
        try:
            run(server.getsockname()[1])
        finally:
            server.close()
        t.join(2)
        self.assertTrue(answered, "the alive check was never answered")
        self.assertLess(answered[0], 0.5)

    def test_petrol_keeps_obd_oil(self):
        last, asked = self.hsfz({}, True)
        self.assertIn("015c", asked)
        self.assertAlmostEqual(last[3], 100)   # oil
        self.assertAlmostEqual(last[4], 90)    # coolant

    def test_oil_zero_with_the_engine_off_and_warm_is_no_value(self):   # 2026-12-24: 81 C, engine off, then 0 C
        for rpm, coolant, shown in (("0000", "78", False), ("0000", "29", True), ("0bb8", "4b", True)):
            with self.subTest(rpm=rpm, coolant=coolant), \
                    unittest.mock.patch.dict(OBD, {0x0C: rpm, 0x05: coolant, 0x5C: "28"}):
                last, _ = self.hsfz({}, True)
                self.assertEqual(last[0] != 0, shown)    # when the oil was read; 0: never
                self.assertNotEqual(last[1], 0)          # the coolant is there

    def test_says_whether_the_engine_runs(self):          # issue 99: a parked car's engine computer answers too
        for rpm, running in (("0bb8", 1), ("0000", 0)):
            with self.subTest(rpm=rpm), unittest.mock.patch.dict(OBD, {0x0C: rpm}):
                last, _ = self.hsfz({}, True)
                self.assertEqual(last[8], running)
        with unittest.mock.patch.dict(OBD):               # refused: it can't be told, so the readings go on as before
            OBD.pop(0x0C, None)
            last, _ = self.hsfz({}, True)
            self.assertEqual(last[8], 1)

    def test_dde8_oil_from_its_own_did(self):
        last, asked = self.hsfz(DDE8, False)
        self.assertNotIn("015c", asked)
        self.assertIn("224517", asked)
        self.assertAlmostEqual(last[3], 100)
        self.assertAlmostEqual(last[5], 94)    # gearbox DA12 0x8E - 48

    def test_dde8_shows_the_oil_temperature_the_cluster_shows(self):
        """125d, 2026-12-21: the cluster's hidden menu said 100 C while 4517 said 87. 428E is what the DDE sends the cluster."""
        last, asked = self.hsfz({**DDE8, 0x428E: "9039", 0x4517: "490c"}, False)
        self.assertAlmostEqual(last[3], 100, places=1)
        self.assertNotIn("224517", asked)

    def test_dde8_that_never_fills_in_the_cluster_value_shows_4517(self):
        last, _ = self.hsfz({**DDE8, 0x428E: "481d", 0x4517: "490c"}, False)   # 0.0 C
        self.assertAlmostEqual(last[3], 87)

    def test_dde8_that_never_fills_in_4517_shows_the_other_oil_reading(self):
        """GitHub issue 68 (B47D20B): 22 4517 answers exactly 0.0 C for ever; 22 4B60 is the plain oil temperature."""
        last, _ = self.hsfz({**DDE8, 0x4517: "2710", 0x4B60: "4c2c"}, False)
        self.assertAlmostEqual(last[3], 95)

    def test_dde8_gearbox_from_the_engine_computer_when_the_gearbox_refuses(self):
        """GitHub issue 68: the DDE has its own copy of the gearbox oil temperature, 22 4F7B (one byte, raw - 40)."""
        last, asked = self.hsfz({**DDE8, 0x4F7B: "78"}, False, gearbox=False)
        self.assertEqual((last[5], last[7]), (80, 0))
        self.assertNotIn("22dc47", asked)      # no diesel has the M differential

    def test_dde8_gearbox_from_the_engine_computer_when_the_gearbox_is_silent(self):
        last, asked = self.third_dial(99, "0055", 10, dids={**DDE8, 0x4F7B: "78"})
        self.assertEqual((last[5], last[7]), (80, 0))
        self.assertEqual([e for e, _ in asked if e != 0x12], [0x18, 0x18])

    def test_dde8_gearbox_copy_that_is_not_filled_in_is_not_shown(self):
        for raw in ("00", "28", "ff"):         # -40, 0 and 215 C
            last, _ = self.hsfz({**DDE8, 0x4F7B: raw}, False, gearbox=False)
            self.assertEqual(last[2], 0, raw)

    def test_dde9_oil_from_its_own_did(self):
        last, asked = self.hsfz(DDE9, False)
        self.assertIn("224a07", asked)
        self.assertAlmostEqual(last[3], 99.96, places=2)

    def test_dde8_over_most(self):
        env = dict(os.environ, ID6_FAKE_MOST="dde8")
        (BUILD / "state").mkdir(parents=True, exist_ok=True)
        last, proc = self.receive([str(BUILD / "mtemp-most"), "--host", "127.0.0.1", "--port", str(closed_port())],
                                  env=env, cycles=10)
        self.assertAlmostEqual(last[3], 100, msg=proc.stderr[-2000:])
        self.assertEqual(last[6], 1)           # via MOST
        self.assertIn("FAKE-COUNT 015C 0", proc.stderr)

    def test_slot_only_diesel_over_most_and_its_answers_are_logged(self):
        """GitHub issue 18: oil through the F303 slot, and the pull's MOST-events.txt shows what the car answered."""
        env = dict(os.environ, ID6_FAKE_MOST="dde-slot")
        state = BUILD / "state"
        state.mkdir(parents=True, exist_ok=True)
        (state / "MOST-events.txt").unlink(missing_ok=True)
        last, proc = self.receive([str(BUILD / "mtemp-most"), "--host", "127.0.0.1", "--port", str(closed_port())],
                                  env=env, cycles=10)
        self.assertAlmostEqual(last[3], 100, msg=proc.stderr[-2000:])
        events = (state / "MOST-events.txt").read_text()
        self.assertIn("engine: diesel DDE7/DDE8", events)
        self.assertIn("12 < 22 4C F0: refused 31", events)
        self.assertIn("12 < 22 45 17 through F303: 4E 20", events)
        self.assertEqual(events.count("12 < 22 45 17: refused 31"), 1)   # each answer once, not every cycle


    def test_a_busy_link_over_most_is_tried_again_at_the_next_read(self):
        """Issue 87: MCodes' forced flap takes the link for a few seconds every 15 s. That is not a silent car, so
        the reading is asked again 3 s later instead of pausing 8 s (gearbox 30 s), and the log gives the reason."""
        env = dict(os.environ, ID6_FAKE_MOST="dde8")
        state = BUILD / "state"
        state.mkdir(parents=True, exist_ok=True)
        (state / "MOST-events.txt").unlink(missing_ok=True)
        lease = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

        def flap_job():   # the link is free for the first reads over MOST, then held for 4 s
            events = state / "MOST-events.txt"
            for _ in range(600):
                if events.exists() and "transport: MOST" in events.read_text():
                    break
                time.sleep(0.05)
            time.sleep(0.5)
            while True:   # like a one-shot job: wait for the reader to let go
                try:
                    lease.bind(("127.0.0.1", 42861))
                    break
                except OSError:
                    time.sleep(0.02)
            time.sleep(4)
            lease.close()
        threading.Thread(target=flap_job, daemon=True).start()
        last, proc = self.receive([str(BUILD / "mtemp-most"), "--host", "127.0.0.1", "--port", str(closed_port())],
                                  env=env, cycles=16)
        fresh = [f[0] for f in self.frames if f[0]]                    # when oil was last read, ms
        self.assertLess(max(b - a for a, b in zip(fresh, fresh[1:])), 9000, msg=proc.stderr[-2000:])
        self.assertIn("link busy", (state / "MOST-events.txt").read_text())


if __name__ == "__main__":
    unittest.main()
