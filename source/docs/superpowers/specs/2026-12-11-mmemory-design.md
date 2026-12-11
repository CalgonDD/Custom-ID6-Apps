# M Memory: design (for owner approval, 2026-12-11)

Sources: `M_Memory_handoff_2026-12-10.zip` versions 1-3 (facts file `M_MEMORY_FACTS_2026-12-10.md`; BMW job files in
EDIABAS simulation, the owner's `HmiMain3D`, the V850 gateway table). Nothing in it has been tried on a car.
Original request (Instagram, an F-series M owner): "Every owner of an F-series BMW M car wants their settings to be
remembered when the engine is restarted"; ideally an app starts when NBT wakes and sets them, instead of giving up M1.

## Intent
F-series M cars start in Efficient / Comfort / Comfort every time. Owners want the **engine, suspension (EDC) and
steering** settings they last used to come back after a restart. All three, each on its own.

## Who it is for
F-series M cars with the M Drive menu on NBT Evo (ID5/ID6): M3 F80, M4 F82/F83, M2 Competition/CS F87, X5 M F85,
X6 M F86. **Not the owner's M240i**: nothing in this app can be tested on the owner's car. Every step relies on M-car
testers using **Pull diagnostics**.

## What is known (from the handoff)
- No command in any BMW job file sets engine, EDC or steering on its own; the car only applies them when the driver
  presses a console button or an M button.
- The head unit (HU) stores two M setups (M1, M2) in the car by sending MOST Sets of `05.00.C72` (`M_DriveTwo`, 10
  bytes) or `05.00.CF3` (`M_DriveTwo2`, 12 bytes). The gateway forwards `C72` to CAN `0x42F` (`CONFIG_MDRV_2`); the
  car keeps the last value. iDrive writes one value per Set (others 0 = no change, trigger 1). Layouts are in the
  facts file, section 4b. Engine/steering/chassis byte positions are CONFIRMED; which of 1/2/3 means
  Comfort/Sport/Sport+ is INFERRED.
- Where the **current** engine/EDC/steering choice can be read is not known. Candidates: `C73` VehicleDynamic,
  `C74`, `CF2` MSystems, `D05` StateMDriveButtonMiko, plus the `C72`/`CF3` Status.
- Open: does the car apply a changed M setup straight away while it is active ("live apply")?

## Approaches (owner picked 1, 2026-12-11)
1. **M-button restore (chosen).** The app remembers the three settings and writes them into one M setup; one press
   of that M button after a start brings them back. Same path as the iDrive M Drive menu; the driver still presses.
2. ICM start-up mode (`2E D6 26`): dropped. The handoff showed it is the controller's own saved state, rewritten at
   every switch-off, and BMW only uses it for testing.
3. Automatic restore with no press: no mechanism found (handoff 3). Kept as a research question only (see Phase 1).

## Phases
### Phase 1 (build now): read-only M Memory with a tester log
- A new app **M Memory** in the installer list, described as "for F-series M cars".
- A **Record** button on the page starts a recording (builder-check ruling, my call): the worker (an `mmemory-qnx`
  process, like the other apps' workers) asks the Vehicle FBlock for `C72`, `CF3`, `C73`, `C74`, `C79`, `CF2`,
  `D05` with MOST **Gets** and turns on their notifications, then logs every Status it receives (time, function, raw
  bytes) to `/var/opt/hmi/data/ID5/MMemory-log.txt`. The recording **keeps running when the page is left** (the M
  buttons bring up iDrive's drive-mode popup, and the iDrive-menu step means leaving the page) and ends after
  **5 minutes**, on **Stop**, or when the app is exited. It then switches the notifications off. It is not started
  automatically, so nothing runs unless a tester asks.
- On the car, a Notification Set or Clear on `05.00.001` can come back as an error (op F, `20 10` + function IDs)
  while the Statuses still arrive (pull 2026-11-29 21-56, mshift_gear_drive). The worker logs `001` errors but never
  treats them as failure, and "which functions answered" counts only real Statuses (op C). Switching notifications
  off is not proven to stop them: Statuses after Stop are logged as such.
- The page shows, in plain words, which of those the car answered, the M1 and M2 setups decoded as far as known
  (raw numbers next to the inferred names), and a short tester guide: "With the page open: press each console
  button (engine, EDC, steering) through its settings, press M1 and M2, and change one row in the iDrive M Drive
  menu. Then use Pull diagnostics."
- **Pull diagnostics** collects `MMemory-log.txt`.
- Phase 1 sends only what the existing MOST guard already allows (Get, and the Notification Set `0x001`). It writes
  nothing to the car.
- The log answers: where the current three settings are read, which values mean Comfort/Sport/Sport+, whether the
  car uses `C72` or `CF3`, and (from the iDrive-menu step) whether live apply happens.

### Phase 2 (after a tester log decodes the bytes, and a separate owner approval): remember and restore
- The worker runs **whenever iDrive runs** (started when the plugin loads, not only with the page open), listening
  to notifications only. This is new: no app does it today; it must not load iDrive (see the Looper starvation
  finding in ID6Memory.md).
- When the three settings change and stay for 5 s, the app writes them into the chosen M setup (M1 or M2, picked
  on the page) with Sets of `C72` or `CF3`, exactly like iDrive: one value per Set, everything else "no change".
- Before the first write it saves that M setup to a file; the page offers **Restore my M setup**.
- Never writes DSC (`cfg0`), M xDrive (`cfg1`), Drivelogic or HUD. Never sends `DSCSwitchHMI`, `ChassisControl` or
  any ICM test hook.
- Needs the MOST guard to allow a Set of exactly `05.00.C72` / `05.00.CF3` (today it refuses every Set except
  notifications). **Owner decision at the start of Phase 2.**
- If live apply exists, writing into the active setup keeps it equal to what the driver just chose (no surprise
  change); no extra behaviour is built on it.

## Goals / non-goals / anti-goals
- Goal: after a restart, one press gives back the last engine, EDC and steering settings.
- Non-goals: non-M cars (SPORT Individual has only engine and chassis Sport/Comfort); automatic restore with no press;
  G-series cars (different controllers).
- Anti-goals (failure even if it works): changing DSC or anything the driver did not choose; a mode changing while
  driving that the driver did not select; losing the owner's own M setup without a way back; slowing iDrive.

## Constraints
- Same repo patterns as the other apps: plugin `.so` + `mmemory-qnx` worker + `MMemory.xml` page; installer entry,
  staging, payload check, README, release.
- MOST through `src/most/dsi_client.c` and its guard; no OBD cable needed.
- Not testable on the owner's car, and the owner's car is **not** used even for a smoke test (owner, 2026-12-11:
  "M testers only"). So the first car run of the new worker is on a tester's M car. To make up for that:
  - the worker is tested on the PC against a fake MOST stand-in (Gets, notifications, the `001` error replies, the
    5-minute end, Stop, the app exiting) before release;
  - it ships marked **(preview)**, with a tester checklist in the release notes and the README;
  - if the page or worker misbehaves, closing the app stops everything (no background part in Phase 1).
- Private BMW files from the handoffs stay out of git.

## Left to the builder
- Page layout (follow the MService/MHybrid text-page pattern), exact wording, and log format.
- Whether to show `CF3` and `C72` side by side or only the one the car answers.
