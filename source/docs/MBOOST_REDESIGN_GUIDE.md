# MBoost from scratch: a redesign guide

How to plan, build and ship your own version of MBoost, the live gauge app for the NBT Evo ID6 head unit
(firmware NBTevo_V20153I, 1280×480) in the 2016 M240i.

Everything here comes from how the current MBoost (2026-11-23) is actually built
and from what the car has shown us. Paths are relative to `Projects/ID6_App_Installer/source/`.

> **The one rule that matters most:** the iDrive HMI can freeze if a plugin sends screen updates at the wrong
> moment or in bursts. Almost every design decision below exists because of that. If you remember nothing else:
> *only a timer tick writes to the screen, a few writes per tick, never from a button or page event.*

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

### 1.1 Hardware

| Item | Why |
| --- | --- |
| The car (NBT Evo ID6, V20153I) | The only real test. The PC can't run the HMI. |
| ENET cable (OBD to Ethernet) | Fast diagnostics over HSFZ (port 6801). Also how the installer reaches the head unit. |
| A Windows PC | Runs the installer (Go + WebView2) and the host tests (MSYS2). |
| Optional: a second way to read the head unit's logs | The installer's diagnostics pull already collects the HMI trace and rescue counts. |

Without the ENET cable plugged in, MBoost still works, more slowly, through the **MOST tunnel**: the head
unit's own route to the car's modules (DSYSMOSTServer via the DSI library). Design for both.

### 1.2 Software and toolchain

| Tool | Version / where | Used for |
| --- | --- | --- |
| QNX SDP 6.5 (`qcc`, `ntoarm-gcc` 4.4.2, `gcc_ntoarmv7le`) | `/opt/qnx650` (WSL/Linux) | Building the plugin `.so` and the worker executable |
| BMW private frameworks | `native/frameworks/libAppFramework.A.so`, `libCoreFramework.A.so` (pulled from the car) | Linking the plugin |
| QNX runtime libraries | `native/runtime/` (`libm.so.2`, `libsocket.so.3`, `libstdc++.so.6`) | Linking against what the car has |
| MSYS2 (`C:\tools\msys64`) with g++ and make | `PATH=/c/tools/msys64/usr/bin` | Host tests (`native/Makefile`) |
| Python 3 (`python`, there is no `python3`) with Pillow | | Art generation, texts, staging, tests |
| Go | `go.mod` | The Windows installer |

**Compiler limits that shape the code:**
- C++ is **gnu++98** with **no exceptions** (`-fno-exceptions`). There's no `std::string`, `<thread>`, lambdas or `auto`. Use fixed `char[]` buffers and `snprintf`.
- C is **C99**, `-Wall -Wextra -Werror`: every warning breaks the build.
- The plugin must not change the size or layout of `bmw::PluginApp` (352 bytes; see `native/sdk/bmw_list.h`).

### 1.3 Knowledge you need

1. **The BMW plugin framework** (`bmw::PluginApp`, reverse-engineered, see `native/sdk/bmw_list.h`):
   - `updateModel(model, value)` overloads for text, `ImageID`, `int`, `bool` and lists. **Only call overloads confirmed present in your car's `libAppFramework`.** The `bool` one (`_ZN3bmw9PluginApp11updateModelEjb`) was checked for V20153I.
   - `addHandler(action, delegate)` for buttons, and `addHandler(state, event, delegate)` for page events (event 11 = visibility, event 1 = focus).
   - `post(Message, delayMs)` posts a delayed message to yourself. This is your timer.
2. **The DescFile XML** (`plugin/MBoost.xml`): `hmiStates` (pages), components (`image`, `label`, `button`, lists), `models` (`imageIdModel`, `raDataModel`), and properties (9 = width, 10 = height, 20 = x, 21 = y, 3 = visible).
3. **Diagnostics:**
   - UDS (`22 xxxx` read data by identifier) to the DME (0x12) and EGS (0x18).
   - OBD-II mode 01 PIDs (`01 0C` RPM, `01 05` coolant, `01 5C` oil temperature…).
   - HSFZ framing on TCP 6801.
   - Negative response codes (NRC 0x21 busy, 0x22, 0x31, 0x7E, 0x7F).
4. **QNX processes:** `fork`/`exec` (`spawn`), `SIGTERM`, `getppid` to notice a dead parent, thread priorities (`tHMI_App` runs at 10, the framework Loopers at 11).
5. **The freeze history:** read `Diagnostics/Crash_analysis_work/FREEZE_MITIGATION_PROPOSAL_2026-11-18.md` and `native/src/hmi_rescue.h` before writing a single `updateModel` call.

### 1.4 Ground rules for this project

- The owner does every install and car action. No live vehicle commands from the build PC.
- MBoost **only reads**. It never writes to a module, codes anything or clears faults (that is MCodes' job).
- On MOST, only the guarded requests are allowed (`dsi_request_allowed`: 0x01, 0x02, 0x05, 0x0F, 0x10). **Never** 0x0C, 0x00, 0x06 or 0x0D.

---

## 2. Architecture & implementation guide

### 2.1 The big picture

```
 ┌───────────────────────── head unit (QNX) ─────────────────────────┐
 │                                                                   │
 │  HMI process (iDrive)                                             │
 │   └─ libMBoost.so  (plugin, C++98)                                │
 │        • page/focus/button handlers  → change STATE only          │
 │        • 100 ms tick                 → reads frames, writes ≤3    │
 │        • rescue thread               → unsticks blocked writes    │
 │              ▲  UDP 127.0.0.1:42860 (text frame "NBG7")           │
 │              │                                                    │
 │  mboost-collector-qnx  (worker, C99, separate process)            │
 │        • diag_link: HSFZ first, MOST tunnel fallback              │
 │        • reads only the signals asked for (--signals MASK)        │
 │                                                                   │
 └───────────────┬─────────────────────────────┬─────────────────────┘
                 │ ENET / HSFZ :6801           │ MOST (DSI → gateway)
                 ▼                             ▼
            ZGW gateway  ──►  DME 0x12 (engine), EGS 0x18 (gearbox)
```

Why two processes? A diagnostic request can block for hundreds of milliseconds. If that happened inside the
HMI process, the whole iDrive would stall. The worker can block, crash or be killed without touching the
HMI, and the plugin's job stays cheap: read a UDP packet and update a few models.

### 2.2 Build order (bottom up)

Build and test each layer on the PC before you start the next.

#### Step 1: The signal table (`boost_signals.def`)

One X-macro line per signal: id, name, range low/high, unit kind, wide caption, narrow caption.

```c
SIGNAL(BOOST, "Boost", 0, 35, PRESSURE_PSI, "Boost", "Boost")
SIGNAL(COOLANT, "Coolant", 0, 130, TEMPERATURE, "Coolant", "Cool")
```

- Everything else is generated from it: the `BD_*` enum, captions, handler tables, the signal list page.
- **Keep the order stable**: saved settings store signal *indexes*. Only ever append.
- Keep the count under 32 so a signal set fits a 32-bit mask (`bd_channels_fit_mask` enforces it).

#### Step 2: The core (`gauge_core.c/h`): pure C, no I/O

- **Decoding:**
  - `bd_decode_did(did, bytes)` for BMW identifiers (e.g. `DA12` gearbox oil temperature);
  - `bd_decode_obd(pid, bytes)` for OBD mode 01.
- **Units:** `bd_display_selected` / `bd_unit_selected` convert stored SI values (bar, °C, km/h) to what the user picked.
- **Bar fill:** `bd_bar(signal, value)` gives 0..1000 in the signal's range, independent of units.
- **Freshness:** `bd_is_fresh(frame, signal, elapsed)` checks a 2.5 s staleness limit (3.5 s for temperatures).
- **Wire format:** `bd_encode` / `bd_parse` handle the text frame (magic `NBG7`, sequence, `sent_ms`, value and age for every signal).

Test it first: `tests/test_core.c` uses recorded payloads, sentinels, signed timing and stale data.

#### Step 3: The diagnostic link (`diag_link.c`, `most/`)

- **One API for both transports:** `diag_link_init`, `diag_link_tick`, `diag_link_up`, `diag_link_request(...)`, `diag_link_on_most`, `diag_link_close`.
- **HSFZ:**
  - find the gateway by UDP broadcast (`discover_gateway`), accepting only the exact `DIAGADR10` tag and rejecting the answer if two different gateways reply;
  - then TCP 6801.
- **MOST fallback:**
  - the DSI client, with `any_ecu` so the EGS can be reached through the tunnel;
  - every outgoing message passes the guard.
- **The lease:** only one app may hold the diagnostic connection. `session` mode offers the lease back between cycles. Waiting for a lease is capped at 3 s.
- **Return codes** your worker must handle:
  - `>0`: reply length;
  - `0`: refused or unusable;
  - `-1`: link lost (drop and reconnect);
  - `-3`: failed but the link is still there (MOST: that module didn't answer).

#### Step 4: The worker (`collector.c`, MBoost section)

```
loop while running and parent alive:
    tick the link
    if link up:
        for each wanted signal whose pause has expired:
            rc = request(signal)
            rc ==  1 → store value + timestamp
            rc == -3 → pause THIS signal (2 s; gearbox 30 s); continue with the next
            rc ==  0 → on MOST, pause 2 s
            rc == -1 → drop the link, break
        offer the lease back
    send one frame over UDP to 127.0.0.1:42860
    sleep to the next cycle (check `running` every ≤100 ms)
```

- **Arguments:** `--host IP | --demo`, `--signals MASK`, `--session`, `--alert-tone`, `--cycles N` (for tests), `--trace`.
- **Schedule:**
  - core signals every cycle;
  - extra OBD PIDs at most every 2 s each, staggered (`start + 100 + i·65 ms`) so they don't all land on the same cycle.
- **Exit cleanly:** on `SIGTERM`, when `getppid()` changes, or when the link is lost for good. The plugin restarts it with back-off (`worker_backoff.h`).

#### Step 5: The plugin skeleton (`mboost.cpp`)

The class holds: the socket, the last frame, visibility bits for every page, the focus flag, the settle/quiet
timers, a pending-change slot per kind of handler, and a **"what is on screen" cache for every model**.

```cpp
bool onInit() {
    rescue_start();                       // freeze watchdog thread (HMI_RESCUE)
    prefs_.load(...) || prefs_.migrate(...);
    open + bind UDP 127.0.0.1:42860, non-blocking, close-on-exec;
    addHandler(page, 11, visibility<i>); addHandler(page, 1, focus<i>);   // every page
    addHandler(40+c, chooseColor<c>);  addHandler(2400+20*row+choice, ...);  addHandler(600+s, ...);
    return true;                           // NOTHING written here
}
```

#### Step 6: The handlers (state only)

```cpp
template <unsigned C> bool chooseColor(const bmw::Parcel&) {
    pendingColor_ = C;                     // remember it
    quietUntil_ = now + 400;               // let the HMI finish its own press animation
    return true;                           // no updateModel, no file I/O, no spawn
}
bool pageEvent(unsigned i, bool show) {
    set/clear visible bit; if shown: settleUntil_ = now + 1500;
    if the gauge page was hidden: stop worker + chime, forget the frame;
    if nothing was visible before: ++generation_, postPoll();
}
```

#### Step 7: The tick (the only place that writes)

```cpp
void tick() {
    reap();                                         // collect exited children
    if (!visible_) { keep polling only to reap; return; }
    applyPending();                                 // handlers' changes → prefs + save
    startCollector(now);                            // only if gauge page visible, back-off respected
    drain();                                        // read every queued UDP frame, keep the newest
    evaluateAlerts(now, elapsed);                   // hysteresis + 12 s chime gap
    if (focused_ && now >= settleUntil_ && now >= quietUntil_) {
        unsigned budget = 3;                        // writes per tick, for the whole app
        flushGauges(budget) / flushSettings(budget);   // order depends on what is visible
    }
    postPoll();                                     // schedule the next tick AFTER the writes
}
```

Every write goes through a helper that compares with the cache and spends budget only on a real change:

```cpp
bool image(unsigned model, unsigned& shown, unsigned value, unsigned& budget) {
    if (shown == value) return true;     // free
    if (!budget) return false;           // try again next tick
    --budget; shown = value;
    trace_update(this, "MBoost", model, bmw::ImageID(value));   // wraps updateModel + rescue timing
    return true;
}
```

`flushGauges` walks the nine gauges **round-robin** from a cursor, so with a budget of 3 every gauge still gets
its turn under load.

#### Step 8: The screen (`MBoost.xml` + images)

- **Gauge page (state 100) at 1280×480:**
  - the background (model 69, image 56300);
  - eight tiles at 216 px wide in two rows, plus one tall tile on the right (slot 8);
  - per gauge: caption label (370+i), value label (300+i), horizontal bar image (320+i), dial image (330+i);
  - an alert strip at the bottom (image model 68 + label 119).
- **Bars and dials are pre-rendered images, not drawn:**
  - horizontal bar: `55000 + palette·16 + step` (16 LED segments since the Option A art, 2026-11-23);
  - vertical bar: `56100 + palette·16 + step` (palette 8 = the blue-silver-orange-red gradient);
  - dial: `58401 + palette·13 + step` (12 steps);
  - `58400` is a transparent 1×1 used to hide whichever of bar or dial isn't in use.
- **Settings pages:** 520 (menu), 521–528 (each setting's radio list), 104 (colour), 500 (gauge list), 510–518 (each gauge's signal list).
- **Texts:** `MBoost_ALL_Texts.zip` (via `native/tools/make_texts.py`).
- **Manifest:** `plugin/MBoost.manifest`, connector id 100, auto-start.

#### Step 9: Settings persistence (`boost_prefs.h`, `small_file.h`)

- **Files:**
  - `MBoost.prefs`: colour plus 8 choice rows;
  - `MBoost.signals`: nine slot assignments, format 'B' v3.
- **Save** from the tick only, with a temp file + `rename()`. **No `fsync`:** it can block for seconds on the head unit's flash.
- **If the save fails,** apply the change anyway and show "Could not save settings".
- **Migrate once** from the old `MBoost-color` / `MBoost-units` files.

#### Step 10: Build, stage, package

1. Copy `native` to `/c/qnxbuild/native_<tag>_<time>`, delete `build/`, run `sh build.sh`.
2. Copy `out/libMBoost.so` and `out/mboost-collector-qnx` back.
3. Run `python tools/stage_payload.py`, then `--check`. It checks every image the code can reference (`RUNTIME_IMAGES`) exists in the zip.
4. Build the installer with `python tools/build_release.py`.
5. Register any new settings files in `install.go` so uninstall removes them.

---

## 3. Design options & possibilities

### 3.1 How to draw gauges

| Option | Pros | Cons |
| --- | --- | --- |
| **Pre-rendered image steps** (current) | One `ImageID` write per change; the HMI just swaps a picture; very cheap | Big image zip (~900 images); resolution limited to the step count; new colours mean regenerating art |
| Text-only values | Smallest; fewest writes | No visual "at a glance" reading |
| Fewer, coarser steps (e.g. 16) | Fewer writes when a value jitters | Steppier needle |
| More steps (64+) | Smoother | More writes (each step change is a write), larger zip |
| Canvas / custom drawing | Free-form | **Not available**: the framework only gives models; no drawing API is known |

Tip: a value that wobbles across a step boundary costs a write every tick. Add **hysteresis on the step**:
only change when the new step differs by ≥1 for two ticks, or by ≥2 at once.

### 3.2 Where the data comes from

| Source | Speed | Needs cable | Notes |
| --- | --- | --- | --- |
| **HSFZ (ENET)** | Fast (tens of ms per request; MShift polls RPM every 35 ms) | Yes | Best for boost/RPM |
| **MOST diagnostic tunnel** | Slow (hundreds of ms), some modules don't answer | No | Must pause failing signals; guard every message |
| **MOST FBlock 05.00 vehicle data** | Pushed by the gateway (speed 0x621, probably RPM 0xCD0) | No | Read-only notifications; still being probed (`--vehicle-probe`). Could replace polling for RPM and speed |
| OBD mode 01 | Standard, slower than BMW identifiers | Same link | Good for extras (load, MAF, trims…) |
| BMW identifiers (`22 xxxx`) | Fast, BMW-specific | Same link | Needs known identifiers per DME/EGS |

### 3.3 Worker ↔ plugin transport

| Option | Pros | Cons |
| --- | --- | --- |
| **Loopback UDP, text frame** (current) | Simple; loss-tolerant; plugin never blocks (non-blocking socket); easy to log | Text parsing cost (small) |
| Binary UDP struct | Less CPU | Version skew is silent; harder to debug |
| Shared memory | Fastest | Locking between processes; a crashed worker can leave it half-written |
| Pipe | Simple | Can block or fill; dies with the reader |

Whatever you pick, put a **magic + version** in the frame (`NBG7`) and reject anything else.

### 3.4 Tick rate and budget

| Choice | Effect |
| --- | --- |
| 100 ms tick, budget 3 (current, with the rescue) | ≤30 writes/s; car-tested with no crashes (74 of 338 writes got stuck, all rescued in ~7 ms) |
| 250 ms tick, budget 3 (old default) | ≤12 writes/s; feels slower |
| Faster than 100 ms | **Not recommended.** No car evidence it's safe |

### 3.5 Settings UI

| Option | Pros | Cons |
| --- | --- | --- |
| **Radio lists (`updateModel(bool)`) + background sync** (current) | Native look; lists are ready when opened | Needs the `bool` overload; many models to keep in sync |
| Write the list only when it opens | Fewer models in total | A burst exactly when the HMI is busiest (page animation). Avoid it |
| Text labels only ("Units: psi"), cycle on press | Very few models | Less discoverable |

### 3.6 Alerts

- **Screen strip only, or strip + chime.** The chime is a separate short process (`--alert-tone`) so audio can't block the plugin.
- Use **hysteresis**: enter above the threshold, leave a few degrees below it. Apply a **minimum gap** between chimes (12 s).
- Oil pressure only counts with the engine running (≥600 rpm), or every start-up would raise it.

### 3.7 Page layouts you could try

- **Fewer, bigger gauges** (e.g. 4 + 1): fewer writes and easier to read while driving.
- **A "track" page:** boost, oil temperature, coolant, gearbox oil temperature, with min/max memory.
- **A peak-hold marker:** a second image layer per gauge, updated at most once a second.
- **Per-gauge colour by threshold** (green/amber/red): a different palette offset instead of an extra model.

---

## 4. Pitfalls & things to avoid

### 4.1 Freeze traps (the important ones)

1. **Writing from a handler.**
    - What happens: a write from a button, focus or visibility handler runs on a framework Looper in the middle of the HMI's own work. This caused real freezes.
    - Instead: handlers set a pending flag; the tick writes.
2. **Writing in `onInit`.**
    - What happens: the HMI is still building the app list.
    - Instead: write nothing until a page is shown **and** the 1.5 s settle has passed.
3. **Bursts.**
    - What happens: one radio press re-sending ~80 models (an earlier version did this) or "refresh all" on page show.
    - Instead: a budget per tick for the **whole app**, and a cache so unchanged values are never re-sent.
4. **Writing while unfocused.**
    - What happens: while an OPTION menu or popup is open, the HMI is animating.
    - Instead: skip flushing when `focused_` is false.
5. **Hover previews.**
    - What happens: a page that renders when the app is only hovered in the list counts as visible, so it starts the worker and writes during the list animation.
    - Instead: use a static preview state (`native/tools/preview.py`) or make sure nothing starts until a real open.
6. **Rescheduling the tick before writing.**
    - What happens: `postPoll()` before the writes can stack ticks when a write is slow.
    - Instead: schedule the next tick **after** this tick's writes.
7. **Removing the rescue.**
    - What happens: some writes get stuck (a framework Looper starves `tHMI_App`).
    - Instead: keep `HMI_RESCUE`. The 100 ms tick (`HMI_FAST_DRAW`) refuses to build without it. That's deliberate.
8. **Unconfirmed framework calls.**
    - What happens: a symbol missing from `libAppFramework` fails at load time and the app disappears.
    - Instead: check every new `updateModel` / `setProperty` overload against the car's library (`native/tools/audit_framework_abi.py`).

### 4.2 Data and bus traps

- **One failing signal stalling the round.** On MOST a module that doesn't answer costs ~2 s per request. Pause *that signal*; keep reading the others.
- **Asking for everything.** Read only the signals on screen or used by an alert (`--signals`). Each extra request takes bus time from the DME.
- **Holding the lease.** Other apps (MShift, MCodes, MHDLive, MTemp) need the gateway too. Offer it back every cycle.
- **Trusting the wrong gateway.** Match the discovery tag exactly. If two answer, trust neither.
- **Stale values shown as live.** Show `--` once a value is older than its stale limit. Never freeze the last number on screen.
- **Unsupported PIDs.** Check the PID support bitmaps before asking for fuel rate and the like.
- **Petrol vs diesel substitutes.** This car is petrol: don't fall back to diesel identifiers.
- **Never send forbidden MOST requests** (0x0C, 0x00, 0x06, 0x0D) or anything outside the allowed function block.

### 4.3 Process and file traps

- **Orphaned workers.** If the HMI restarts, the worker must notice (`getppid()` changed) and exit.
- **Restart storms.** A worker that exits at once must be restarted with back-off, not every tick.
- **Zombies.** `reap()` with `waitpid(WNOHANG)` every tick, even while hidden, until children are gone.
- **`fsync` on the head unit.** It can block for seconds. Use temp file + `rename`, and save from the tick only.
- **Not closing the socket on shutdown.** Rebinding 42860 fails until the old one is gone.
- **Inheriting file descriptors.** Set `FD_CLOEXEC` so workers don't keep the plugin's socket open.

### 4.4 Asset and ID traps

- **Image IDs are probably global across apps.** Overlaps have already happened twice: earlier dials vs MCodes 57002/57010–57012, and MLaunch vs another app's 57800/57801. Keep a table of every app's ranges and check new ones against it.
- **Model and action IDs must match the XML exactly.** A handler registered on the wrong id does nothing, silently.
- **Saved signal indexes:** inserting a signal in the middle of `boost_signals.def` scrambles everyone's saved gauges.
- **Missing images:** a referenced ID that isn't in the zip shows nothing. `stage_payload.py --check` catches this only if `RUNTIME_IMAGES` lists the full range.

### 4.5 Toolchain traps

- **gcc 4.4 / C++98:** no `nullptr`, `override`, `<cstdint>` in some headers, range-for or lambdas.
- **`-Werror` with C enum mixing:** compile C files as C objects, not as C++.
- **QNX-only headers** (`errno.h`, `fcntl.h`, `stdio.h`) must be included explicitly. MSYS2 often pulls them in for you, so host builds hide the mistake.
- **Escaping in shell heredocs:** writing C strings containing `\n` through a heredoc can turn them into real newlines. Edit those lines in an editor.

---

## 5. Testing & validation

Validate each stage before building the next.

### Stage 1: Core

- **Test:** `tests/test_core.c` (recorded payloads, decode, units, `bd_bar`, encode/parse round-trip, stale handling).
- **Pass:** every decoded value matches a known-good recording, and the frame round-trips exactly.

### Stage 2: Worker on the PC

- **Test:** `tests/test_transport.py` runs the worker against a fake HSFZ gateway. `tests/test_mboost_most.py` runs it against a fake MOST tunnel where the gearbox never answers.
- **Check:**
  - only the selected signals are requested;
  - OBD extras at most every 2 s;
  - a failing gearbox doesn't delay DME reads;
  - demo mode never touches the vehicle;
  - the worker exits on `SIGTERM` and when its parent dies.

### Stage 3: Plugin against the stub framework

- **Test:** `build/test-plugin-MBoost` (shared screen-rule test) and `build/test-mboost` (`tests/test_mboost.cpp`). Both use `tests/stubs/bmw_list.h`, which records every `updateModel`.
- **Must pass:**
  - **early click:** a press during the settle writes nothing;
  - **focus loss:** nothing is written while unfocused;
  - **hide:** the worker stops and nothing is written;
  - **budget:** never more than 3 writes in a tick;
  - **deltas:** an unchanged frame produces zero writes;
  - **settings:** a radio press writes nothing from the handler, and the tick writes ≤3;
  - **save failure:** the change still applies.
- Also run the slow variant (`test-plugin-MBoost-slow`, 250 ms) and the back-off test (`test-backoff-MBoost`).

### Stage 4: Rescue

- **Test:** `build/test-hmi-rescue`.
- **Check:** a write stuck ≥50 ms raises `tHMI_App`. Priority is always restored. Another app's rescue is respected.

### Stage 5: Visual check on the PC

- Render the page from the real XML and image zip with sample values (as done for the MBoost preview, `native/build/mboost_preview/`).
- **Check:**
  - tiles line up;
  - bars and dials hide each other correctly;
  - the alert strip fits;
  - "--" shows with no data;
  - every colour palette looks right.

### Stage 6: Build and package

- The QNX build is clean under `-Werror`.
- `stage_payload.py --check` reports every app payload verified.
- `audit_framework_abi.py` shows that every imported symbol exists in the car's `libAppFramework`.
- The Go tests pass. The known Windows-only failures are executable bit and symlinks.

### Stage 7: On the car (owner only)

In this order, one step at a time:
1. Install and restart iDrive. MBoost appears in the list, and hovering it doesn't start anything.
2. Open it with the engine off and no cable. "--" values, no freeze, OPTION opens and closes cleanly.
3. Engine on, cable in. All nine gauges read, and boost moves with the throttle.
4. Unplug the cable while it runs. It falls back to MOST, slower but still reading, and the gearbox still shows.
5. Settings: change units, style, colour and a gauge's signal. Lists open already ticked, and changes stick after an iDrive restart.
6. Alert: set coolant high to its lowest option with a warm engine. The strip shows, and the chime sounds if chosen, no more than once every 12 s.
7. Open and close MBoost repeatedly, switch to other apps, and open the OPTION menu while it runs.
8. Do a diagnostics pull with "trace" ticked. Check:
    - every stuck write was rescued;
    - no write came from a handler;
    - the write rate stayed within budget.

**A stage passes only on evidence** (test output, a trace, the owner's report), never on "it should work".

---

## 6. Appendix: reference numbers

| Thing | Value |
| --- | --- |
| Screen | 1280×480 |
| Connector id | 100 (`MBoost.manifest`) |
| Plugin / worker | `libMBoost.so` / `mboost-collector-qnx` in `/var/opt/hmi/data/ID5/Plugins/MBoost/` |
| Settings files | `/var/opt/hmi/data/ID5/MBoost.prefs`, `MBoost.signals` (old: `MBoost-color`, `MBoost-units`) |
| UDP port | 42860 (loopback) |
| Frame | text, magic `NBG7`, 31 signals × value + age, max 768 bytes |
| Stale limits | 2.5 s (3.5 s temperatures) |
| Tick | 100 ms visible (250 ms without fast draw), 1000 ms idle |
| Budget | 3 writes per tick, whole app |
| Settle / quiet | 1.5 s after show or focus return / 0.4 s after a press |
| Rescue | stuck ≥50 ms → `tHMI_App` 10→12 |
| Worker restart | back-off from 2 s |
| Pauses | failing signal 2 s, gearbox on MOST 30 s; OBD extras ≤ every 2 s |
| Chime gap | 12 s |
| Lease wait | ≤3 s |
| Diagnostic addresses | DME 0x12, EGS 0x18; HSFZ TCP 6801 |
| Gauge page | state 100; captions 370+i, values 300+i, bars 320+i, dials 330+i, alert 68/119, background 69 |
| Settings pages | 520, 521–528, 104 (colour), 500, 510–518 |
| Actions | colours 40–48, setting choices 2400+20·row+choice, signals 600+s |
| Images (Option A) | bars 55000–55256, normal strip 55500, vertical 56100–56244, background 56300, alert strip 58399, transparent 58400, dials 58401–58608. Art: `native/tools/make_mboost_art.py`; preview: `native/tools/render_mboost_page.py` |

**Files to read first:** `native/src/mboost.cpp`, `native/src/gauge_core.h`, `native/src/boost_signals.def`,
`native/src/collector.c` (MBoost section), `native/src/diag_link.h`, `native/src/hmi_rescue.h`,
`native/src/boost_prefs.h`, `native/plugin/MBoost.xml`, `native/sdk/bmw_list.h`, `tests/test_mboost.cpp`.
