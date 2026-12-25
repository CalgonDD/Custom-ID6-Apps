"""Exercise the real C collector against a loopback HSFZ gateway; no car needed."""
import re
import socket
import struct
import subprocess
import threading
import time
import unittest
from pathlib import Path

BIN = str(Path(__file__).resolve().parents[1] / "build/mboost-collector")
ETHANOL_REPLY = bytes([0x6c, 0x88]) + bytes(15) + bytes([42]) + bytes(20)  # reply[17] = 42%
VALUES = {0x4201: bytes.fromhex("63ca"), 0x4205: bytes.fromhex("31e5"),
          0x5889: bytes.fromhex("104e"), 0x4A49: bytes.fromhex("004e"),
          0x580F: bytes.fromhex("82"), 0xDA12: bytes.fromhex("008e")}
VALUES.update({0x56D7: bytes.fromhex("1169"), 0x586F: bytes.fromhex("09c1"), 0x4300: bytes.fromhex("0bf8")})
VALUES[0x59D4] = bytes.fromhex("3431")   # charge air before the throttle, 40 C (issue 45)
VALUES[0x4425] = bytes.fromhex("03b6")   # oil in the pan, 95 C
RAIL_58F0 = {k: v for k, v in VALUES.items() if k != 0x56D7} | {0x58F0: bytes.fromhex("4e20")}   # 100 bar
CAR_VALUES = {0x4201: bytes.fromhex("6589"), 0x4205: bytes.fromhex("32dd"),
              0x5889: bytes.fromhex("1015"), 0x4A49: bytes.fromhex("ffff"),
              0x580F: bytes.fromhex("8c"), 0xDA12: bytes.fromhex("005a")}
CAR_VALUES.update({did: VALUES[did] for did in (0x56D7, 0x586F, 0x4300)})
# Diesel engine computers (GitHub issue 26; BMW's SGBDs d83bx7c0 / d94bx7a0, DIESEL_DIDS_2026-12-12.md). Each answers
# only its own DIDs, so a petrol DID sent to it would be refused (and the test fails on the request below).
# Family A (DDE7/DDE8, G30 530d): ambient 1000 hPa, boost 2000 hPa abs, charge air 40 C, rail ~1500 bar, oil 3.5 bar,
# coolant 90 C, lambda 1.5, oil temperature 100 C (428E, what the cluster gets; the filtered 4517 says 87).
DDE8 = {0x4CF0: bytes.fromhex("8000"), 0x4841: bytes.fromhex("3333"), 0x4843: bytes.fromhex("36b0"),
        0x4748: bytes.fromhex("7fff"), 0x4B5E: bytes.fromhex("0dac"), 0x461B: bytes.fromhex("4a38"),
        0x4AF4: bytes.fromhex("05dc"), 0x428E: bytes.fromhex("9039"), 0x4517: bytes.fromhex("490c"), 0xDA12: bytes.fromhex("008e"),
        0x4B60: bytes.fromhex("4c2c"),   # oil in the pan, 95 C
        0x4500: bytes.fromhex("4e1e"), 0x48A5: bytes.fromhex("5bba")}   # issue 78: ~576 C before the cat, ~187 Nm
# GitHub issue 68 (B47D20B): 4517 answers exactly 0.0 C for ever and the gearbox refuses every read; the engine computer
# has the plain oil temperature (4B60, 95 C) and its own copy of the gearbox's (4F7B, one byte, 80 C).
DDE8_STUCK = {**{k: v for k, v in DDE8.items() if k != 0xDA12}, 0x428E: bytes.fromhex("481d"), 0x4517: bytes.fromhex("2710"), 0x4F7B: bytes.fromhex("78")}
# GitHub issue 78: d73n57e0 / d72n47a0 / d73n57a0 scale 4841 by 0.091554 (2000 hPa = 5555, 1000 hPa = 2AAA). 22 F150
# names the DDE (T_GRTB.PRG): 0F17B0 is d73n57e0. Without a listed index the scale is told from the reading at rest.
DDE_N57 = {**DDE8, 0x4841: bytes.fromhex("5555"), 0xF150: bytes.fromhex("0f17b0")}
DDE_N57_REST = {**DDE8, 0x4841: bytes.fromhex("2aaa")}
# Full-review M4: 8000 x 0.091554 = 3000 hPa abs (2 bar of boost), above the 450 kPa limit at the other scale.
DDE_N57_HIGH = {**DDE_N57, 0x4841: bytes.fromhex("8000")}
# Full-review S9: a DDE7/8 with no listed index, driving at 1600 hPa abs (28F6 x 0.15259): the same 1.6 x ambient an
# N57 shows at rest. Moving (80 km/h), so it must keep the DDE7/8 scale.
DDE8_MOVING = {**DDE8, 0x4841: bytes.fromhex("28f6")}
# Family B (DDE9): the same readings, signed, other DIDs.
DDE9 = {0x42AF: bytes.fromhex("03e8"), 0x4210: bytes.fromhex("07d0"), 0x4213: bytes.fromhex("0c3b"),
        0x4412: bytes.fromhex("3a98"), 0xEC03: bytes.fromhex("0dac"), 0x4256: bytes.fromhex("0e2f"),
        0x436D: bytes.fromhex("05dc"), 0x4A07: bytes.fromhex("0e93"), 0xDA12: bytes.fromhex("008e")}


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


# GitHub issue 18 (2020 420d, B47): an engine computer that refuses some or all plain 22 reads (7F 22 31) and gives the
# value only through the temporary slot F303 (2C 03 clear, 2C 01 define, 22 F3 03 read; ISTA does the same).
SLOT_MODES = {"dde_slot": (DDE8, set()), "dde9_slot": (DDE9, set()),        # everything refused plain
              "dde_mixed": (DDE8, set(DDE8) - {0x428E}),                    # only the oil temperature refused plain
              "dde_silent": ({0xDA12: DDE8[0xDA12]}, set())}                # says diesel, refuses both ways
OBD_VALUES = {0x0C: bytes([0x0B, 0xB8]), 0x0D: bytes([0]), 0x0F: bytes([0x50]), 0x5C: bytes([0x8C]), 0x42: bytes([0x37, 0xDC])}
# Oil answered as raw 40 = 0 C: (engine speed, coolant) say whether that is a measurement (2026-12-24).
OIL_ZERO = {"oil_off_warm": {0x0C: bytes(2), 0x05: bytes([120])}, "oil_off_frost": {0x0C: bytes(2), 0x05: bytes([41])},
            "oil_cold_start": {0x0C: bytes([0x0B, 0xB8]), 0x05: bytes([75])}}
# DCT gearboxes (2026-12-11, docs/superpowers/specs/2026-12-11-dct-gearbox-temp-design.md): which gearbox read each
# mode answers, and with what (all 90 degC). Every other gearbox read is refused (7F 22 31 / 7F 21 11).
DCT = {"mdct": {0xDE31: bytes(20) + bytes.fromhex("005a") + bytes(16)},   # 38 bytes, bytes 20-21 s16
       "7dct": {0x40A0: bytes.fromhex("0168")},                           # s16 / 4
       "mdct_old": {0x210A: bytes([90 + 55])},                           # 21 0A: raw - 55
       "8hp_tu": {0x6000: bytes([90 + 40])},                             # 2018 8HP (GSZFBCE): no DA12; raw - 40
       "aisin": {0x403D: bytes([90 + 40])}}                              # Aisin GSAW01: raw - 40


class TransportTest(unittest.TestCase):
    def run_collector(self, mode="normal", extra=(), cycles=1):
        udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        udp.bind(("127.0.0.1", 0))
        udp.settimeout(4)
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        server.settimeout(4)
        requests, errors = [], []
        slot = []   # the DID the F303 slot stands for now

        def gateway():
            try:
                conn, _ = server.accept()
                with conn:
                    conn.settimeout(3)
                    # The paced test specifies its own 30 ms response delay.
                    # Avoid platform-dependent Nagle delays between deliberate
                    # frame fragments being mistaken for collector scheduling.
                    conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                    while True:
                        first = conn.recv(1)
                        if not first:
                            break
                        length, ctrl = struct.unpack(">IH", first + exact(conn, 5))
                        self.assertEqual(ctrl, 1)
                        req = exact(conn, length)
                        requests.append(req)
                        self.assertEqual(req[0], 0xF4)
                        if req[2] == 0x01:  # OBD mode 01 (MBoost --signals): DME only, answered at once
                            self.assertEqual((length, req[1]), (4, 0x12))
                            pid = req[3]
                            data = OBD_VALUES.get(pid)
                            if pid == 0x40 and mode in ("obd_ethanol", "no_ethanol"):   # 0x52 supported or not
                                data = bytes([0, 0, 0x40 if mode == "obd_ethanol" else 0, 0])
                            if pid == 0x52:
                                data = bytes([0x80])
                            if pid == 0x0D and mode == "dde8_moving":
                                data = bytes([80])
                            if pid == 0x0D and mode in ("engine_off", "at_255"):
                                data = bytes([255])
                            if mode in OIL_ZERO and pid in (0x0C, 0x05, 0x5C):
                                data = {**OIL_ZERO[mode], 0x5C: bytes([40])}[pid]
                            if pid == 0x0C and mode == "engine_off":
                                data = bytes(2)
                            if pid == 0x01:   # monitor status: byte B bit 3 = compression ignition
                                data = bytes([0, 0x0F if mode in SLOT_MODES else 0x07, 0, 0])
                            conn.sendall(frame(2, req))  # ack
                            reply = bytes([0x41, pid]) + data if data else bytes([0x7F, 0x01, 0x31])
                            conn.sendall(frame(1, bytes([0x12, 0xF4]) + reply))
                            continue
                        if req[2] == 0x21:  # the old M DCT read, 21 0A, to the gearbox only
                            self.assertEqual((length, req[1], req[3]), (4, 0x18, 0x0A))
                            data = DCT.get(mode, {}).get(0x210A)
                            conn.sendall(frame(2, req))
                            reply = bytes([0x61, 0x0A]) + data if data else bytes([0x7F, 0x21, 0x11])
                            conn.sendall(frame(1, bytes([0x18, 0xF4]) + reply))
                            continue
                        if mode in SLOT_MODES and req[1] == 0x12:
                            values, plain = SLOT_MODES[mode]
                            uds, did = req[2:], int.from_bytes(req[3:5], "big")
                            if uds == b"\x2c\x03\xf3\x03":
                                reply = bytes([0x6C]) + uds[1:] if slot else b"\x7f\x2c\x31"   # nothing to clear yet
                                slot.clear()
                            elif uds[:4] == b"\x2c\x01\xf3\x03":
                                self.assertEqual(uds[6:], b"\x01\x02")
                                source = int.from_bytes(uds[4:6], "big")
                                if source in values:
                                    self.assertEqual(slot, [])   # cleared first: a second definition is appended
                                    slot.append(source)
                                reply = bytes([0x6C]) + uds[1:4] if source in values else b"\x7f\x2c\x11"   # no slot at all
                            else:
                                self.assertEqual(uds[0], 0x22)
                                if did == 0xF303 and slot:
                                    reply = b"\x62\xf3\x03" + values[slot[0]]
                                else:
                                    reply = b"\x62" + uds[1:] + values[did] if did in plain else b"\x7f\x22\x31"
                            conn.sendall(frame(2, req))
                            conn.sendall(frame(1, bytes([0x12, 0xF4]) + reply))
                            continue
                        self.assertEqual(length, 5)
                        if req[2] == 0x2c:  # the always-on ethanol read, a different UDS service
                            self.assertEqual(req[1], 0x12)
                            self.assertEqual(req[3:], bytes([0x88, 0x01]))
                            if mode == "heartbeat":
                                conn.sendall(frame(0x12, bytes([0, 0xF4])))
                                alive_header = exact(conn, 6)
                                alive_length, alive_ctrl = struct.unpack(">IH", alive_header)
                                self.assertEqual(alive_ctrl, 0x13)
                                self.assertEqual(alive_length, 2)
                                self.assertEqual(exact(conn, alive_length), bytes([0, 0xF4]))
                            conn.sendall(frame(2, req))  # ack
                            reply = b"\x7f\x2c\x31" if mode in ("obd_ethanol", "no_ethanol") else ETHANOL_REPLY
                            conn.sendall(frame(1, bytes([req[1], 0xF4]) + reply))
                            continue
                        self.assertEqual(req[2], 0x22)  # read only
                        ecu, did = req[1], int.from_bytes(req[3:], "big")
                        if (ecu, did) != (0x18, 0xF150):   # the gearbox's own index, asked once for the log on an unknown gearbox
                            self.assertEqual(ecu, 0x18 if did in (0xDA12, 0xDE31, 0x40A0, 0x6000, 0x403D) else 0x12)
                        if mode == "timeout":
                            time.sleep(.8)
                            return
                        if mode == "oversized":
                            conn.sendall(struct.pack(">IH", 500000, 1))
                            return
                        if mode == "heartbeat":
                            conn.sendall(frame(0x12, bytes([0, 0xF4])))
                            # Read the full reply, including its declared body.
                            alive_header = exact(conn, 6)
                            alive_length, alive_ctrl = struct.unpack(">IH", alive_header)
                            self.assertEqual(alive_ctrl, 0x13)
                            self.assertEqual(alive_length, 2)
                            self.assertEqual(exact(conn, alive_length), bytes([0, 0xF4]))
                        conn.sendall(frame(2, req))  # ack
                        # Wrong source with a valid-looking payload must be ignored.
                        conn.sendall(frame(1, bytes([0x99, 0xF4, 0x62]) + req[3:] + b"\0\0"))
                        conn.sendall(frame(1, bytes([ecu, 0xF4, 0x7F, 0x22, 0x78])))
                        if ecu == 0x18 and (mode == "no_trans" or mode in DCT) and did not in DCT.get(mode, {}):
                            result = bytes([ecu, 0xF4, 0x7F, 0x22, 0x31])
                        elif ecu == 0x18 and mode in DCT:
                            result = bytes([ecu, 0xF4, 0x62]) + req[3:] + DCT[mode][did]
                        else:
                            values = {"car_snapshot": CAR_VALUES, "rail_58f0": RAIL_58F0, "dde8": DDE8, "dde8_stuck": DDE8_STUCK,
                                      "dde9": DDE9, "dde_n57": DDE_N57, "dde_n57_rest": DDE_N57_REST, "dde_n57_high": DDE_N57_HIGH, "dde8_moving": DDE8_MOVING}.get(mode, VALUES)
                            payload = values.get(did)
                            if payload is None:   # not this engine computer's DID
                                result = bytes([ecu, 0xF4, 0x7F, 0x22, 0x31])
                            else:
                                if mode == "extra_pressure" and did == 0x4205:
                                    payload += b"\xaa"
                                if mode == "extra_iat" and did == 0x580F:
                                    payload += b"\xaa"
                                result = bytes([ecu, 0xF4, 0x62]) + req[3:] + payload
                        if mode == "paced":
                            time.sleep(.030)
                        raw = frame(1, result)
                        # Fragment both header and body to catch partial-read bugs.
                        for part in (raw[:2], raw[2:7], raw[7:]):
                            conn.sendall(part)
            except Exception as exc:
                errors.append(exc)

        t = threading.Thread(target=gateway, daemon=True)
        t.start()
        try:
            result = subprocess.run([BIN, "--host", "127.0.0.1", "--port", str(server.getsockname()[1]),
                                     "--udp-port", str(udp.getsockname()[1]), "--cycles", str(cycles), *extra],
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            packets = []   # one a cycle, and one per value in the first round
            udp.settimeout(0.3)
            try:
                while True:
                    packets.append(udp.recv(1024).decode().split())
            except socket.timeout:
                pass
            self.assertGreaterEqual(len(packets), cycles)
            self.packets = packets
            packet = packets[-1]
            self.assertEqual(packet[0], "NBG7")
            self.assertGreater(int(packet[4]), 0)
            t.join(2)
            self.assertFalse(t.is_alive())
            if errors:
                raise errors[0]
            return packet, requests, result.stderr
        finally:
            udp.close()
            server.close()

    def test_recorded_values_and_fragmented_transport(self):
        p, requests, _ = self.run_collector()
        # 10 reads + the engine index (22 F150, refused here) + the two diesel checks (22 4CF0, 22 42AF), refused
        # + OBD 01 01, which says petrol
        self.assertEqual(len(requests), 14)
        self.assertEqual([bytes(r[2:]).hex() for r in requests[:4]], ["22f150", "224cf0", "2242af", "0101"])
        self.assertFalse([r for r in requests if r[2] == 0x2C and r[3] != 0x88])   # never the F303 slot on a petrol car
        self.assertEqual(int(p[2]), 0)  # not demo
        self.assertEqual(int(p[3]), 511)
        values = [float(p[i]) for i in (5, 7, 9, 11, 13)]
        self.assertAlmostEqual(values[0], 0)
        self.assertAlmostEqual(values[1], 4174*16/65535*14.7, places=5)
        self.assertAlmostEqual(values[2], 7.8)
        self.assertAlmostEqual(values[3], 49.5)
        self.assertAlmostEqual(values[4], 94)
        self.assertAlmostEqual(float(p[15]), 89.14)
        self.assertAlmostEqual(float(p[17]), 2.497)
        self.assertAlmostEqual(float(p[19]), 33.25)

    def test_first_values_are_sent_as_they_are_read(self):
        """2026-12-21: the first round reads everything (~0.5 s), and nothing was shown until it was done."""
        self.run_collector("paced", cycles=3)
        valid = [int(p[3]) for p in self.packets]
        self.assertEqual(valid[0], 1)                                  # boost alone, then one more each time
        self.assertEqual([bin(v).count("1") for v in valid[:9]], list(range(1, 10)))
        self.assertEqual(valid[9:], [511] * 2)                         # then one packet a round as before

    def test_fast_channels_and_staggered_slow_updates(self):
        packet, requests, trace = self.run_collector("paced", ("--trace",), cycles=32)
        self.assertEqual(int(packet[3]), 511)
        self.assertEqual(len(packet), 5 + 2 * 36)  # NBG7: 36 value/age pairs; only the default nine are read
        self.assertNotIn(bytes.fromhex("f4120152"), requests)
        for did in ("4205", "5889", "4A49", "56D7", "586F"):
            samples = re.findall(rf"RAW mono_ms=(\d+) ecu=12 did={did}", trace)
            self.assertEqual(len(samples), 32)
            self.assertLess((int(samples[-1])-int(samples[1]))/30, 215)
        for did in ("580F", "DA12", "4300"):
            samples = re.findall(rf"RAW mono_ms=(\d+) ecu=\w+ did={did}", trace)
            gaps = [int(b)-int(a) for a,b in zip(samples[1:], samples[2:])]
            self.assertTrue(gaps)
            self.assertTrue(all(1700 < gap < 2300 for gap in gaps), (did,gaps))

    def test_selected_signals_read_obd_pids_only_when_chosen(self):
        # Boost + engine RPM + OBD oil temperature + voltage: those OBD PIDs are asked, AFR (22 5889) is not.
        mask = (1 << 0) | (1 << 11) | (1 << 9) | (1 << 10)
        packet, requests, _ = self.run_collector("obd", ("--signals", str(mask)), cycles=12)
        asked = {bytes(r[2:]) for r in requests}
        for pid in (0x0C, 0x5C, 0x42):
            self.assertIn(bytes([0x01, pid]), asked)
        self.assertNotIn(bytes.fromhex("225889"), asked)
        self.assertNotIn(bytes.fromhex("0104"), asked)       # engine load: not chosen
        valid = int(packet[3])
        self.assertTrue(valid & (1 << 11) and valid & (1 << 9) and valid & (1 << 10), valid)
        self.assertAlmostEqual(float(packet[5 + 2 * 11]), 750.0)   # RPM: 0x0BB8 / 4
        self.assertAlmostEqual(float(packet[5 + 2 * 9]), 100.0)    # oil: 0x8C - 40
        self.assertAlmostEqual(float(packet[5 + 2 * 10]), 14.3, places=3)

    def test_no_speed_with_the_engine_off_is_zero_not_255(self):
        # Issue 110: with the engine off the DME answers 01 0D with FF; a real 255 km/h has the engine turning.
        for mode, want in (("engine_off", 0), ("at_255", 255)):
            with self.subTest(mode=mode):
                packet, _, _ = self.run_collector(mode, ("--signals", str(1 << 0 | 1 << 12)), cycles=12)
                self.assertTrue(int(packet[3]) & (1 << 12))
                self.assertEqual(float(packet[5 + 2 * 12]), want)

    def test_oil_zero_with_the_engine_off_and_warm_is_no_value(self):
        # 2026-12-24, owner's recording: 81 C, engine off, 0 C two seconds later with the coolant at 82 C.
        for mode, shown in (("oil_off_warm", False), ("oil_off_frost", True), ("oil_cold_start", True)):
            with self.subTest(mode=mode):
                packet, _, _ = self.run_collector(mode, ("--signals", str(1 << 9)), cycles=12)
                self.assertEqual(bool(int(packet[3]) & (1 << 9)), shown)
                if shown:
                    self.assertEqual(float(packet[5 + 2 * 9]), 0)

    def test_charge_air_before_the_throttle(self):
        # Issue 45 (B48): BMW's own measured temperature in front of the throttle, 22 59D4; a diesel has its own number.
        k = 31
        packet, requests, _ = self.run_collector("normal", ("--signals", str(1 << k)), cycles=20)
        self.assertTrue(int(packet[3]) >> k & 1)
        self.assertAlmostEqual(float(packet[5 + 2 * k]), 40, places=1)
        self.assertNotIn("22580f", {bytes(r[2:]).hex() for r in requests})
        # Issue 79 (S55, MEVD17.2.G): 59D4 refused (7F 22 31), so the standard OBD intake air (01 0F) instead, and
        # 59D4 is not asked again.
        packet, requests, _ = self.run_collector("car_snapshot", ("--signals", str(1 << k)), cycles=20)
        asked = [bytes(r[2:]).hex() for r in requests]
        self.assertTrue(int(packet[3]) >> k & 1)
        self.assertAlmostEqual(float(packet[5 + 2 * k]), 40, places=1)
        self.assertEqual(asked.count("2259d4"), 1)
        self.assertIn("010f", asked)
        for mode in ("dde8", "dde9"):
            packet, requests, _ = self.run_collector(mode, ("--signals", str(1 << k)), cycles=20)
            self.assertAlmostEqual(float(packet[5 + 2 * k]), 40, places=0)
            self.assertNotIn("2259d4", {bytes(r[2:]).hex() for r in requests})

    def test_diesel_gauges(self):
        # Issue 78: measured lambda (4AF4, shown as lambda), exhaust temperature before the catalyst (4500) and the
        # actual engine torque (48A5) on a DDE7/8. A petrol DME and a DDE9 are not asked.
        for k, did, want in ((33, "224af4", 1.5), (34, "224500", 0x4e1e * 0.031281 - 50),
                             (35, "2248a5", 0x5bba * 0.114443 - 2500)):
            packet, requests, _ = self.run_collector("dde8", ("--signals", str(1 << k)), cycles=20)
            self.assertEqual(int(packet[3]), 1 << k)
            self.assertAlmostEqual(float(packet[5 + 2 * k]), want, places=1)
            self.assertIn(did, {bytes(r[2:]).hex() for r in requests})
            for mode in ("normal", "dde9"):
                packet, requests, _ = self.run_collector(mode, ("--signals", str(1 << k | 1 << 7)), cycles=20)   # + coolant
                self.assertFalse(int(packet[3]) >> k & 1)
                self.assertNotIn(did, {bytes(r[2:]).hex() for r in requests})

    def test_oil_pan_temperature(self):
        # The second oil sensor, in the pan: 22 4425 on petrol, 22 4B60 on DDE7/8; a DDE9 has none and must not be asked.
        k = 32
        for mode, did in (("normal", "224425"), ("dde8", "224b60")):
            packet, requests, _ = self.run_collector(mode, ("--signals", str(1 << k)), cycles=20)
            self.assertEqual(int(packet[3]), 1 << k)
            self.assertAlmostEqual(float(packet[5 + 2 * k]), 95, places=1)
            self.assertIn(did, {bytes(r[2:]).hex() for r in requests})
        packet, requests, _ = self.run_collector("car_snapshot", ("--signals", str(1 << k)), cycles=20)   # refused: "--"
        self.assertFalse(int(packet[3]) >> k & 1)
        # With a reading this engine does not have (timing on a diesel): clearing that one must leave this one.
        packet, _, _ = self.run_collector("dde8", ("--signals", str(1 << k | 1 << 2)), cycles=20)
        self.assertEqual(int(packet[3]), 1 << k)
        packet, requests, _ = self.run_collector("dde9", ("--signals", str(1 << k | 1 << 7)), cycles=20)
        self.assertFalse(int(packet[3]) >> k & 1)
        self.assertFalse({"224425", "224b60"} & {bytes(r[2:]).hex() for r in requests})

    def test_rail_pressure_from_the_older_number(self):
        # Every petrol engine but the newest refuses 56D7; 58F0 is the same reading (x 0.005 bar) and quick, so the slow
        # OBD value (01 23) is only for a car that refuses both.
        packet, requests, _ = self.run_collector("rail_58f0", ("--signals", str(1 << 5)), cycles=6)
        asked = [bytes(r[2:]).hex() for r in requests]
        self.assertEqual((asked.count("2256d7"), asked.count("2258f0")), (1, 5))
        self.assertTrue(int(packet[3]) >> 5 & 1)
        self.assertAlmostEqual(float(packet[5 + 2 * 5]), 100, places=2)

    def test_ethanol_without_the_mhd_monitor_uses_the_obd_reading(self):
        # Issue 41: a bootmod3 car refuses 2C 88 01; the OBD ethanol % (PID 52) is used if the car says it has it.
        ethanol = 8
        packet, requests, _ = self.run_collector("obd_ethanol", ("--signals", str(1 << ethanol)), cycles=3)
        self.assertTrue(int(packet[3]) & (1 << ethanol))
        self.assertAlmostEqual(float(packet[5 + 2 * ethanol]), 50.2, places=1)
        packet, requests, events = self.run_collector("no_ethanol", ("--signals", str(1 << ethanol)), cycles=3)
        self.assertFalse(int(packet[3]) & (1 << ethanol))
        self.assertNotIn(bytes.fromhex("0152"), {bytes(r[2:]) for r in requests})
        # Issues 41/57: why it stays empty is noted once per run (the event line also goes to the diagnostics file).
        self.assertEqual(events.count("ethanol not read: 2C 88 01 refused"), 1, events)
        self.assertIn("OBD 52 not offered (PIDs 41-60 ", events)

    def diesel(self, mode):
        """GitHub issue 26 (G30 530d): the diesel engine computer answers its own DIDs; the petrol ones are never sent
        (on a DDE 4201 is battery voltage and 4300 another value). Boost, AFR, charge air, gearbox, rail, oil pressure
        and coolant come from the DDE; timing has no diesel DID (--); oil temperature (OBD 5C) comes from the DDE."""
        mask = (1 << 9) - 1 - (1 << 8) | (1 << 9)   # the eight DID gauges + oil temperature, no ethanol
        p, requests, _ = self.run_collector(mode, ("--signals", str(mask)), cycles=3)
        asked = {bytes(r[2:]).hex() for r in requests}
        for petrol in ("224201", "224205", "225889", "224a49", "22580f", "2256d7", "22586f", "224300", "015c", "2c8801"):
            self.assertNotIn(petrol, asked)
        self.assertIn("22f150", asked)   # its index, for the log (issue 54)
        valid = int(p[3])
        self.assertEqual(valid & 0x3FF, 0x3FF & ~(1 << 2) & ~(1 << 8), bin(valid))
        value = lambda k: float(p[5 + 2 * k])
        self.assertAlmostEqual(value(0), (200 - 100) * .145037738, places=2)   # boost psi
        self.assertAlmostEqual(value(1), 1.5 * 14.7, places=3)                 # AFR from lambda
        self.assertAlmostEqual(value(3), 40, places=0)                         # charge air
        self.assertAlmostEqual(value(5), 1500, places=0)                       # rail bar
        self.assertAlmostEqual(value(6), 3.5, places=3)                        # oil bar
        self.assertAlmostEqual(value(7), 90, places=0)                         # coolant
        self.assertAlmostEqual(value(9), 100, places=0)                        # oil temperature
        return asked

    def test_diesel_dde8(self):
        asked = self.diesel("dde8")
        self.assertIn("224841", asked)

    def test_n57_named_by_its_index(self):
        """Issue 78: 22 F150 = 0F17B0 (d73n57e0) sets the 0.091554 boost scale: 2000 hPa abs is 1 bar of boost."""
        p, requests, _ = self.run_collector("dde_n57", ("--signals", "1"), cycles=3)
        self.assertTrue(int(p[3]) & 1)
        self.assertAlmostEqual(float(p[5]), (200 - 100) * .145037738, places=1)

    def test_n57_at_rest_without_a_listed_index(self):
        """Issue 78: at rest an N57's 4841 x 0.15259 reads about 1.67 x ambient, not 0.6 x: boost 0, not +0.67 bar."""
        p, requests, _ = self.run_collector("dde_n57_rest", ("--signals", "1"), cycles=3)
        self.assertTrue(int(p[3]) & 1)
        self.assertAlmostEqual(float(p[5]), 0, places=0)

    def test_n57_high_boost_is_shown(self):
        """Full review M4: 3000 hPa abs on an N57 is 2 bar of boost, not "--" (range checked at the N57 scale)."""
        p, requests, _ = self.run_collector("dde_n57_high", ("--signals", "1"), cycles=3)
        self.assertTrue(int(p[3]) & 1)
        self.assertAlmostEqual(float(p[5]), (300 - 100) * .145037738, places=0)

    def test_unlisted_diesel_driving_is_not_taken_for_an_n57(self):
        """Full review S9: the at-rest scale rule only runs at 0 km/h; driving at 1.6 bar abs keeps the DDE7/8 scale."""
        p, requests, _ = self.run_collector("dde8_moving", ("--signals", "1"), cycles=3)
        self.assertTrue(int(p[3]) & 1)
        self.assertAlmostEqual(float(p[5]), (160 - 100) * .145037738, places=0)

    def test_diesel_whose_oil_and_gearbox_readings_are_elsewhere(self):
        packet, _, _ = self.run_collector("dde8_stuck", ("--signals", str(1 << 4 | 1 << 9)), cycles=3)
        self.assertEqual(int(packet[3]), 1 << 4 | 1 << 9)
        self.assertAlmostEqual(float(packet[5 + 2 * 4]), 80)
        self.assertAlmostEqual(float(packet[5 + 2 * 9]), 95)

    def test_diesel_dde9(self):
        asked = self.diesel("dde9")
        self.assertIn("224210", asked)

    def test_diesel_that_refuses_plain_reads(self):
        """GitHub issue 18: every live value refused as a plain read, all of them read through the F303 slot."""
        self.assertIn("2c01f30348410102", self.diesel("dde_slot"))
        self.assertIn("2c01f30342100102", self.diesel("dde9_slot"))

    def test_diesel_uses_the_slot_only_for_what_is_refused(self):
        asked = self.diesel("dde_mixed")
        self.assertEqual({a for a in asked if a.startswith("2c01")}, {"2c01f303428e0102"})

    def test_diesel_that_answers_neither_way_never_gets_petrol_reads(self):
        """4201 is the battery voltage on a DDE: dashes, not a wrong boost. Each DID is tried through the slot once."""
        p, requests, _ = self.run_collector("dde_silent", ("--signals", "255"), cycles=3)
        asked = [bytes(r[2:]).hex() for r in requests]
        for petrol in ("224201", "224205", "224300"):
            self.assertNotIn(petrol, asked)
        self.assertEqual(asked.count("2c01f30348410102"), 1)
        self.assertEqual(int(p[3]), 1 << 4)   # the gearbox only

    def test_rejected_transmission_is_missing(self):
        p, _, _ = self.run_collector("no_trans")
        self.assertEqual(int(p[3]), 495)

    def gearbox_reads(self, requests):
        return [r[2:] for r in requests if r[1] == 0x18]

    def test_dct_gearbox_temperatures(self):
        for mode, last in (("mdct", b"\x22\xde\x31"), ("7dct", b"\x22\x40\xa0"), ("mdct_old", b"\x21\x0a"),
                           ("8hp_tu", b"\x22\x60\x00"), ("aisin", b"\x22\x40\x3d")):
            p, requests, _ = self.run_collector(mode, cycles=2)
            self.assertEqual(int(p[3]), 511, mode)                      # the gearbox tile has a value
            self.assertAlmostEqual(float(p[5 + 2 * 4]), 90.0, msg=mode)  # BD_TRANS
            reads = [r for r in self.gearbox_reads(requests) if r != b"\x22\xf1\x50"]   # not the index asked for the log
            self.assertEqual(reads[0], b"\x22\xda\x12", mode)         # 8HP first
            self.assertEqual(reads.count(b"\x22\xda\x12"), 1, mode)   # then remembered: never asked again
            self.assertEqual(reads[-1], last, mode)

    def test_8hp_asks_only_da12(self):
        _, requests, _ = self.run_collector(cycles=2)
        self.assertEqual(set(self.gearbox_reads(requests)), {b"\x22\xda\x12"})

    def test_no_gearbox_answer_is_asked_once(self):
        p, requests, log = self.run_collector("no_trans", cycles=2)
        self.assertEqual(int(p[3]), 495)
        self.assertEqual(self.gearbox_reads(requests),
                         [b"\x22\xda\x12", b"\x22\xde\x31", b"\x22\x40\xa0", b"\x21\x0a", b"\x22\x60\x00", b"\x22\x40\x3d",
                          b"\x22\xf1\x50"])   # then its index, once, for the log
        # one line for Get diagnostics: what this car is and which reads it left empty
        self.assertRegex(log, r"car: engine family \d+, gearbox 000000 \(answer -2, read 6\), on cable, not read: DA12")

    def test_heartbeat_reply_uses_full_ediabaslib_shape(self):
        p, requests, _ = self.run_collector("heartbeat")
        self.assertEqual(len(requests), 14)   # + the engine index and the diesel checks
        self.assertEqual(int(p[3]), 511)

    def test_extra_did_bytes_do_not_become_valid_readings(self):
        for mode, expected_mask in [("extra_pressure", 510), ("extra_iat", 503)]:
            with self.subTest(mode=mode):
                p, requests, _ = self.run_collector(mode)
                self.assertEqual(len(requests), 14)
                self.assertEqual(int(p[3]), expected_mask)

    def test_timeout_is_bounded(self):
        start = time.monotonic()
        p, _, _ = self.run_collector("timeout")
        self.assertEqual(int(p[3]), 0)
        self.assertLess(time.monotonic()-start, 2)

    def test_oversized_frame_is_rejected(self):
        p, _, _ = self.run_collector("oversized")
        self.assertEqual(int(p[3]), 0)

    def test_this_cars_snapshot_and_ambiguous_timing_trace(self):
        p, requests, trace = self.run_collector("car_snapshot", ("--trace",))
        self.assertEqual(len(requests), 14)
        self.assertEqual(int(p[3]), 507)  # timing alone remains unavailable
        self.assertAlmostEqual(float(p[5]), .027761, places=5)
        self.assertAlmostEqual(float(p[7]), 14.775593, places=5)
        self.assertEqual(float(p[11]), 57)
        self.assertEqual(float(p[13]), 42)
        self.assertIn("did=4A49 payload=FFFF unavailable reason=ambiguous-FFFF", trace)
        self.assertEqual(trace.count("RAW mono_ms="), 9)

    def test_no_trans_flag_never_queries_egs(self):
        p, requests, _ = self.run_collector(extra=("--no-trans",))
        self.assertEqual(int(p[3]), 495)
        self.assertEqual(len(requests), 13)
        self.assertTrue(all(r[1] == 0x12 for r in requests))

    def test_demo_never_uses_vehicle(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
            udp.bind(("127.0.0.1", 0))
            udp.settimeout(2)
            r = subprocess.run([BIN, "--demo", "--cycles", "1", "--udp-port", str(udp.getsockname()[1])],
                               capture_output=True, timeout=2)
            self.assertEqual(r.returncode, 0)
            self.assertEqual(udp.recv(1024).decode().split()[2:4], ["1", str((1 << 36) - 1)])   # demo: all 36 signals
        r = subprocess.run([BIN, "--demo", "--host", "127.0.0.1"], capture_output=True)
        self.assertEqual(r.returncode, 2)


if __name__ == "__main__":
    unittest.main()
