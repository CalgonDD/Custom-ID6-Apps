# Custom ID6 Apps

Native apps for the BMW **NBT Evo ID6** head unit, plus a Windows installer that puts them on the car over a
wired ENET cable. The apps appear in iDrive under **My Vehicle** and run full-screen on the iDrive display.

## The apps

| App | What it does |
| --- | --- |
| **MBoost** | Nine live engine gauges (boost, temperatures, ethanol and more), colour themes, metric or imperial units. |
| **MShift** | Rev bar with a shift light, speed, the current gear and a selectable shift point. |
| **MHDLive** | MHD map, exhaust and cooling controls on one page, with what the engine reports back. |
| **MCodes** | Engine fault codes (read and clear), battery voltage and exhaust-flap control. |
| **MStrobe** | Exterior light patterns (front, rear, both), only in Park at zero speed. |
| **MTemps** | Oil, coolant and gearbox temperatures with a warm-up guide. |
| **MLaunch** | Acceleration timer in mph (0-60, 0-100, 60-130, 100-200) or km/h (0-60, 0-100, 0-200, 100-200), with a start tree, 0-30 split, peak speed, gap to your best and saved records. |
| **MTools** | Snow, rain or meteor effects over iDrive, your own car picture in My Vehicle, and Restart iDrive. |
| **Airplay** | Your iPhone's screen (with sound) on the iDrive display, using Screen Mirroring. See [Airplay](#airplay-iphone-screen-mirroring). |

## Screenshots

Photos of the apps running on the head unit in the car.

<table>
  <tr>
    <td><img src="docs/screenshots/mshift.jpg" alt="MShift: shift light, speed, RPM and the current gear" width="400"><br><sub>MShift: shift light, speed, RPM and the current gear</sub></td>
    <td><img src="docs/screenshots/mboost.jpg" alt="MBoost: live engine gauges" width="400"><br><sub>MBoost: live engine gauges</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mtemps.jpg" alt="MTemps: warm-up temperatures" width="400"><br><sub>MTemps: warm-up temperatures</sub></td>
    <td><img src="docs/screenshots/mlaunch.jpg" alt="MLaunch: acceleration timer" width="400"><br><sub>MLaunch: acceleration timer</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mhdlive.jpg" alt="MHDLive: MHD maps, exhaust and cooling" width="400"><br><sub>MHDLive: MHD maps, exhaust and cooling</sub></td>
    <td><img src="docs/screenshots/mstrobe.jpg" alt="MStrobe: light patterns" width="400"><br><sub>MStrobe: light patterns</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mcodes-menu.jpg" alt="MCodes: menu" width="400"><br><sub>MCodes: menu</sub></td>
    <td><img src="docs/screenshots/mcodes-fault-codes.jpg" alt="MCodes: engine fault codes" width="400"><br><sub>MCodes: engine fault codes</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mcodes-battery.jpg" alt="MCodes: battery voltage" width="400"><br><sub>MCodes: battery voltage</sub></td>
    <td><img src="docs/screenshots/mcodes-exhaust-flap.jpg" alt="MCodes: exhaust flap" width="400"><br><sub>MCodes: exhaust flap</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mtools-snow.jpg" alt="MTools: snow" width="400"><br><sub>MTools: snow</sub></td>
    <td><img src="docs/screenshots/mtools-rain.jpg" alt="MTools: rain" width="400"><br><sub>MTools: rain</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mtools-meteor.jpg" alt="MTools: meteor shower" width="400"><br><sub>MTools: meteor shower</sub></td>
    <td></td>
  </tr>
</table>


## Airplay (iPhone screen mirroring)

Airplay shows your iPhone's screen on the iDrive display using the iPhone's own **Screen Mirroring**. The car
appears on the iPhone as **BMW iDrive**.

- **Picture:** landscape fills the screen; portrait is shown in the middle at full height. Turning the phone while
  mirroring works.
- **Sound:** through the car's speakers, decoded by the car itself. The phone sets the volume, and the radio or
  other source stays paused while you mirror. The sound is usually in step with the picture (now and then up to
  about 0.8 s behind for a few seconds).
- **YouTube:** videos sent with the AirPlay button play too (at about 480p, through the phone's connection), with
  their adverts. Known issues: some adverts fail to play, and the receiver has once stopped when YouTube resumed
  after a restart.
- **Steps aside at once** for reverse gear, park distance control, another iDrive screen or a menu, and comes back
  when the Airplay page has the controller again. If the receiver stops, the app restarts it.

### Requirements

- **Tested on one car only:** NBT Evo ID6 with `NBTevo_V20153I`, with one iPhone. Other firmware the installer
  accepts may work but has not been tried.
- **Wireless Apple CarPlay** enabled in the car. Airplay uses CarPlay's Wi-Fi network, its Bonjour service (how the
  iPhone finds the car) and the network ports CarPlay already opens. Without wireless CarPlay it is not expected to
  work (not tested).
- An **iPhone** joined to the car's CarPlay Wi-Fi (a connected CarPlay phone already is). A running CarPlay session
  is not needed for the iPhone to find the car, but picture and sound have only been tested with CarPlay connected.

### Steps

1. Install with **Airplay** ticked, then restart iDrive.
2. Make sure the iPhone is on the car's CarPlay Wi-Fi (for example, CarPlay is connected).
3. On iDrive open **My Vehicle → Airplay**. The page says *Waiting for your iPhone*. The car is only visible to the
   iPhone while this page is open.
4. On the iPhone open **Control Centre → Screen Mirroring → BMW iDrive**.
5. To stop, choose **Stop Mirroring** on the iPhone and leave the Airplay page (or just leave the page).

### Known issue: CarPlay's picture after mirroring

After you mirror, the next time you open CarPlay its picture can stay frozen (or show the "camera film" image if
CarPlay had not shown a picture yet that drive). Waiting does not help. Opening Airplay without mirroring does not
cause it.

**Manual fix (always works):** press **MENU** on the iDrive controller, then open **CarPlay** again.

The Airplay app does the same thing for you: the first time you open CarPlay after mirroring, it briefly takes
CarPlay's screen and gives it straight back (you may see a one-frame flash of the menu). Because this calls into the
iDrive software directly, it only switches on where it recognises that exact software, and does nothing anywhere
else.

| iDrive software | Automatic fix |
| --- | --- |
| `NBTevo_V20153I` | On, tested in a car |
| Four other ID6 iDrive builds (BMW hmiMain `007_001_016`, `007_030_001`, `007_039_008`, `007_047_001`) | On, checked on a PC only, not yet in a car |
| Any other version | Off: use the manual fix |

## Install

1. Download `ID6-App-Installer-Windows-x64.zip` from the [Releases](../../releases) page and unzip it.
2. Park the car, switch on the ignition and let iDrive start. Connect the computer to the OBD port with a wired
   ENET cable.
3. Enable temporary SSH on the head unit, then open **ID6 App Installer.exe**.
4. **Find car**, check the SSH fingerprint, **Check compatibility**, tick the apps you want and **Install**.
5. Restart iDrive when the installer says the files are verified, then open the apps from **My Vehicle**.

The installer checks the head unit's firmware and system files before it changes anything, keeps a backup on the
car, and can uninstall everything again. Its **Pull diagnostics** button collects read-only reports to help find
problems.

## Supported head units

NBT Evo ID6 firmware listed in [`source/installer-profiles.json`](source/installer-profiles.json). The installer
refuses to install on firmware it does not recognise. Readings depend on the car's engine and modules, so some
gauges may show "--" on other cars.

## Building from source

The built apps are not stored in git; they are attached to each release (`ID6-App-Installer-payloads.zip`).
Building the native apps needs the QNX 6.5 toolchain and the head unit's own framework libraries, which are not
included. See [`source/docs/BUILD.md`](source/docs/BUILD.md).

## Safety

Use these apps only when it is safe and legal to do so. Install and test parked. MStrobe and the MHD and flap
controls change how the car behaves: check your local rules before using them on the road. You use this software
at your own risk.

## Licence

MIT, see [`source/LICENSE`](source/LICENSE). Notices for the open-source code this project builds on are in
[`source/third-party`](source/third-party).

Airplay's receiver (`airplay-receiver-qnx`) is a separate program under the **GPL-3**: it is built from
[UxPlay](https://github.com/FDH2/UxPlay) with OpenSSL and libplist. Its complete source, the build script and every
change to UxPlay are in [`source/third-party/AirPlay-receiver-source.zip`](source/third-party/AirPlay-receiver-source.zip),
with its licences next to it.

## Credits

Developed by CalgonDD, with help from Claude (Anthropic).

* iDriveDeck by inotbarnacle (ID6 Apps contributors) is the original project this one started from; parts of its
  code are used under its MIT licence. [iDriveDeck source and license](https://github.com/inotbarnacle/iDriveDeck)
* NBT-AAD by nanaisu showed the QNX Screen route the full-screen renderer uses (a Screen window over iDrive, placed
  with LayerManagerControl), and supplied the car-data subscription declaration and the meanings of several MOST
  signals. [NBT-AAD source and license](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
* UxPlay by FDH2 and contributors provides the AirPlay protocol in Airplay's receiver (GPL-3).
  [UxPlay source and license](https://github.com/FDH2/UxPlay)
* The Chinese translation of the installer is by 小白151 ([JackieZ123430](https://github.com/JackieZ123430)) (MIT).
* The installer's window uses go-webview2 and go-winloader by John Chadwick (MIT and ISC).
  [go-webview2](https://github.com/jchv/go-webview2), [go-winloader](https://github.com/jchv/go-winloader)
