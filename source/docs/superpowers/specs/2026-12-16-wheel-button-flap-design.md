# Steering-wheel button for the exhaust flap (#61) - short design

Date: 2026-12-16. App ideas fork. Nothing goes to GitHub. Owner: "Yes, build both".

## Why
Users want to open and close the exhaust flap from the steering wheel, without touching the screen (#61, from #19:
"cruise control up to open and down to close", like a Mosselman iControl). Owner's choices: it works all the time,
with no app open; it lives inside MCodes.

## What we know
- The cruise-control stalk (CAN 0x194) is NOT in the head unit's gateway table: no app can see it. Not possible.
- The multifunction buttons (CAN 0x1D6: volume, skip, phone, voice, the diamond button) ARE copied to MOST
  15.02.400/401/511/512/513/516, and CAN 0x1F7 to 15.02.C30/C31 (V850 gateway tables 2026-11-20). Which bit is
  which button is not known. iDrive acts on all of them.
- NOT proven: that our process can hear them. Our MOST listener (most_vehicle.c) reported "other MOST traffic: 0
  messages" in all 26 pulls so far; it has only ever heard Vehicle 05.00.
- Lead for later: iDrive's car-data library has a type for the "special function button MFL" (the diamond) and
  for the M Drive buttons (CActionSpecialFunctionButtonMFL, CStateMDriveButtonMiko in libhmiremoting.so), but no
  car-data name exposes them. Using them would mean studying the iDrive program itself (HmiMain3D), which we do
  not have from a car.

## Approaches
1. Inside MCodes (owner picked): one switch on the Exhaust Flap page; MCodes starts a small listener when iDrive
   starts, the way M Memory's watch already runs with no page open. Least new code; the flap stays in one place.
2. Separate app: own list entry and page, a second copy of the flap control, one more app able to force the
   flap. Rejected by the owner.
3. A program started by the car's own startup files: edits head-unit system files. Ruled out.

## Step 1: listen test (read-only, sends nothing on MOST)
- New worker option `--wheel-probe` in mcodes-qnx (my call: the feature lives in MCodes, so its worker carries the
  probe too): registers as a MOST client the way `--tyre-probe` does, logs every message of every FBlock except
  05.00 for 40 s, and lists the registry entries (is 15.02 in it?). Installer-only section (iDrive's Save
  Diagnostics runs its sections unattended, and nobody would be pressing buttons).
- Save Diagnostics section "Wheel buttons" with on-screen steps: during the 40 s press, in order, a few seconds
  apart: volume up, volume down, skip forward, skip back, phone, voice, diamond (once short, once held 2 s).
- Result decides step 2: which press shows up distinctly, and whether holding one shows as its own message.
- If nothing is heard: stop and tell the owner. The diamond lead above is the only other path.

## Step 2: the feature (only after step 1 shows a usable press)
- MCodes Exhaust Flap page gets one more tile: "Wheel button: Off / On". Off by default; the choice is saved
  in a file next to MCodes-flap-mode, kept across restarts.
- When On, the MCodes plugin starts `mcodes-qnx --wheel` a few seconds after iDrive starts and keeps it running
  (restart pace like M Memory's watch). Switching Off stops it and hands the flap back.
- The press: the user teaches it (my call, because which bit is which button is unknown until step 1 runs on a
  car). Pressing the tile when Off starts "learning": hold the chosen wheel button about 2 s within 20 s. The one
  MOST function whose value changed, stayed changed 1.5-6 s and went back is saved as the button. Then a hold of
  1.5 s or more on that button toggles the flap between "Force open" and "Car controls" (a short press does nothing,
  so the button keeps its normal job). My call: one button, toggle, because the request's up/down pair is not
  available. The listener uses the existing `--flap` command and the shared MCodes-flap-mode file, so the
  "MHDLive is forcing the exhaust" check still applies, and it re-sends every 15 s while forced, as the page does.
- Hand-back: a second hold, or switching the tile Off. Since the flap hold (release-next e4a5a78, issue 40) a forced
  flap stays forced across restarts until Disabled; a flap forced from the wheel behaves the same as one forced on
  the page (one shared choice). This replaces the earlier "car switched off" hand-back.
- Never sends anything on MOST; listening only. The flap write is the existing owner-approved DME command.

## Not in scope
Cruise stalk (not possible); volume/skip as the trigger if iDrive also acts on them (would change the track);
M Drive buttons (lead only).

## Tests (step 2)
Learning and hold logic (pure): 05.00 ignored; a 2 s hold is learned, a 0.5 s tap or a 7 s change is not; a
changing signal is not learned; a learned hold fires once per hold and re-arms on release; a tap never fires.
Listener: non-05.00 messages reach the worker, nothing is sent. Page: tile saved and restored, listener started at iDrive start only when On,
stopped and flap released when Off.
