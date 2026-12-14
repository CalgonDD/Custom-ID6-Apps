# Save Diagnostics: save diagnostics on the car, collect them later

Date: 2026-12-12. Status: draft for the owner's approval.

## Why

Most problem reports end with "do a diagnostic pull straight after it happens". Few people carry a laptop on a
drive, and much of what a pull reads does not last: the system log (`sloginfo`) is a memory buffer that fills up
and is wiped by a restart, several app logs live in `/dev/shmem`, and the app trace files are rotated. By the time
the user gets home, the evidence is gone and we go back and forth asking for another pull (issues 19, 20, 6).

Save Diagnostics lets anyone press one button on the iDrive right after a problem. The car keeps that snapshot. The next
time the laptop is connected, the installer's normal diagnostic pull brings the snapshots back with everything
else.

## Goals

- A separate app, **Save Diagnostics**, installable on its own. Not an M name: the M names are for car apps and this is a helper (owner's decision). Its folder and file names use `SaveDiag`: people may have MBoost or MStrobe without MTools (owner's
  decision). Uninstalling it removes it like any other app.
- One button, **Save diagnostics**. It saves a timestamped snapshot on the car and says when it is done.
- The page lists the saved snapshots (time and size) so the user can tell us "the one at 14:32".
- The installer's diagnostics pull gets a new tick box that copies every saved snapshot into the diagnostics
  folder next to `report.txt`.
- Aimed at testers, but in the normal app list for everyone.

## Non-goals

- Uploading anything from the car. Snapshots only leave the car through the installer's pull.
- Catching what led up to a whole-unit restart (Josh's crash type). After a restart the memory logs are already
  gone; the button saves what is left. The unit's own reset records are read by the existing pull.
- Deleting snapshots from the installer, or a "delete" button in the app (the rotation below handles space).

## Anti-goals (a failure even if it works)

- The button freezing or slowing the iDrive. The November freeze came from work on the HMI thread; Save Diagnostics's page
  must only start a separate process and return (the MTools `mtools_spawn` pattern).
- Save Diagnostics writing anything to the car's modules. It sends only the read-only requests the laptop pull
  already sends (UDS 22 reads, the MOST vehicle probe's Get/Notification, which it clears). No writes, no routines:
  never 2E or 31 to any address, and never anything but reads to address 07.
- Filling the head unit's storage.
- A second diagnostics script that drifts away from the installer's pull.

## Approaches considered

A. **The button runs the installer's own pull sections (chosen).** At install time the installer
   writes the pull's sections onto the car as one script. The button runs it.
   Pro: the snapshot matches a laptop pull, so it is read the same way; a section added to the pull reaches
   Save Diagnostics on the next install; little new code. Con: the script on the car is only as new as the last Save Diagnostics install.

B. A separate snapshot program written just for Save Diagnostics. Tunable, but a second copy of the diagnostics to keep in
   step, so it drifts.

C. Save only the system log and trace. Quickest, but misses our apps' own logs, which MBoost and AirPlay problems
   need.

The owner chose a separate app over a button in MTools, named Save Diagnostics; approach A was my pick, accepted.

## Design

### On the car

- Plugin folder: `/var/opt/hmi/data/ID5/Plugins/SaveDiag/` with the plugin library, the page, and
  `savediag-snapshot.sh` (written by the installer, see below).
- Snapshots: `/var/opt/hmi/data/ID5/SaveDiag/snapshots/snapshot-YYYYMMDD-HHMMSS.txt`. Kept outside the plugin folder
  so an Save Diagnostics reinstall does not wipe them; uninstall removes both folders.
- Pressing **Save diagnostics**: the plugin spawns `/bin/sh savediag-snapshot.sh` as its own process (like MTools'
  helpers) and shows "Saving…". A second press while one is running does nothing. When the process ends the page
  shows "Saved 14:32" or "Could not save (reason)".
- The script writes to `snapshot-….txt.part` and renames it when done, so a pull never collects half a file.
- Space (owner: "no risk of using all the space"). Hard limits, enforced by the script itself:
  - Each snapshot is at most **3 MB**. Every section's output goes through `dd` limited to what is left of the
    3 MB, so no single section can overshoot; sections that do not fit are listed as skipped at the end.
  - At most **5** snapshots. Before a new one starts, the oldest are deleted until there are at most 4.
    So the folder can never exceed **15 MB**.
  - It refuses to start ("Not enough space on the iDrive") unless the drive holding `/var/opt/hmi/data` has at
    least **100 MB** free, and re-checks between sections: below 100 MB it stops, keeps what it wrote, and says
    so. The smallest free space seen on a real car's data partitions is about 245 MB (eight pulls, 2026-11 to 12).
  - A leftover `.part` file from a save that was cut off (iDrive restart) is deleted at the start of the next save.
  - Uninstalling Save Diagnostics deletes the snapshots folder too.
  - A PC test runs the script with a fake section that prints 50 MB and checks the snapshot stays at 3 MB and the
    folder at 15 MB.
- Typical size: a full laptop pull's `report.txt` is 0.5 to 1.9 MB (eight real pulls measured), so most snapshots
  fit whole.
- Time limit: each section keeps the pull's own limits; the whole script stops itself after **4 minutes**, keeping
  what it has.

### What a snapshot contains

Every section of the installer's pull (owner's decision: include everything), in two passes:

1. First the sections that read memory logs a few minutes can overwrite: `syslog`, `trace`, `most`, `airplayrx`,
   `processes`, then `carplaypic` (it reads what is on screen at that moment), then the rest of the head-unit-only sections (`system`, `network`, `watchdog`, `deps`,
   `carplaypic`, `mcodes`, `mserviceapp`, `tuneapps`, `mmemory`).
2. Then the sections that ask the car's modules, which take longest: `lighting`, `mhybrid`, `modules` (about
   30 s), `vehicle` (about 40 s, needs the engine running).

Before pass 2, the snapshot waits for our apps to let go of the car (owner's decision). MBoost and MStrobe stop
their workers as soon as their page is hidden (`mboost.cpp` and `mstrobe.cpp`, on page hide), and pressing the
button means leaving their page, so they are already stopping; MStrobe first puts the lighting module back in its
default session. Pass 1 (every app's own logs) is always saved straight away and never waits.

- After pass 1, it checks with `pidin` for any worker of MBoost, MHDLive, MCodes, MStrobe, MTemps, MLaunch,
  MShift, MService, BM3, MGFlasher, MHybrid or the M Memory recorder (worker names from the installer's app list).
- If one is running, it waits, checking every second, for up to **15 seconds**.
- If none is running by then, pass 2 runs. If one still is (in practice the M Memory recorder, which records in
  the background), pass 2 is skipped and the snapshot says which worker was running. Pass 2 never runs next to
  another of our workers.

Only `hashes` is left out: it is computed on the PC and the installer adds it at pull time anyway.

The page says, above the button: **Engine must be running.** (owner's wording). Saving takes about 2 minutes;
the page says so while it runs. With the engine off the module sections still run and simply record what did not
answer, as in a laptop pull. Sections for apps that are not installed already
print a one-line "not installed" note, as in a laptop pull.

Each snapshot starts with a header: the save time, the head unit's uptime, the Save Diagnostics version, and the list of
installed apps.

The installer builds `savediag-snapshot.sh` from the same `diagSection` list the pull uses (every section except
`hashes`), so there is one source of truth. The snapshot's list is every pull section except `hashes`; a test
checks that the two lists stay the same.

### In the installer

- Save Diagnostics appears in the app list like the others, with an icon and a one-line description: "Save diagnostics on
  the car right after a problem; the next diagnostic pull collects them."
- Diagnostics pull: a new tick box, **Saved snapshots from Save Diagnostics**, ticked by default when Save Diagnostics is installed.
  It copies every finished `snapshot-*.txt` into `SaveDiag-snapshots/` in the diagnostics folder and lists each
  one's time and size at the top of `report.txt`. It never deletes them from the car.
- Release notes and the README explain it in plain words.

## Constraints

- Head unit is QNX 6.5 on NBT EVO; the pull's shell snippets already run there over SSH. The snapshot runs the
  same snippets locally (no SSH), with the same `PATH`/`LD_LIBRARY_PATH` assumptions the pull's snippets
  document (for example `head` is not on the non-interactive PATH).
- Must work over MOST as well as OBD; the module pass uses whichever the apps already use.
- Private data: system logs contain GPS lines. Snapshots stay on the car and in the user's own diagnostics
  folder, exactly like a pull today; nothing new leaves the car.
- Commits as CalgonDD; release only with the owner's approval.

## Lessons from earlier apps (owner: "make sure we don't have any of the same issues")

Each is a requirement, with the place the fix already lives so the builder reuses it:

1. **M Memory reboot (issue 24).** A MOST 05.00.001 Notification Set made M cars' `most` process trip the
   watchdog and reboot the unit. The pull's `vehicle` section sends that Notification with `--subscribe`. The
   snapshot runs `vehicle` **without `--subscribe`**: listen-only, nothing sent on MOST (`most_vehicle.c`,
   `vehicle_probe(..., subscribe=0, ...)`). A test checks the snapshot script never contains `--subscribe`.
2. **Looper starvation freeze (Nov 18).** Busy work on the HMI threads starved `tHMI_App`. The plugin only starts
   the helper and returns; it uses the shared rescue (`hmi_rescue.h`, 50 ms) like every other app.
3. **MTools blank page (issue 4).** On some cars `waitpid` gives ECHILD for a live child, so an app thought its
   helper had ended. The plugin checks its helper with `kill(pid, 0)` as `diagnostic_worker.h` does, not
   `waitpid` alone.
4. **MOST fallback never loaded (Nov 18).** Spawned programs lacked `/opt/sys/lib`. The script sets
   `LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib` and its own `PATH` (no `head` on this unit's PATH).
5. **Endless 1-2 ms timers (Nov 30).** `CHmiTimer::_setTimer`'s second number is the repeat period. Any timer
   the plugin uses follows the existing apps' tick pattern, not a new raw `_setTimer` call.
6. **Plugin methods named start/stop** clash with the SDK's `PluginApp::start()/stop()`. Never use those names.
7. **Page switches.** iDrive sends focus_out, a context change and hidden for the old page; a knob resting on a
   strip button loads that button's page in the background. A press only counts on the press event while the
   page is visible (MStrobe's `visible_` guard), so a save is never started by a page switch.
8. **Pull section too slow took SSH down (2026-11-18).** Each section keeps its own time limit; the 4-minute cap
   is a backstop.
9. **Host tests that only counted spawns.** Tests check the spawned program's arguments against the files the
   installer actually puts on the car.
10. **Uninstall and reinstall.** Unique app ID; uninstall removes the plugin and the snapshots folder; reinstall
    keeps snapshots.

## Risks to check on the car first

- The script runs as a child of HmiMain3D, not over SSH. Its user and environment are not recorded anywhere. The
  script sets `PATH` and `LD_LIBRARY_PATH` itself (the values the pull's snippets document), and the first car test
  is one save, pulled and read, to confirm `sloginfo`, `pidin`, `/var/dump` and `LayerManagerControl` produce
  output. MTools' helpers already run this way and read and write under `/var/opt/hmi/data`.

## Left to the builder

- The app's ID number (next free one), icon, and page layout (follow MTools' list page shape).
- How the plugin learns the process has finished (MTools' existing pattern for its helpers).
- Exact wording of the on-screen messages, in the style of the other apps.
