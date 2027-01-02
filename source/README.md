# Custom ID6 Apps: quick start

Nineteen native apps for the BMW NBT Evo ID6 head unit, plus M Apps (five of them on one page), installed with the
**ID6 App Installer** for Windows x64 (it needs Microsoft WebView2, which Windows 10 and 11 already have).

**Tested cars:** all of these apps have only been tested on an F22 M240i with iDrive version `NBTevo_V20153I` and
an F22 M235i with `NBTevo_N18092I`. If any app does not work, or the head unit goes black and restarts, choose
**Get diagnostics** in the installer and email the zip it saves to calgondd@gmail.com, and I will try to resolve it.

| App | What it does |
| --- | --- |
| MBoost | Nine live engine gauges, bar or dial style, metric or imperial units, optional alerts. |
| MShift | Rev bar with a shift light, speed, current gear (1-8, P, R, N) and gear-change point. The rev range (5,000, 6,000, 7,000 or 8,000 rpm) is chosen in the installer; OPTION > Speed units can show the speed like the dial. |
| MHDLive | MHD map, exhaust and cooling controls on one full-screen page, with what the engine reports back. |
| MCodes | Engine (DME) fault codes: read and clear (fault titles only in release builds; a source build shows "Description unavailable"). Battery voltage and exhaust-flap control (only the B58 flap command is car-tested; other engines' commands are untested, so please send Get diagnostics from any car that tries them). |
| MService | iDrive's service history: add an entry, delete an entry MService added, or restore a saved copy (MService keeps a copy before every change). |
| MStrobe | Exterior light patterns and lamp tests. No Park or speed check in this build: off-road use only. |
| MTemps | Oil, coolant and gearbox temperatures with a warm-up guide. OPTION > Target temperatures sets your own warmed-up targets (defaults 85 / 75 / 40 °C). |
| MLaunch | Acceleration timer, mph or km/h modes, with a start tree, split, peak speed, gap to best and saved records. |
| MTools | Snow, rain or meteor effects over iDrive, your own car picture in My Vehicle, Restart iDrive, and an accent colour that replaces iDrive's orange highlights (22 colours or Custom; iDrive restarts by itself). |
| M Apps | MShift, MBoost, MTemps, MLaunch and MStrobe on one page, with buttons on the left to switch. Install M Apps **or** the five separate apps, not both: the installer swaps them and keeps your settings. |
| Airplay | Your iPhone's screen with sound on iDrive (Screen Mirroring). Needs wireless CarPlay and an iPhone on the car's CarPlay Wi-Fi. |
| BM3 | Live settings for a bootmod3 CustomROM: maps 1-4, burbles, exhaust flap and Active Sound. Untested on a car. Not made or supported by bootmod3. |
| MGFlasher | Live settings for MG Flasher Custom Code 7.3 to 7.3.4. Untested on a car. Not made or supported by MG Flasher. |
| MHybrid | Plug-in hybrids only: the high-voltage battery live. Reads only. |
| MDrive | G-force, a power and torque estimate (Dyno), drive recording, Engine Health and tyre pressures and temperatures in one app. Reads only. Partly tested on a car. |
| MTyres | MDrive's tyre page as an app of its own: tyre pressures and temperatures with your own limits, and six engine readings beside the car. Reads only. Test version: untested on a car as its own app. |
| MxDrive | Rear-wheel drive on request for one F-series xDrive setup (brake module 0F1860 with transfer case 0F1480), until the ignition is switched off. Only in Park, standing still, engine running, after you accept its warning. Untested on a car. |
| MDPF | Diesels only (DDE 7 or DDE 8): the particulate filter's soot, ash, temperature and distance since the last regeneration. It can ask the engine computer for a regeneration and register a new filter (not on AdBlue cars). Untested on a car. |
| Save Diagnostics | One button that saves a diagnostics snapshot on the car straight after a problem; the next Get diagnostics collects it. |

## Airplay

1. Your iPhone must be on the car's **CarPlay Wi-Fi** (wireless CarPlay is required).
2. iDrive: **My Vehicle → Airplay** (the car only shows up while this page is open).
3. iPhone: **Control Centre → Screen Mirroring → BMW iDrive**.

Tested on `NBTevo_V20153I` with one iPhone; wireless CarPlay is needed. If CarPlay's picture is frozen the first
time you open it after mirroring, press **MENU**, then open **CarPlay** again. On `NBTevo_V20153I` the app does
this for you (four other iDrive builds are recognised but not yet car-tested).

**OPTION > Settings** on the Airplay page sets the sound/picture delay for YouTube videos in 20 ms steps, the
receiver name (BMW iDrive, BMW, My BMW or Car) and **Reset to defaults**.

## Connect and install

1. Park, switch on the ignition and let iDrive start. Connect the computer to the OBD port with a wired ENET
   cable.
2. Enable temporary SSH on the head unit.
3. Open `ID6 App Installer.exe` and press **Find car**. It finds the car, reads the iDrive version and the screen size and
   checks that the apps fit. The usual password is filled in; if another tool unlocked the car, type its password
   under **For experts** first.
4. Add the apps you want.
5. Press **Install**. Keep iDrive on and the cable connected until it finishes.
6. When the installer says the files are verified, restart iDrive with the volume knob (or MTools > Restart iDrive
   later) and open the apps from **My Vehicle**.

**Remove** next to an app, or **Remove all apps**, takes apps off the car and keeps a backup on the car. **Delete backups** clears
old backups when you no longer need them.

## When something does not work

- **A gauge shows "--":** that reading is not available on this car, the engine is off, or the car could not be
  reached. Most apps read the engine through the ENET cable; with no cable they try the car's internal MOST
  network instead.
- **Get diagnostics** collects read-only reports (system, app logs, transport events, MCodes replies, MStrobe
  lighting module checks) into one zip on the Desktop. Nothing on the car is changed.
- If an install stops part-way, run it again: the installer recovers from its own backup. Use **Clean up and
  install** only when it offers it and no other installer is open.

## Safety

Install and test parked. MStrobe, MHDLive and the MCodes flap control change how the car behaves; check your local
rules before using them on the road. MxDrive changes how the car drives and MDPF changes values in the engine
computer: read the warnings on their pages first. You use this software at your own risk.

## Building

Build and packaging steps are in [docs/BUILD.md](docs/BUILD.md). Licence: [free for personal use](LICENSE).

### MShift shift point and display redline

With the 8,000 RPM dial, **OPTION → Shift light setting** offers 5,500–8,000 RPM in 100 RPM steps. Its **Display redline** page sets the separate 7,000–8,000 RPM indicator. The default redline is 8,000. The selection is shared by MShift and M Apps and survives theme changes and reinstalls. The display redline is independent of the shift light and does not change the engine limiter. Lower-range dials retain their original settings.
