# Custom ID6 Apps: quick start

Ten native apps for the BMW NBT Evo ID6 head unit, plus M Apps (five of them on one page), installed with the
**ID6 App Installer** for Windows x64 (it needs Microsoft WebView2, which Windows 10 and 11 already have).

**Tested cars:** all of these apps have only been tested on an F22 M240i with iDrive version `NBTevo_V20153I` and
an F22 M235i with `NBTevo_N18092L`. If any app does not work, or the head unit goes black and restarts, tick every
box under **Pull diagnostics**, zip the folder it saves and attach the zip to a new issue at
https://github.com/CalgonDD/Custom-ID6-Apps/issues, and I will try to resolve it.

| App | What it does |
| --- | --- |
| MBoost | Nine live engine gauges, bar or dial style, metric or imperial units, optional alerts. |
| MShift | Rev bar with a shift light (5,500-7,000 rpm), speed, current gear (1-8, P, R, N) and gear-change point. |
| MHDLive | MHD map, exhaust and cooling controls on one full-screen page, with what the engine reports back. |
| MCodes | Engine (DME) fault codes: read and clear (fault titles only in release builds; a source build shows "Description unavailable"). Battery voltage and exhaust-flap control, with a choice to restore or release the flap after iDrive restarts. Engine-specific commands are not tested on all cars; please send Pull diagnostics if one fails. |
| MService | iDrive's service history: add an entry, delete an entry MService added, or restore a saved copy (MService keeps a copy before every change). |
| MStrobe | Exterior light patterns and lamp tests. No Park or speed check in this build: off-road use only. |
| MTemps | Oil, coolant and gearbox temperatures with a warm-up guide. OPTION > Target temperatures sets your own warmed-up targets (defaults 85 / 75 / 40 °C). |
| MLaunch | Acceleration timer, mph or km/h modes, with a start tree, split, peak speed, gap to best and saved records. |
| MTools | Snow, rain or meteor effects over iDrive, your own car picture in My Vehicle, Restart iDrive, and an accent colour that replaces iDrive's orange highlights (22 colours or Custom; iDrive restarts by itself). |
| M Apps | MShift, MBoost, MTemps, MLaunch and MStrobe on one page, with buttons on the left to switch. Install M Apps **or** the five separate apps, not both: the installer swaps them and keeps your settings. |
| Airplay | Your iPhone's screen with sound on iDrive (Screen Mirroring). Needs wireless CarPlay and an iPhone on the car's CarPlay Wi-Fi. |

## Airplay

1. Your iPhone must be on the car's **CarPlay Wi-Fi** (wireless CarPlay is required).
2. iDrive: **My Vehicle → Airplay** (the car only shows up while this page is open).
3. iPhone: **Control Centre → Screen Mirroring → BMW iDrive**.

Tested on `NBTevo_V20153I` with one iPhone; wireless CarPlay is needed. If CarPlay's picture is frozen the first
time you open it after mirroring, press **MENU**, then open **CarPlay** again. On `NBTevo_V20153I` the app does
this for you (four other iDrive builds are recognised but not yet car-tested).

## Connect and install

1. Park, switch on the ignition and let iDrive start. Connect the computer to the OBD port with a wired ENET
   cable.
2. Enable temporary SSH on the head unit.
3. Open `ID6 App Installer.exe` and press **Find car**. Enter the SSH password and check the SSH fingerprint
   before you trust it.
4. Type the **iDrive version** exactly as iDrive shows it (for example `NBTevo_N18092I`; it ends in a letter) and
   pick the **iDrive display resolution**. Both are required. Then press **Check compatibility**.
5. Tick the apps you want and press **Install**. Keep iDrive on and the cable connected until it finishes, and
   note the backup path it reports.
6. When the installer says the files are verified, restart iDrive with the volume knob (or MTools > Restart iDrive
   later) and open the apps from **My Vehicle**.

**Uninstall** removes the selected apps (or all of them) and keeps a backup on the car. **Delete backups** clears
old backups when you no longer need them.

## When something does not work

- **A gauge shows "--":** that reading is not available on this car, the engine is off, or the car could not be
  reached. Most apps read the engine through the ENET cable; with no cable they try the car's internal MOST
  network instead.
- **Pull diagnostics** collects read-only reports (system, app logs, transport events, MCodes replies, MStrobe
  lighting module checks) into a folder on the computer. Nothing on the car is changed.
- If an install stops part-way, run it again: the installer recovers from its own backup. Use **Clear lock and
  install** only when it offers it and no other installer is open.

## Safety

**MCodes flap preferences.** The installer sets the initial restart preference. To change it later, press
**OPTION** on the MCodes menu or Exhaust flap page and choose **Restore forced flap after restart** (default)
or **Release flap after restart**. This changes what happens at the next iDrive restart, not the current flap
position. Updates leave the saved preference alone.

**Advanced only:** MCodes re-sends a forced flap command every 15 seconds by default because some cars
drop the request after about 20 seconds. Only if you have verified that your car holds the flap longer,
put `resend=<seconds>` (15–600, e.g. `resend=300`) in
`/var/opt/hmi/data/ID5/MCodes-flap-resend` on the head unit. MCodes reads this file at each iDrive startup.
The installer never edits it. To restore the 15-second default, remove the file and restart iDrive.

Install and test parked. MStrobe, MHDLive and the MCodes flap control change how the car behaves; check your local
rules before using them on the road. You use this software at your own risk.

## Building

Build and packaging steps are in [docs/BUILD.md](docs/BUILD.md). Licence: [MIT](LICENSE).
