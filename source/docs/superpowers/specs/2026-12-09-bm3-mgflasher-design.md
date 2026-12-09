# BM3 and MGFlasher: design

Status: APPROVED by the owner 2026-12-09 ("I approve"). Flap and Active Sound greyed out when no bootmod3 marker is found (owner agreed). Nothing is built yet.
Repo: the GitHub version (`Projects/ID6_Apps_GitHub/source`). After it is built and tested here, the main ID6 chat is
briefed to add both apps to the Private Build, as with the units work.

## 1. Intent

Two new iDrive apps for cars tuned with bootmod3 or MG Flasher. They do for those tunes what MHDLive does for MHD:
switch maps and the tune's live options from iDrive, and show what the engine reports back.

Why: users with those tunes want them. The owner's car runs MHD, so **nobody here can test either app on a car**. The
owner will release them marked untested; people with those tunes will test them and report problems, with
diagnostics. The design therefore puts safety and good diagnostics ahead of features.

## 2. Goals, non-goals, anti-goals

Goals
- **BM3**: map slots 1-4 (the active slot read when the page opens), exhaust flap (auto / open / closed), Active
  Sound (on / off), burbles (off, 4, 8, 12).
- **MGFlasher**: a Gen 1 / Gen 2 / Off choice (saved), then map 0-4, burbles, Max Cooling, exhaust flap, valet,
  antilag, ethanol override (on/off and %), radiator flap (Gen 2 only); ethanol content shown (read only).
- Each tile shows what the engine reports back, like MHDLive.
- Every request and reply logged, so a tester's diagnostics show exactly what happened.
- Installable from the installer like the other apps; README, About and release notes updated.

Non-goals
- No flashing, no tune changes beyond the tune's own live options listed above.
- No MOST-only features beyond what the protocol allows (BM3 burbles are network-only, see 5.2).
- Not part of M Apps.

Anti-goals (a failure even if it "works")
- Any write sent before the gate passes (BM3: ROM identified; MGFlasher: valid current value read).
- Anything sent to an MHD car or a stock car. The app must refuse when the tune isn't recognised.
- Copying bootmod3's or MG Flasher's logos, pictures or wording, or implying they made or support these apps.
- An iDrive freeze: the apps must follow the freeze rules every other app follows.

## 3. Constraints

- **Car-safety rules:** both apps write to the DME (0x12). Each needs this approved design and a car test plan before
  car use; the test plan is the testers' checklist in the release notes (section 9).
- **Never run installs, SSH or vehicle commands from the build machine.** Host tests only (fake gateway).
- **Freeze rules** (`Diagnostics/Crash_analysis_work/FINDINGS_HMI_freeze`, as in MService and MHDLive): no screen writes
  in button or show/hide handlers; writes only from `tick()`; `kSettleMs` after a page change, `kQuietMs` after a
  press; `hmi_rescue.h`; `trace_update()`.
- **Licence:** iDriveDeck and its bootmod3 source are MIT. Request bytes, DIDs, addresses, the ROM table and test
  approach may be reused with their MIT notices kept (a `THIRD_PARTY_NOTICES` entry and a header comment in each
  reused file). Their wordmark images are not used.
- **Connector ids** must be unique: 251 (BM3) and 252 (MGFlasher), checked against our taken list (100, 103, 104,
  105, 115, 120, 217-219, 247-250), iDriveDeck's (103, 111, 116, 239, 240) and the Doom fork's.
- Commits only with the owner's approval, as CalgonDD, no co-author line.

## 4. Approaches (owner picked A)

- **A. Modelled on MHDLive (picked).** Each app: a full-screen page of tiles drawn by the shared screen program
  (`dash-screen-qnx` + its own `<App>_screen.pak`), a thin plugin, and a one-shot worker per press using our
  `diag_link.c` (network, then MOST). Most work for pages and pictures, but consistent with our apps and the safest
  against freezes.
- B. Port iDriveDeck's apps nearly as they are. Quickest, but their plugins update iDrive from the poll handler (the
  freeze pattern we fixed) and look different; we'd rewrite that part anyway.
- C. One combined "Tune" app. One install, but a car runs one tune, so half the app is always unusable and it's easier
  to press the wrong tune's control.

## 5. Design

### 5.1 Shape (both apps)

Follow **MService** (the newest app) for the file layout, and **MHDLive** for behaviour:

| Part | BM3 | MGFlasher |
|---|---|---|
| Generator | `tools/make_bm3.py` | `tools/make_mgflasher.py` |
| Outputs | `plugin/BM3.xml`, `.manifest`, `_screen.pak`, `_ALL_Images.zip`, `_ALL_Texts.zip`, `src/dash_models_BM3.h` | same for `MGFlasher` |
| Plugin | `src/bm3.cpp` | `src/mgflasher.cpp` |
| Worker | `src/bm3_worker.c` -> `bm3-qnx` | `src/mgf_worker.c` -> `mgflasher-qnx` |
| Protocol (pure, tested) | `src/bm3_proto.c/.h`, `src/bm3_profiles.h` | `src/mgf_proto.c/.h` |
| Host tests | `tests/test_bm3_proto.c`, `tests/test_bm3_page.cpp`, `tests/test_bm3_worker.py` | same for MGF |

- The plugin starts the worker for one request at a time and reads its one-line answer through a pipe, polled from
  `tick()` (as MService). A press while a request runs is ignored and noted ("Busy").
- The worker prints one result line (`OK ...`, `REFUSED ...`, `ERROR ...`) plus `S` step lines; every request and
  reply in hex goes to the app's trace file, which Diagnostics already collects.
- Leaving the page while a **read** runs ends it; a **write** is never killed mid-way.
- Last confirmed values are kept in `/var/opt/hmi/data/ID5/BM3-*` / `MGFlasher-*` files (outside the plugin folder,
  removed by Uninstall), so the tiles show something while the DME is asleep, marked "last known".
- Our own names and art; the page footer says "Not made or supported by bootmod3 / MG Flasher".

### 5.2 BM3

**Gate: identify the ROM first.** (Changed by the owner's answers, section 10: a one-time "runs bootmod3?" Yes first, plain read before `2C`, F301 cleared after.) When the page opens (after `kSettleMs`), the worker runs `--identify`:
for each marker address `807FFE50`, `0977FE4C`, `801FFDAC`, `8005FE1E`: `2C 03 F3 01` (clear), `2C 02 F3 01 24 <addr>
00 FF` (define), `22 F3 01` (read 255 bytes); on NRC 11/12/13/31/7E/7F try `23 14 <addr> FF` direct read; on those
NRCs move to the next address; any other failure stops. Parse the marker (three layouts, research doc 1, step 1); it
must match **exactly one** row of the 150-ROM table. Then read the current map (`23 14 <map> 01`).
- Identified: the plugin keeps the ROM id and row for this page visit; map tiles enabled.
- Not identified: map and burble tiles show "ROM not supported - send diagnostics"; **no map or burble write is ever
  sent**. Flap and Active Sound are DME services that don't depend on the ROM (research doc) but still need a
  bootmod3 marker to have been found at all, so they are disabled too when no `BM3_` marker was read. (Owner's
  "refuse when the tune isn't recognised".)

**Controls**
| Tile | Request | Success | Verify |
|---|---|---|---|
| Map 1-4 | `<SID> 14 <map> 02 (N-1) 01`, SID from the ROM row (3D or 3E) | `7D` / `7E 3D` | read back; "Map N active" only if readback = N, else "sent, not confirmed" |
| Burbles off/4/8/12 | on: 24-byte table to `<timing>`, then `01` to `<enable>`; off: `00` to `<enable>` first, then zero table | positive reply each | read both back, must match |
| Active Sound on/off | `2E 5F FD 00` on, `01` off | `6E 5F FD` | none possible: shown as "sent" |
| Flap auto/open/closed | `2F 60 FD 00` / `2F 60 FD 03 14 FE` / `2F 60 FD 03 23 28` | `6F 60 FD ..` | none possible: "sent" |

- **S55: no flap fallback.** If the flap request gets NRC 13 or 31, the tile says "Flap not supported on this engine
  yet - send diagnostics". The two known S55 byte sets disagree.
- Leaving the page sends flap **auto** (hand back) if open/closed was set in this visit (as MCodes does).
- *My call (builder check):* the DME lets a forced flap go after about 20 s, so while the page is open and open/closed
  is chosen, the request is re-sent every second from `tick()` (as MCodes' flap page). If MCodes' own override
  (`/var/opt/hmi/data/ID5/MCodes-flap-mode`) is not 0, BM3's flap tiles say "MCodes is holding the flap - set it to
  Disabled there first" and send nothing, so the two apps never fight over the valve.
- Burbles are network (HSFZ) only: on MOST the tile says "Burbles need the network connection".
- ROM table and exact write bytes (burble table/enable writes, MGF two-byte writes, the "Verified" multiplier): taken
  from iDriveDeck at commit `9ded3910ca77d628ebe381e95cbb7adb0c78738d` (the research's commit), with the bm3 profile
  table regenerated by `tools/make_bm3_profiles.py`; header comment with source, commit and MIT notice. *Builder
  check:* the research alone doesn't give these bytes, so the source must be fetched (owner question, section 10).

### 5.3 MGFlasher

**Tune question, then generation choice** (section 10). The first page (and OPTION) offers **Gen 1 (R0/R1)**, **Gen 2 (R4/F4)**, **Off**. Saved to
`/var/opt/hmi/data/ID5/MGFlasher-profile` as `MGF73 GEN1` / `MGF73 GEN2` / `disabled`. Without a valid file the worker
sends nothing. The page says "For MG Flasher Custom Code 7.3 to 7.3.4 only".

**Gate: read before write.** Every write first reads the current value (`23 14 <addr> <size>`, byte order: Gen 1
big-endian, Gen 2 little-endian); it must be in range (antilag even). Otherwise: "Cannot read a valid current setting.
Nothing sent."

**Write:** `2E <DID hi> <DID lo> <value> <checksum>`, checksum `(hi + lo + value) & 0xFF`; expect `6E <DID>`.
NRC 21: wait 200 ms, retry up to 20 times. **NRC 69 is a refusal** (iDriveDeck treats it as accepted; we don't until a
tester's log shows why). Any other NRC: "Refused (NRC xx)". Then read the active-DID echo (Gen 1 `5180F5D4`, Gen 2
`60107F14`): `9696` checksum rejected, `6969` value rejected, = DID -> read the feature again; "Verified" only if it
equals the value; else "sent, not confirmed".

**Controls** (feature table, research doc 2): map 0-4, burbles (OEM, App slider, Level 1-3, Off), Max Cooling on/off,
exhaust (OEM, Closed, Open), valet on/off, antilag 1500-6000 rpm (steps of 500, my call: 10 choices fit a tile row;
the protocol allows 100 rpm steps), ethanol override on/off and 0-100 % in steps of 5 (owner 2026-12-09; shown with - / + tiles),
radiator flap OEM/Closed/Open (Gen 2 only; hidden on Gen 1). Ethanol content shown, read only.
- Network (HSFZ) first, then the MOST fallback like BM3 (owner 2026-12-09: upstream was network-only, with no reason;
  every MGF request is 5-7 bytes). Superseded: "Network (HSFZ) only, as upstream".

### 5.4 Pages

The look is decided with previews before building (the owner approves previews for every app). Proposed:
- **BM3**: one page. Top bar: ROM id and state ("ROM R4C9H5V02 - supported", "Reading ROM...", "ROM not supported").
  Row 1: Map 1-4. Row 2: Flap Auto / Open / Closed, Active Sound On / Off. Row 3: Burbles Off / 4 / 8 / 12.
- **MGFlasher**: page 1: Map 0-4, Exhaust, Burbles, Max Cooling, Valet; page 2 (OPTION "More..."): antilag, ethanol,
  radiator; OPTION "Generation..." opens the Gen page. Ethanol content in the top bar.
- Tiles: the active value highlighted from the last confirmed read; "last known" when from the saved file.

### 5.5 Installer

- Add both to `apps` in `install.go` with their workers, `dash-screen-qnx` and packs; list order by
  `tools/set_list_order.py`; build in `build.sh`; release packaging in `tools/build_release.py`; reader files in the
  uninstall list.
- Before installing either, the installer shows: "Needs a bootmod3 CustomROM / MG Flasher Custom Code 7.3-7.3.4.
  Untested on a car. Never install on a car with MHD or a stock tune." The user must tick to confirm.
- BM3 and MGFlasher can't both be ticked (a car runs one tune); MHDLive can be installed alongside but the warning
  says to use only the app for the tune the car runs.
- Accent colour: add both to `accentApps` and the accent map (their outlines and rings follow it, like MHDLive).

### 5.6 Docs and release

- README: Apps table rows, a section per app (what it needs, controls, what's untested, how to send diagnostics),
  screenshots (previews, labelled "(preview)").
- GitHub About: add both apps (owner rule).
- Release notes: "untested on a car; not made or supported by bootmod3 or MG Flasher; please send diagnostics",
  plus the testers' checklist (section 9).

## 6. Tests (host only)

- `test_bm3_proto.c`: the three marker layouts, exactly-one-match rule (zero and two matches refused), request bytes
  for every control, burble table values, SID per row.
- `test_bm3_worker.py` with a fake DME: identify on each marker address and the NRC fall-through; **no write before
  identification** (unknown ROM, no marker, two matches); map write + readback mismatch = not confirmed; flap NRC 31 =
  "not supported" and no fallback bytes; burbles refused on MOST.
- `test_mgf_proto.c`: checksums, byte order per generation, range checks.
- `test_mgf_worker.py` with a fake DME: **no write without a valid read**; no profile file = nothing sent; NRC 21
  retries; NRC 69 = refused; 9696 / 6969 echoes; Gen 1 radiator refused; status and a write over MOST (fake tunnel).
- `test_bm3_page.cpp` / `test_mgf_page.cpp`: freeze rules (no writes in handlers, quiet and settle), one job at a
  time, a write never killed, 200-press button bash, page leave hands the flap back.
- Go: both apps staged, the install warning and tick required, BM3 + MGFlasher not both installable.
- QNX build compiles cleanly.

## 7. Credits

`THIRD_PARTY_NOTICES` (or the README credits): iDriveDeck by inotbarnacle (MIT), idrive7-apps by
cauliflowermossgrape (MIT), BM3 Live by ezl0l, with their MIT texts.

## 8. Left to the builder

Picture and model ids, tile sizes within the approved previews, file names of last-known values, trace format, how
the fake DME is extended, and where the generators share code with `make_mservice.py`.

## 9. Testers' checklist (goes in the release notes)

Parked, ignition on, engine off unless stated; send Diagnostics after each:
1. Open the app: does the top bar show your ROM id (BM3) / the right generation (MGF)?
2. Switch map 1 -> 2 -> 1: does the tile and the car's own display agree?
3. BM3 flap open / closed / auto (engine running, parked): does the valve move? Leave the page: back to auto?
4. Burbles / Active Sound: one change, then back.
5. MGF: Max Cooling on then off; valet on then off.
6. Anything "not confirmed" or "not supported": send Diagnostics with your car, engine and tune version.

## 10. Owner answers (2026-12-09, "Yes, all three")

1. **MGFlasher tune check:** keep read-before-write; in addition, the first time the app opens it asks "Does this car
   run MG Flasher Custom Code 7.3? Yes / No" (saved in `MGFlasher-profile` with the generation); nothing is ever
   sent until Yes. The installer warning and release notes say this answer and the generation choice are the only
   protection (no MG Flasher marker is known).
2. **BM3 identify:** ask once "Does this car run bootmod3? Yes / No" (saved, `BM3-confirmed`); nothing is sent until
   Yes. Then for each marker address try the plain read `23 14 <addr> FF` first (changes nothing); only if that is
   refused, use the `2C` define + `22 F3 01` path, and clear F301 (`2C 03 F3 01`) straight after. The "no write
   before identification" test checks no 3D/3E/2E/2F before identification, and no `2C` before the Yes.
3. **Source:** download iDriveDeck (MIT) at commit `9ded3910ca77d628ebe381e95cbb7adb0c78738d` into
   `D:\BMW APP DEV\Reference\iDriveDeck_9ded391_source` (read only) for the exact write bytes and the ROM table.

## 11. Calls made by me (check while reading)

- Flap re-sent every second while the BM3 page is open; BM3 refuses the flap while MCodes holds it (5.2).
- BM3 flap and Active Sound also disabled until a `BM3_` marker is read (5.2).
- MGF antilag in 500 rpm steps (5.3). Ethanol % in steps of 5 (owner).
- Connector ids 251 / 252; BM3 and MGFlasher can't both be installed (3, 5.5).
- Previews of both apps' pages come before any building (5.4).
