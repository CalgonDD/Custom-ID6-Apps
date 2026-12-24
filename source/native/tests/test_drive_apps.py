"""Verify the two new workers on a simulated HSFZ gateway."""
import os
import shutil
from pathlib import Path
import socket
import struct
import subprocess
import threading
import unittest

from test_transport import exact, frame

BUILD = Path(__file__).resolve().parents[1] / "build"


def worker_cmd(path, *args):
    """The worker's command line. The MShift worker refuses to run without a live parent (getppid() > 1: it stops
    when its app dies). Started straight from a native Windows Python, MSYS2's getppid() reports 1, so the worker
    exited with code 2 here (the 2 "known" PC failures until 2026-12-07). On Windows an MSYS shell stays in
    between as the parent ("; exit $?" keeps it from exec'ing the worker); elsewhere the worker runs directly."""
    cmd = [str(path), *map(str, args)]
    if os.name == "nt":
        sh = shutil.which("sh")
        if sh:
            return [sh, "-c", '"$0" "$@"; exit $?', *cmd]
    return cmd

# Every mhdlive-worker action ends with print_state()'s three eight-byte
# readback (map slot, exhaust mode, Max Cooling) before the worker's normal
# result line, so each transaction list below must answer those too, and
# each expected result must be prefixed with the "STATE ..." line it prints.
# Reply bytes are arbitrary valid values (map 2, exhaust OEM, cooling off) -
# print_state()'s own result doesn't gate the action's "Confirmed"/refusal
# text, which depends only on the action's own exchange(), not this one.
STATE_READS = [
    ("23244004ed480001", ["6301"]),
    ("23244004edb60001", ["6300"]),
    ("23244004ed920001", ["6300"]),
]
STATE_LINE = "STATE 2 1 1\n"


class DriveAppsTest(unittest.TestCase):
    def run_worker(self, worker, args, transactions):
        errors = []
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            listener.settimeout(3)

            def gateway():
                conn = None
                try:
                    conn, _ = listener.accept()
                    try:
                        conn.settimeout(3)
                        for request, responses in transactions:
                            while True:
                                try:
                                    size, control = struct.unpack(">IH", exact(conn, 6))
                                    break
                                except EOFError:
                                    conn.close()
                                    conn, _ = listener.accept()
                                    conn.settimeout(3)
                            self.assertEqual(control, 1)
                            self.assertEqual(exact(conn, size), bytes.fromhex("f412"+request))
                            for response in responses:
                                conn.sendall(frame(1, bytes.fromhex("12f4"+response)))
                        self.assertEqual(conn.recv(1), b"", "Unexpected repeat or extra command")
                    finally:
                        conn.close()
                except Exception as error:
                    errors.append(error)

            thread = threading.Thread(target=gateway)
            thread.start()
            result = subprocess.run(
                worker_cmd(BUILD/worker, "--host", "127.0.0.1", "--port", listener.getsockname()[1], *args),
                capture_output=True, text=True, check=True, timeout=6)
            thread.join(4)
            self.assertFalse(thread.is_alive())
            if errors:
                raise errors[0]
            return result.stdout

    def test_map_two_has_only_one_request_and_requires_matching_echo(self):
        result = self.run_worker("mhdlive-worker", ["--map", "2"],
                                 [("2f0101", ["7f2f78", "6f0100", "6f0101"])] + STATE_READS)
        self.assertEqual(result, STATE_LINE + "Confirmed: Map 2\n")

    def test_wrong_echo_does_not_confirm_and_refusal_is_reported(self):
        result = self.run_worker("mhdlive-worker", ["--map", "1"], [("2f0100", ["6f0101"])] + STATE_READS)
        self.assertIn("Map result unknown", result)
        result = self.run_worker("mhdlive-worker", ["--map", "1"], [("2f0100", ["7f2f31"])] + STATE_READS)
        self.assertIn("refused by DME (NRC 31)", result)

    def test_maps_three_and_four_use_their_own_slot_bytes(self):
        for slot, index in ((1, "00"), (3, "02"), (4, "03")):
            with self.subTest(slot=slot):
                result = self.run_worker("mhdlive-worker", ["--map", str(slot)],
                                         [("2f01"+index, ["6f01"+index])] + STATE_READS)
                self.assertEqual(result, f"{STATE_LINE}Confirmed: Map {slot}\n")

    def test_shift_worker_decodes_live_rpm_and_speed(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as listener:
            listener.bind(("127.0.0.1", 0))
            listener.settimeout(2)
            self.run_worker("mshift-worker", ["--cycles", "1", "--udp-port", str(listener.getsockname()[1])],
                            [("010c", ["410c61a8"]), ("010d", ["410d64"])])
            sampled_ms, rpm, kph = struct.unpack("=Qii", listener.recv(64))
            self.assertGreater(sampled_ms, 0)
            self.assertEqual((rpm,kph), (6250,100))

    def test_no_speed_with_the_engine_off_is_zero_not_255(self):
        """Issue 110: parked with the engine off the DME answers 01 0D with FF. A real 255 has the engine turning."""
        for args, transactions, want in (
                ([], [("010c", ["410c0000"]), ("010d", ["410dff"])], (0, 0)),
                ([], [("010c", ["410c61a8"]), ("010d", ["410dff"])], (6250, 255)),
                (["--speed-only"], [("010d", ["410dff"]), ("010c", ["410c0000"])], (-1, 0)),        # MLaunch
                (["--speed-only"], [("010d", ["410dff"]), ("010c", ["410c61a8"])], (-1, 255)),
                (["--speed-only"], [("010d", ["410dff"]), ("010c", ["7f0131"])], (-1, 255))):   # not known: kept
            with self.subTest(args=args, want=want), socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as listener:
                listener.bind(("127.0.0.1", 0))
                listener.settimeout(2)
                self.run_worker("mshift-worker", ["--cycles", "1", "--udp-port", str(listener.getsockname()[1]), *args],
                                transactions)
                self.assertEqual(struct.unpack("=Qii", listener.recv(64))[1:], want)

    def test_shift_worker_waits_for_a_busy_gateway(self):
        with socket.socket() as gateway, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as lock:
            gateway.bind(("127.0.0.1", 0))
            gateway.listen()
            gateway.settimeout(0.2)
            lock.bind(("127.0.0.1", 42861))
            with subprocess.Popen(
                worker_cmd(BUILD/"mshift-worker", "--host", "127.0.0.1",
                           "--port", gateway.getsockname()[1], "--cycles", "6"),
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            ) as worker:
                try:
                    with self.assertRaises(TimeoutError):
                        gateway.accept()
                    self.assertIsNone(worker.poll())
                    lock.close()
                    gateway.settimeout(2)
                    conn, _ = gateway.accept()
                    with conn:
                        conn.settimeout(2)
                        length, ctrl = struct.unpack(">IH", exact(conn, 6))
                        self.assertEqual(ctrl, 1)
                        self.assertEqual(exact(conn, length), bytes.fromhex("f412010c"))
                finally:
                    if worker.poll() is None:
                        worker.terminate()


if __name__ == "__main__":
    unittest.main()
