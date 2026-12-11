# M Memory Phase 1 (tester recorder) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A read-only iDrive app, M Memory (preview), whose Record button logs every Vehicle FBlock Status about the
M Drive setups and current modes for 5 minutes, for M-car testers to send with Pull diagnostics.

**Architecture:** A recorder module (`mm_record.c`) on the existing DSI MOST client does Gets + one Notification Set of
seven 05.00 functions and logs every message; a worker `mmemory-qnx --record` runs it and prints status lines; the
plugin `libMMemory.so` (full-screen page drawn by `dash-screen-qnx` from `MMemory_screen.pak`, the MHybrid way) starts
and stops the worker and shows what arrived. Installer, staging and diagnostics wiring as MHybrid.

**Tech Stack:** C99 (QNX 6.5 ARM / MSYS host), C++ plugin (AppFramework), Python (PIL generator, tests), Go installer.

**Spec:** `docs/superpowers/specs/2026-12-11-mmemory-design.md` (Phase 1 only).

## Global Constraints

- Read-only: only MOST Gets (op 1) and Notification Set/Clear of `05.00.001` (op 0). `dsi_message_allowed` in
  `src/most/dsi_client.c` is **not changed**.
- Functions recorded, in this order: `C72, CF3, C73, C74, C79, CF2, D05` (FBlock 0x05, instance 0x00).
- Recording: started only by **Record**; ends after **300 s**, on **Stop**, or when the plugin is destroyed (app
  exit). Leaving the page does **not** end it. It always ends with the Notification Clear.
- `05.00.001` error replies (op F) are logged, never treated as failure; "answered" counts only op C Statuses.
- Log: `/var/opt/hmi/data/ID5/MMemory-log.txt`, moved to `MMemory-log.txt.previous` above 256 KiB at the start of
  a recording (as `MS_LOG_FILE`). Every message: ms since start, `src`, fkt, op, length, all bytes in hex.
- App id `MMemory`, display "M Memory", connector **245**, worker `mmemory-qnx`, screen ports
  `MMEM_SCREEN_CONTROL_PORT = 42917`, `MMEM_SCREEN_STATUS_PORT = 42918`, `MMEM_SCREEN_SURFACE = 1316`.
- Marked **(preview)**, "For F-series M cars. Records what the head unit reports about M Drive; changes nothing."
- Never tried on the owner's car. Commits by CalgonDD, no co-author line. No BMW files from the handoffs in git.

## Review Focus

1. Worker ended by SIGTERM (Stop or app exit) mid-recording: the Notification Clear is still sent and `DONE` printed.
   Test in Task 2.
2. A car without M Drive (or MOST not available): no crash; page says nothing answered / MOST not available. Tests in
   Tasks 2 and 3.
3. Record pressed again while a recording runs, or the page reopened during one: no second worker; page shows the
   running recording and its time left. Test in Task 3.
4. A chatty bus for 5 minutes: log rotation keeps the file bounded. Test in Task 2.
5. Messages for other FBlocks or other 05.00 functions: logged only if 05.00, never counted as answers for the
   seven. Test in Task 1.

---

### Task 1: Recorder module and setup decode

**Files:**
- Create: `native/src/mm_record.h`, `native/src/mm_record.c`
- Create: `native/tests/test_mm_record.c` (uses `tests/fake_dsi.c` as `tests/test_most_vehicle.c` does)
- Modify: `native/Makefile` (`build/test-mm-record` as `build/test-most-vehicle`; add to `test:` and run it)

**Interfaces:**
- Produces:
  - `typedef void (*mm_line_fn)(void *u, const char *line);` — status lines for the worker's stdout.
  - `int mm_record(unsigned seconds, FILE *log, mm_line_fn out, void *u, const volatile sig_atomic_t *stop);`
    returns 0 when it ran (even if nothing answered), -1 when MOST is not available.
  - Lines passed to `out`: `M up` (client + Vehicle 05.00 found), `M none` (05.00 not listed), `A <FKT> <HEX>` (each
    op C Status of one of the seven, FKT as 3 hex digits), `L <seconds left>` (once a second), `E <text>`.
  - `struct mm_setup { int index, engine, chassis, steering; };`
    `int mm_setup_decode(unsigned fkt, const uint8_t *p, size_t n, struct mm_setup *s);` 1 when decoded.
    C72 Status (11 bytes): index b3, engine b5, chassis b6, steering b7. CF3 Status (12 bytes): index b0, engine b3,
    chassis b4, steering b5. Anything else or shorter: 0.
- Consumes: `dsi_client.h` (`dsi_client_run`, `dsi_send_to`, `dsi_client_stop`, `dsi_unregister_client`),
  `vp_pack_fktids` from `most_vehicle.h`; Notification Set/Clear bytes exactly as `vehicle_probe` steps 2-3 build them.

- [ ] **Step 1: Write the failing tests** in `test_mm_record.c`:
  - `test_gets_and_notification`: after `M up`, the fake recorded 7 Gets (op 1) to fkts `C72, CF3, C73, C74, C79,
    CF2, D05` in that order, then exactly one op 0 to fkt `001` whose payload packs those seven.
  - `test_status_logged_in_full`: deliver CF3 op C with 12 bytes `00 02 01 03 02 03 01 00 02 03 FF FF`; log has all 12
    bytes; `out` got `A CF3 00020103020301000203FFFF`.
  - `test_001_error_is_not_failure`: deliver `05.00.001` op F `20 10 0C 72`; it is in the log, no `A` line, run
    continues and returns 0.
  - `test_other_messages`: 05.00.621 op C is logged, no `A`; FBlock 06 message not logged.
  - `test_stop_clears`: set `*stop` after 1 s of a 300 s run: returns within 1 s and the last op 0 sent to `001` is
    the Clear.
  - `test_time_limit`: `seconds = 2` ends after 2-3 s with the Clear sent.
  - `test_setup_decode`: C72 `00 00 03 01 02 03 02 01 01 00 02` → index 1, engine 3, chassis 2, steering 1; CF3
    `01 03 02 02 01 03 01 00 02 03 FF FF` → index 1, engine 2, chassis 1, steering 3; length 10 for C72 → 0.
  - `test_guard_unchanged`: `dsi_message_allowed(0x05, 0x00, 0xC72, 0)` is 0, `(0x05,0x00,0x001,0)` is 1.
- [ ] **Step 2: Run** `make build/test-mm-record && ./build/test-mm-record` — Expected: build fails (no `mm_record.h`).
- [ ] **Step 3: Implement** `mm_record.c` as `mservice_worker.c`'s `do_km` thread/wait pattern: client thread,
  wait for client (5 s) and registry (2 s), Gets, Notification Set, loop until `seconds` or `*stop`, Clear,
  `dsi_unregister_client`, stop the thread (3 s bound). Log writes flushed per line.
- [ ] **Step 4: Run** the same command — Expected: `test-mm-record: all passed`, no `assertion` line.
- [ ] **Step 5: Commit** `git add native/src/mm_record.* native/tests/test_mm_record.c native/Makefile` —
  "M Memory: recorder module for the M Drive values (read-only)".

### Task 2: Worker

**Files:**
- Create: `native/src/mmemory_worker.c` (host `build/mmemory-host` with `-DID6_DATA_ROOT='"build/state"'` as
  `build/mhybrid-host`; fake `build/mmemory-most` with `tests/fake_most_mmemory.c` as `build/mhybrid-most`)
- Create: `native/tests/fake_most_mmemory.c` (`ID6_FAKE_MOST=up`: Vehicle 05.00 listed, answers C72 and CF3 Gets
  with the Task 1 sample bytes, the Notification Set with an op F `001` error; `ID6_FAKE_MOST=nomdrive`: 05.00
  listed, every Get answered op F; unset: no library)
- Create: `native/tests/test_mmemory_worker.py` (as `tests/test_mhybrid_worker.py`)
- Modify: `native/Makefile` (targets above; run the Python test in `test:`)

**Interfaces:**
- Consumes: Task 1 `mm_record`.
- Produces: `mmemory-qnx --record [SECONDS]` (default and maximum 300). Stdout: Task 1's lines, then `DONE` last
  always. SIGTERM/SIGINT set the stop flag. Log path from Global Constraints (`ID6_DATA_ROOT` prefix on host).

- [ ] **Step 1: Write the failing tests** in `test_mmemory_worker.py`:
  - `test_records_and_logs`: `up`, `--record 2`: stdout has `M up`, `A C72 ...`, `A CF3 ...`, ends `DONE`; log
    exists with the C72 bytes and the `001` error line.
  - `test_sigterm_still_clears`: `--record 300`, SIGTERM after 1 s: exits within 2 s, `DONE` printed, log's last MOST
    line is the Notification Clear.
  - `test_no_mdrive`: `nomdrive`, `--record 2`: `M up`, no `A` line, `DONE`, exit 0.
  - `test_no_most`: unset: `E MOST not available`, `DONE`, exit 0.
  - `test_log_rotates`: a 300 KiB `MMemory-log.txt` before the run becomes `.previous`; the new log is small.
  - `test_seconds_capped`: `--record 900` behaves as 300 (stdout first `L` is `L 300` or `L 299`).
- [ ] **Step 2: Run** `make build/mmemory-most && python -B tests/test_mmemory_worker.py` — Expected: FAIL (no worker).
- [ ] **Step 3: Implement** `mmemory_worker.c`: argument check, log open/rotate, signals, `mm_record`, `DONE`.
- [ ] **Step 4: Run** the same — Expected: `OK`.
- [ ] **Step 5: Commit** — "M Memory: mmemory-qnx --record worker".

### Task 3: Page, plugin and page test

**Files:**
- Create: `native/tools/make_mmemory.py` (as `tools/make_mhybrid.py`, via `tune_app`/`tune_page`/`fs_tiles`):
  page 100 only, KIND as MService's theme. Places: 0 = **Record/Stop** button (raAction 50). Text models: status
  line, seven function lines (`C72 M_DriveTwo: <hex or "no answer">` …), `M1:`/`M2:` lines ("engine 3, chassis 2,
  steering 1 (meanings not confirmed)"), and the tester guide from the spec (4 lines). Writes `plugin/MMemory.xml`,
  manifest, zips, `plugin/MMemory_screen.pak`, `src/dash_models_MMemory.h`, a preview PNG.
- Create: `native/src/mmemory.cpp` (worker start/pipe/line reading as `src/mservice.cpp`'s `startWorker`; dash page
  as `src/mhybrid.cpp`)
- Modify: `native/src/screen_control.h` (the three MMEM values from Global Constraints)
- Create: `native/tests/test_mmemory_page.cpp` (as `tests/test_mhybrid_page.cpp`); `native/Makefile`
  `build/test-mmemory-page`, in `test:`

**Interfaces:**
- Consumes: Task 2 worker command line and stdout lines; `mm_setup_decode` (include `mm_record.h` and compile
  `mm_record.c`'s decode into the plugin, or move `mm_setup_decode` to a header-only `static inline` — implementer's
  choice, one copy).
- Produces: `libMMemory.so`, worker path `/var/opt/hmi/data/ID5/Plugins/MMemory/mmemory-qnx`.

- [ ] **Step 1: Write the failing tests** in `test_mmemory_page.cpp`:
  - Record (raAction 50) starts the worker with `--record 300`; status shows "Recording: 5:00 left".
  - Record again while running: no second start; button now means Stop and sends SIGTERM.
  - Page left (page-gone timer) while recording: worker still running; page reopened shows "Recording: m:ss left".
  - Lines `A C72 0000030102030201010002` and `A CF3 ...` update the function lines and the M1/M2 lines.
  - `M none` → status "This car does not report M Drive values"; `E MOST not available` → "MOST not available".
  - `DONE` → status "Recording saved. Use Pull diagnostics to send it."
  - Plugin destroy while recording sends SIGTERM.
- [ ] **Step 2: Run** `python tools/make_mmemory.py && make build/test-mmemory-page && ./build/test-mmemory-page` —
  Expected: build fails (no `mmemory.cpp`).
- [ ] **Step 3: Implement** the generator and plugin.
- [ ] **Step 4: Run** the same — Expected: all checks pass. Look at the preview PNG; send it to the owner.
- [ ] **Step 5: Commit** — "M Memory: page and plugin".

### Task 4: Build, installer, diagnostics, docs

**Files:**
- Modify: `native/build.sh` (`libMMemory.so` as the MHybrid line; `worker src/mmemory_worker.c src/mm_record.c
  src/most_vehicle.c out/core.o -o out/mmemory-qnx`)
- Modify: `install.go` (`apps` row `{"MMemory", "mmemory-qnx", "245", []string{"dash-screen-qnx",
  "MMemory_screen.pak"}}`; uninstall list `MMemory-log.txt` and `.previous`; diagnostics section
  `M Memory: M Drive recording (read-only)` that cats both log files; anything else MHybrid's row needed),
  `tools/stage_payload.py` (`("MMemory", "mmemory-qnx", "245")` and its file sets as MHybrid),
  `tools/build_release.py` / `native/tools/make_accent_maps.py` / `native/tools/set_list_order.py` /
  `tune_app.py` if they list apps (as commit 62db0b2 did), web `i18n/*.json` (name and the Global Constraints
  description), `README.md` (Apps row "M Memory (preview)"; a section: F-series M cars only, read-only, the tester
  checklist from the spec, how to send Pull diagnostics; preview image)
- Test: `mmemory_test.go` (as `mhybrid_test.go`: the row, the staged files, the diagnostics section text)

- [ ] **Step 1: Write the failing Go test** `mmemory_test.go`; run `go test -run MMemory .` — Expected: FAIL.
- [ ] **Step 2: Wire** the files above; run the QNX build (copy `native/` to `/c/qnxbuild/native_g_mmem_<time>`,
  `sh build.sh`, copy back `libMMemory.so`, `mmemory-qnx`); `python -B tools/stage_payload.py` then `--check` —
  Expected: "Verified all 15 app payloads and the ARM helper."
- [ ] **Step 3: Run everything:** `make test PYTHON=C:/Python315/python.exe` (exit 0, no `assertion .* failed` in
  the log), `go vet .`, `go test ./...` — Expected: all ok.
- [ ] **Step 4: Commit** — "Add M Memory (preview): M Drive recorder for M-car testers". Release only with the
  owner's separate OK.
