"""MCodes with the OBD gateway unreachable, falling back to a simulated MOST tunnel.

build/mcodes-most is the real worker linked against the fake DSI library and fake DME
(tests/fake_most_mcodes.c sets what the DME answers). The fake stamps every tunnel reply with
ECU 0x12 whatever was asked, so a module other than the DME must come back silent, not with the
DME's answer. Slow by nature: the tunnel waits at least 2 s for each silent module.
"""
from pathlib import Path
import os
import socket
import subprocess
import threading
import time
import unittest

BUILD = Path(__file__).resolve().parents[1] / "build"
STATE = BUILD / "state"


def closed_port():
    """A local port nothing listens on, so every OBD/HSFZ connect is refused."""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class MCodesMostTest(unittest.TestCase):
    def run_job(self, args, fake="up", timeout=150):
        env = dict(os.environ)
        env.pop("ID6_FAKE_MOST", None)
        if fake:
            env["ID6_FAKE_MOST"] = fake
        STATE.mkdir(parents=True, exist_ok=True)
        result = subprocess.run(
            [BUILD / "mcodes-most", "--host", "127.0.0.1", "--port", str(closed_port()), *args],
            capture_output=True, text=True, timeout=timeout, env=env, check=True)
        return result.stdout.splitlines(), result.stderr

    def test_no_obd_and_no_most_library_reports_both(self):
        out, _ = self.run_job(["--battery"], fake=None)
        self.assertEqual(out, ["E Car not reachable over OBD or MOST. Ignition on?", "DONE"])

    def test_wheel_button_is_learned_and_its_hold_is_seen(self):
        """Issue 61: the listener was handed the "running" flag as its stop flag, so it gave up at once."""
        env = dict(os.environ, ID6_FAKE_MOST="wheel")
        learned = subprocess.run([BUILD / "mcodes-most", "--wheel-learn"], capture_output=True, text=True, timeout=30, env=env)
        self.assertIn("LEARNED 15 02 516 C 2 0000", learned.stdout.splitlines())
        self.assertEqual(learned.returncode, 0)
        with subprocess.Popen([BUILD / "mcodes-most", "--wheel", "15 02 516 C 2 0000"], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True, env=env) as watch:
            timer = threading.Timer(15, watch.kill)
            timer.start()
            try:
                self.assertEqual(watch.stdout.readline(), "HOLD\n")
                self.assertIsNone(watch.poll())   # it goes on listening after the first hold
            finally:
                timer.cancel()
                watch.kill()

    def test_a_wheel_listener_that_gets_no_client_id_says_how_far_it_got(self):
        """Issues 61/95: on testers' cars the listener never gets its MOST client id; the line must show whether the
        server connected, answered anything, or refused the registration."""
        env = dict(os.environ, ID6_FAKE_MOST="silent")
        out = subprocess.run([BUILD / "mcodes-most", "--wheel-learn"], capture_output=True, text=True, timeout=30, env=env)
        self.assertIn("WHEEL no answer from DSYSMOSTServer (no MOST client id within 5 s; connected 1, "
                      "disconnected 0, answers 0, refused 1, last refused 0x80000000)", out.stdout.splitlines())

    def test_battery_voltage_over_most(self):
        out, err = self.run_job(["--battery"])
        self.assertEqual(out[0], "N MOST")   # the app shows "via MOST" from this line
        self.assertIn("V 12589", out)
        self.assertEqual(out[-1], "DONE")
        self.assertIn("MCodes battery job over the MOST tunnel", err)

    def test_flap_hold_and_release_over_most(self):
        for name in ("MCodes-flap-mode", "MHDLive-exhaust"):
            (STATE / name).unlink(missing_ok=True)
        out, _ = self.run_job(["--flap", "1"])
        self.assertEqual(out, ["N MOST", "P E OK", "DONE"])
        self.assertEqual((STATE / "MCodes-flap-mode").read_text().strip(), "1")
        out, _ = self.run_job(["--flap", "0"])
        self.assertEqual(out, ["N MOST", "P E OK", "DONE"])
        self.assertEqual((STATE / "MCodes-flap-mode").read_text().strip(), "0")

    def test_flap_goes_straight_to_most_when_the_gauges_found_no_obd(self):
        """Issue 87: the forced flap is sent again every 15 s. Trying the absent OBD gateway five times first kept
        the shared link for about 5 s each time, and MTemps, MBoost and MLaunch lost their readings."""
        marker = STATE / "HSFZ-unreachable"   # written by a gauge worker once it had to use the MOST tunnel
        marker.unlink(missing_ok=True)
        start = time.monotonic()
        plain, _ = self.run_job(["--flap", "1"])
        tried_obd = time.monotonic() - start
        marker.write_text("")
        try:
            start = time.monotonic()
            out, _ = self.run_job(["--flap", "1"])
            straight = time.monotonic() - start
        finally:
            marker.unlink()
        self.assertEqual(out, plain)
        self.assertEqual(out, ["N MOST", "P E OK", "DONE"])
        self.assertLess(straight, tried_obd - 1.5)

    def test_scan_reads_the_engine_only_and_completes(self):
        # Engine (DME) only, so over MOST - where only the DME is known to answer - a scan is complete.
        out, _ = self.run_job(["--scan"])
        self.assertIn("F 12 123456 2F -1", out)
        answered = [line for line in out if line.startswith(("M ", "X "))]
        self.assertEqual(answered, ["M 12 1 -1"], "a module other than the DME was asked")
        self.assertIn("R 1 1 1", out)
        self.assertNotIn("T", out)
        self.assertEqual(out[-1], "DONE")

    def test_scan_all_over_most_reports_silent_modules_and_finishes(self):
        # The fake DME answers for 12 only; every other module is silent (2 s each), and the pass still completes.
        out, _ = self.run_job(["--scan-all"], timeout=200)
        self.assertIn("F 12 123456 2F -1", out)
        self.assertIn("X 29", out)
        silent = [line for line in out if line.startswith("X ")]
        self.assertIn(f"R {len(silent) + 1} 1 0", out)
        self.assertNotIn("T", out)
        self.assertEqual(out[-1], "DONE")

    def test_clear_erases_the_engine_only_over_most(self):
        out, _ = self.run_job(["--clear"])
        self.assertIn("N MOST", out)
        self.assertIn("C 1 1", out)              # both erases answered by the DME, sent to it directly
        self.assertIn("R 1 1 1", out)            # then the DME read again
        self.assertEqual([line for line in out if line.startswith(("M ", "X "))], ["M 12 1 -1"])
        self.assertEqual(out[-1], "DONE")

    def test_clear_refused_over_most_suggests_full_ignition_or_a_cable(self):
        # Issue 9 (Mini): reads work over MOST, but the DME answers 7F 14 22 to every clear.
        out, _ = self.run_job(["--clear"], fake="refuse")
        self.assertIn("E Clear refused (NRC 22). Ignition fully on, or try a cable.", out)
        self.assertIn("C 0 0", out)
        self.assertEqual(out[-1], "DONE")

    def test_clear_refused_over_most_falls_back_to_the_obd_clear(self):
        out, _ = self.run_job(["--clear"], fake="refuse-14")
        self.assertFalse([line for line in out if line.startswith("E ")], out)
        self.assertIn("C 1 1", out)
        self.assertIn("R 1 1 1", out)

    def test_transport_events_are_logged_for_the_diagnostics_pull(self):
        log = STATE / "MOST-events.txt"
        log.unlink(missing_ok=True)
        self.run_job(["--battery"])
        text = log.read_text()
        self.assertIn("mcodes transport: MOST", text)
        self.assertIn("mcodes MCodes battery job over the MOST tunnel", text)


if __name__ == "__main__":
    unittest.main()
