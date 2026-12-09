"""MService worker (src/mservice_worker.c, built as build/mservice-host by the Makefile) against a fake head unit.

The fake is an HSFZ server on 127.0.0.1 that does what the car did on 2026-12-08 (MService chat, results/car_write_*):
ERASE (31 01 A0 80) empties the history file, ADD (31 01 A0 81 + record) appends the record, each answered
71 01 A0 8x 00. Faults can be injected per request. The worker runs in a temporary folder (its paths are relative in
the host build). The dealer entry used here is car-shaped with a made-up workshop number (never the owner's).

Usage (from native/): python tests/test_mservice_worker.py [path to worker]"""
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
WORKER = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else NATIVE / "build" / "mservice-host"
if not WORKER.exists() and WORKER.with_suffix(".exe").exists():
    WORKER = WORKER.with_suffix(".exe")


def record(day, month, year, km, number, codes, dealer=0):
    b = bytes([day, month, year >> 8, year & 0xFF, 0]) + km.to_bytes(4, "big") + bytes([dealer])
    b += number.encode() + b"  " + bytes([1, len(codes)])
    for c in codes:
        b += bytes([c, 1, 0, 0, 0, 0, 0, 0])
    return b


OLD = record(12, 5, 2019, 51234, "01234", [1, 4, 11, 16], dealer=1)   # made-up entry and number
NEW = record(8, 12, 2026, 132102, "00000", [1, 4])
OTHER = record(1, 3, 2023, 80000, "05555", [1], dealer=1)
ERASE = bytes.fromhex("3101A080")
ADD = bytes.fromhex("3101A081")


class FakeHU:
    """faults: {request number (1-based): 'nrc' | 'silent' | 'noeffect' | 'pending' | 'hold' | 'down'}; 'down' closes
    the connection and refuses every later request; 'hold' answers "response pending" and then waits until the test
    sets self.release (at most 8 s, inside the worker's 10 s pending limit)."""

    def __init__(self, history, faults=None):
        self.history = history
        self.faults = dict(faults or {})
        self.requests = []
        self.down = False
        self.release = threading.Event()
        self.sock = socket.socket()
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(4)
        self.port = self.sock.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            threading.Thread(target=self.session, args=(conn,), daemon=True).start()

    def session(self, conn):
        def read(n):
            b = b""
            while len(b) < n:
                part = conn.recv(n - len(b))
                if not part:
                    raise ConnectionError
                b += part
            return b

        def reply(payload):
            conn.sendall(struct.pack(">IH", len(payload) + 2, 1) + bytes([0x63, 0xF4]) + payload)

        try:
            while True:
                length, ctrl = struct.unpack(">IH", read(6))
                body = read(length)
                if ctrl != 1 or body[:2] != bytes([0xF4, 0x63]):
                    continue
                if self.down:
                    conn.close()
                    return
                uds = body[2:]
                self.requests.append(uds)
                fault = self.faults.get(len(self.requests))
                if fault == "down":
                    self.down = True
                    conn.close()
                    return
                if fault == "silent":
                    continue
                if fault == "nrc":
                    reply(bytes([0x7F, 0x31, 0x22]))
                    continue
                if fault == "pending":
                    reply(bytes([0x7F, 0x31, 0x78]))
                    time.sleep(0.3)
                if fault == "hold":
                    reply(bytes([0x7F, 0x31, 0x78]))
                    self.release.wait(8)
                if fault != "noeffect":
                    if uds == ERASE:
                        self.history.write_bytes(b"")
                    elif uds[:4] == ADD:
                        old = self.history.read_bytes() if self.history.exists() else b""
                        self.history.write_bytes(old + uds[4:])
                reply(bytes([0x71]) + uds[1:4] + b"\x00")
        except (ConnectionError, OSError):
            return

    def close(self):
        self.sock.close()


class WorkerTest(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        (self.dir / "state").mkdir()
        self.history = self.dir / "state" / "servicehistory.bin"
        self.data = self.dir / "state" / "MServiceData"
        self.hu = None

    def tearDown(self):
        if self.hu:
            self.hu.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    def start_hu(self, faults=None):
        self.hu = FakeHU(self.history, faults)
        return self.hu

    def run_worker(self, *args, port=None):
        cmd = [str(WORKER), *args]
        if port is not None:
            cmd += ["--host", "127.0.0.1", "--port", str(port)]
        p = subprocess.run(cmd, cwd=self.dir, capture_output=True, text=True, timeout=60)
        lines = p.stdout.splitlines()
        self.assertEqual(lines[-1], "DONE", p.stdout)
        return lines

    def records(self, lines):
        return [(int(l.split()[1]), bytes.fromhex(l.split()[2])) for l in lines if l.startswith("R ")]

    def copies(self, lines):
        return [l.split() for l in lines if l.startswith("C ")]

    def written(self):
        p = self.data / "written.bin"
        return p.read_bytes() if p.exists() else b""

    # ---- list ----
    def test_list_reads_the_history_and_saves_the_first_open_copy(self):
        self.history.write_bytes(OLD)
        lines = self.run_worker("--list")
        self.assertIn("F ok 1", lines)
        self.assertEqual(self.records(lines), [(0, OLD)])
        copies = self.copies(lines)
        self.assertEqual(len(copies), 1)
        self.assertEqual(copies[0][2:4], ["f", "1"])
        self.assertLessEqual(len(copies[0][4]), 30)   # the car's file systems limit names (QNX4: 48)
        self.assertEqual((self.data / copies[0][4]).read_bytes(), OLD)
        # The first-open copy is saved once only.
        self.assertEqual(len(self.copies(self.run_worker("--list"))), 1)

    def test_list_reports_a_missing_and_a_damaged_file(self):
        self.assertIn("F missing", self.run_worker("--list"))
        self.history.write_bytes(OLD + NEW[:10])
        lines = self.run_worker("--list")
        self.assertIn("F bad 2", lines)
        self.assertEqual(self.records(lines), [(0, OLD)])

    # ---- write ----
    def test_write_puts_the_new_entry_on_top_and_checks_every_step(self):
        self.history.write_bytes(OLD)
        self.run_worker("--list")
        hu = self.start_hu()
        lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        self.assertIn("OK", lines, lines)
        self.assertEqual(hu.requests, [ERASE, ADD + NEW, ADD + OLD])
        self.assertEqual(self.history.read_bytes(), NEW + OLD)
        self.assertEqual(self.records(lines), [(1, NEW), (0, OLD)])
        self.assertEqual(self.written(), NEW)
        self.assertFalse((self.data / "job.txt").exists())
        whys = [c[2] for c in self.copies(lines)]
        self.assertEqual(sorted(whys), ["f", "w"])
        w_copy = [c for c in self.copies(lines) if c[2] == "w"][0]
        self.assertEqual((self.data / w_copy[4]).read_bytes(), OLD)   # the copy is the history before the write

    def test_write_on_an_empty_history_sends_no_erase(self):
        hu = self.start_hu()
        lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        self.assertIn("OK", lines)
        self.assertEqual(hu.requests, [ADD + NEW])

    def test_write_survives_response_pending(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu({2: "pending"})
        self.assertIn("OK", self.run_worker("--write", NEW.hex(), port=hu.port))
        self.assertEqual(self.history.read_bytes(), NEW + OLD)

    def test_a_refusal_after_the_erase_puts_the_old_history_back(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu({3: "nrc"})
        lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        self.assertIn("X restored", lines, lines)
        self.assertNotIn("OK", lines)
        self.assertEqual(self.history.read_bytes(), OLD)
        self.assertEqual(hu.requests, [ERASE, ADD + NEW, ADD + OLD, ERASE, ADD + OLD])
        self.assertEqual(self.written(), b"")
        self.assertFalse((self.data / "job.txt").exists())

    def test_every_failing_step_ends_unchanged_restored_or_asking_for_restore(self):
        for number in (1, 2, 3):
            for fault in ("nrc", "silent", "noeffect"):
                with self.subTest(step=number, fault=fault):
                    self.history.write_bytes(OLD)
                    shutil.rmtree(self.data, ignore_errors=True)
                    hu = self.start_hu({number: fault})
                    lines = self.run_worker("--write", NEW.hex(), port=hu.port)
                    hu.close()
                    self.hu = None
                    x = [l for l in lines if l.startswith("X ")]
                    self.assertEqual(len(x), 1, lines)
                    if x[0] in ("X unchanged", "X restored"):
                        self.assertEqual(self.history.read_bytes(), OLD)
                        self.assertFalse((self.data / "job.txt").exists())
                    else:
                        self.assertTrue(x[0].startswith("X needs-restore "))
                    self.assertEqual(self.written(), b"")

    def test_when_putting_back_fails_too_the_marker_asks_for_restore(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu({2: "down"})
        lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        need = [l for l in lines if l.startswith("X needs-restore ")]
        self.assertEqual(len(need), 1, lines)
        copy = need[0].split()[2]
        self.assertEqual(self.history.read_bytes(), b"")
        self.assertIn(f"J restore {copy}", self.run_worker("--list"))
        hu.close()
        hu = self.start_hu()
        lines = self.run_worker("--restore", copy, port=hu.port)
        self.assertIn("OK", lines)
        self.assertEqual(self.history.read_bytes(), OLD)
        self.assertFalse((self.data / "job.txt").exists())
        self.assertNotIn("J restore", " ".join(self.run_worker("--list")))

    def test_a_job_cut_off_after_its_last_step_is_finished_by_the_next_list(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu({3: "down"})   # the last ADD is never answered: the worker is "cut off" there
        lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        copy = [l for l in lines if l.startswith("X needs-restore ")][0].split()[2]
        marker = self.data / "job.txt"
        self.assertTrue(marker.exists())
        self.history.write_bytes(NEW + OLD)   # ... but the head unit had done it
        lines = self.run_worker("--list")
        self.assertIn("J ok", lines)
        self.assertEqual(self.written(), NEW)
        self.assertEqual(self.records(lines)[0], (1, NEW))
        self.assertFalse(marker.exists())
        # A job cut off before anything changed: the history still equals the copy.
        marker.write_text(f"copy {copy}\nexpect {(NEW + NEW + OLD).hex().upper()}\nadd -\n")
        self.history.write_bytes(OLD)
        self.assertIn("J undone", self.run_worker("--list"))
        self.assertFalse(marker.exists())
        self.assertEqual(self.written(), NEW)

    def test_only_one_job_at_a_time(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu()
        lock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        lock.bind(("127.0.0.1", 42897))
        try:
            lines = self.run_worker("--write", NEW.hex(), port=hu.port)
            self.assertIn("E another MService job is running; nothing changed", lines)
            self.assertIn("J running", self.run_worker("--list"))
        finally:
            lock.close()
        self.assertEqual(hu.requests, [])
        self.assertEqual(self.history.read_bytes(), OLD)

    def test_twenty_writes_at_once_make_exactly_one_entry(self):
        self.history.write_bytes(OLD)
        # The first job is held (response pending) until all 20 have been started, however slowly this PC starts
        # processes (2026-12-09: at about 130 ms each, a 0.3 s pause let the first job finish before the 4th started,
        # so the later ones ran one after another and each wrote; the lock itself was fine).
        hu = self.start_hu({2: "hold"})
        procs = [subprocess.Popen([str(WORKER), "--write", NEW.hex(), "--host", "127.0.0.1", "--port", str(hu.port)],
                                  cwd=self.dir, stdout=subprocess.PIPE, text=True) for _ in range(20)]
        give_up = time.monotonic() + 7
        while sum(p.poll() is not None for p in procs) < 19 and time.monotonic() < give_up:
            time.sleep(0.05)   # the other 19 have each met the lock and stopped
        hu.release.set()
        outs = [p.communicate(timeout=120)[0] for p in procs]
        self.assertEqual(sum("\nOK\n" in o for o in outs), 1, outs)
        self.assertEqual(self.history.read_bytes(), NEW + OLD)
        self.assertEqual(self.written(), NEW)

    def test_diagnostics_busy_changes_nothing(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu()
        lease = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        lease.bind(("127.0.0.1", 42861))   # the shared diagnostics lease (src/diagnostic_lease.h)
        try:
            lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        finally:
            lease.close()
        self.assertIn("X unchanged", lines)
        self.assertEqual(hu.requests, [])
        self.assertFalse((self.data / "job.txt").exists())

    def test_no_head_unit_changes_nothing(self):
        self.history.write_bytes(OLD)
        lines = self.run_worker("--write", NEW.hex(), port=1)
        self.assertIn("E cannot reach the head unit's diagnostic server", lines)
        self.assertIn("X unchanged", lines)
        self.assertEqual(self.history.read_bytes(), OLD)

    def test_a_damaged_history_or_entry_is_never_written(self):
        hu = self.start_hu()
        self.history.write_bytes(OLD + b"\x01\x02")
        lines = self.run_worker("--write", NEW.hex(), port=hu.port)
        self.assertTrue(any(l.startswith("E entry 2 of the history is unreadable") for l in lines), lines)
        self.history.write_bytes(OLD)
        self.assertIn("E the new entry is not a valid record; nothing changed",
                      self.run_worker("--write", NEW[:-1].hex(), port=hu.port))
        self.assertEqual(hu.requests, [])

    # ---- delete ----
    def test_delete_only_entries_added_in_mservice(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu()
        self.run_worker("--write", NEW.hex(), port=hu.port)
        hu.requests.clear()
        self.assertIn("E that entry was not added in MService; nothing changed",
                      self.run_worker("--delete", "1", OLD.hex(), port=hu.port))
        self.assertIn("E the history changed since it was shown; nothing changed",
                      self.run_worker("--delete", "0", OLD.hex(), port=hu.port))
        self.assertEqual(hu.requests, [])
        lines = self.run_worker("--delete", "0", NEW.hex(), port=hu.port)
        self.assertIn("OK", lines)
        self.assertEqual(hu.requests, [ERASE, ADD + OLD])
        self.assertEqual(self.history.read_bytes(), OLD)

    def test_identical_entries_count_separately(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu()
        self.run_worker("--write", NEW.hex(), port=hu.port)
        self.history.write_bytes(NEW + NEW + OLD)   # a second identical entry that MService did not write
        self.assertEqual(self.records(self.run_worker("--list")), [(1, NEW), (0, NEW), (0, OLD)])

    # ---- restore ----
    def test_restore_puts_a_copy_back_and_keeps_entries_not_added_in_mservice(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu()
        self.run_worker("--write", NEW.hex(), port=hu.port)
        lines = self.run_worker("--list")
        w_copy = [c for c in self.copies(lines) if c[2] == "w"][0][4]   # holds OLD only
        self.history.write_bytes(NEW + OLD + OTHER)   # OTHER: a dealer entry added since, not in the copy
        hu.requests.clear()
        lines = self.run_worker("--restore", w_copy, port=hu.port)
        self.assertIn("OK", lines)
        self.assertEqual(self.history.read_bytes(), OLD + OTHER)   # NEW removed (MService's), OTHER kept
        self.assertEqual(hu.requests, [ERASE, ADD + OLD, ADD + OTHER])
        self.assertTrue(any(c[2] == "r" for c in self.copies(lines)))   # today's history saved first

    def test_restore_refuses_a_bad_name_or_a_damaged_copy(self):
        hu = self.start_hu()
        self.assertIn("E no such copy", self.run_worker("--restore", "../servicehistory.bin", port=hu.port))
        self.data.mkdir(parents=True)
        (self.data / "c1700000000-w-1.bin").write_bytes(OLD[:-3])
        self.assertIn("E the copy is damaged (entry 1); nothing changed",
                      self.run_worker("--restore", "c1700000000-w-1.bin", port=hu.port))
        self.assertEqual(hu.requests, [])

    def test_the_log_records_every_request_and_reply(self):
        self.history.write_bytes(OLD)
        hu = self.start_hu()
        self.run_worker("--write", NEW.hex(), port=hu.port)
        log = (self.dir / "state" / "MService-log.txt").read_text()
        self.assertIn("== ", log)
        self.assertIn("ERASE (4 bytes): 31 01 A0 80", log)
        self.assertIn("reply (5 bytes): 71 01 A0 81 00", log)
        self.assertIn("write done", log)


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1], verbosity=1)
