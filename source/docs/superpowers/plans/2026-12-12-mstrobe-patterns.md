# MStrobe 40 patterns, more lamps and cars, M2 Competition Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** MStrobe plays 40 patterns (10 existing, 30 new), chosen from a new patterns page. The patterns use each car's lamps through a lamp-role engine that covers FEM+REM, BDC, FRM3 and LED headlight modules, over HSFZ and MOST. The M2 Competition is added as a car picture.

**Architecture:**
- Patterns are written over **roles** (high beam L, brake R, ...), not module ids.
- A per-family map turns each role into one output and its request bytes, with a fallback chain.
- The worker takes a pattern id 0–39. Ids 0–3 keep today's timed D542 path. Ids 4–39 run through the role engine.
- The plugin gains page 101 (the patterns page). Page 100 swaps REAR for PATTERNS.

**Tech Stack:** C99 worker, C++03 plugin, Python 3 generators and host tests, the fake HSFZ gateway in `tests/test_mstrobe.py`, and the fake MOST (`tests/fake_dme.c`).

**Spec:** `source/docs/superpowers/specs/2026-12-12-mstrobe-patterns-design.md`. It has the pattern table, the role table and "Calls made after the builder check". Read all of it. This plan does not repeat the pattern descriptions.

Paths are relative to `source/native/` unless they start with `source/`.

## Global Constraints

- **Dipped beam is never pulsed or switched on, on any car:**
  - FEM/BDC: D542 0x03 and outputs 0x01/0x02.
  - FRM3: D542 0x01 and outputs 0x04/0x05.
  - FLM02: function 0x05.
  - 0xFE is never used to switch on, and the hand-all-back `2F 45 01 00 FE` is never sent.
- **A family may only send ids that are in its role map.** The map is the allow-list.
- **Every "on" is followed by its "off"**, on Stop, on SIGTERM, on a refusal and on a lost link. Control is always handed back the family's way.
- **Family A (car-proven) must stay byte-identical for patterns 0–9:**
  - FEM `2F 45 01 03 <id> <0|1>`, hand back `2F 45 01 00`;
  - REM `2E 45 01 <id> <0|1>`.
- **BDC hand-back:** at the end, `2F 45 01 00 <id> 00` for each output used, then `2F 45 01 00`. A wrong-length refusal of either is ignored.
- **FRM3 (0x72):**
  - on `2F 01 <id> 03 64`, off `2F 01 <id> 03 00`, hand back `2F 01 <id> 00`;
  - `10 03` first, tester present during the run, `10 01` at the end;
  - ids from BMW's `ID` column only.
- **FLM02 0x43/0x44:**
  - detect with `22 D7 A7`;
  - `2E D6 DC 00 <fn> 01` / `00`, with fn 0F high, 33 DRL, 35 side light, 34 cornering, 49 front indicator;
  - `10 03` / `10 01`.
- **TMS 0x41/0x42:**
  - detect with `22 DF 0B`;
  - `2E DF 0B <ch> 01` / `00`, with ch 06 side marker, 07 accent, 09/0A DRL;
  - `10 03` / `10 01`.
- **Timing floor:** no step shorter than 50 ms on and 40 ms dark. Each pattern lasts 6–20 s.
- **A refused optional lamp falls back.** NRC 0x31 or 0x12 marks that output not fitted for the run and uses the role's fallback. Any other NRC, or a lost link, ends the pattern cleanly.
- **On BDC cars,** a `22 4500` byte is only trusted for ids below 0x10.
- **New tile names have no "..."** (owner, 2026-12-12), so the tile reads "PATTERNS".
- **Never copy third-party shows.** `Boring_Lights_Shows.md` names, sequences and timings are not used. Only command bytes come from `New Lights_Command_Reference.md`.
- **QNX -Werror:** static header helpers need `__attribute__((unused))`.
- **Suite:** run `make test PYTHON=C:/Python315/python.exe`, then grep for `assertion .* failed` (MSYS exits 0 on a failed assert).
- **Commits are local and only after the owner approves:** CalgonDD author, no co-author line, nothing pushed.
- **Depends on the MService plan, Task 4:** `fake_dme_raw("EE/hex", ...)`, the per-ECU fake MOST. If that isn't merged yet, do that task's fake change first, here, unchanged.

## Rulings made while planning

- **Pattern ids:** the worker takes `0`–`39` as one or two digits. One-digit ids keep their meaning.
- **Randomness:** a 32-bit xorshift is seeded from `MSTROBE_SEED` when it is set (host tests), else `time ^ pid`.
- **Fast test builds:** `-DMSTROBE_TIME_DIV=20` divides every sleep. It is used by `build/mstrobe-fast` and `build/mstrobe-most`. The shipped build uses 1. Request bytes are unchanged.
- **Cornering (FEM/BDC):** the D542 timed function `09`/`0A`, with duration = the step's on time. That is the only new D542 use.
- **Morse Badge:** the installer writes `MStrobe-badge` into MStrobe's and M Apps' plugin folders, next to their `mstrobe-qnx` (like `gateway-ip.txt`; ruling 2026-12-12, was `ID6_DATA_ROOT/MStrobe-badge`), one line in `[A-Z0-9]{1,6}`. The worker uses `M` when the file is missing or invalid. Badges by car:

  | Car | Badge |
  |---|---|
  | M240i | M240I |
  | M140i | M140I |
  | M2 Competition | M2 |
  | M3, M4, M5, M6 | M3, M4, M5, M6 |
  | 750i | 750I |

## Review Focus

1. **Stop pressed in the first 100 ms of a pattern, before any lamp went on.** Expect no "off" sent for lamps never switched on, the hand-back still sent, and the result `D`. Test: `test_stop_before_first_step_hands_back` (Task 2).
2. **A car where every role of a new pattern reads FF or is refused.** Expect the pattern to end `L` (no selected lamp supported) with everything off. It must not spin through the steps sending nothing for 20 s. Test: `test_pattern_with_no_usable_lamp_ends_L` (Task 4).
3. **A badge file with lowercase letters, spaces, more than 6 characters or no newline.** Expect "M", or the uppercased valid part; never a crash or an empty Morse. Test: `test_badge_file_variants` (Task 4).
4. **FRM3 asked for patterns 0–3 after this change.** Expect today's timed path, byte-identical, with no `2F 01` sent. Test: `test_frm3_timed_patterns_unchanged` (Task 2).
5. **A worker argument of `40`, `07` or `4a`.** Expect exit 2 and nothing sent. Test: `test_pattern_id_bounds` (Task 4).

---

### Task 1: Pin today's behaviour (golden request logs)

**Files:**
- Create: `tests/golden/mstrobe/` with one `<pattern>_<car>.txt` per case, holding the gateway's request list, one hex line each.
- Modify: `tests/test_mstrobe.py`. Add a new `GoldenTest` class, and `GOLDEN=write` to regenerate.

**Interfaces:**
- Produces: `golden(pattern, car_kind) -> list[str]` and the files.
  - The car kinds are `fem` (today's `car()`), `fem_rear2e` (`car(rear="2e")`), `bdc` and `led` (as in `MultiCarTest`), and `frm3`.
  - Later tasks assert against `fem*` unchanged.
  - Only Task 2 may change `bdc`, by appending the hand-back lines, and must ledger it.

- [ ] **Step 1: Write `GoldenTest.test_patterns_match_golden`.** For patterns `0`–`9` × the 5 car kinds, run `UNGATED`, then compare `gw.requests` (hex) with the file. When `GOLDEN=write` is set, write the file instead.
- [ ] **Step 2: Generate the files** from today's code with `GOLDEN=write`, and read three of them by eye. Check for `2F450103...`, `2F4501 00`, REM `2E4501...`, and FRM3 `X` cases with no switching.
- [ ] **Step 3: Run the test without `GOLDEN`.** Expect OK. This is a characterisation test, so it passes now on purpose.
- [ ] **Step 4: Commit**: `git commit -am "MStrobe: golden request logs for patterns 0-9"`

---

### Task 2: The lamp-role engine, with FRM3 per side and BDC hand-back

**Files:**
- Create: `src/mstrobe_roles.h`: roles, per-family maps, fallbacks, layer per role.
- Modify: `src/mstrobe_worker.c`:
  - patterns 4–9 rewritten over roles;
  - `side_set` and `usable` become role based;
  - FRM3 per-side, the refusal fallback, the BDC double hand-back.
- Modify: `tests/test_mstrobe.py` (new tests), `Makefile` (header in `HEADERS`).

**Interfaces:**
- Produces:
  - `enum role { R_HB_L, R_HB_R, R_IND_FL, R_IND_FR, R_MIR_L, R_MIR_R, R_DRL_L, R_DRL_R, R_ANGEL_L, R_ANGEL_R, R_SIDE_L, R_SIDE_R, R_MARK_L, R_MARK_R, R_DESIGN_L, R_DESIGN_R, R_PARK_L, R_PARK_R, R_FOG_L, R_FOG_R, R_TAIL_L, R_TAIL_R, R_BOOT_L, R_BOOT_R, R_BRAKE_L, R_BRAKE_R, R_BFL_L, R_BFL_R, R_RFOG_L, R_RFOG_R, R_REV_L, R_REV_R, R_IND_RL, R_IND_RR, R_PLATE, R_CHMSL, R_CORNER_L, R_CORNER_R, R_COUNT }`. A step's lamps are a `uint64_t` mask of `1ull << role`.
  - `struct role_step { uint64_t on; unsigned short on_ms, gap_ms; }`.
  - `unsigned role_output(int family, unsigned role)`. It returns the output code (`REAR_BIT` for rear-module ids, as today), or 0 when the family has none.
    - Family A and B follow the spec's role table.
    - Family D follows the spec's FRM3 list in "Calls made after the builder check". `R_HB_*` and `R_CORNER_*` are 0B/0C there.
  - `const unsigned char *role_fallbacks(unsigned role)`: a 0xFF-terminated list of roles, in the spec's order.
  - `unsigned role_layer(unsigned role)`: the layer bit, using today's `layer_bit` values plus the spec's "nearest layer" rule.
  - In the worker: `static unsigned char role_show(struct diag_link *link, const struct role_step *steps, unsigned count, unsigned repeats)`. It returns today's result bytes (`D`, `K`, `L`, `N`, ...).
- Behaviour:
  - Patterns 4–9 become `role_step` tables with today's timings.
  - Custom (9) keeps its overlay (`side_overlay`), with roles inside.
  - FRM3 no longer answers `X` for 4–9.
  - A role with no usable output (map gives 0, FF in `22 4500`, or refused with NRC 31/12) tries its fallbacks in order, then is skipped.

- [ ] **Step 1: Write the failing tests:**
  - `test_family_a_patterns_still_match_golden`: the Task 1 goldens for `fem` and `fem_rear2e` are unchanged.
  - `test_bdc_hands_back_per_output_then_all`: the `bdc` request log is the golden plus, at the end, `2F45010012 00`-style lines for each output used, then `2F450100`.
  - `test_frm3_wigwag_uses_2f01_and_session`:
    - The FRM3 fake accepts `2F01`.
    - The log is: `1003` first; then `2F010B0364`, `2F010B0300`, `2F010C0364`, `2F010C0300`, ...; then `2F010B00`, `2F010C00`; then `1001`.
    - No `2F0104` or `2F0105` anywhere.
  - `test_frm3_timed_patterns_unchanged`: patterns 0–3 on `frm3` match the golden.
  - `test_other_refusal_still_ends_cleanly`: NRC 0x22 on 0x12 gives today's `N` path, with everything off and the hand-back sent.
  - `test_stop_before_first_step_hands_back`: SIGTERM 50 ms after start. Expect no `...01` "on" without its "off", the hand-back present, and the exit code as in today's SIGTERM test.
  - `test_no_dipped_beam_ever`: across every request of every case in this class, none matches `2F45010301`, `2F45010302`, `2F010403`, `2F010503`, `2E45010[12]`, or FE with 01.
- [ ] **Step 2: Run them and check that they fail.**
  - Run: `make build/mstrobe && C:/Python315/python.exe -B tests/test_mstrobe.py GoldenTest MStrobeTest MultiCarTest RoleTest`
  - Expected: the FRM3 and BDC tests fail (`X` result, no per-output hand-back).
- [ ] **Step 3: Implement `src/mstrobe_roles.h` and the worker changes.** Keep `lamp_allowed()` as the final check before every send, and extend it with FRM3 0x04/0x05.
- [ ] **Step 4: Run them and check that they pass.** Run the same command, plus the full `make test` and the assert grep.
- [ ] **Step 5: Commit**: `git commit -am "MStrobe: lamp-role engine; FRM3 per side; BDC per-output hand-back"`

---

### Task 3: The LED headlight modules (FLM02, TMS)

**Files:**
- Modify: `src/mstrobe_roles.h`. Add the LED fallback entries: high beam → FLM02 0F, DRL → 33, side light → 35, cornering → 34, front indicator → 49, side marker → TMS 06, DRL part → TMS 09/0A.
- Modify: `src/mstrobe_worker.c`:
  - `detect_led()` runs once per run with reads only, after `detect()`;
  - send through `2E D6 DC` / `2E DF 0B`;
  - `10 03` before the first LED switch, and `10 01` at the end, per module used.
- Modify: `tests/test_mstrobe.py`. The `Gateway` fake answers 0x41–0x44 when asked to.

**Interfaces:**
- Consumes: Task 2's `role_output`, `role_fallbacks` and `role_show`.
- Produces: `static int led_set(struct diag_link *link, unsigned role, unsigned on)`. It returns 0 when accepted; −1 when there is no LED module for that role; otherwise a negative code, as `output_set` does.
- LED outputs are tried **only as a fallback:** when the role's FEM/BDC output is 0, reads FF, or is refused with NRC 31/12.

- [ ] **Step 1: Write the failing tests:**
  - `test_led_car_without_fl_outputs_uses_flm02_high_beam`:
    - BDC car whose 0x07/0x08/0x12/0x13 read FF; FLM02 answers `22D7A7` at 0x43 and 0x44.
    - Wig-wag (4) sends `1003` to 0x43, then `2ED6DC000F01` / `2ED6DC000F00`, alternating 0x43/0x44, then `1001` to both.
  - `test_led_never_function_05`: across all LED tests, no `2ED6DC0005`.
  - `test_no_led_module_no_led_requests`: today's `car()` gives no request to 0x41–0x44 other than the detect reads.
  - `test_tms_side_marker_fallback`: BDC with marker 0x32 reading FF, and TMS answering at 0x41. A step using `R_MARK_L` sends `2EDF0B0601` / `00` to 0x41.
- [ ] **Step 2: Run them and check that they fail.** Expected: no 0x43 requests.
- [ ] **Step 3: Implement it.**
- [ ] **Step 4: Run them and check that they pass,** with the goldens still matching. Then run the full suite.
- [ ] **Step 5: Commit**: `git commit -am "MStrobe: LED headlight modules as role fallbacks"`

---

### Task 4: The 30 new patterns

**Files:**
- Create: `src/mstrobe_patterns.h`. It holds the steps of ids 10–39 and `pattern_step`.
- Modify: `src/mstrobe_worker.c`:
  - two-digit ids;
  - the badge file;
  - seeding;
  - `MSTROBE_TIME_DIV`;
  - the `L` result when a pattern has no usable lamp.
- Create: `tests/test_mstrobe_patterns.c`.
- Modify: `Makefile`. Add `build/test-mstrobe-patterns`, add `build/mstrobe-fast` (`-DMSTROBE_TIME_DIV=20`), and wire both into `test`.
- Modify: `tests/test_mstrobe.py` (a new `NewPatternTest` class).

**Interfaces:**
- Consumes: Task 2's roles, `struct role_step` and `role_show`.
- Produces:
  - `int pattern_step(unsigned id, unsigned i, uint32_t *rng, const char *badge, struct role_step *out)`. It returns 1 with step `i` of pattern `id` (10–39), or 0 after the last step. Random patterns draw only from `*rng`.
  - `const char *pattern_name(unsigned id)`: the spec's names for 0–39.
  - `unsigned pattern_tab(unsigned id)`: 0 CLASSIC, 1 EMERGENCY, 2 QUICK, 3 MOVING, 4 CALM, 5 PLAY, as the spec's Category column.
- Each pattern's steps follow its approved one-line description in the spec. The exact timings are the builder's choice, within the constraints. Morse uses: a dot is one unit, a dash is three units, the gap between parts is one unit, the gap between letters is three units, and one unit is 150 ms. Birthday follows the song's rhythm only (public domain).

- [ ] **Step 1: Write the failing C tests** in `tests/test_mstrobe_patterns.c`:

```c
for (unsigned id = 10; id < 40; ++id) {
    uint32_t rng = 1; struct role_step s; unsigned i = 0, total = 0;
    while (pattern_step(id, i, &rng, "M240I", &s)) {
        assert(s.on_ms >= 50 && s.gap_ms >= 40);
        assert(s.on >> R_COUNT == 0);
        total += s.on_ms + s.gap_ms; ++i;
    }
    assert(i > 0 && total >= 6000 && total <= 20000);
    assert(pattern_name(id) && pattern_tab(id) <= 5);
}
/* deterministic with a fixed seed, different with another */
/* tab counts: CLASSIC 5, EMERGENCY 5, QUICK 8, MOVING 7, CALM 8, PLAY 7 */
/* Morse Badge "M2": first steps are dash dash (on 450), letter gap 450, then ..--- */
```

- [ ] **Step 2: Write the failing worker tests** in `NewPatternTest`, using `build/mstrobe-fast`:
  - `test_every_new_pattern_every_family`: ids 10–39 × the `fem_rear2e`, `bdc`, `frm3` and `led` cars, with `MSTROBE_SEED=7`. Check:
    - the result is `D` or `K`;
    - every id sent is in that family's map;
    - every on has its off;
    - the hand-back is present;
    - no dipped-beam match (reuse Task 2's helper).
  - `test_pattern_with_no_usable_lamp_ends_L`: a `bdc` car with every output reading FF and refusing with NRC 31, running id 25 (Firefly). The result is `L` within 2 s of the fast build.
  - `test_badge_file_variants`:
    - `MStrobe-badge` = `m2\n`, `M2`, `M 2`, `TOOLONG7` and an empty file.
    - The first 3 steps of id 37 match the Morse for `M2`, `M2`, `M2`, `M` and `M` respectively. Invalid content falls back to `M`; lowercase is uppercased; the space is dropped.
  - `test_pattern_id_bounds`: `40`, `07`, `4a`, `-1` and `100` exit 2 with no request sent.
  - `test_refused_optional_lamp_falls_back`: the BDC fake refuses `2F45010330` (angel eye L) with NRC 31. Id 30 (Paddock Wink) then switches `R_DRL_L` (`2F45010303..`) instead and ends `D`. Task 2 builds the fallback; this is its first pattern that needs it.
- [ ] **Step 3: Run them and check that they fail.** Expected: `pattern_step` is undeclared, and the worker exits 2 for `10`.
- [ ] **Step 4: Implement it.**
- [ ] **Step 5: Run them and check that they pass.** Then run the full suite and the assert grep.
- [ ] **Step 6: Commit**: `git commit -am "MStrobe: 30 new patterns (ids 10-39)"`

---

### Task 5: Every pattern over MOST

**Files:**
- Modify: `tests/fake_most_mstrobe.c`. Add `ID6_FAKE_MOST` = `fem`, `bdc`, `frm3` and `led`. They use `fake_dme_raw("40/...")`, `("72/...")`, `("43/...")` so that each module answers as itself.
- Modify: `Makefile`. `build/mstrobe-most` gets `-DMSTROBE_TIME_DIV=20`.
- Modify: `tests/test_mstrobe.py`. Add a new `MostPatternTest` class.

**Interfaces:**
- Consumes: the MService plan's Task 4 ECU-aware fake (see Global Constraints), and Tasks 2–4.

- [ ] **Step 1: Write the failing tests:**
  - `test_every_pattern_over_most`: ids 0–39 on `fem` and `bdc` over the fake MOST, with no gateway. Each run reports `O`, then the same checks as `test_every_new_pattern_every_family`.
  - `test_frm3_and_led_over_most`: ids 4, 18 and 24 on `frm3` and `led`.
  - `test_most_stall_mid_pattern_ends`: the fake goes silent after request 20. Everything is off where the link allows, the process ends within 30 s, and the result is `N` or `G`.
- [ ] **Step 2: Run them and check that they fail.** Expected: 0x40 never answers, so the result is `U`.
- [ ] **Step 3: Implement the fake modes.** The worker should need no change; if it does, ledger it.
- [ ] **Step 4: Run them and check that they pass,** then run the full suite.
- [ ] **Step 5: Commit**: `git commit -am "MStrobe: all patterns over the fake MOST"`

---

### Task 6: The patterns page and the main page

**Files:**
- Modify: `tools/make_mstrobe_fullscreen.py`:
  - page 100 `TILES = ["FRONT", "UK COVERT", "CUSTOM", "PATTERNS", "STOP"]` and `ACTIONS = [20, 22, 23, <goto 101>, 24]`;
  - page 101 has a "Choose a pattern" title, 6 tabs, a 3×3 grid, BACK and STOP;
  - the layout is the approved preview's (`D:\BMW APP DEV\Previews\MStrobe_patterns_2026-12-12\`, the script `scratchpad/mstrobe_preview.py`): tabs 220×54 at x=40, y=92+62i; grid tiles 300×74 at x=300 with a 16 px gap; BACK at (300,380); STOP at (932,380).
- Modify: `src/mstrobe.cpp`:
  - page 101 handlers;
  - tab state (`tab_`, last used tab kept);
  - grid slot to pattern id through the generated table;
  - starting a pattern from 101 goes to page 100, then `spawn(kPattern, "<id>")`;
  - opening 101 stops a running pattern (the same path as leaving page 100).
- Modify: `plugin/MStrobe.xml` (generated).
- Regenerate: the images zip and the pack. Each grid tile needs a picture per pattern (40) and each tab one per state.
- Modify: `tests/test_mstrobe_page.cpp`, or the existing plugin test for MStrobe. Check `Makefile` for its name.
- **M Apps (owner, 2026-12-12: "make sure it goes into M Apps"):** M Apps has its own MStrobe page (`src/mapps.cpp`, `tools/make_mapps.py`, MStrobe at OFFSET 9000, page box (75,50,1205,448), its own `mapps-screen-qnx`). Give it the same main tiles, patterns page, tabs and pattern ids. Fit the layout inside M Apps' page box, to the right of the strip. Model, action and image ids get M Apps' MStrobe offset. Extend the M Apps page test (`tests/test_mapps*`) with the same cases as `tabs_switch_grid`, `grid_press_returns_to_100_and_starts` and `main_tiles`. Write previews to `...\built\MApps_*.png`.

**Interfaces:**
- Consumes: Task 4's `pattern_name` and `pattern_tab`. The generator holds the same 40 names and tabs in Python. A test checks that the two match, by compiling a tiny dump of `pattern_name`/`pattern_tab`, or by parsing `mstrobe_patterns.h` with a regex.
- New ids: actions `40`–`48` (grid slots 0–8), `50`–`55` (tabs), `56` (BACK), and `24` (STOP, the same as today).
  - Keep the handlers for 21 (REAR) and 27–32 (the OPTION menu) as they are.
  - Models and images come from a free range. Add a generator assert that no id collides with the existing ones.

- [ ] **Step 1: Write the failing page tests:**
  - `patterns_tile_opens_101`.
  - `tabs_switch_grid`: the EMERGENCY tab shows Wig-wag, Side chase, Police, UK Covert X and Rear wig-wag in slots 0–4. Slots 5–8 are blank and pressing them does nothing.
  - `grid_press_returns_to_100_and_starts`: on QUICK, slot 1 (SOS) gives page 100 and a worker started with `"11"`.
  - `opening_101_stops_running_pattern`.
  - `last_tab_remembered`.
  - `names_match_worker`: the generator's table equals `pattern_name`/`pattern_tab`.
  - `main_tiles`: page 100 shows FRONT, UK COVERT, CUSTOM, PATTERNS and STOP, with knob order left to right.
  - `no_dots_in_new_tile_names`.
- [ ] **Step 2: Run them and check that they fail.**
- [ ] **Step 3: Implement it.** Regenerate. Write previews of 100 and of 101 with each tab to `D:\BMW APP DEV\Previews\MStrobe_patterns_2026-12-12\built\`, for the owner.
- [ ] **Step 4: Run them and check that they pass,** then run the full suite.
- [ ] **Step 5: Commit**: `git commit -am "MStrobe: patterns page (6 tabs, 3x3 grid)"`

---

### Task 7: The M2 Competition car, and the badge file from the installer

**Files:**
- Modify: `tools/mstrobe_cars.py`:
  - add `("M2_Competition", "M2 Competition")` to `CHOICES`;
  - add a `CARS["M2_Competition"]` entry. Measure its lamps on `art/mstrobe_cars/M2_Competition.webp` the same way as the other six (`source/docs/mstrobe_car_choice/source/fit_cars.py`; add the name there too).
- M Apps: the installer already swaps the chosen car into M Apps' images too (`mstrobeCarFiles`); add a Go test that M2_Competition is swapped into M Apps' files.
- Modify: `source/web/app.js` `MSTROBE_CARS`, `source/install.go` `mstrobeCars`, and `source/tools/stage_payload.py` `CARS`.
- Modify: `source/install.go`. When MStrobe is installed, write `MStrobe-badge` with the chosen car's badge (see Rulings) under the data root, next to the other MStrobe data. Do this the same way the installer already writes per-app data files; find the existing mechanism, don't add a new one.
- Test: the installer's Go tests for the car choice (`go test ./...` in `source/`) and `stage_payload.py --check`.

**Interfaces:**
- Consumes: Task 4's badge file format.

- [ ] **Step 1: Write the failing tests:**
  - a Go test that `M2_Competition` is accepted and staged;
  - a Go test that the badge file content is `M2\n` for that car and `M240I\n` for the default;
  - a Python check in `mstrobe_cars.py`'s own self-test (if it has none, add an assert block) that every name in `CHOICES` has a `CARS` entry (except the default M240i) and a picture.
- [ ] **Step 2: Run them and check that they fail.**
- [ ] **Step 3: Implement it.** Generate the M2 pictures. Write `D:\BMW APP DEV\Previews\MStrobe_cars_M2_2026-12-12\` previews (all lamps off, and each layer lit) for the owner.
- [ ] **Step 4: Run them and check that they pass.** Then:
  - run the full native suite and `go test ./...`;
  - run the QNX build: copy native to `/c/qnxbuild/native_g_mstrobe`, `rm -rf build`, then `export PATH=/c/QNX650/host/win32/x86/usr/bin:/c/tools/msys64/usr/bin:$PATH && sh build.sh`, and expect exit 0;
  - copy `out/*-qnx` and `out/*.so` back;
  - run `stage_payload.py` and `--check`, and expect "Verified all 15 app payloads and the ARM helper."
- [ ] **Step 5: Commit**: `git commit -am "MStrobe: M2 Competition car picture; badge file for Morse Badge"`
- [ ] **Step 6: Hand over to the owner:**
  - the previews (pages and M2);
  - the car test in the spec: F22, cable then MOST, every tab, Stop mid-pattern, then a pull.
  - No release until the owner says so.
