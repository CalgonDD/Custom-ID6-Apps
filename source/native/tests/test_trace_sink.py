"""Exercise the real trace sink without starting any diagnostic client."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import unittest

BIN = str(Path(__file__).resolve().parents[1] / "build/test-trace-sink")
PORT = 42865


class TraceSinkTest(unittest.TestCase):
    def test_exclusive_writer_rotation_and_recovery(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            installed = root / "trace/Plugins/MBoost/mboost-collector-qnx"
            installed.parent.mkdir(parents=True)
            installed.touch()
            proc = subprocess.Popen([BIN], cwd=folder)
            sender = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            current = root / "trace/HMI-apps-trace.txt"
            previous = root / "trace/HMI-apps-trace.previous.txt"
            try:
                # Startup is asynchronous; wait for a record, not an arbitrary sleep.
                limit = time.monotonic() + 3
                while time.monotonic() < limit:
                    sender.sendto(b"startup\n", ("127.0.0.1", PORT))
                    if current.exists() and current.stat().st_size:
                        break
                    self.assertIsNone(proc.poll())
                    time.sleep(.01)
                else:
                    self.fail("trace sink did not publish a startup record")
                duplicate = subprocess.run([BIN], cwd=folder, timeout=2)
                self.assertNotEqual(duplicate.returncode, 0)
                # A producer exits; the independently running sink remains.
                subprocess.run([sys.executable, "-c",
                    "import socket; s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); "
                    "s.sendto(b'producer-exited\\n',('127.0.0.1',42865))"], check=True)
                self.assertIsNone(proc.poll())
                for i in range(24):
                    marker = f"record-{i:02d} " + "x" * 160 + "\n"
                    sender.sendto(marker.encode(), ("127.0.0.1", PORT))
                    limit = time.monotonic() + 2
                    while time.monotonic() < limit:
                        try:
                            if marker in current.read_text():
                                break
                        except FileNotFoundError:
                            pass  # between rename and create
                        time.sleep(.005)
                    else:
                        self.fail("sink stopped receiving records")
                self.assertTrue(previous.exists())
                self.assertLessEqual(previous.stat().st_size, 1024)
                self.assertLessEqual(current.stat().st_size, 1024)
                self.assertIn("record-23", current.read_text())
                self.assertIn("record-", previous.read_text())
                installed.unlink()
                self.assertEqual(proc.wait(timeout=7), 0)
            finally:
                sender.close()
                proc.terminate()
                proc.wait(timeout=6)

    def test_unwritable_output_does_not_stop_receiver(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            installed = root / "trace/Plugins/MBoost/mboost-collector-qnx"
            installed.parent.mkdir(parents=True)
            installed.touch()
            # A directory at the file path makes fopen fail deterministically.
            current = root / "trace/HMI-apps-trace.txt"
            current.mkdir()
            proc = subprocess.Popen([BIN], cwd=folder)
            sender = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try:
                time.sleep(.05)
                sender.sendto(b"not-writable\n", ("127.0.0.1", PORT))
                time.sleep(.05)
                self.assertIsNone(proc.poll())
                current.rmdir()
                limit = time.monotonic() + 3
                while time.monotonic() < limit:
                    sender.sendto(b"recovered\n", ("127.0.0.1", PORT))
                    current = root / "trace/HMI-apps-trace.txt"
                    if current.exists() and "recovered" in current.read_text():
                        break
                    time.sleep(.01)
                else:
                    self.fail("sink did not recover after file creation became possible")
            finally:
                sender.close()
                proc.terminate()
                proc.wait(timeout=6)


if __name__ == "__main__":
    unittest.main()
