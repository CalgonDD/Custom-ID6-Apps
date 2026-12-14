# Save Diagnostics Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An iDrive app, Save Diagnostics, whose one button saves a diagnostics snapshot on the car, which the
installer's diagnostics pull later collects.

**Architecture:** The installer's own pull sections (`diagSections` in `install.go`) are turned into one shell script,
`savediag-snapshot.sh`, by a Go function; a golden-file test keeps the checked-in copy identical. The plugin
`libSaveDiag.so` (full-screen page drawn by `dash-screen-qnx` from `SaveDiag_screen.pak`, the M Memory way) starts the
script as its worker, reads its status lines and lists saved snapshots. The pull gets a tick box that copies them.

**Tech Stack:** Go installer, POSIX sh (QNX 6.5 `/bin/sh`, tested with MSYS `sh`), C++ plugin (AppFramework),
Python (PIL page generator, tests).

**Spec:** `docs/superpowers/specs/2026-12-12-save-diagnostics-design.md` (approved 2026-12-12, including its
"Lessons from earlier apps" section).

## Global Constraints

- App id `SaveDiag`, display name **Save Diagnostics** (not an M name), connector **246**, worker
  `savediag-snapshot.sh`, screen ports `SAVEDIAG_SCREEN_CONTROL_PORT = 42927`, `SAVEDIAG_SCREEN_STATUS_PORT = 42928`,
  `SAVEDIAG_SCREEN_SURFACE = 1317`. List weight: `set_list_order.py` `TOP = 238` (15 apps, 238-224).
- Snapshots: `/var/opt/hmi/data/ID5/SaveDiag/snapshots/snapshot-YYYYMMDD-HHMMSS.txt`, written as `….txt.part`, then
  renamed.
- Hard space limits: **3 MB** per snapshot (every section through `dd` limited to what is left), at most **5**
  snapshots (delete oldest until 4 before starting), refuse to start and stop between sections below **100 MB**
  free on the drive holding `/var/opt/hmi/data`; leftover `.part` deleted at the next start.
- Pass 1 order: `syslog`, `trace`, `most`, `airplayrx`, `processes`, `carplaypic`, `system`, `network`,
  `watchdog`, `deps`, `mcodes`, `mserviceapp`, `tuneapps`, `mmemory`. Pass 2: `lighting`, `mhybrid`, `modules`,
  `vehicle`. Left out: `hashes`.
- `vehicle` runs **without `--subscribe`** (listen-only; the Notification Set rebooted M cars, issue 24).
- Before pass 2: wait up to **15 s** (1 s checks, `pidin`) for every worker in `apps` except `airplay-receiver-qnx`,
  `mtools-snow-qnx` and this app's own; still running after 15 s → skip pass 2 and write which worker.
- Whole script capped at **4 minutes**; each section keeps its own limits. Script sets
  `PATH=/bin:/usr/bin:/sbin:/usr/sbin:/proc/boot` and `LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib`.
- Page text: **Engine must be running.** above the button; "Saving… (about 2 minutes)" while running.
- Plugin: only starts the script and returns; `hmi_rescue.h` like every app; child checked with `kill(pid, 0)`
  (`diagnostic_worker.h`), not `waitpid` alone; press counted only while the page is visible; no methods named
  `start`/`stop`; no new raw `_setTimer` call.
- Pull: tick box **Saved snapshots from Save Diagnostics**, copies `snapshot-*.txt` (not `.part`) into
  `SaveDiag-snapshots/` and lists each one's time and size at the top of `report.txt`; never deletes on the car.
- Uninstall removes the plugin and `/var/opt/hmi/data/ID5/SaveDiag`; reinstall keeps snapshots.
- Never tried on the owner's car. Commits by CalgonDD, no co-author line. Release only with the owner's OK.

## Review Focus

1. A section that prints far more than 3 MB (or never ends): snapshot stops at 3 MB, script still renames and
   prints `DONE`. Test in Task 1.
2. iDrive restarts mid-save: a `.part` left behind is never collected and is deleted by the next save. Tests in
   Tasks 1 and 3.
3. Button pressed again, or page left and reopened, while a save runs: no second script; page shows "Saving…".
   Test in Task 2.
4. Low space mid-save (free drops under 100 MB): stops, keeps what it wrote, says so. Test in Task 1.
5. A future pull section that sends `--subscribe` or a new car-writing command: the golden test and the
   `--subscribe` test fail. Test in Task 1.

---

### Task 1: Snapshot script (Go generator, golden file, host tests)

**Files:**
- Create: `savediag.go` — `func saveDiagScript(sections []diagSection, workers []string) string`, and
  `var saveDiagPass1, saveDiagPass2 []string` (names from Global Constraints)
- Create: `native/plugin/savediag-snapshot.sh` (generated; golden copy)
- Create: `savediag_test.go`

**Interfaces:**
- Consumes: `diagSections` and `diagSection{name, label, script}` from `install.go`; `apps` worker names.
- Produces: the script's stdout protocol, one line each: `P <section>` (starting a section), `W <worker>`
  (waiting for it), `K <worker>` (pass 2 skipped because of it), `L` (stopped: low space), `F` (stopped: 3 MB full),
  `DONE <file name> <bytes>`, `E <reason>` (could not start: `space`, `busy`, `write`).
  Env overrides for host tests only: `SAVEDIAG_ROOT` (replaces `/var/opt/hmi/data/ID5`), `SAVEDIAG_FREE_KB`
  (replaces the `df` reading), `SAVEDIAG_WAIT_S` (replaces 15).

- [ ] **Step 1: Write the failing tests** in `savediag_test.go`:
  - `TestSaveDiagScriptIsTheGoldenFile`: `saveDiagScript(diagSections, saveDiagWorkers())` equals
    `native/plugin/savediag-snapshot.sh`; with `UPDATE_SAVEDIAG=1` it rewrites the file instead.
  - `TestSaveDiagCoversEveryPullSectionButHashes`: pass1 ∪ pass2 == every `diagSections` name except `hashes`,
    no duplicates.
  - `TestSaveDiagNeverSubscribes`: the script contains no `--subscribe`; it does contain `--vehicle-probe`.
  - `TestSaveDiagHostRuns` (MSYS `sh`, skipped when no `sh`): with fake sections, `SAVEDIAG_ROOT` a temp dir:
    a normal run prints `DONE`, leaves one `.txt`, no `.part`, and the file starts with a header: save time,
    uptime, `Save Diagnostics <version>`, and the installed apps (folders under `$ROOT/Plugins`); a section printing 50 MB gives a file of at most
    3 MB and an `F` line; 6 runs leave 5 files; a stale `.part` is gone after the next run;
    `SAVEDIAG_FREE_KB=50000` prints `E space` and writes nothing; free dropping below 100 MB between sections
    (a fake section lowering a file read by the free-space function) prints `L` and still `DONE`; a fake worker
    process named in `workers` still alive after `SAVEDIAG_WAIT_S=1` prints `K <name>` and no pass-2 `P` lines.
- [ ] **Step 2: Run** `go test -run SaveDiag .` — Expected: FAIL (`saveDiagScript` undefined).
- [ ] **Step 3: Implement** `saveDiagScript` and generate the golden file (`UPDATE_SAVEDIAG=1 go test -run
  SaveDiagScriptIsTheGoldenFile .`). Each section's snippet runs in a subshell piped through
  `dd bs=1024 count=<KB left>`; free space from `df -k` of `$ROOT`; `pidin` for the worker check; a background
  `sleep 240; kill` guard for the 4-minute cap. Strip ` --subscribe` from `vehicle` only.
- [ ] **Step 4: Run** `go test -run SaveDiag .` and `sh -n native/plugin/savediag-snapshot.sh` — Expected: ok.
- [ ] **Step 5: Commit** — "Save Diagnostics: snapshot script from the pull's sections".

### Task 2: Page, plugin and page test

**Files:**
- Create: `native/tools/make_savediag.py` (as `tools/make_mmemory.py`): page 100. Place 0 = **Save diagnostics**
  button (raAction 50). Text models: "Engine must be running.", status line, five snapshot lines
  (`14:32  12 Dec  1.2 MB`). Writes `plugin/SaveDiag.xml`, manifest, zips, `plugin/SaveDiag_screen.pak`,
  `src/dash_models_SaveDiag.h`, a preview PNG.
- Create: `native/src/savediag.cpp` (worker start/pipe/line reading as `src/mmemory.cpp`; page as it)
- Modify: `native/src/screen_control.h` (the three SAVEDIAG values)
- Create: `native/tests/test_savediag_page.cpp`; `native/Makefile` `build/test-savediag-page`, in `test:`

**Interfaces:**
- Consumes: Task 1's stdout protocol; worker path `/var/opt/hmi/data/ID5/Plugins/SaveDiag/savediag-snapshot.sh`;
  snapshots dir from Global Constraints.
- Produces: `libSaveDiag.so`.

- [ ] **Step 1: Write the failing tests** in `test_savediag_page.cpp`:
  - Press (raAction 50) while visible starts the worker once; status "Saving… (about 2 minutes)".
  - Press again while running, or page hidden and shown: no second start; status still "Saving…".
  - Press events arriving while the page is not visible (page switch, knob on a strip button) start nothing.
  - `P syslog` → status "Saving: system log"; `W mboost-collector-qnx` → "Waiting for MBoost to stop…";
    `K mmemory-qnx` → after DONE, status adds "Module checks skipped: M Memory was running".
  - `DONE snapshot-20261212-143200.txt 1258291` → "Saved 14:32"; the list's first line is that snapshot.
  - `E space` → "Not enough space on the iDrive"; `E busy` → "Already saving"; worker gone without `DONE` →
    "Could not save".
  - List shows at most five lines, newest first, ignores `.part` files.
  - The helper is checked with `kill(pid, 0)`; a fake `waitpid` returning ECHILD for a live child does not end
    "Saving…" (the issue-4 case).
- [ ] **Step 2: Run** `python tools/make_savediag.py && make build/test-savediag-page && ./build/test-savediag-page`
  — Expected: build fails (no `savediag.cpp`).
- [ ] **Step 3: Implement** the generator and plugin.
- [ ] **Step 4: Run** the same — Expected: all pass. Send the preview PNG to the owner.
- [ ] **Step 5: Commit** — "Save Diagnostics: page and plugin".

### Task 3: Build, installer, pull tick box, docs

**Files:**
- Modify: `native/build.sh` (`libSaveDiag.so` as the MMemory line, with `$apps_rescue`)
- Modify: `install.go` (`apps` row `{"SaveDiag", "savediag-snapshot.sh", "246", []string{"dash-screen-qnx",
  "SaveDiag_screen.pak"}}`; uninstall also removes `/var/opt/hmi/data/ID5/SaveDiag`; anything else MMemory's row
  needed), `vehicle_actions.go` (`gatherDiagnostics`: when the new choice is ticked, list and fetch every
  `snapshot-*.txt` into `SaveDiag-snapshots/`, summary lines at the top of `report.txt`, nothing deleted),
  `webapp.go` + web UI (the tick box, ticked by default when SaveDiag is installed), `tools/stage_payload.py`
  (worker from `("plugin", "savediag-snapshot.sh")`), `native/tools/set_list_order.py` (`TOP = 238`, add
  `SaveDiag`), and any other app list commit 62db0b2 touched, web `i18n/*.json` (name, description "Save
  diagnostics on the car right after a problem; the next diagnostic pull collects them."), `README.md` (Apps row
  and a short how-to)
- Test: `savediag_install_test.go` (as `mmemory_test.go`: the row, staged files, uninstall line, pull copies
  `.txt` but not `.part`, deletes nothing)

- [ ] **Step 1: Write the failing Go tests**; run `go test -run SaveDiag .` — Expected: FAIL.
- [ ] **Step 2: Wire** the files above; QNX build (copy `native/` to `/c/qnxbuild/native_g_savediag_<time>`,
  `sh build.sh`, copy back `libSaveDiag.so`); `python -B tools/stage_payload.py` then `--check` — Expected:
  "Verified all 16 app payloads and the ARM helper." (count = current count + 1).
- [ ] **Step 3: Run everything:** `make test PYTHON=C:/Python315/python.exe` (exit 0, no `assertion .* failed`),
  `python tools/set_list_order.py --check`, `go vet .`, `go test ./...` — Expected: all ok.
- [ ] **Step 4: Write** `D:\BMW APP DEV\CAR_STEPS_<date>_SAVEDIAG.md`: install, one save with the engine running,
  pull, read the snapshot (system log, trace and pidin have output — the HmiMain3D-child check from the spec).
- [ ] **Step 5: Commit** — "Add Save Diagnostics: save a diagnostics snapshot on the car". Release only with the
  owner's separate OK.
