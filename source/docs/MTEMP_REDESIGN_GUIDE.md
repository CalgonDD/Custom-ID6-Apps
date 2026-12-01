# MTemp from scratch: a redesign guide

How to plan, build and ship your own version of MTemp, the warm-up app (engine oil, coolant and gearbox oil, with
a warm-up estimate and a rev guide) for the NBT Evo ID6 head unit (V20153I, 1280×480) in the 2016 M240i.

MTemp was added on 2026-11-23, built on this project's freeze rules. **It hasn't run on the car yet.** Paths are relative to
`D:\BMW APP DEV\Projects\ID6_App_Installer\source\`. See `MBOOST_REDESIGN_GUIDE.md` for the shared groundwork.

> MTemp is the calmest app in the lineup: its data changes about once a second. Use that. A slow tick and a
> small budget cost nothing here, and every write you don't make is a freeze you can't cause.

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
| Hardware | The car; the ENET cable (optional: MTemp must also work through the MOST tunnel); a cold engine for real tests |
| Toolchain | QNX SDP 6.5 `qcc` (gnu++98, C99, `-Werror`, no exceptions); BMW `libAppFramework`/`libCoreFramework`; MSYS2 for host tests; Python + Pillow for art |
| Knowledge | OBD 01 05 (coolant, `A − 40` °C) and 01 5C (oil, `A − 40` °C); BMW UDS `22 DA12` gearbox oil temperature from the EGS (0x18); `diag_link` return codes; the freeze rules; how a time estimate behaves with noisy integer samples |
| Rules | Read only. The owner does installs and car tests. Only the guarded MOST requests |

---

## 2. Architecture & implementation guide

### 2.1 Overview

```
 libMTemp.so (plugin)                         mtemp-qnx (worker)
 ┌───────────────────────────────────┐  UDP      ┌───────────────────────────────────────┐
 │ handlers → state only             │ :42868    │ every 1 s:                             │
 │ tick 250 ms:                      │◄──────────│  DME 01 5C oil, 01 05 coolant          │
 │  validity (stale 4.5 s / 6.5 MOST)│ warm_frame│  EGS 22 DA12 gearbox (also via MOST)   │
 │  WarmProgress → estimate          │ (binary)  │ -3 → pause that signal (gearbox 30 s,  │
 │  values, bars, status, rev guide  │           │       others 2 s)                       │
 │  ≤3 writes, deltas only           │           │ lease offered back every cycle          │
 └───────────────────────────────────┘           └───────────────────────────────────────┘
```

### 2.2 Build order

#### Step 1: The frame (`warm_frame.h`)

```c
struct warm_frame { uint64_t sample[3]; double celsius[3]; int32_t via_most; };   // oil, coolant, gearbox
```

- `sample[i] == 0` means never read.
- Each reading has **its own timestamp**, so one paused signal can go stale while the others stay live.
- `via_most` lets the plugin allow a longer stale limit on the slow transport.

#### Step 2: The worker (`warm_worker.c`)

- One request per signal per cycle, so 3 requests a second. 450 ms timeout each.
- `DIAG_AUTO` (HSFZ first, then MOST), `session=1`, `any_ecu=1` so the EGS can be reached through the tunnel. This project's car answers DA12 over MOST (seen 2026-11-18).
- **Per-signal pauses:**
    - `-3` (failed, link kept): gearbox 30 s, others 2 s;
    - `0` on MOST: 2 s;
    - `-1`: drop the link.
- Exits on SIGTERM, when the parent changes, or when the link is lost for good. The plugin restarts it with back-off.
- `--hmi-trace` mode doubles as the shared trace writer.

#### Step 3: The estimate (`warm_progress.h`): pure logic, test it alone

- **Targets:** oil 85 °C, coolant 75 °C, gearbox 40 °C. "Reached" only clears below 81 / 70 / 35 (hysteresis).
- **Rate:** measured over windows of ≥15 s. The anchor resets after gaps over 45 s.
- **Estimate:** the slowest fluid's `(target − value) / rate`. Given only if every unfinished fluid rises at ≥0.015 °C/s and the result is ≤30 min.
- **Returns:** `0` when everything is warm, `-1` with no estimate yet, otherwise seconds.

#### Step 4: The screen (`plugin/MTemp.xml`, images 58100–58150)

| Model | What |
| --- | --- |
| 50, 51, 52 | Oil, coolant and gearbox value text |
| 53 | Status line: "Measuring warm-up trend", "Estimated warm-up m:ss", "Temperature targets reached", or a "no gearbox" message |
| 54 | Rev guide: "Warm-up guide 2500 RPM" below 60 °C oil, else 3500 |
| 60, 61, 62 | Bars: image 58100 + step (0–20) |

#### Step 5: The plugin (`mtemps.cpp`)

- **Handlers:** visibility (event 11) and focus (event 1) on the page. State only.
- **Tick (250 ms):**
    1. Reap the worker.
    2. If visible, start it (with back-off).
    3. Drain the socket.
    4. Work out validity per signal (stale limit depends on `via_most`).
    5. Update `WarmProgress`.
    6. Build the wanted texts and bar steps.
    7. Write in priority order: values → bars → status → guide. At most **3 per tick**, only changes.
- **Settle** 1.5 s after show or focus, then a **ramp** of 1 write per tick for 2 s.
- **Hide or finalize:** stop the worker and close the socket.

#### Step 6: Wire it up

- `build.sh`: the plugin `.so` and `mtemp-qnx`.
- `tools/stage_payload.py`: APPS entry MTemp / connector **115**, and its RUNTIME_IMAGES.
- `native/tools/make_texts.py`: the texts zip. Manifest connector 115, list weight 210.
- `install.go`: app list, labels, dependencies.
- `hmi_trace_sink.h`: list `mtemp-qnx` so its trace lines are collected.

---

## 3. Design options & possibilities

| Topic | Options | Trade-offs |
| --- | --- | --- |
| **Signals** | Add intake air, ambient, or the DME's own oil temperature DID | More requests per second; each costs bus time. Keep it at about 3–5 a second |
| **Gearbox source** | EGS DA12 (current) / skip on MOST | Including it on MOST needs the 30 s pause, or a silent EGS costs ~2 s every cycle |
| **Estimate** | Linear trend (current) / exponential fit / a learned per-car warm-up curve | Linear is simple but pessimistic near the target; a fit is better but noisier early |
| **Rev guide** | Fixed 2500/3500 (current) / scaled by oil temperature / show the RPM limit as a bar | Scaled is friendlier; a bar costs extra images |
| **Display** | Bars (current) / round dials (reuse MBoost's dial art) / a single "ready" lamp | Dials look nicer; a lamp is the fewest writes |
| **Units** | °C only (current) / follow MBoost's °F/°C choice | Sharing the setting means reading `MBoost.prefs`. Keep it read-only from MTemp |
| **Tick** | 250 ms (current) / 500 ms | Data is 1 Hz, so 500 ms is still fine and halves wake-ups |
| **Auto-close** | Show "Warm" and stop the worker once everything is reached | Frees the gateway for other apps on a long drive |

---

## 4. Pitfalls & things to avoid

1. **Writing from show/hide or `onInit`.**
    - What happens: calling `tick()` from the visibility event and writing in `onInit`. That's exactly the freeze pattern.
    - Instead: only the tick writes.
2. **One silent module costing every cycle.**
    - What happens: an EGS that doesn't answer through MOST costs a ~2 s timeout each time.
    - Instead: pause that signal on its own (30 s); the others carry on.
3. **One staleness rule for both transports.**
    - What happens: MOST readings arrive late, so they flicker to `--`.
    - Instead: use 4.5 s on HSFZ and 6.5 s on MOST.
4. **An early estimate that jumps around.**
    - What happens: integer °C samples make short-window rates noisy.
    - Instead: require ≥15 s windows and a minimum rate; show "Measuring warm-up trend" until then.
5. **The estimate never finishing.**
    - What happens: idling can stall warm-up below target.
    - Instead: cap at 30 min and fall back to "measuring".
6. **"Reached" flapping on the target line.**
    - Instead: use hysteresis (81/70/35 to clear).
7. **Keeping the worker running while hidden.**
    - What happens: it holds bus time and the lease for nothing.
    - Instead: stop it on hide.
8. **Image ID clashes.**
    - What happens: IDs are probably global.
    - Instead: check 58100–58150 against every other app's ranges before changing art.
9. **Missing includes on QNX.**
    - What happens: `errno.h`, `fcntl.h` and `stdio.h` had to be added for `qcc`, though MSYS2 builds passed without them.
    - Instead: always do a real QNX build before calling it done.
10. **A cold-engine test that isn't cold.**
    - What happens: a warm engine skips the interesting part.
    - Instead: test from a proper cold start (overnight).

---

## 5. Testing & validation

| Stage | How | Pass when |
| --- | --- | --- |
| Estimate | Unit tests on `WarmProgress` with scripted samples (rising, flat, gaps over 45 s, hovering at target) | Right ETA within a second; `-1` while flat; `0` once reached; no flapping |
| Worker | Fake gateway / fake MOST tunnel (as `tests/test_mboost_most.py`), gearbox silent | DME reads continue at 1 Hz; gearbox paused for 30 s; exits on SIGTERM and when the parent dies |
| Plugin | `build/test-mtemp` (`tests/test_warm_launch.cpp`, `TEST_WARM`) | No writes in settle, unfocused or hidden; ≤3 per tick; ramp honoured; worker stopped on hide |
| Rescue | `build/test-hmi-rescue` | As for every app |
| Packaging | QNX build; `stage_payload.py --check` | MTemp payload verified, images present |
| Car (owner) | Cold start with the cable; cold start without it (MOST); open and close often; OPTION while open; a diagnostics pull | Oil and coolant climb; gearbox shows on both transports; the estimate appears after ~15–30 s of rising readings; no freeze |

---

## 6. Appendix: reference numbers

| Thing | Value |
| --- | --- |
| Connector / weight | 115 / 210 |
| Worker | `mtemp-qnx`, 1 Hz, 450 ms per request |
| Requests | DME 0x12: `01 5C`, `01 05`; EGS 0x18: `22 DA12` |
| UDP | 42868, `warm_frame` |
| Stale | 4500 ms (HSFZ) / 6500 ms (MOST) |
| Pauses | 2 s; gearbox 30 s |
| Targets / clear | 85/75/40 °C · 81/70/35 °C |
| Rev guide | 2500 rpm below 60 °C oil, else 3500 |
| Tick / hidden | 250 ms / 1000 ms |
| Settle / ramp | 1.5 s / 2 s |
| Budget | 3 writes per tick |
| Models | 50–52 values, 53 status, 54 guide, 60–62 bars |
| Images | 58100–58120 bars (21 steps), 58150 |
