# DCT gearbox temperature (owner approved 2026-12-11)

Source: `DCT_temp_handoff_2026-12-10.zip` (`DCT_TEMP_FACTS_2026-12-10.md`; BMW job files checked in EDIABAS
simulation; nothing sent to a car).

## Intent
The gearbox temperature tile is empty on DCT cars: the apps only ask the ZF 8HP read `22 DA12`. Make it work on DCT
cars in every app that shows it: MBoost, MTemps and M Apps (which ships the same two workers).

## Design
- One shared reader, `src/gearbox_temp.h`, used by `mboost-collector-qnx` (collector.c) and `mtemp-qnx`
  (warm_worker.c). All reads go to the gearbox unit 0x18 and are read-only.
- First read tries, in order, until one gives a value, then sticks to that one:
  1. `22 DA12` (ZF 8HP): u16 − 48 °C (unchanged);
  2. `22 DE31` (M DCT, `DKG_10`): data bytes 20–21, s16 °C (need ≥ 22 data bytes);
  3. `22 40A0` (front-drive 7DCT, `GSGE01QT/QW`): s16 ÷ 4 °C;
  4. `21 0A` (older M DCT software, iDriveDeck capture): raw − 55 °C (raw 7–235).
  Every value must be within −48…180 °C.
- If all four are refused, the gearbox is marked "none" and not asked again until the worker restarts (each page
  open). A link failure (-1) or a MOST miss (-3) changes nothing and behaves as today (30 s pause on MOST).
- 8HP cars: one request per read, exactly as today.

## Approaches
- Read `22 F150` first and pick by job-file index — one more request type, still needs a fallback. Not chosen.
- **Try in order and remember (chosen):** no extra request on 8HP cars, works without knowing the index list.

## Not covered / risk
- No DCT car has been tested; DCT over MOST (no cable) is unproven.
- `4205` (7DCT unit temperature) is not used, so the DME's `4205` decode is untouched.
- Tests: tests/test_transport.py drives the real collector with a fake gateway (M DCT, 7DCT, old M DCT, none, and
  "remembered"). warm_worker.c only swaps its gearbox read for the shared one (one line).
