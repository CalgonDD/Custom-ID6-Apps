# BM3 and MGFlasher Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Two new iDrive apps, BM3 (bootmod3) and MGFlasher (MG Flasher Custom Code 7.3), built like MService/MHDLive, released untested for users to test.

**Architecture:** Per app: a pure protocol module (request bytes, parsing, rules; host-tested), a one-shot worker over `diag_link` (prints one result line), a thin plugin that starts the worker from `tick()` and draws a full-screen tile page through the shared `dash-screen-qnx`, and a generator that writes the pack, XML and header. Installer, build and docs integration last.

**Tech Stack:** C99 (workers, protocol), C++98 plugins (`-fno-exceptions -fno-rtti`), Python 3 generators (PIL), Go installer, QNX 6.5.0 ARM cross build, MSYS2 host tests.

**Spec:** `source/docs/superpowers/specs/2026-12-09-bm3-mgflasher-design.md` (approved 2026-12-09). Upstream bytes: `D:\BMW APP DEV\Reference\iDriveDeck_9ded391_source` (MIT, read only).

## Global Constraints

- Never run installs, SSH or vehicle commands. Host tests only.
- Never change `Projects/ID6_App_Installer` (the Private Build); it is briefed in Task 9.
- **No commits or pushes** without the owner's explicit approval (overrides this skill's "Commit" steps: each task ends with a checkpoint instead). Commits, when approved: author CalgonDD <361326359+CalgonDD@users.noreply.github.com>, no co-author line.
- Nothing is sent to the DME until the user answered **Yes** to "Does this car run bootmod3?" / "Does this car run MG Flasher Custom Code 7.3?" (saved).
- BM3: no `3D`/`3E`/`2E`/`2F` before a `BM3_` marker is read; maps and burbles only with exactly one matching ROM row; plain `23 14 <addr> FF` read before any `2C`; F301 cleared (`2C 03 F3 01`) right after a `2C` define; no S55 flap fallback bytes ever.
- MGF: no `2E` without a valid current value read first; NRC 69 = refused; Gen 1 radiator refused; HSFZ only.
- Freeze rules: no screen writes in handlers; writes only from `tick()`; `kSettleMs` 1500 after a page change, `kQuietMs` 400 after a press; `hmi_rescue.h`; `trace_update()`; one worker at a time; a write is never killed.
- Our own names and art. Footer: "Not made or supported by bootmod3" / "...by MG Flasher". MIT notices kept in every file with upstream bytes or tables.
- Connector ids: BM3 251, MGFlasher 252. Saved files under `/var/opt/hmi/data/ID5/` (`BM3-*`, `MGFlasher-*`), removed by Uninstall.
- Ethanol override % in steps of 5; antilag 1500-6000 rpm in steps of 500.
- Files keep their existing line endings; new files LF.

## Review Focus

1. **DME asleep / no reply on page open** (ignition just on, gateway not up) - expect "No reply from the DME - try again with the ignition on", tiles from last-known files marked "last known", nothing written. Test in Task 3 and Task 6 (worker: no reply -> exit line `ERROR no reply`, no further requests).
2. **Marker read refused on all four addresses** (S55 and others) - expect "No bootmod3 marker found - send diagnostics", every control greyed out, F301 cleared if it was defined. Task 3 test `test_all_addresses_refused_clears_f301`.
3. **User presses many tiles quickly during a write** - expect only the first runs, later presses ignored with "Busy", no queued writes. Tasks 4 and 7 page tests (20 presses in one tick = 1 worker).
4. **MG profile file damaged or the user picked the wrong generation** - expect nothing sent (damaged) or "Cannot read a valid current setting. Nothing sent." Task 6 tests `test_damaged_profile_sends_nothing`, `test_out_of_range_read_sends_nothing`.
5. **Page left while the flap is forced** - expect flap auto sent once, and the 1 s re-send stops. Task 4 page test `flap_released_on_leave`.

---

### Task 1: Page previews (owner approval gate)

**Files:**
- Create: `D:\BMW APP DEV\Previews\BM3_MGFlasher_2026-12-09\preview_bm3_mgf.py` and its PNGs

- [ ] **Step 1:** Using `Projects/ID6_App_Installer/design/mservice/preview_mservice_v2.py` helpers (as `Previews/MService_units_2026-12-09/units_tile_preview.py`), draw: BM3 tune question page; BM3 main page identified (ROM `R4C9H5V02` supported, map 2 active, flap Auto, sound On, burbles Off); BM3 "No bootmod3 marker found" (all greyed); BM3 "ROM not supported" (maps/burbles greyed, flap/sound live); MGF tune question + generation page; MGF page 1 (Map 0-4, Exhaust OEM/Closed/Open, Burbles OEM/App/L1/L2/L3/Off, Max Cooling, Valet); MGF page 2 (Antilag -/+ 500 rpm, Ethanol override On/Off and -/+ 5 %, Radiator OEM/Closed/Open, ethanol content in the bar). Footer text per Global Constraints. No upstream logos.
- [ ] **Step 2:** Run it; check every PNG by eye (Read tool) for clipped text.
- [ ] **Step 3:** Send the PNGs to the owner. **Stop until the owner approves the look.** Later tasks use the approved layout's coordinates.

### Task 2: BM3 protocol module

**Files:**
- Create: `native/src/bm3_profiles.h` (copied from `Reference/.../source/native/src/workers/bm3_profiles.h`, MIT header kept, plus a line naming commit 9ded391), `native/src/bm3_proto.h`, `native/src/bm3_proto.c`
- Test: `native/tests/test_bm3_proto.c`; Makefile target `build/test-bm3-proto` added to `test:`

**Interfaces:**
- Produces:
  - `enum { BM3_MARKER_SIZE = 255 };`
  - `int bm3_match(const unsigned char *marker /*255*/);` -> profile index, or -1 none, -2 more than one (upstream's matcher, kept, plus the two-match result)
  - `int bm3_has_marker(const unsigned char *marker);` -> 1 if it starts `BM3_`
  - `size_t bm3_req_plain_read(const unsigned char addr[4], unsigned char *out);` -> `23 14 a0 a1 a2 a3 FF`
  - `size_t bm3_req_define(const unsigned char addr[4], unsigned char *out);` -> `2C 02 F3 01 24 a0..a3 00 FF`; `bm3_req_clear` -> `2C 03 F3 01`; `bm3_req_read_f301` -> `22 F3 01`
  - `int bm3_fallthrough_nrc(unsigned nrc);` -> 1 for 11, 12, 13, 31, 7E, 7F
  - `size_t bm3_req_write(unsigned char sid, const unsigned char addr[4], const unsigned char *bytes, unsigned n, unsigned char *out);` -> `sid 14 a0..a3 n bytes...`; ack `sid+40` (3D) or `7E 3D` (3E)
  - `size_t bm3_req_map(int profile, unsigned slot /*1..4*/, unsigned char *out);` -> write of `{slot-1, 1}` to the row's map address
  - `void bm3_burble_table(int profile, unsigned preset /*0..3*/, unsigned char table[24]);` -> every byte `(unsigned char)(0 - preset*4*factor)`
  - `size_t bm3_req_flap(unsigned mode /*0 auto,1 open,2 closed*/, unsigned char *out);` -> `2F 60 FD 00` / `2F 60 FD 03 14 FE` / `2F 60 FD 03 23 28`
  - `size_t bm3_req_sound(int on, unsigned char *out);` -> `2E 5F FD 00` (on) / `2E 5F FD 01` (off)
  - `const char *bm3_rom(int profile);`, `unsigned bm3_profile_count(void);`

- [ ] **Step 1: Write the failing test** `test_bm3_proto.c`: one marker per layout from upstream `entrynav/tests/test_bm3.c` (binary 64 and 80, S58, older text) maps to its ROM; a marker naming no listed ROM -> -1; a marker naming two -> -2; `bm3_profile_count()==150`; `bm3_req_map(idx("R4C9H5V02"),2,...)` == `3E 14 60 03 80 06 02 01 01`; MEVD17 row `011000` map 3 == `3D 14 D0 01 D0 06 02 02 01`; `bm3_burble_table(row,2,t)` all bytes `0xF0` (factor 2: -16); preset 0 all `0x00`; flap and sound bytes exactly as listed; `bm3_fallthrough_nrc(0x31)==1`, `(0x22)==0`.
- [ ] **Step 2:** `make build/test-bm3-proto && ./build/test-bm3-proto` -> fails to build (no `bm3_proto.h`).
- [ ] **Step 3:** Implement the module (no I/O).
- [ ] **Step 4:** Run -> `bm3 proto: ok`.
- [ ] **Step 5:** Checkpoint (no commit).

### Task 3: BM3 worker

**Files:**
- Create: `native/src/bm3_worker.c` (host build `build/bm3-host`, QNX `bm3-qnx`)
- Test: `native/tests/test_bm3_worker.py` (fake HSFZ DME on 127.0.0.1, as `tests/test_mservice_worker.py`)

**Interfaces:**
- Consumes: Task 2; `diag_link_init/up/request/close` (`src/diag_link.h`), DSI client name `bm3`.
- Produces (command line): `bm3-qnx --host <ip> [--port 6801] --confirmed <file> --identify | --map 1..4 | --flap 0..2 | --sound 0|1 | --burbles 0..3`. Output, one final line: `OK rom=<ROM> map=<n>` (identify), `OK map=<n> verified`, `OK burbles=<p> verified`, `OK flap=<m> sent`, `OK sound=<0|1> sent`, `WARN <text>` (sent, not confirmed), `REFUSED <text>`, `ERROR <text>`; and `NOMARKER`, `UNSUPPORTED rom=<ROM|?>` from identify. Every request/reply hex goes to the trace (`S` lines on stderr).
- Every command re-identifies first (no state carried between runs); `--flap` and `--sound` need a `BM3_` marker but not a ROM row; `--map`/`--burbles` need one row. `--burbles` on MOST -> `REFUSED Burbles need the network connection`. Flap NRC 13/31 -> `REFUSED Flap not supported on this engine yet - send diagnostics` (no other bytes). `--confirmed` file missing or not exactly `yes\n` -> `REFUSED Not confirmed` and **no connection opened**.

- [ ] **Step 1: Write the failing tests:** `test_unconfirmed_sends_nothing` (fake records zero requests); `test_plain_read_first` (first DME request is `23 14 80 7F FE 50 FF`; with the plain read answered, no `2C` ever); `test_define_path_clears_f301` (plain read refused NRC 31 -> `2C 02...`, `22 F3 01`, then `2C 03 F3 01` before anything else); `test_all_addresses_refused_clears_f301` (-> `NOMARKER`, no 2E/2F/3D/3E); `test_unknown_rom_no_map_write` (`--map 2` -> `UNSUPPORTED`, no 3D/3E); `test_two_rows_refused`; `test_map_verified` and `test_map_readback_mismatch_warns`; `test_burbles_order_on_and_off` (on: timing then enable; off: enable then timing; both read back); `test_burbles_refused_on_most` (worker given the MOST transport flag used by mservice tests); `test_flap_nrc31_no_fallback` (no request starting `2F 60 FD 03 14 7A` or `EB 85`); `test_no_reply` (-> `ERROR no reply`).
- [ ] **Step 2:** Run -> fails (no worker).
- [ ] **Step 3:** Implement `bm3_worker.c`.
- [ ] **Step 4:** `$(PYTHON) -B tests/test_bm3_worker.py` -> OK. Add to `test:`.
- [ ] **Step 5:** Checkpoint.

### Task 4: BM3 generator, plugin and page test

**Files:**
- Create: `native/tools/make_bm3.py` (as `make_mservice.py`: PAGES, PLACES, text models, pack, XML with OPTION "Tune question..." , manifest, zips, `src/dash_models_BM3.h`), `native/src/bm3.cpp`
- Test: `native/tests/test_bm3_page.cpp` (stand-in worker as `test_mservice_page.cpp`), Makefile `build/test-bm3-page`

**Interfaces:**
- Consumes: Task 3's command line and result lines; the approved previews (Task 1) for places and pictures.
- Produces: `plugin/BM3.xml`, `BM3.manifest` (connector 251), `BM3_screen.pak`, `BM3_ALL_Images.zip`, `BM3_ALL_Texts.zip`, worker path `/var/opt/hmi/data/ID5/Plugins/BM3/bm3-qnx`, files `BM3-confirmed` (`yes\n`), `BM3-last` (last confirmed rom/map/flap/sound/burbles).
- Behaviour: page open -> question page if not confirmed; else `--identify` after `kSettleMs`; tiles enabled per Global Constraints; a press starts one worker (others ignored, bar "Busy"); while flap forced and page shown, `--flap <m>` re-sent every 1000 ms from `tick()`; `MCodes-flap-mode` not `0` -> flap tiles say "MCodes is holding the flap - set it to Disabled there first" and send nothing; leaving the page after forcing -> one `--flap 0`.

- [ ] **Step 1: Write the failing page test:** unconfirmed -> no worker started at all; Yes -> file `yes\n`, identify started once after settle; `NOMARKER` -> every control tile blank picture; `UNSUPPORTED` -> map/burble blank, flap/sound live; 20 presses in one tick -> 1 worker; a write job never killed on page leave; flap re-sent at 1 s while forced, stops on leave, `--flap 0` sent once on leave; MCodes holding -> no flap worker; 200-press bash; `hmi_test_write_count==0` (no iDrive writes).
- [ ] **Step 2:** Run -> fails.
- [ ] **Step 3:** Implement generator then plugin; run `python -B tools/make_bm3.py <preview dir>` and compare the rendered pages with the approved previews.
- [ ] **Step 4:** Page test passes.
- [ ] **Step 5:** Checkpoint.

### Task 5: MGF protocol module

**Files:** Create `native/src/mgf_proto.h/.c` (feature table copied from upstream `mg_flasher_worker.c` lines 9-31 with MIT notice); test `native/tests/test_mgf_proto.c`.

**Interfaces:**
- Produces: `enum mgf_feature { MGF_MAP, MGF_BURBLE, MGF_COOLING, MGF_ANTILAG, MGF_EXHAUST, MGF_VALET, MGF_ETHANOL_ENABLE, MGF_ETHANOL_VALUE, MGF_RADIATOR, MGF_ETHANOL_CONTENT, MGF_FEATURE_COUNT };` `int mgf_load_profile(const char *path);` -> 0 Gen 1, 1 Gen 2, -1 (file must be exactly `MGF73 GEN1\n` / `MGF73 GEN2\n`); `size_t mgf_req_read(int gen, enum mgf_feature f, unsigned char *out);` (`23 14 <addr> <size>`, -1 size 0 if Gen 1 radiator); `int mgf_decode(int gen, enum mgf_feature f, const unsigned char *reply, size_t n, unsigned *raw);` (Gen 1 big-endian, Gen 2 little-endian); `int mgf_valid(enum mgf_feature f, unsigned raw);` (antilag even, `min*mult..max*mult`); `size_t mgf_req_write(enum mgf_feature f, unsigned value, unsigned char *out);` -> `2E hi lo value (hi+lo+value)&FF`; `unsigned mgf_verify_raw(enum mgf_feature f, unsigned value);` -> `value * read_multiplier`; `size_t mgf_req_echo(int gen, unsigned char *out);` (`23 14 <5180F5D4|60107F14> 02`).

- [ ] **Step 1: Failing test:** `mgf_req_write(MGF_COOLING,1)` == `2E 69 47 01 B1`; antilag value 30 (3000 rpm) == `2E 69 48 1E CF`, verify raw 6000; ethanol value 85 verify raw 17000; Gen 2 map read == `23 14 60 10 7F 32 02`; decode Gen 1 `63 00 02` -> 2, Gen 2 `63 02 00` -> 2; antilag raw 6001 invalid; Gen 1 radiator read -> 0 bytes; profile `MGF73 GEN2` without newline -> -1.
- [ ] **Step 2-4:** fail, implement, pass (`build/test-mgf-proto` in `test:`).
- [ ] **Step 5:** Checkpoint.

### Task 6: MGF worker

**Files:** Create `native/src/mgf_worker.c` (`build/mgf-host`, `mgflasher-qnx`); test `native/tests/test_mgf_worker.py`.

**Interfaces:**
- Produces: `mgflasher-qnx --host <ip> --profile <file> --status | --<feature> <value>` (features: `map`, `burbles`, `cooling`, `antilag`, `exhaust`, `valet`, `ethanol-enable`, `ethanol-value`, `radiator`). Lines: `--status` -> one `V <feature> <raw|->` per feature then `OK`; writes -> `OK <feature>=<value> verified` / `WARN ...` / `REFUSED ...` / `ERROR ...`. HSFZ only (MOST -> `REFUSED MG Flasher needs the network connection`). The profile file holds `MGF73 GEN1\n` / `MGF73 GEN2\n` written only after the tune question's Yes (Task 7).
- [ ] **Step 1: Failing tests:** `test_damaged_profile_sends_nothing` (zero requests); `test_out_of_range_read_sends_nothing` (read 7 for map -> no `2E`); `test_nrc21_retries_then_ok` (3 busy then 6E: 4 writes, 200 ms apart ±50); `test_nrc69_is_refused`; `test_echo_9696` and `test_echo_6969`; `test_verified`; `test_gen1_radiator_refused`; `test_most_refused`; `test_no_reply`.
- [ ] **Step 2-4:** fail, implement (one 2E per run; retry rule from upstream except NRC 69), pass; add to `test:`.
- [ ] **Step 5:** Checkpoint.

### Task 7: MGF generator, plugin and page test

**Files:** Create `native/tools/make_mgflasher.py`, `native/src/mgflasher.cpp`, `native/tests/test_mgf_page.cpp`.
- Produces: `plugin/MGFlasher.*` (connector 252), worker path `.../Plugins/MGFlasher/mgflasher-qnx`, files `MGFlasher-profile`, `MGFlasher-last`.
- Behaviour: question page (Yes / No) -> generation page (Gen 1 R0/R1, Gen 2 R4/F4, Off) -> page 1; `--status` after settle fills tiles; radiator tiles blank on Gen 1; antilag and ethanol use -/+ tiles that change a pending value shown in the tile, and a "Set" tile sends it (one write per Set); OPTION "More...", "Generation...", "Tune question...".
- [ ] **Step 1: Failing page test:** No / Off -> profile `disabled\n` and no worker ever; Gen 1 -> radiator blank; ethanol -/+ steps of 5 clamp 0..100, Set sends `--ethanol-value 85`; antilag steps 500 clamp 1500..6000, Set sends `--antilag 30`; 20 presses -> 1 worker; 200-press bash; no iDrive writes.
- [ ] **Step 2-4:** fail, implement, pass.
- [ ] **Step 5:** Checkpoint.

### Task 8: Build, installer, docs

**Files:** Modify `native/Makefile` (host targets, `test:`), `native/build.sh` (QNX: `libBM3.so`, `bm3-qnx`, `libMGFlasher.so`, `mgflasher-qnx`), `install.go` (`apps` rows `{"BM3","bm3-qnx","251",{"dash-screen-qnx","BM3_screen.pak"}}`, `{"MGFlasher","mgflasher-qnx","252",...}`; `accentApps` + both; reader files for uninstall; `BM3`/`MGFlasher` mutually exclusive like `mAppsMembers`), web UI + `i18n/*.json` (the tick-to-confirm warning text from spec 5.5), `native/tools/set_list_order.py`, `native/tools/make_accent_maps.py` (then `ID6_PUBLIC=1` map), `tools/build_release.py`, `README.md` (Apps table, two sections, previews labelled "(preview)", testers' checklist), `THIRD_PARTY_NOTICES` (iDriveDeck MIT, idrive7-apps MIT, BM3 Live credit).
- [ ] **Step 1: Failing Go tests:** `TestTuneAppsStaged` (both apps' workers, screen program and packs staged), `TestTuneAppsNeedConfirm` (install request without the confirm tick refused), `TestBM3AndMGFlasherExclusive`, `TestTuneAppsUninstallFiles` (`BM3-confirmed`, `BM3-last`, `MGFlasher-profile`, `MGFlasher-last` removed).
- [ ] **Step 2-4:** fail, implement, pass: `go test -timeout 40m ./...`.
- [ ] **Step 5:** Full verification: `make test` (PATH with MSYS2 usr/ucrt64/mingw64, `PYTHON=C:/Python315/python.exe`) exit 0; QNX build in `/c/qnxbuild/tune_<date>` exit 0 with no errors; release dry run `python -B tools/build_release.py <scratch dir>` lists both apps.
- [ ] **Step 6:** Notes to `D:\BMW APP DEV\ID6Memory.md` and `PROJECT_STATUS.md`. Checkpoint; ask the owner about commit / release (GitHub About gets both apps at release, owner rule).

### Task 9: Brief the main chat for the Private Build

- [ ] **Step 1:** Save `git diff` + new files list to `Projects/ID6_Apps_GitHub_build/tune_apps_<date>/`; SendMessage to `local_a747ea9b-96cf-4f69-bc62-6331699b71a1` with what to add to P (files, installer rows, connectors 251/252, tests) and the path. No status relays to the user beyond "sent".
