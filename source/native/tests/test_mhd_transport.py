"""Regression test for the exchange() request-length bug: read_mhd_byte()'s
0x23 ReadMemoryByAddress request is 8 bytes, but exchange() used to reject
anything over 4 (an 8-byte request header, 4 bytes left for the UDS payload)
and return -1 before ever sending it - MHDLive's own state readback
(Current Map / Exhaust / Max Cooling on its status page) was silently always
"unknown", even though the switch commands (3-byte 0x2F requests, under the
old 4-byte cap too) worked fine. Exercises the real compiled mhdlive-worker binary
against a fake loopback gateway standing in for the car - no car needed.

Run as part of `make test` in native/. The simulator executes host binaries;
QNX linking and the actual head-unit UI require separate checks.
"""
import socket
import struct
import subprocess
import threading
import unittest
from pathlib import Path

BIN = str(Path(__file__).resolve().parents[1] / "build/mhdlive-worker")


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


ADDRESS_REPLY = {0x4004ED48: "map_byte", 0x4004EDB6: "exhaust_byte", 0x4004ED92: "cooling_byte"}


class MhdTransportTest(unittest.TestCase):
    def run_status(self, map_byte=2, exhaust_byte=1, cooling_byte=0, obd=None):
        """map_byte/exhaust_byte/cooling_byte are the DME's raw reply bytes
        for the three 0x23 ReadMemoryByAddress reads print_state() makes
        (map slot 0-3, exhaust mode 0-2, cooling 0-1). The gateway answers
        each request by its own address bytes rather than assuming a fixed
        order or count, since read_mhd_byte() retries once on an
        out-of-range reply before giving up on that one field."""
        replies = {"map_byte": map_byte, "exhaust_byte": exhaust_byte, "cooling_byte": cooling_byte}
        # V2 readings (2026-12-11): OBD 01 <pid> -> its data bytes; a PID not listed gets a negative reply.
        obd = {0x42: b"\x37\x78", 0x05: bytes([88 + 40]), 0x5C: bytes([92 + 40])} if obd is None else obd
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        server.settimeout(4)
        requests = []
        errors = []

        def gateway():
            try:
                conn, _ = server.accept()
                with conn:
                    conn.settimeout(3)
                    while True:
                        try:
                            header = exact(conn, 6)
                        except EOFError:
                            break
                        length, ctrl = struct.unpack(">IH", header)
                        self.assertEqual(ctrl, 1)
                        req = exact(conn, length)
                        requests.append(req)
                        if req[2] == 0x01:   # OBD mode 01 (the readings): 41 <pid> <data>, or 7F 01 12
                            data = obd.get(req[3])
                            body = bytes([0x41, req[3]]) + data if data else b"\x7f\x01\x12"
                            conn.sendall(frame(1, bytes([0x12, 0xF4]) + body))
                            continue
                        # 0xF4 tester, target 0x12 (DME), 0x23 ReadMemoryByAddress,
                        # 0x24 format, 4-byte address, 2-byte size - 8 UDS bytes,
                        # the exact length exchange() used to reject outright.
                        self.assertEqual(req[0], 0xF4)
                        self.assertEqual(req[1], 0x12)
                        self.assertEqual(req[2], 0x23)
                        self.assertEqual(len(req), 2 + 8)
                        address = int.from_bytes(req[4:8], "big")
                        field = ADDRESS_REPLY[address]
                        conn.sendall(frame(1, bytes([0x12, 0xF4, 0x63, replies[field]])))
            except Exception as exc:
                errors.append(exc)

        t = threading.Thread(target=gateway, daemon=True)
        t.start()
        try:
            result = subprocess.run(
                [BIN, "--host", "127.0.0.1", "--port", str(server.getsockname()[1]), "--status"],
                capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            server.close()
            t.join(2)
            self.assertFalse(t.is_alive())
            if errors:
                raise errors[0]
            return result.stdout, requests
        finally:
            server.close()

    def test_state_reads_actually_reach_the_dme(self):
        # Before the fix: exchange() returned -1 for the 8-byte request
        # without ever calling transfer() to send it, so `requests` would
        # stay empty and the DME would never even see these reads.
        _, requests = self.run_status()
        self.assertEqual(len([r for r in requests if r[2] == 0x23]), 3)
        for req in (r for r in requests if r[2] == 0x23):
            self.assertEqual(len(req), 10)  # 2-byte HSFZ addressing + 8-byte UDS

    def test_readback_values_reach_the_status_line(self):
        # map_byte=2 -> slot 3 (1-based), exhaust_byte=1 -> Force Open (2),
        # cooling_byte=0 -> off (1). Before the fix this was always "STATE 0 0 0"
        # regardless of what the DME held, since read_mhd_byte() always got -1.
        stdout, _ = self.run_status(map_byte=2, exhaust_byte=1, cooling_byte=0)
        self.assertEqual(stdout.splitlines()[0], "STATE 3 2 1")

    def test_a_read_back_known_to_be_stale_does_not_replace_the_saved_exhaust_choice(self):
        # GitHub issue 28 (G30): the flap switches but the read-back address keeps "force open". The page marks that
        # read as not believed (MHDLive-untrusted, bit 2); the status read still saved it over the driver's choice,
        # so every iDrive restart came back as Forced open.
        state = Path(BIN).parent / "state"
        state.mkdir(exist_ok=True)
        files = {name: state / name for name in ("MHDLive-exhaust", "MHDLive-untrusted")}
        before = {name: f.read_bytes() if f.exists() else None for name, f in files.items()}
        try:
            files["MHDLive-exhaust"].write_text("3\n")      # the driver chose Force closed
            files["MHDLive-untrusted"].write_text("2\n")
            self.run_status(exhaust_byte=1)                  # the car still reads back Force open
            self.assertEqual(files["MHDLive-exhaust"].read_text(), "3\n")
            files["MHDLive-untrusted"].write_text("5\n")    # map and cooling not believed: the exhaust read still is
            self.run_status(exhaust_byte=1)
            self.assertEqual(files["MHDLive-exhaust"].read_text(), "2\n")
        finally:
            for name, f in files.items():
                f.unlink(missing_ok=True) if before[name] is None else f.write_bytes(before[name])

    def test_out_of_range_reply_is_reported_unknown_not_guessed(self):
        # read_mhd_byte()'s own limit check (reply[1]<=limit) should still
        # reject a value outside the field's real range after the fix, not
        # just the length cap that used to block every read outright.
        stdout, _ = self.run_status(map_byte=9, exhaust_byte=1, cooling_byte=0)
        self.assertEqual(stdout.splitlines()[0], "STATE 0 2 1")

    def test_status_also_reads_battery_coolant_and_oil(self):
        # V2 look: 12 V (01 42, millivolts), coolant (01 05) and oil (01 5C), A - 40 degrees C.
        stdout, requests = self.run_status()
        self.assertEqual(stdout.splitlines()[1], "LIVE 14200 88 92")
        self.assertEqual(sorted(r[3] for r in requests if r[2] == 0x01), [0x05, 0x42, 0x5C])
        self.assertTrue(all(len(r) == 4 for r in requests if r[2] == 0x01))   # read-only: just 01 <pid>

    def test_oil_zero_with_the_engine_off_and_warm_is_unknown(self):   # 2026-12-24
        for rpm, coolant, want in ((b"\0\0", 122, "82 -999"), (b"\0\0", 41, "1 0"), (b"\x0b\xb8", 122, "82 0")):
            stdout, _ = self.run_status(obd={0x42: b"\x30\xd4", 0x0C: rpm, 0x05: bytes([coolant]), 0x5C: b"\x28"})
            self.assertEqual(stdout.splitlines()[1], "LIVE 12500 " + want)

    def test_unanswered_readings_are_unknown(self):
        stdout, _ = self.run_status(obd={0x42: b"\x30\xd4"})
        self.assertEqual(stdout.splitlines()[1], "LIVE 12500 -999 -999")


if __name__ == "__main__":
    unittest.main()
