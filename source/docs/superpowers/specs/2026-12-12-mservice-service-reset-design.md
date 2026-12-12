# MService: service status and reset (design, 2026-12-12)

## Intent

MService can already edit iDrive's service history. The owner wants it to also show each service item the car
tracks (oil, brake pads, brake fluid, vehicle check, ...) and **reset an item to BMW's default**, the same as a dealer
reset after a service. It is for every ID5/ID6 car, petrol and diesel, and it must work over the cable (HSFZ) and over
MOST. The owner tests it on his car before anything goes to GitHub.

Source of the protocol: `BMW_app_research_all_2026-12-11.zip` → `service_reset/SERVICE_RESET_FACTS_2026-12-10.md`
(bytes taken from BMW's own compiled jobs; nothing in it has been sent to a car). The zip holds private BMW files: it
never goes into git or a public post.

## Goals

- A "Service status" page listing every item the cluster reports, with what is left (distance, % or date).
- Reset one item at a time to BMW's default, after a check page that says what will happen.
- Correct bytes for each module's CBS version, found from the module itself, never from the car model.
- The same behaviour over HSFZ and over the MOST tunnel.

## Non-goals (owner, 2026-12-12)

- Setting due dates or distances ("just reset to the default").
- A separate read-only release first: the owner chose **one step**; he tests the full build on his car before release.
- Rebooting the cluster or setting its clock (ISTA does both; this app never does).

## Anti-goals (a build that does these has failed even if it "works")

- Any car request from inside iDrive's process (freeze lesson, Nov 18). The plugin only starts the worker and shows
  its lines.
- Sending CBS 6 bytes to a CBS 5 module or the reverse.
- Reporting "Done" because the module answered positively when a fresh read does not show the item reset (MHD lesson,
  issue 28).
- Retrying a refused reset in a loop, or a refusal with no reason shown (Mini lesson, issue 9).
- Hanging the worker or the page on a MOST timeout (MBoost gearbox lesson).
- Changing anything on the existing, car-tested history pages 100-108 other than the one new tile on page 100.

## Constraints from earlier apps (owner: "make sure we don't fall into any previous issues")

| Past problem | Rule here |
|---|---|
| iDrive freeze from writes starved by busy threads | All car work in `mservice-qnx`; the page uses the full-screen program (`dash_screen.c`) exactly as the history pages do. |
| Two apps on the gateway at once | Hold the shared diagnostics lease (`diagnostic_lease.h`, as the history writes do) from the first request to the last. |
| MOST never loaded before the LD_LIBRARY_PATH fix | Start the worker the way MService already starts it; host tests run the reset over the fake MOST tunnel from day one. |
| A failed MOST request stalled later reads | Each request has a timeout; a failure ends that step with an `E` line and the worker still prints `DONE`. |
| Petrol-only assumptions (diesel, issue 26) | The engine's version comes from its `22 F1 50` index; diesel DDEs are in the table where the research knows them. |
| Decode tuned to one car (S55/N55 vs B58) | Every module's version comes from its own `22 F1 50` answer. |
| Refusal with no explanation (issue 9) | After any negative answer, read `22 10 02` from the cluster (CBS 6) and show the reason in words. |
| "Done" when the read-back disagreed (issue 28) | After a reset, read `22 10 01` again; "Done" only if that item now shows the reset values. |
| Two screen items on one model (issue 13) | New pages go through `tools/make_mservice.py`; its asserts must cover the new model and action ranges. |
| A second press sent a second write | Presses while a reset is queued or running are ignored (as history writes). |
| Pulls that could not explain a problem (issue 19) | Every request and reply goes to `MService-log.txt`, which the diagnostics pull already collects. |

## Approaches considered

- **A. A "Service status" tile on the history page leading to new pages (chosen by the owner).** The car-tested history
  flow stays as it is.
- B. Service status as MService's first page, history one press away. More visible, but it changes the tested first
  page and every knob order, so the history side would need a full re-test. Not chosen.
- Release in two steps (read-only first) was offered; the owner chose one step and his own car test instead.

## What the owner decided

- Reset only, to BMW's default. No due-date setting.
- Approach A, one release step, tested by the owner before GitHub.
- It must work over MOST ("everything needs to work on MOST").
- Resets are offered on **every module type in the version table** (owner, 2026-12-12: "Option 2"), not only on types
  proven on a car. Modules whose index is not in the table stay read-only.

## The design

### Pages (approach A)

| Page | Name | Contents |
|---|---|---|
| 100 | Service history (existing) | One new tile, "Service status", added to the bottom row (the row becomes six narrower tiles). The existing five keep their place numbers. |
| 109 | Service status | Up to 6 rows per page: item name, what is left (km / miles per the existing units choice, %, or due month/year per the existing date choice), and a short state ("due", "overdue", "ok", "reset not offered"). Previous page / Next page. Picking a row opens 110. A "Read again" tile. |
| 110 | Check and reset | The item, the module that will be written (cluster / engine / DSC and its address), the CBS version found, the exact request in hex, any warning, and the buttons "Reset" and "Back to the list". The result of the reset is shown on this same page (as page 103 shows a write). |

Warnings on page 110:
- Brake pads (items 0x02, 0x06): "Only reset after fitting new pads and wear sensors. A worn sensor sets the warning
  again."
- Every item: "Ignition on, car stopped. The car refuses a reset while moving."

### Worker (`mservice-qnx`)

New modes:
- `--cbs-list`: reads `22 F1 50` from 0x60, 0x12 and 0x29 (each answer logged; a module that does not answer is
  reported, not an error for the whole list), then `22 10 01` from the cluster, and prints one line per item.
- `--cbs-reset ID`: the same reads, then the reset of item ID on its owning module, then `22 10 01` again.

Transport: `diag_link` (the HSFZ-then-MOST link MBoost and MTemps use) to the car's modules. The history requests keep
using the head unit's own server (0x63) exactly as now.

Output lines (one line each, read by `src/mservice.cpp`; existing `E`, `S`, `DONE` keep their meaning):
- `V <ecu> <index hex|none> <5|6|?>`: a module's `22 F1 50` index and the CBS version it maps to.
- `I <id> <value> <unit> <state> <month> <year> <count> <owner> <resettable 0|1>`: one item from `22 10 01`.
- `R ok <id>` / `R refused <id> <NRC> <reason code|->` / `R unchanged <id>`: the reset result.
- `T HEX`: the exact reset request, so page 110 can show it before the press (from `--cbs-list`).

### Protocol (from the research; all default session, no `10 03`)

Read: `22 10 01` → `62 10 01` then 12 bytes per item, no count byte. Byte 0 item id; 1-2 value big-endian; byte 3 low
nibble unit (0 %, 1 ×10 km, 2 days, F invalid), high nibble status; 4 service count (low 5 bits); 5 availability %;
6 forecast distance; 7 due month (low nibble; F none); 8 due year (low 6 bits, years after 2000; 0x3F none); 9-11 not
used here.

Owners: oil 0x01 and NOx additive 0x0D → engine 0x12; front pads 0x02 and rear pads 0x06 → DSC 0x29; every other
item → cluster 0x60.

Reset: `2E 10 01` + 12 bytes: `01 <id> 64 1F 80 00 0F FF <month> <year> FF 00`, where month/year are **always** the
"no change" value of the owning module's version: `0F 3F` on CBS 6, `FF FF` on CBS 5. No date is ever built. These
are the bytes BMW's jobs build for the default reset (ISTA's own defaults); the module itself restarts the interval.
So every reset request is one of two fixed byte strings per item.

Before any reset, the worker reads the road speed with OBD `01 0D` from 0x12 over the same link; the reset is only
sent at 0 km/h. If the speed cannot be read, no reset is sent ("Could not confirm the car is stopped"). The engine and
DSC are not known to refuse while moving, so the cluster's own check is not enough.

DSC_25 (CBS 5 DSC): BMW's job reads `22 F1 01` from the DSC before the write. The worker does the same read and logs it
(its meaning is not decoded), then writes.

After any negative reply: if the cluster is CBS 6, read `22 10 02` and report its code:
0 none, 1 bad odometer, 2 bad date, 3 bad coding, 4 module not ready, 5 vehicle moving, 6 not allowed for this item,
7 substitute value active, 8 car parked/ignition off.

### After the reset: what "Done" means

The worker re-reads `22 10 01` from the **module it wrote** (0x12, 0x29 or 0x60), once a second for up to 10 s, and
compares the item with the copy read just before the reset. "Done" (`R ok`) when the item's availability (byte 5)
is now 100 (0x64) **or** its service count (byte 4) has gone up **or** its remaining value (bytes 1-2) has gone up.
If none of these happens in 10 s: `R unchanged` ("Sent, but the car still shows the old value"). The cluster list is
then read again so page 109 shows what the cluster now reports (for oil and pads it may lag behind the owning module;
the page says so if they differ).

### Over MOST

Every module is asked over whichever link `diag_link` has (cable first, then MOST). Reads of 0x60 and 0x29 through
the MOST tunnel have not been tried on a car yet, and neither has any write. A module that does not answer is shown
as "No answer from the cluster/engine/DSC (via MOST)", its items are not offered for reset, and the rest of the page
still works. The owner's car test (cable, then no cable) settles it before release.

### Code to reuse

A read-only CBS probe was built in the original project on 2026-12-10 (`Projects/ID6_App_Installer/source/native/
src/cbs_read.h`: index → family/version table, the 12-byte decode and the refusal texts; tests `tests/test_cbs_read.c`).
Copy it into this tree (never change that project), extend its table as above, and use it from `mservice-qnx`.

### Version table (`22 F1 50` index → CBS version), from BMW's T_GRTB

- Cluster 0x60: KOMB25 (0F1630, 0F1634, 0F1638, 0F163C, 0F1C30, 0F2440, 0F2450) = 5; KOMB01 (0F1160, 0F2070, 0F2080,
  0F25E0) = 5; KOMBRDCT (0F1636, 0F163A) = 6; KOMB_G11 (0F2270, 0F2280, 0F2360, 0F24C0, 0F2540) = 6; KOMBSP18 Mini
  (0F28A0) = 6.
- Engine 0x12: DME_BX8 (0F1D20, 0F1D22, 0F1D26), MEVD1724 (0F1810), S55 (0F1EA0) = 5; DME8FF_R (0F2422, 0F2424,
  0F2426, 0F2428, 0F2429, 0F242A, 0F242C, 0F242E, 0F25A0, 0F25A2, 0F26B4, 0F26E0) = 6. 0F2428 is the owner's B58
  (DME 8.6.1): the facts file left it out and wrongly guessed DME_BX8; our 18 Nov scan and BMW's T_GRTB say DME8FF_R,
  CBS 6 (checked 2026-12-10, `Projects/ID6_App_Installer/SERVICE_RESET_DESIGN_V2_2026-12-10.md`).
- DSC 0x29: DSC_25 (0F1620, 0F1860, 0F1F30, 0F18F0) = 5; DSC_I1 (0F1970, 0F1C50), DSC_G11 (0F2100) = 6.
- Anything not in the table (version "?"): its items are listed but **not offered for reset** ("not supported on this
  car yet"); the index is in the log so it can be added.

Known gaps in the research (version unknown, so reset not offered until filled): engines MEVD172Y, MEVD172, S63TU_R0,
N63TU_R0 and the diesels D73N57E0, D72N47A0, D70BX7A0, D83BX7C0 (the issue 26 G30 530d); D75BX7A0 is CBS 5; DSC_10,
DSC_G30N. To be asked of the PSDZDATA agent.

### Which items are offered for reset

Offered: oil 0x01, front pads 0x02, brake fluid 0x03, rear pads 0x06, particulate filter 0x07, spark/glow plugs 0x0A,
NOx additive 0x0D, vehicle check 0x11 and 0x64, gearbox oil 0x23 — when the owning module's version is known.

Shown, never reset: Service Inclusive 0x05, handover 0x14, running-in 0x15, MOT 0x20, emissions 0x21, and every other
id (their "default" is a date the app does not set). Delivery state 0xFF is refused by BMW's own job and is never sent.

### Data kept

Before every reset the worker saves the full `22 10 01` reply to `MServiceData/cbs-before-<epoch>.txt`, so old values
can be written back by hand if ever needed. There is no undo button.

## Tests (host, before the car)

- Fake modules for 0x60, 0x12 and 0x29 over HSFZ **and** over the fake MOST tunnel, for:
  a CBS 6 car (KOMB_G11, DME8FF_R, DSC_G11), a CBS 5 car (KOMB25, DME_BX8, DSC_25), the owner's mixed car (cluster
  0F163A KOMBRDCT CBS 6, engine 0F2428 DME8FF_R CBS 6, DSC 0F1860 DSC_25 CBS 5), a car with an unknown index, a refusal with `22 10 02` = 5, a module that
  answers positively but whose next read is unchanged, and a MOST timeout in the middle.
- Each test checks the exact request bytes sent, that no reset is sent to an unknown-version module, and the `R` line.
- Page test: the new tile on 100, pages 109/110, knob order, presses ignored while a reset runs, the history pages
  unchanged.

## Car test (owner, before release)

Ignition on, parked: open Service status and compare it with iDrive's own service screen; reset one item that is due
(or the vehicle check), then check iDrive's screen and the cluster. Once over the cable, once without it (MOST). A pull
afterwards gives MService-log.txt.

## Left to the builder

- The tile and row artwork, following the existing MService style.
- New page, place, model and action numbers. Constraint: `make_mservice.py` today allows 60 places
  (`TILE_MODEL0 + places <= RING_MODEL0`, `SELECT0 + places <= BG_MODEL0`) and uses 55; pages 109/110 and the new tile
  need 11 more, so the ranges must move. Existing places 0-54, their select actions and every car-tested id stay the
  same; only new ones get new numbers. `mservice.cpp`'s per-page arrays (`pageKnob_[9]`, the page masks) grow to cover
  109 and 110.
- How the plugin words each state, within the rules above.
