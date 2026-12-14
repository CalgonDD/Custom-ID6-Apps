# MHybrid: design

Status: APPROVED by the owner 2026-12-10 ("Approve both": design and previews v2 in native/build/mhybrid_preview). Builder check done (answers marked *builder check*). Nothing is built yet.
Repo: the GitHub version (`Projects/ID6_Apps_GitHub/source`).
Sources: the handoff `agent_handoff_2026-12-10.zip` (`HYBRIDDECK_FACTS_2026-12-10.md`, from BMW's EDIABAS files in
ISTA 4.49.23; facts only), upstream iDriveDeck's HybridDeck docs at commit 9ded391
(`Reference/iDriveDeck_9ded391_source/source/docs/HYBRID-AND-TUNING.md`), GitHub issue #13.

## 1. Intent

A new iDrive app, **MHybrid**, for plug-in hybrid owners: it shows the high-voltage battery's live state (charge,
health, power, voltage, current, temperatures) and, on a button, the battery's detail (cell extremes and the
high-voltage system's state).

Why: issue #13 (LeongKY) asked for HybridDeck; upstream's HybridDeck doesn't work on their car. The owner wants our
own version, built like our other full-screen apps with all their fixes, rather than a port. **Nobody here has a
hybrid**, so it ships marked untested and its diagnostics must show exactly what the car answered.

## 2. Goals, non-goals, anti-goals

Goals
- Its own app under My Vehicle (not part of M Apps), full screen like MTemps, with every fix the other full-screen
  apps have (section 3).
- **One page, one surface.** A **Battery detail** button on the page switches the same screen between the main
  readings and the detail readings, and a **Back** button (same place) switches back. No second iDrive page, no
  overlay (owner 2026-12-10: "similar to M Apps it needs to be one app, no new pages overlayed").
- **Live:** it reads the whole time the screen is open and stops when you leave it, like MBoost and MTemps. No pause
  and no Refresh (owner 2026-12-10: "I want it to be live info").
- **Choose what's shown, like MTemps** (owner 2026-12-10): OPTION opens iDrive list pages, as MTemps' units and
  targets pages do, to pick the reading for each of the 8 tiles; the choice is saved on the car.
- Works over the network (ENET/HSFZ gateway) and over the MOST tunnel when nothing is plugged into OBD, like MStrobe
  (owner: "is there anyway to get it working over MOST?").
- Every request and reply logged, and a read-only diagnostics section that tells us, from one tester's pull, which
  route reaches the battery unit and which readings it answers.
- Installable from the installer, uninstallable, with README, release notes and GitHub About updated.

Non-goals
- No writes of any kind to any module. No charging control, no SOC limits, no eDrive mode changes.
- Not part of M Apps, not an OPTION page of another app.
- No i3/i8 specific pages (they use another battery file; MHybrid shows what that file has in common, see 5.3).

Anti-goals (a failure even if it "works")
- **Any request other than a `22` read reaching the battery unit (address 07).** The same unit accepts writes that
  open or close the high-voltage contactors and put the battery in test-bench mode. MHybrid must be unable to send
  them: the request builder only builds `22 <id>`, and a test proves a changed byte is caught.
- Showing a wrong value as if it were right (for example upstream's `DD7B` "health fallback", which BMW labels as the
  capacity calibration setting, not health). A reading we can't decode for sure shows a dash.
- Keeping the car awake: polling stops when the page is hidden, like every other app (upstream's 10-minute pause is
  dropped at the owner's request).
- An iDrive freeze: the freeze rules every other app follows (section 3).

## 3. Constraints

- **Full-screen app fixes, all inherited by using the shared screen program (`dash-screen-qnx`) and plugin pattern:**
  wide-screen fit (layer size, `screen_layer.h`), list preview card fitting wide screens (`display.go` handles every
  app's `StatePreview` card), hide/restore leaving the render order (side by side with upstream full-screen apps),
  `hmi_rescue.h` at 50 ms, `trace_update()`, accent colour.
- **Freeze rules** (as MTemps/MService): no screen writes in button or show/hide handlers; writes only from `tick()`;
  `kSettleMs` after a page change, `kQuietMs` after a press.
- **Read-only to the car.** Car steps are read-only, parked, and wait for the owner's "start"; never run installs,
  SSH or vehicle commands from the build machine. Host tests only (fake gateway / fake MOST).
- **Unique numbers:** connector **244** (free of ours, upstream iDriveDeck's list in `coexist_test.go`, and NBT
  Tools' 230); screen control/status ports **42909/42915**, worker frame port **42916**, surface **1315**, list weight
  **236** (*builder check:* 42910-42914 are upstream iDriveDeck's, per `tests/test_upstream_ports.py`).
- **No BMW files** in the repo or release: only ids, byte layouts and our own wording. Upstream is MIT; we take
  facts (which ids it reads), not code, so no notice is needed beyond credit in the README.
- Commits only with the owner's approval, as CalgonDD, no co-author line. Nothing goes to GitHub without approval.

## 4. Approaches (owner picked A, 2026-12-10)

- **A. Modelled on MTemps (picked).** A generator (`tools/make_mhybrid.py`) makes the page, pictures and
  `dash_models_MHybrid.h`; the shared `dash-screen-qnx` draws it; a thin plugin (`src/mhybrid.cpp`) shows values; a
  loop worker (`src/mhybrid_worker.c` -> `mhybrid-qnx`) reads the car with `diag_link.c` and sends a frame over
  loopback UDP once a second. Inherits every proven fix.
- B. Its own drawing program like MShift's. Freer graphics (battery picture, live cell bars) but much more new code,
  and each fix redone by hand.
- C. A tab inside M Apps. Rejected by the owner: it must be its own app.

## 5. Design

### 5.1 Parts

| Part | File |
|---|---|
| Generator | `native/tools/make_mhybrid.py` (outputs `plugin/MHybrid.xml`, `.manifest`, `_screen.pak`, `_ALL_Images.zip`, `_ALL_Texts.zip`, preview card, `src/dash_models_MHybrid.h`) |
| Plugin | `native/src/mhybrid.cpp` |
| Worker | `native/src/mhybrid_worker.c` -> `mhybrid-qnx` |
| Protocol (pure, tested) | `native/src/hybrid_proto.c/.h`: the id table, request builder (`22` only), reply decoders, plausibility |
| Frame | `native/src/hybrid_frame.h` (worker -> plugin) |
| Host tests | `tests/test_hybrid_proto.c`, `tests/test_mhybrid_page.cpp`, `tests/test_mhybrid_worker.py` |

### 5.2 Route (network, then MOST)

- `diag_link` with `transport = DIAG_AUTO`, `kind = DIAG_LOOP`, **`any_ecu = 1`** (like MStrobe), so MOST requests
  may go to 07 as well as the DME.
- Every reply is checked to come from the module asked (07 or 12); a reply from another module is discarded.
- The frame carries `via_most`; the page shows a small "MOST" marker like the other apps.
- If 07 never answers on the route in use, the page says "Hybrid battery not answering" (not a row of dashes with no
  reason), and the trace records the route and the negative reply or timeout.

### 5.3 What it reads

First, once per page visit: `22 F1 50` at 07 -> battery file (SGBD index, handoff table):
`0F22C0`/`0F22C8` SME_F15, `0F1A00` SME_I1, `0F1880` SME_10, `0F1DB0` SME_F18. The file decides which ids are
polled (only ids that file has). Unknown index: poll the main ids anyway (reads only), show "Battery unit
0Fxxxx not recognised - send diagnostics" in the status line.

**Polling** (*my call, builder check*):
- One **cycle** reads every id of the view on screen, one id per request, in table order (voltage and current
  back to back, so Power uses a pair read within the same cycle). A new cycle starts 1 s after the last one ended.
- On the network a cycle takes well under a second. Over MOST each unanswered request can wait 2 s, so a reading
  shows a dash only when it is older than **3 cycles** (not a fixed 4.5 s).
- **Back-off:** when 07 has not answered for 3 whole cycles, the worker stops asking 07 for anything but `DD BC`,
  tried once every 10 s, and the status line says "Hybrid battery not answering"; the DME readings carry on. The
  first answer from 07 brings the full list back.
- The detail view polls only the detail ids (main polling stops while it is shown), and the main view only the ids
  its 8 chosen tiles (plus the power dial's voltage and current) need.

**Readings** (any of these can be picked for a main tile; a reading older than 3 cycles shows a dash; the defaults
for tiles 1-8 are Charge, Health, Pack voltage, Pack current, Battery coolant, Engine coolant, 12 V, Cell temp highest):

| Tile | Request | Decode (data after `62 xx xx`) | Notes |
|---|---|---|---|
| Charge | 07 `22 DD BC` | first u16 BE / 10 % | 0.5-100 accepted |
| Health | 07 `22 63 35` | u32 BE, % | 0-100 accepted. `DD7B` is **not** used |
| Pack voltage | 07 `22 DD B4` (SME_I1/SME_10: `DD 68` if `DD B4` refused) | u16 BE / 100 V | |
| Pack current | 07 `22 DD 69` | s32 BE / 100 A | sign unproven: shown with the sign BMW sends until a car confirms |
| Battery power (the fixed dial, not a tile) | - | V x A / 1000 kW, voltage and current from the same cycle | sign follows current, flagged in the test checklist |
| Battery coolant | 07 `22 DD 6C` | s16 BE / 100 °C | `7F FF` = dash |
| Engine coolant | 12 OBD `01 05` | A - 40 °C | |
| 12 V | 12 OBD `01 42` | (256A + B) / 1000 V | |

**More readings** (shown in the Battery detail view; each can also be picked for a main tile):

| Tile | Request | Decode | Files |
|---|---|---|---|
| Real charge | 07 `22 DD C4` | u16 / 100 %, then u8 valid (1) | all four |
| Cell temp lowest / highest / average | 07 `22 DD C0` | 3 x s16 / 100 °C, then u8 plausible | all four |
| Charge / discharge current limit | 07 `22 DD 7D` | 2 x u16 / 10 A | all four |
| Contactors | 07 `22 DD 60` | u8: 0 open, 1 closed, 2 welded, 3 undefined | all four |
| HV interlock | 07 `22 DD 64` | u8: 0 not OK, 1 OK | all four |
| Insulation | 07 `22 DD 6A` | 3 x u16 kOhm (after-run, **running**, internal), then 3 x u8 valid: shows the **second** u16, gated by the **second** valid byte | all four |
| Battery unit | from `22 F1 50` | SME_F15 etc. | - (detail view only) |

Cell voltage min/max (`DF A0`) is left out: its byte offsets are unproven (add once a pull shows them).

- **OPTION** (iDrive list pages, as MTemps):
  - **Choose tiles** -> Tile 1 ... Tile 8 -> a list of every reading above (except Battery unit). Saved in
    `/var/opt/hmi/data/ID5/MHybrid-tiles` (8 reading numbers; a bad or missing file means the defaults).
  - **Temperature units** -> Celsius / Fahrenheit, saved in `/var/opt/hmi/data/ID5/MHybrid-units` (issue #4).
  - **All back to default.**
- Values out of BMW's plausible range show a dash; the raw reply is in the trace.

### 5.4 Page (one surface)

Proposed (the look is decided with previews before any app code, as for every app):

```
 MHybrid                                         [MOST]  [Battery detail]
 +-----------+ +-----------+ +-----------+ +-----------+   +-----------+
 | 78 %      | | 96 %      | | 352.4 V   | | -12.3 A   |   |  4.3 kW   |
 | CHARGE    | | HEALTH    | | PACK VOLT | | CURRENT   |   |  POWER    |
 +-----------+ +-----------+ +-----------+ +-----------+   |  (dial)   |
 +-----------+ +-----------+ +-----------+ +-----------+   |           |
 | 24.1 °C   | | 88 °C     | | 14.1 V    | | 24.9 °C   |   +-----------+
 | BATT COOL | | ENG COOL  | | 12 V      | | CELL MAX  |
 +-----------+ +-----------+ +-----------+ +-----------+
 [ status: OK / Hybrid battery not answering ]
```

- **Battery detail** button (top right): built like MStrobe's on-page buttons (*builder check:* MTemps has none):
  a real button on the underlying iDrive page, with the highlight ring drawn on the full-screen surface when the
  iDrive knob lands on it (`mstrobe.cpp` `knobSelect`). Pressing it redraws the same surface with the detail tiles
  and the button becomes **Back**. The plugin tells the worker which set to poll (builder's choice how).
- The 8 tiles show the readings chosen in OPTION (section 5.3); each tile's bar, unit and label follow its reading.
- OPTION's list pages are iDrive's own settings pages, as in MTemps (owner: "like MTemps so you can customise what
  you want shown in options"); the app's own screen stays one surface.
- Our own art in the MTemps style; accent colour follows MTools.

### 5.5 Diagnostics

New pull section "MHybrid: hybrid battery (read-only)": runs `mhybrid-qnx --probe` once over the network route and
once forced over MOST, each reading `22 F1 50` at 07 and every main and detail id once, printing request, reply (hex)
or NRC/timeout, and the decoded value. Plus the worker's trace file. Tests prove the probe only sends `22`/`01`.

### 5.6 Installer

- Add to `apps` in `install.go` (`MHybrid`, `mhybrid-qnx`, connector 244, `dash-screen-qnx`, `MHybrid_screen.pak`),
  `stage_payload.py`, `build.sh`, `build_release.py`, uninstall list, accent apps, list order, About text.
- No tick-to-confirm warning (read-only app); its description says "plug-in hybrids only; untested on a car".

### 5.7 Docs and release

README row and section (what it shows, plug-in hybrids only, untested, how to send diagnostics), preview pictures
labelled "(preview)", GitHub About, release notes with the testers' checklist:
1. Parked, ignition on, OBD unplugged: open MHybrid, photo of both views.
2. Same with the ENET cable in.
3. Pull diagnostics with MHybrid ticked; note whether the car was charging or discharging (for the current's sign).

## 6. Tests (host only)

- `test_hybrid_proto.c`: request builder makes only `22 xx xx` (a mutation to `2E`/`31` is caught); every decoder
  with BMW's layouts (DDBC three u16, 6335 u32, DD69 s32 negative, DD6C `7F FF` = dash, DFA0 out-of-range = dash);
  file table picks the right ids; unknown index still polls main ids.
- `test_mhybrid_worker.py` with a fake gateway and fake MOST: replies from the wrong module discarded; 07 silent ->
  "not answering"; detail ids polled only while detail is shown; only the chosen tiles' ids polled; never sends anything but
  `22`/`01`; `--probe` output.
- `test_mhybrid_page.cpp`: the button toggles the view without a new page, no screen write from handlers, stale ->
  dash, units switch, tile choice saved and read back (bad file -> defaults).
- `coexist_test.go` / `test_upstream_ports.py`: connector 244 and the new ports clear of ours and upstream's.
- Go tests: install/uninstall lists include MHybrid; preview card test covers it automatically.

## 7. Left to the builder

Exact tile positions, art and fonts (after the owner approves previews); the plugin's internal state machine; trace
format (follow MTemps); the order of readings in the tile list.

## 8. Not proven

- Whether 07 answers through the head unit at all, on either route.
- The current's sign, the DFA0 offsets, and which battery file each car uses.
- That the main ids answer on a given car (BMW's file says they exist; no car here has a battery unit).
