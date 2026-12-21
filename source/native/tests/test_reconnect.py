"""The gauge workers get their readings back by themselves after the car's gateway was gone for a while (owner 2026-12-21).

The fake gateway goes away while the worker reads: "gone" (connections closed, new ones refused) or "silent" (it accepts
but never answers). A worker that exits is started again after 2 s, as the plugins do. Checked: the time from the
gateway's return to the first new reading."""
import shutil
import socket
import struct
import subprocess
import threading
import time
import unittest
from pathlib import Path

BUILD = Path(__file__).resolve().parents[1] / "build"
SH = shutil.which("sh")
RESTART_S = 2.0   # kCollectorRetryMs / kWorkerRetryMs
DIDS = {0x4201: "63ca", 0x4205: "31e5", 0x5889: "104e", 0x4A49: "004e", 0x580F: "82", 0xDA12: "008e",
        0x56D7: "1169", 0x586F: "09c1", 0x4300: "0bf8"}
OBD = {0x01: "00070000", 0x05: "82", 0x0C: "0bb8", 0x0D: "32", 0x5C: "8c"}


def exact(conn, n):
    out = b""
    while len(out) < n:
        data = conn.recv(n - len(out))
        if not data:
            raise EOFError
        out += data
    return out


class Gateway:
    def __init__(self):
        self.state, self.conns, self.port = "up", [], 0
        self.listen()

    def listen(self):
        self.server = socket.socket()
        self.server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.server.bind(("127.0.0.1", self.port))
        self.server.listen(16)
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self.accept, args=(self.server,), daemon=True).start()

    def accept(self, server):
        while True:
            try:
                conn, _ = server.accept()
            except OSError:
                return
            self.conns.append(conn)
            threading.Thread(target=self.serve, args=(conn,), daemon=True).start()

    def serve(self, conn):
        try:
            while True:
                size, ctrl = struct.unpack(">IH", exact(conn, 6))
                body = exact(conn, size)
                if ctrl != 1 or self.state != "up":
                    continue
                uds = body[2:]
                data = OBD.get(uds[1]) if uds[0] == 1 else DIDS.get(int.from_bytes(uds[1:3], "big")) if uds[0] == 0x22 else None
                echo = uds[1:2] if uds[0] == 1 else uds[1:3]
                reply = bytes([uds[0] + 0x40]) + echo + bytes.fromhex(data) if data else bytes([0x7F, uds[0], 0x31])
                conn.sendall(struct.pack(">IH", len(reply) + 2, 1) + bytes([body[1], 0xF4]) + reply)
        except (OSError, EOFError):
            pass

    def set(self, state):
        if state == "gone":
            self.server.close()
            for conn in self.conns:
                conn.close()
            self.conns = []
        elif self.state == "gone":
            self.listen()
        self.state = state


def boost(data):
    """The moment of the newest boost value, None when the frame has none."""
    f = data.split()
    return int(f[4]) - int(f[6]) if int(f[3]) & 1 else None


def shift(data):
    sampled, rpm, _ = struct.unpack("<Qii", data)
    return sampled if rpm >= 0 else None


def temps(data):
    return struct.unpack_from("<Q", data)[0] or None   # the oil temperature's


class ReconnectTest(unittest.TestCase):
    def back_after(self, binary, port, newest, args, how, away):
        gateway = Gateway()
        rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        rx.bind(("127.0.0.1", port))
        rx.settimeout(0.05)
        command = [SH, "-c", '"$0" "$@"; exit $?', str(BUILD / binary), "--host", "127.0.0.1", "--port", str(gateway.port), *args]
        proc = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        restart_at = last = None

        def wait_for_new(seconds):
            nonlocal proc, restart_at, last
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                if proc.poll() is not None and restart_at is None:
                    restart_at = time.monotonic() + RESTART_S
                if restart_at and time.monotonic() >= restart_at:
                    proc, restart_at = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL), None
                try:
                    at = newest(rx.recv(2048))
                except socket.timeout:
                    continue
                if at is not None and at != last:
                    last = at
                    return True
            return False

        try:
            self.assertTrue(wait_for_new(12), "no first reading")
            end = time.monotonic() + 1.5
            while time.monotonic() < end:
                wait_for_new(0.1)
            gateway.set(how)
            end = time.monotonic() + away
            while time.monotonic() < end:
                wait_for_new(0.1)
            gateway.set("up")
            start = time.monotonic()
            self.assertTrue(wait_for_new(20), "never came back")
            return time.monotonic() - start
        finally:
            proc.kill()
            proc.wait()
            subprocess.run(["taskkill", "/F", "/IM", binary + ".exe"], capture_output=True) if shutil.which("taskkill") else \
                subprocess.run(["pkill", "-f", str(BUILD / binary)], capture_output=True)
            gateway.set("gone")
            rx.close()

    def check(self, binary, port, newest, args, short_limit):
        for how, away, limit in (("gone", 2, short_limit), ("silent", 2, short_limit), ("gone", 8, 7)):
            with self.subTest(how=how, away=away):
                took = self.back_after(binary, port, newest, args, how, away)
                print("%s %s for %d s: new readings %.1f s after it is back" % (binary, how, away, took), flush=True)
                self.assertLess(took, limit)

    def test_mboost(self):
        self.check("mboost-collector", 42998, boost, ["--udp-port", "42998", "--session"], 3)

    def test_mshift(self):
        self.check("mshift-worker", 42997, shift, ["--udp-port", "42997"], 2)

    def test_mtemps(self):
        self.check("mtemp", 42868, temps, [], 5)


if __name__ == "__main__":
    unittest.main()
