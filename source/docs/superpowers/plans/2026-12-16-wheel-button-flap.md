# Steering-wheel button for the exhaust flap - Implementation Plan

> Native execution in this session (owner: "Yes, build both"; no subagents in this fork). Checkbox steps.

**Goal:** Step 1: a read-only listen test that shows which steering-wheel presses reach our process. Step 2: an MCodes
switch "Wheel button" that, once taught a button, toggles the exhaust flap Force open <-> Car controls on a 1.5 s hold,
with no app open.

**Architecture:** Pure learn/hold logic in `src/wheel_hold.c`; `most_vehicle.c` gains `wheel_listen()` (the DSI client
the tyre probe uses, passing every non-05.00 message to a callback); `mcodes-qnx` gains `--wheel-probe`,
`--wheel-learn`, `--wheel <key>`; the MCodes plugin runs the listener as a second child and does the flap itself
(one place for the MHDLive check, the 15 s re-send and the flap hold).

**Spec:** `docs/superpowers/specs/2026-12-16-wheel-button-flap-design.md`

## Global Constraints
- Nothing is sent on MOST by the listener: no Get, no Notification Set. The flap uses the existing `--flap` job.
- No commits without the owner's yes (CalgonDD, no co-author line). Nothing to GitHub.
- Flap modes: 0 Car controls (Disabled), 1 Force open, 2 Force closed. Files `/var/opt/hmi/data/ID5/MCodes-flap-mode`,
  `MHDLive-exhaust` (2 or 3 = MHDLive forcing: never force).
- New saved key file: `/var/opt/hmi/data/ID5/MCodes-wheel` (one line, e.g. `15 02 516 C 2 0000`; missing = Off).
- Hold rule: a hold is the payload differing from the learned idle payload for >= 1500 ms. Learning accepts a change
  that lasted 1500-6000 ms and returned to the exact idle payload, on a function steady >= 2000 ms before it.

## Review Focus
- A function that changes on its own (a counter, a sensor) must never be learned as the button.
- A tap (< 1.5 s) must never move the flap; one long hold moves it once, not every tick.
- MHDLive forcing the exhaust: a wheel hold must not force the flap (shows the same message as the page).
- The listener exiting (DSI gone) must not leave the plugin spinning: restart after 10 s, never faster.
- Turning the tile Off with the flap forced hands it back (mode 0).

---

### Task 1: Learn and hold logic
**Files:** Create `src/wheel_hold.h`, `src/wheel_hold.c`, `tests/test_wheel_hold.c`; Makefile target
`build/test-wheel-hold` added to `test:`.
**Produces:**
- `struct wheel_key { uint8_t fb, inst, op, len; uint16_t fkt; uint8_t idle[8]; };`
- `int wheel_key_format(const struct wheel_key*, char *out, size_t cap)` / `int wheel_key_parse(const char*, struct wheel_key*)` (1 ok)
- `struct wheel_learn` + `void wheel_learn_init(struct wheel_learn*)`,
  `int wheel_learn_msg(struct wheel_learn*, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n, uint64_t ms, struct wheel_key *out)` (1 = learned)
- `struct wheel_watch` + `void wheel_watch_init(struct wheel_watch*, const struct wheel_key*)`,
  `int wheel_watch_msg(struct wheel_watch*, fb, inst, fkt, op, p, n, ms)` and `int wheel_watch_poll(struct wheel_watch*, uint64_t ms)` (1 = HOLD, once per hold)
- [ ] Tests: 05.00 never learned; 2 s hold after 3 s steady learned with the right key; 0.5 s tap and 7 s change not
  learned; a function changing every 300 ms not learned; key text round-trips; watch: hold fires once at 1500 ms via
  poll (event-style messages), re-arms on idle, a 1 s tap never fires, other functions ignored. RED, then GREEN.

### Task 2: Listener and probe
**Files:** `src/most_vehicle.c/.h` (`int wheel_listen(unsigned seconds, wheel_fn fn, void *u, int print, const volatile sig_atomic_t *stop)`,
seconds 0 = until stop; print=1 prints `WHEEL registry <addr> key <fbinst>` lines and `WHEEL +ms fb.inst.fkt op len hex`);
`src/collector.c` DIAG_ONLY: `--wheel-probe` (40 s, print), `--wheel-learn` (20 s, prints `LEARNED <key>` or
`NOTHING`), `--wheel <key>` (until stopped, prints `HOLD` per hold) - handled before any gateway work;
build.sh line 67 and Makefile mcodes targets link `src/most_vehicle.c src/wheel_hold.c`.
`install.go`: section "wheel" after "tyres", runs `MCodes/mcodes-qnx --wheel-probe` like the tyres section; NOT in
`saveDiagPass2`.
- [ ] Test in tests/test_most_vehicle.c: registry + a 15.02 message + a 05.00 message delivered; callback sees only the
  15.02 one; no request sent. Go: the section exists, names the press order, is not in saveDiagPass2.

### Task 3: MCodes plugin and page
**Files:** `src/mcodes.cpp`, `tools/make_mcodes_fullscreen.py`, `tools/make_drive_apps.py` (MCodes design: action 34,
text model 79), `private/test_mcodes_page.cpp`.
- Place 12 "Wheel button" on page 104 at (440, 330, 400, 56), picture `kFsTileImage0+15`; texts 77/78 move up a row,
  79 under the tile; action 34; knob handler 12.
- Tile: Off -> learning (`--wheel-learn`; text "Hold the steering-wheel button for 2 s") -> On (key saved, watcher
  started) / back to Off with "No button heard". On -> Off: watcher stopped, key file removed, flap handed back if forced.
- Watcher: second child + pipe; started 5 s after onInit when a key is saved; restarted 10 s after it ends; drained
  every tick (tick kept alive while it runs, at the idle 250 ms). `HOLD` -> `chooseFlap(flapMode_ ? 0 : 1)`, the
  shared body of selectFlap (MHDLive check, busy queue).
- [ ] Page tests: tile press starts the learner; LEARNED saves the file and starts `--wheel <key>`; HOLD forces open,
  next HOLD hands back; MHDLive forcing blocks it; Off stops it and releases; saved key starts the watcher after 5 s
  at onInit; a dead watcher restarts after 10 s, not before.

### Task 4: Whole check
- [ ] Full native suite, Go tests, QNX car build + stage, previews of page 104, notes in ID6Memory.md and PROJECT_STATUS.md.
