"""MTemps' worker (src/warm_worker.c) against a loopback HSFZ gateway and the fake MOST tunnel; no car needed.

GitHub issue 26 (G30 530d, 2026-12-12): a diesel DDE refuses OBD oil temperature (01 5C), so on a diesel the worker
reads the DDE's own DID (engine_family.h): 22 4517 on DDE7/DDE8, 22 4A07 on DDE9. Petrol cars keep 01 5C."""
import os
import socket
import struct
import subprocess
import threading
import unittest
from pathlib import Path

BUILD = Path(__file__).resolve().parents[1] / "build"
WARM_PORT = 42868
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
                    frames.append(struct.unpack("<3Q3di", rx.recv(256)[:52]))
            except socket.timeout:
                pass
        self.assertTrue(frames, proc.stderr[-2000:])
        return frames[-1], proc

    def hsfz(self, dids, obd_ok):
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
                        elif uds[0] == 0x22 and ecu == 0x18 and uds[1:3] == b"\xda\x12":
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

    def test_petrol_keeps_obd_oil(self):
        last, asked = self.hsfz({}, True)
        self.assertIn("015c", asked)
        self.assertAlmostEqual(last[3], 100)   # oil
        self.assertAlmostEqual(last[4], 90)    # coolant

    def test_dde8_oil_from_its_own_did(self):
        last, asked = self.hsfz(DDE8, False)
        self.assertNotIn("015c", asked)
        self.assertIn("224517", asked)
        self.assertAlmostEqual(last[3], 100)
        self.assertAlmostEqual(last[5], 94)    # gearbox DA12 0x8E - 48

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


if __name__ == "__main__":
    unittest.main()
