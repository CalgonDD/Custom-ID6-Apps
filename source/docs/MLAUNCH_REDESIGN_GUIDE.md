# MLaunch from scratch: a redesign guide

How to plan, build and ship your own version of MLaunch, the acceleration timer (0–60 / 60–130 mph, 0–100 /
100–200 km/h, with the last three times and a best per mode), for the NBT Evo ID6 head unit (V20153I, 1280×480) in
the 2016 M240i.

MLaunch was added on 2026-11-23, with its screen loop built for this project's freeze rules. **It hasn't run on the car yet.** Paths
are relative to `D:\BMW APP DEV\Projects\ID6_App_Installer\source\`. See `MBOOST_REDESIGN_GUIDE.md` for the shared
groundwork.

> **The key idea: timing and drawing are separate.** The result comes from the worker's own timestamps, fed to the
> timer in order. The screen can be slow, skip ticks or be busy with the rescue, and the time is still exact.
>
> **Safety:** acceleration runs belong on private ground or a track, never on public roads.

---

## Contents

1. [Prerequisites & requirements](#1-prerequisites--requirements)
2. [Architecture & implementation guide](#2-architecture--implementation-guide)
3. [Design options & possibilities](#3-design-options--possibilities)
4. [Pitfalls & things to avoid](#4-pitfalls--things-to-avoid)
5. [Testing & validation](#5-testing--validation)
6. [Appendix: reference numbers](#6-appendix-reference-numbers)

---

## 1. Prerequisites & requirements

| Area | What you need |
| --- | --- |
| Hardware | The car; the **ENET cable** (HSFZ gives a sample every 40 ms; MOST is far too slow for timing); a safe private place to run |
| Toolchain | QNX SDP 6.5 `qcc` (gnu++98 / C99, `-Werror`); BMW frameworks; MSYS2; Python + Pillow for the glyph art |
| Knowledge | OBD `01 0D` returns **integer km/h**, so speed is quantised in 1 km/h steps. You need to interpolate crossings between samples. Also: monotonic clocks, and the freeze rules |
| Rules | Read only. The owner does installs and runs |

---

## 2. Architecture & implementation guide

### 2.1 Overview

```
 libMLaunch.so (plugin)                                   mlaunch-qnx (= mshift-qnx --speed-only)
 ┌─────────────────────────────────────────────┐   UDP       ┌───────────────────────────────┐
 │ handlers (page, focus, 4 mode buttons)      │  :42869     │ every 40 ms: 01 0D speed       │
 │   → state only (pendingMode_)               │◄────────────│ sends {sampled_ms, -1, kph}    │
 │ tick 100 ms:                                │ drive_frame │ HSFZ (MOST fallback)            │
 │   feed EVERY frame, in order, with its own  │             └───────────────────────────────┘
 │   timestamp → launch_timer (pure C)         │
 │   build wanted glyphs → write ≤4 changes    │
 │   save records/mode (temp+rename, no fsync) │
 └─────────────────────────────────────────────┘
```

### 2.2 Build order

#### Step 1: The timer (`launch_timer.c/h`): pure C, no I/O, no clock

- **States:** `IDLE → ARMED → RUNNING → DONE | ABORTED`.
- **Modes:**
    - `0–60 mph`: 0 → 96.561 km/h;
    - `60–130 mph`: 96.561 → 209.215;
    - `0–100 km/h`;
    - `100–200 km/h`.
- **Armed:** at 0 km/h (standing modes), or below the start speed (rolling modes).
- **Standing start:**
    - the first non-zero sample starts the run;
    - the launch instant is then **refined** by extrapolating the first two speed steps back to 0 km/h, never before the last 0 km/h sample.
- **Rolling start:** the start instant is interpolated where the speed crossed the start value.
- **Finish:** interpolated between the two samples either side of the target. A 30 mph split is kept for 0–60.
- **Abort:**
    - speed back to 0;
    - lifting 4 km/h below the run's peak;
    - over 60 s;
    - a `-1` (no data) sample while running;
    - start and finish in one sample step (not measurable).
- `lt_format_seconds` gives `s.hh`, truncated to hundredths.

#### Step 2: The records (`launch_records.h`, `small_file.h`)

- **One file per mode:** best, last, previous, third, in a fixed format (`'L'`, version, little-endian ms), so older files still load.
- **Saving:** from the tick only, temp file + `rename()`, **no fsync**.
- **Sanity check:** any value over 60 s is ignored when loading.

#### Step 3: The worker

There's no new code: the MShift worker built as `mlaunch-qnx` and run with `--speed-only --udp-port 42869`.
Speed every 40 ms, RPM sent as `-1`.

#### Step 4: The screen (`plugin/MLaunch.xml`, `launch_assets.h`)

| Model | What | Images |
| --- | --- | --- |
| 50 | Background per mode | 58200 + mode |
| 51 | Status (idle, ready, running, done, best, aborted, no data, waiting) | 58270 + status |
| 52 | Progress bar | 58280 + step (31 steps) |
| 60–64 | Big time, 5 glyphs (gold when it's a new best) | 58210 / 58230 + glyph |
| 70–72 | Live speed, 3 glyphs | small glyphs 58250+ |
| 75–79, 80–84, 85–89 | Last, previous and third times | small glyphs |

Glyphs: `0–9`, `.` and blank (12 per set). Mode buttons are actions **41–44** in the OPTION menu.

#### Step 5: The plugin (`mlaunch.cpp`)

**Handlers (state only):**
- visibility and focus: losing either stops the worker and abandons a run;
- mode buttons set `pendingMode_` and start a 0.4 s quiet.

**Tick (100 ms):**
1. Reap. If visible **and focused**, start the worker with back-off.
2. Apply `pendingMode_`: reset the timer, load that mode's records, save `MLaunch.mode`.
3. **Drain every datagram** and feed each `(sampled_ms, kph)` to `lt_update` in order. A gap over 750 ms feeds `-1`, which aborts as "no data".
4. On FINISHED: shift the history, update the best, save the mode's file.
5. Build `wanted_[]` (one image per model, 40 models) from the state.
6. If the settle, ramp and quiet times allow it, write up to **4** differences: status and the live time first, then speed and bar, then the history rows.

### 2.3 Why the old loop was rewritten

| Before | Now |
| --- | --- |
| 16 ms tick | 100 ms tick |
| The whole 5-glyph row re-sent on any change (~300 writes/s while timing) | Per-glyph deltas, ≤4 writes per tick (1–2 typical) |
| Writes from the visibility event, mode buttons and `onInit` | Only the tick writes |
| Saves with fsync | temp + rename, no fsync |

---

## 3. Design options & possibilities

| Topic | Options | Trade-offs |
| --- | --- | --- |
| **Speed source** | OBD 01 0D (current; integer km/h) / a BMW DID with decimal speed / MOST 05.00 notification 0x621 | A finer source gives better accuracy; MOST notifications work without the cable but their timing is unproven |
| **Sample rate** | 40 ms (current) / 25–30 ms | Faster is more accurate but takes more lease time from other apps. Run alone while timing |
| **Start detection** | Extrapolated first move (current) / first-movement threshold / "rollout" (drag-strip style, start after 1 ft) | Rollout gives quicker, comparable numbers, but say so on screen |
| **Extra modes** | ¼ mile (needs distance: integrate speed), 50–70 mph in-gear, 80–120 km/h | Each is a new `start/finish` pair; ¼ mile needs a distance integrator |
| **Live time display** | Hundredths (current) / tenths while running and hundredths at the end | Tenths changes fewer glyphs per tick |
| **History** | Last three + best (current) / a per-session log file | A log file means more saves; write it after the run, never during |
| **Gear and RPM at the finish** | Extra worker requests | Costs sample rate during the run; read them after the finish |

---

## 4. Pitfalls & things to avoid

1. **Timing on the tick clock.**
    - What happens: if the result depends on when the tick ran, a slow write or a rescue changes the time.
    - Instead: always use the worker's `sampled_ms`, and feed every frame in order.
2. **Only reading the newest frame.**
    - What happens: dropping frames loses the crossing samples.
    - Instead: drain the socket fully each tick.
3. **Treating integer km/h as exact.**
    - What happens: up to ±1 km/h error at the finish.
    - Instead: interpolate between the samples either side of the target.
4. **A start time from the first non-zero sample.**
    - What happens: the car moved earlier; the first 1 km/h sample is late.
    - Instead: refine by extrapolation, bounded by the last 0 km/h sample.
5. **Keeping a run alive through a data gap.**
    - Instead: abort with "no data". Never guess.
6. **Running while OPTION is open.**
    - What happens: the screen can't update anyway, and writes then are a freeze risk.
    - Instead: abandon the run and stop the worker.
7. **Full-row rewrites.**
    - What happens: the ~300 writes a second the old loop made are the worst pattern this project has seen.
    - Instead: per-glyph deltas and a budget.
8. **fsync on save.**
    - What happens: it can block the HMI thread for seconds on flash.
    - Instead: temp file + rename only.
9. **Image ID clashes.**
    - What happens: the old 57800–57911 range overlapped another app's 57800/57801.
    - Instead: keep a table of every app's ranges.
10. **Worker changes.**
    - What happens: MLaunch shares its worker with MShift.
    - Instead: test `--speed-only` after any change to it.
11. **Corrupt or old record files.**
    - Instead: check the magic and version, and ignore values over 60 s.
12. **Testing on public roads.** Don't. Validate the timing on the PC with recorded or synthetic traces, then on private ground.

---

## 5. Testing & validation

| Stage | How | Pass when |
| --- | --- | --- |
| Timer | Unit tests feeding synthetic speed traces (steady acceleration, lift, 0 km/h return, timeout, single-step finish, rolling modes) | Results match the analytic time within 10 ms; aborts fire correctly |
| Records | Load and save round-trip; old-format file; corrupt file; save failure | Old files load; corrupt ones are ignored; a failed save doesn't lose the in-memory result |
| Plugin | `build/test-mlaunch` (`tests/test_warm_launch.cpp`, `TEST_LAUNCH`) | **Time shown = timer result for the same samples**; ≤4 writes per tick; nothing in settle, quiet or unfocused; focus loss abandons the run; a stall gives "no data" |
| Worker | `tests/test_drive_apps.py` (add a `--speed-only` case if it isn't there yet) | 40 ms cadence, RPM -1 |
| Rescue | `build/test-hmi-rescue` | As for every app |
| Packaging | QNX build; `stage_payload.py --check` | MLaunch payload verified |
| Car (owner, private ground) | Stand still ("ready") → 0–60 run → it stops at 60 and goes into the history; open OPTION mid-run (abandoned, no freeze); switch mode (its background and history appear after ~1.5 s); a diagnostics pull | Plausible time; clean abandon; every stuck write rescued |

---

## 6. Appendix: reference numbers

| Thing | Value |
| --- | --- |
| Connector / weight | 120 / 211 |
| Worker | `mlaunch-qnx --speed-only` (OBD 01 0D every 40 ms) |
| UDP | 42869, `drive_frame`, stale 750 ms |
| Tick / hidden | 100 ms / 1000 ms |
| Settle / ramp / quiet | 1.5 s / 1 s / 0.4 s |
| Budget | 4 writes per tick |
| Worker retry | 1.5 s with back-off |
| Timer limits | timeout 60 s, lift abort 4 km/h below peak, 30 mph split |
| Modes / actions | 0–60, 60–130 mph, 0–100, 100–200 km/h / 41–44 |
| Models | 50 background, 51 status, 52 bar, 60–64 big time, 70–72 speed, 75/80/85 history rows |
| Images | 58200–58311 |
| Files | `/var/opt/hmi/data/ID5/MLaunch.records` (0–60), `.60-130`, `.0-100`, `.100-200`, `.mode` |
