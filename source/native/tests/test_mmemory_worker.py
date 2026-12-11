"""The M Memory worker (src/mmemory_worker.c, mmemory-qnx --record) against the fake DSI (tests/fake_most_mmemory.c).

Covers: stdout lines and the log, SIGTERM still clears, a car without M Drive, no MOST, log rotation, the 300 s cap.
The host build keeps its log under build/state relative to its working directory, so each test runs in a temporary
directory."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import time
import unittest

WORKER = str(Path(__file__).resolve().parents[1] / "build" / "mmemory-most")


class Worker(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.state = Path(self.tmp.name) / "build" / "state"
        self.state.mkdir(parents=True)
        self.log = self.state / "MMemory-log.txt"

    def tearDown(self):
        self.tmp.cleanup()

    def start(self, mode, *args):
        env = dict(os.environ)
        env.pop("ID6_FAKE_MOST", None)
        if mode:
            env["ID6_FAKE_MOST"] = mode
        return subprocess.Popen([WORKER, *args], cwd=self.tmp.name, env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)

    def run_worker(self, mode, *args, timeout=15):
        p = self.start(mode, *args)
        out, err = p.communicate(timeout=timeout)
        return p.returncode, out.splitlines(), err

    def test_records_and_logs(self):
        rc, lines, err = self.run_worker("up", "--record", "2")
        self.assertEqual(rc, 0, err)
        self.assertIn("M up", lines)
        self.assertIn("A C72 0000030102030201010002", lines)
        self.assertIn("A CF3 00020103020301000203FFFF", lines)
        self.assertEqual(lines[-1], "DONE")
        text = self.log.read_text()
        self.assertIn("05.00.C72 op C src 0100 len 11 00 00 03 01 02 03 02 01 01 00 02", text)
        self.assertIn("05.00.001 op F src 0100 len 4 20 10 0C 72", text)

    def shell(self, mode, script, timeout=15):
        """Runs script in the MSYS shell (Windows Python can't send a real SIGTERM); $W is the worker."""
        env = dict(os.environ, ID6_FAKE_MOST=mode, W=WORKER)
        return subprocess.run([shutil.which("sh"), "-c", script], cwd=self.tmp.name, env=env, capture_output=True,
                              text=True, timeout=timeout)

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_sigterm_ends_cleanly(self):
        t0 = time.monotonic()
        r = self.shell("up", '"$W" --record 300 & pid=$!; sleep 1.5; kill -TERM $pid; wait $pid')
        self.assertLess(time.monotonic() - t0, 4.5)
        self.assertEqual(r.stdout.splitlines()[-1], "DONE", r.stderr)
        self.assertNotIn("Notification", self.log.read_text())   # issue 24: no Set/Clear ever
        self.assertIn("== recording ended (stopped)", self.log.read_text())

    @unittest.skipUnless(shutil.which("sh"), "needs a POSIX shell for a closed pipe")
    def test_closed_stdout_still_ends(self):
        """The plugin closes its end of the pipe when it is destroyed: the worker must still finish its log."""
        self.shell("up", '"$W" --record 2 | (exec 0<&-)')
        self.assertIn("== recording ended", self.log.read_text())

    def test_no_mdrive(self):
        rc, lines, err = self.run_worker("nomdrive", "--record", "2")
        self.assertEqual(rc, 0, err)
        self.assertIn("M up", lines)
        self.assertFalse([l for l in lines if l.startswith("A ")])
        self.assertEqual(lines[-1], "DONE")

    def test_no_most(self):
        rc, lines, err = self.run_worker(None, "--record", "2")
        self.assertEqual(rc, 0, err)
        self.assertEqual(lines, ["E MOST not available", "DONE"])

    def test_log_rotates(self):
        self.log.write_bytes(b"x" * (300 * 1024))
        rc, _, err = self.run_worker("up", "--record", "1")
        self.assertEqual(rc, 0, err)
        self.assertEqual((self.state / "MMemory-log.txt.previous").stat().st_size, 300 * 1024)
        self.assertLess(self.log.stat().st_size, 100 * 1024)

    @unittest.skipUnless(shutil.which("sh") and shutil.which("kill"), "needs a POSIX shell to send SIGTERM")
    def test_seconds_capped(self):
        r = self.shell("up", '"$W" --record 900 & pid=$!; sleep 1.5; kill -TERM $pid; wait $pid')
        left = [int(l.split()[1]) for l in r.stdout.splitlines() if l.startswith("L ")]
        self.assertIn(left[0], (299, 300), r.stdout)

    def test_bad_arguments(self):
        for args in ((), ("--record", "0"), ("--record", "x"), ("--write",)):
            rc, _, _ = self.run_worker("up", *args)
            self.assertEqual(rc, 2, args)


if __name__ == "__main__":
    unittest.main()
