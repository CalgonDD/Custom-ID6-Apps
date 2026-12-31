# Custom ID6 Apps

**WARNING: uninstall the apps before doing any MHD/BM3/MGFlasher flashing/tuning as it may interrupt the flash.**

**These apps are free.** Is someone charging you for them? See the [🚫 Wall of shame](WALL_OF_SHAME.md).

**Download the latest version:** [🖥️ Windows installer (.exe)](https://github.com/CalgonDD/Custom-ID6-Apps/releases/latest/download/ID6.App.Installer.exe) · [📱 Android app (.apk)](https://github.com/CalgonDD/Custom-ID6-Apps/releases/latest/download/ID6-App-Installer-Android.apk)

**How to install:** [🖥️ Windows laptop guide](docs/WINDOWS_GUIDE.md) · [📱 Android phone guide](docs/PHONE_GUIDE.md)

Native apps for the BMW **NBT Evo ID6** head unit, plus a Windows installer and an Android phone
app that put them on the car over an ENET cable or a Wi-Fi ENET adapter (Wi-Fi is confirmed by one user with the phone app, not on our own cars). The apps
appear in iDrive under **My Vehicle** and run full-screen on the iDrive display.

**Find me here:** https://linktr.ee/CalgonDD

> **Unofficial project:** these apps are not made, approved, endorsed or supported by BMW. BMW, the BMW and M logos, M,
> iDrive and BMW's model names are trademarks of BMW AG. This project has no rights to them and claims none.

> **Tested cars:** these apps have only been tested on two cars, and the apps marked "Untested on a car" below on
> none: an F22 M240i with iDrive version `NBTevo_V20153I`
> and an F22 M235i with `NBTevo_N18092I`. If any app does not work, or the head unit goes black and restarts, open the
> installer, choose **Get diagnostics** and email the zip it saves to calgondd@gmail.com, and I will try to resolve it.

> **Works alongside NBT-AAD:** users have confirmed that these apps and NBT-AAD (Android Auto for NBT Evo) run side by
> side on the same head unit ([#35](https://github.com/CalgonDD/Custom-ID6-Apps/issues/35)).

## The apps

| App | What it does |
| --- | --- |
| **Boost** | Nine live engine gauges (boost, temperatures, ethanol and more), bar or dial style, metric or imperial units and alerts. |
| **Shift** | Rev bar with a shift light, speed, the current gear and a selectable shift point. The rev range (5,000, 6,000, 7,000 or 8,000 rpm) is chosen in the installer. |
| **MHDLive** | MHD map, exhaust and cooling controls on one page, with what the engine reports back. Classic or V2 look. |
| **Codes** | Engine fault codes (read and clear), battery voltage and exhaust-flap control. |
| **Service** | iDrive's service history: add an entry, delete an entry Service added, or restore a saved copy. See [Service](#service). |
| **Strobe** | Exterior light patterns (front, side, rear, police, UK covert) and lamp tests, on a picture of your car (seven to pick from in the installer). No Park or speed check: off-road use only. |
| **Temps** | Oil, coolant and gearbox temperatures with a warm-up guide. |
| **Launch** | Acceleration timer in mph (0-60, 0-100, 60-130, 100-200) or km/h (0-60, 0-100, 0-200, 100-200), with a start tree, 0-30 mph or 0-50 km/h split, peak speed, gap to your best and saved records. |
| **Apps** | Shift, Boost, Temps, Launch and Strobe in one app, with a strip of buttons on the left to switch between them. Install the Apps app or those five, not both. |
| **Tools** | 14 screen effects over iDrive (snow, rain, fairy lights and more), your own car picture in My Vehicle (see [Tools: your own car picture](#tools-your-own-car-picture)), an accent colour for iDrive in place of the orange, the BMW M iDrive theme (thirteen iDrive versions, most tested on an emulator only, not on a car), five more iDrive themes kept on the car's hard disk (see [Tools](#tools) for the supported iDrive versions), app themes you switch on the car, the colour of BMW's own Sport displays, and Restart iDrive. |
| **Airplay** | Your iPhone's screen (with sound) on the iDrive display, using Screen Mirroring. See [Airplay](#airplay-iphone-screen-mirroring). |
| **BM3** | Live settings for a **bootmod3 CustomROM**: switch maps 1-4, burbles, exhaust flap and Active Sound. **Untested on a car.** See [BM3](#bm3). |
| **MGFlasher** | Live settings for **MG Flasher Custom Code 7.3 to 7.3.4**: map slots, burbles, exhaust flap, Max Cooling, Valet Mode, antilag, ethanol override and the radiator flap. **Untested on a car.** See [MGFlasher](#mgflasher). |
| **Hybrid** | Plug-in hybrids only: the high-voltage battery live (charge, health, pack voltage and current, power, temperatures, 12 V), eight tiles you choose and a Battery detail view. Reads only. **Untested on a car.** See [Hybrid](#hybrid). |
| **Drive** | Five pages in one app: G-force, a power and torque estimate (Dyno), drive recording, Engine Health (misfires, distance with the engine light on, time at each temperature) and tyre pressures and temperatures. Reads only. **Partly tested on a car.** See [Drive](#drive). |
| **Tyres** (test version) | The Tyres page from Drive as an app of its own: each wheel's pressure and temperature with your own limits, and six engine readings you choose beside the car. Reads only. **Partly tested on a car.** See [Tyres](#tyres). |
| **xDrive** (test version) | Rear-wheel drive on request for one F-series xDrive setup, until the ignition is switched off. It asks the brake module (DSC) to stop driving the transfer case. **Untested on a car.** Read the warning first: see [xDrive](#xdrive). |
| **DPF** (test version) | Diesels only (DDE 7 or DDE 8): the particulate filter's soot, ash, temperature and distance since the last regeneration. It can ask the engine computer for a regeneration and register a new filter. **Untested on a car.** See [DPF](#dpf). |
| **Save Diagnostics** | One button that saves a diagnostics snapshot on the car straight after a problem, with no laptop. The next **Get diagnostics** collects it. Uses at most 15 MB and never fills the iDrive. **Untested on a car.** See [Save Diagnostics](#save-diagnostics). |

BM3 and MGFlasher are unofficial: not made or supported by bootmod3 or MG Flasher. Install them only on a car that runs
that tune (never with MHD or a stock tune). Only one of MHDLive, BM3 and MGFlasher can be on the car at a time: the
installer asks before one replaces another.

The xDrive and DPF apps are test versions, not full releases. They change things on the car, and neither has been tested on a car it is made for. Read
[xDrive](#xdrive) and [DPF](#dpf) before you use them.

Tyres is a test version too. It only reads, and its Options page and side readings have not been tried on a car yet. See [Tyres](#tyres).

## Looks

Pick how the apps look in the installer, for one app or the **same look for all apps**. There are 36 looks. Here is Boost
in each of them (previews made on a PC, not photos, with M branding switched off).

**24 new looks** (not tried on a car yet):

<table>
  <tr>
    <td><img src="docs/screenshots/looks/boost-amber.jpg" alt="Boost in the Amber look (preview)" width="270"><br><sub>Amber</sub></td>
    <td><img src="docs/screenshots/looks/boost-arcade.jpg" alt="Boost in the Arcade look (preview)" width="270"><br><sub>Arcade</sub></td>
    <td><img src="docs/screenshots/looks/boost-avionics.jpg" alt="Boost in the Avionics look (preview)" width="270"><br><sub>Avionics</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-blueprint.jpg" alt="Boost in the Blueprint look (preview)" width="270"><br><sub>Blueprint</sub></td>
    <td><img src="docs/screenshots/looks/boost-brass.jpg" alt="Boost in the Brass look (preview)" width="270"><br><sub>Brass</sub></td>
    <td><img src="docs/screenshots/looks/boost-broadcast.jpg" alt="Boost in the Broadcast look (preview)" width="270"><br><sub>Broadcast</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-carbon.jpg" alt="Boost in the Carbon look (preview)" width="270"><br><sub>Carbon</sub></td>
    <td><img src="docs/screenshots/looks/boost-chrome.jpg" alt="Boost in the Chrome look (preview)" width="270"><br><sub>Chrome</sub></td>
    <td><img src="docs/screenshots/looks/boost-chronograph.jpg" alt="Boost in the Chronograph look (preview)" width="270"><br><sub>Chronograph</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-comic.jpg" alt="Boost in the Comic look (preview)" width="270"><br><sub>Comic</sub></td>
    <td><img src="docs/screenshots/looks/boost-cyber.jpg" alt="Boost in the Cyber look (preview)" width="270"><br><sub>Cyber</sub></td>
    <td><img src="docs/screenshots/looks/boost-industrial.jpg" alt="Boost in the Industrial look (preview)" width="270"><br><sub>Industrial</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-pop.jpg" alt="Boost in the Pop look (preview)" width="270"><br><sub>Pop</sub></td>
    <td><img src="docs/screenshots/looks/boost-segment_amber.jpg" alt="Boost in the Segment Amber look (preview)" width="270"><br><sub>Segment Amber</sub></td>
    <td><img src="docs/screenshots/looks/boost-segment_blue.jpg" alt="Boost in the Segment Blue look (preview)" width="270"><br><sub>Segment Blue</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-segment_green.jpg" alt="Boost in the Segment Green look (preview)" width="270"><br><sub>Segment Green</sub></td>
    <td><img src="docs/screenshots/looks/boost-segment_red.jpg" alt="Boost in the Segment Red look (preview)" width="270"><br><sub>Segment Red</sub></td>
    <td><img src="docs/screenshots/looks/boost-segment_white.jpg" alt="Boost in the Segment White look (preview)" width="270"><br><sub>Segment White</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-stripe.jpg" alt="Boost in the Stripe look (preview)" width="270"><br><sub>Stripe</sub></td>
    <td><img src="docs/screenshots/looks/boost-studio.jpg" alt="Boost in the Studio look (preview)" width="270"><br><sub>Studio</sub></td>
    <td><img src="docs/screenshots/looks/boost-synthwave.jpg" alt="Boost in the Synthwave look (preview)" width="270"><br><sub>Synthwave</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-tactical.jpg" alt="Boost in the Tactical look (preview)" width="270"><br><sub>Tactical</sub></td>
    <td><img src="docs/screenshots/looks/boost-telemetry.jpg" alt="Boost in the Telemetry look (preview)" width="270"><br><sub>Telemetry</sub></td>
    <td><img src="docs/screenshots/looks/boost-thermal.jpg" alt="Boost in the Thermal look (preview)" width="270"><br><sub>Thermal</sub></td>
  </tr>
</table>

**The first 12:**

<table>
  <tr>
    <td><img src="docs/screenshots/looks/boost-current.jpg" alt="Boost in the Current look (preview)" width="270"><br><sub>Current</sub></td>
    <td><img src="docs/screenshots/looks/boost-classic.jpg" alt="Boost in the Classic look (preview)" width="270"><br><sub>Classic</sub></td>
    <td><img src="docs/screenshots/looks/boost-clean.jpg" alt="Boost in the Clean look (preview)" width="270"><br><sub>Clean</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-dusk.jpg" alt="Boost in the Dusk look (preview)" width="270"><br><sub>Dusk</sub></td>
    <td><img src="docs/screenshots/looks/boost-easy_read.jpg" alt="Boost in the Easy Read look (preview)" width="270"><br><sub>Easy Read</sub></td>
    <td><img src="docs/screenshots/looks/boost-elegant.jpg" alt="Boost in the Elegant look (preview)" width="270"><br><sub>Elegant</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-future.jpg" alt="Boost in the Future look (preview)" width="270"><br><sub>Future</sub></td>
    <td><img src="docs/screenshots/looks/boost-grid_runner.jpg" alt="Boost in the Grid Runner look (preview)" width="270"><br><sub>Grid Runner</sub></td>
    <td><img src="docs/screenshots/looks/boost-light_grid.jpg" alt="Boost in the Light Grid look (preview)" width="270"><br><sub>Light Grid</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/looks/boost-neon.jpg" alt="Boost in the Neon look (preview)" width="270"><br><sub>Neon</sub></td>
    <td><img src="docs/screenshots/looks/boost-retro.jpg" alt="Boost in the Retro look (preview)" width="270"><br><sub>Retro</sub></td>
    <td><img src="docs/screenshots/looks/boost-track.jpg" alt="Boost in the Track look (preview)" width="270"><br><sub>Track</sub></td>
  </tr>
</table>

- Boost, Temps and Launch have all 36 looks. Shift, Codes, Service, Strobe, Tools, Hybrid, Save
  Diagnostics, Drive, Tyres, xDrive, DPF and Apps have 35 (no Clean). MHDLive has its own two, Classic and V2. BM3,
  MGFlasher and Airplay have one.
- **History graphs:** in Brass, Cyber, Pop, Stripe, Tactical and Telemetry the gauge pages also draw a small graph
  of the last 8 seconds under each value.
- **M logos and names:** this page and the installer use the apps' plain names. The installer's **M look for apps** switch is off to start with, so
  the apps on the car have the plain names and pictures shown here. Switch it on and the apps on the car carry an M in their
  names and pictures (an M goes in front of Boost, Temps and so on).
- To change either later, install the app again. Your settings and records stay. Or change looks on the car: see **App
  themes** under [Tools](#tools).

## Languages

- **The apps on the car** can be in English, Bulgarian, Chinese (Simplified), Croatian, Czech, Danish, Dutch,
  Estonian, Finnish, French, German, Greek, Hungarian, Italian, Japanese, Latvian, Lithuanian, Norwegian, Polish,
  Portuguese, Romanian, Russian, Serbian, Slovak, Slovenian, Spanish, Swedish, Turkish or Ukrainian. Pick one under
  **Language for the apps** in the installer, which then downloads it. The translations are new: if something reads
  wrong in your language, please open an issue.
- **The installer** itself is in 28 languages besides English, and opens in your computer's language.

## Screenshots

Pictures marked *preview* or *screen render* were made on a PC from the apps' own pictures, with example values. Pictures marked *emulator* come from our private iDrive emulator, not a car. The others are photos of a head unit in a car. The apps are shown with M branding switched off.

<table>
  <tr>
    <td><img src="docs/screenshots/drive-dyno.jpg" alt="Drive: Dyno, power and torque on a live graph (preview)" width="400"><br><sub>Drive: Dyno, power and torque on a live graph (preview)</sub></td>
    <td><img src="docs/screenshots/drive-gforce.jpg" alt="Drive: G-Force with its trail and peaks (preview)" width="400"><br><sub>Drive: G-Force with its trail and peaks (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/tyres.jpg" alt="Tyres, also the Tyres page in Drive: pressure, temperature and six readings you choose (preview)" width="400"><br><sub>Tyres, also the Tyres page in Drive: pressure, temperature and six readings you choose (preview)</sub></td>
    <td><img src="docs/screenshots/drive-record.jpg" alt="Drive: Record a drive (preview)" width="400"><br><sub>Drive: Record a drive (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/drive-health.jpg" alt="Drive: Health, misfires and time at each temperature (preview)" width="400"><br><sub>Drive: Health, misfires and time at each temperature (preview)</sub></td>
    <td><img src="docs/screenshots/xdrive.jpg" alt="xDrive: rear-wheel drive on request (preview)" width="400"><br><sub>xDrive: rear-wheel drive on request (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/dpf.jpg" alt="DPF: soot, ash and regeneration (preview)" width="400"><br><sub>DPF: soot, ash and regeneration (preview)</sub></td>
    <td><img src="docs/screenshots/shift.jpg" alt="Shift: shift light, speed, RPM and the current gear (preview, Carbon look)" width="400"><br><sub>Shift: shift light, speed, RPM and the current gear (preview, Carbon look)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/boost.jpg" alt="Boost: live engine gauges (preview)" width="400"><br><sub>Boost: live engine gauges (preview)</sub></td>
    <td><img src="docs/screenshots/temps.jpg" alt="Temps: warm-up temperatures (preview)" width="400"><br><sub>Temps: warm-up temperatures (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/launch.jpg" alt="Launch: acceleration timer, a new best in 0-60 mph (screen render)" width="400"><br><sub>Launch: acceleration timer, a new best in 0-60 mph (screen render)</sub></td>
    <td><img src="docs/screenshots/mhdlive.jpg" alt="MHDLive: MHD maps, exhaust and cooling" width="400"><br><sub>MHDLive: MHD maps, exhaust and cooling</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/bm3.jpg" alt="BM3: bootmod3 maps, burbles, exhaust flap and Active Sound (preview)" width="400"><br><sub>BM3: bootmod3 maps, burbles, exhaust flap and Active Sound (preview)</sub></td>
    <td><img src="docs/screenshots/bm3-tune-question.jpg" alt="BM3: the tune question, asked before anything is sent (preview)" width="400"><br><sub>BM3: the tune question, asked before anything is sent (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mgflasher.jpg" alt="MGFlasher: map slots, burbles, exhaust flap, Max Cooling and Valet Mode (preview)" width="400"><br><sub>MGFlasher: map slots, burbles, exhaust flap, Max Cooling and Valet Mode (preview)</sub></td>
    <td><img src="docs/screenshots/mgflasher-antilag-ethanol.jpg" alt="MGFlasher: antilag RPM, ethanol override and the radiator flap (preview)" width="400"><br><sub>MGFlasher: antilag RPM, ethanol override and the radiator flap (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mgflasher-tune-question.jpg" alt="MGFlasher: the tune question, asked before anything is sent (preview)" width="400"><br><sub>MGFlasher: the tune question, asked before anything is sent (preview)</sub></td>
    <td><img src="docs/screenshots/mgflasher-generation.jpg" alt="MGFlasher: choose the DME generation (preview)" width="400"><br><sub>MGFlasher: choose the DME generation (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/mhdlive-v2.jpg" alt="MHDLive: the V2 look, chosen in the installer" width="400"><br><sub>MHDLive: the V2 look, chosen in the installer</sub></td>
    <td><img src="docs/screenshots/strobe-car-m140i.jpg" alt="Strobe: M140i (1 Series), every lamp lit (preview)" width="400"><br><sub>Strobe: M140i (1 Series), every lamp lit (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/strobe-car-m240i.jpg" alt="Strobe: M240i (2 Series, the default) (preview)" width="400"><br><sub>Strobe: M240i (2 Series, the default) (preview)</sub></td>
    <td><img src="docs/screenshots/strobe-car-m3.jpg" alt="Strobe: M3 Competition (preview)" width="400"><br><sub>Strobe: M3 Competition (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/strobe-car-m4.jpg" alt="Strobe: M4 Competition (preview)" width="400"><br><sub>Strobe: M4 Competition (preview)</sub></td>
    <td><img src="docs/screenshots/strobe-car-m5.jpg" alt="Strobe: M5 Competition (preview)" width="400"><br><sub>Strobe: M5 Competition (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/strobe-car-m6.jpg" alt="Strobe: M6 Competition (preview)" width="400"><br><sub>Strobe: M6 Competition (preview)</sub></td>
    <td><img src="docs/screenshots/strobe-car-750i.jpg" alt="Strobe: 7 Series (750i) (preview)" width="400"><br><sub>Strobe: 7 Series (750i) (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/codes-menu.jpg" alt="Codes: menu (preview)" width="400"><br><sub>Codes: menu (preview)</sub></td>
    <td><img src="docs/screenshots/codes-fault-codes.jpg" alt="Codes: engine fault codes (preview, example codes)" width="400"><br><sub>Codes: engine fault codes (preview, example codes)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/codes-battery.jpg" alt="Codes: battery voltage (preview)" width="400"><br><sub>Codes: battery voltage (preview)</sub></td>
    <td><img src="docs/screenshots/codes-exhaust-flap.jpg" alt="Codes: exhaust flap (preview)" width="400"><br><sub>Codes: exhaust flap (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/tools-snow.jpg" alt="Tools: snow (preview)" width="400"><br><sub>Tools: snow (preview)</sub></td>
    <td><img src="docs/screenshots/tools-rain.jpg" alt="Tools: rain (preview)" width="400"><br><sub>Tools: rain (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/tools-meteor.jpg" alt="Tools: meteor shower (preview)" width="400"><br><sub>Tools: meteor shower (preview)</sub></td>
    <td><img src="docs/screenshots/tools-menu.jpg" alt="Tools: effects, app themes, car picture, Restart iDrive, Accent colour and iDrive theme (preview)" width="400"><br><sub>Tools: effects, app themes, car picture, Restart iDrive, Accent colour and iDrive theme (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/tools-accent-colours.jpg" alt="Tools: Accent colour, 22 colours or Custom (preview)" width="400"><br><sub>Tools: Accent colour, 22 colours or Custom (preview)</sub></td>
    <td><img src="docs/screenshots/tools-sport-displays.jpg" alt="Tools: Sport displays, the colour and Drive's Dyno figures (preview)" width="400"><br><sub>Tools: Sport displays, the colour and Drive's Dyno figures (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/boost-charge-air-oil-pan.jpg" alt="Boost: the new Charge air and Oil pan temp gauges (screen render)" width="400"><br><sub>Boost: the new Charge air and Oil pan temp gauges (screen render)</sub></td>
    <td><img src="docs/screenshots/strobe-patterns-page.jpg" alt="Strobe: choose a pattern on its own page (emulator)" width="400"><br><sub>Strobe: choose a pattern on its own page (emulator)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/tools-idrive-themes.jpg" alt="Tools: iDrive theme, BMW, BMW M and five more themes (preview)" width="400"><br><sub>Tools: iDrive theme, BMW, BMW M and five more themes (preview)</sub></td>
    <td><img src="docs/screenshots/idrive-theme-bmw-home.jpg" alt="iDrive with the normal BMW theme (emulator)" width="400"><br><sub>iDrive with the normal BMW theme (emulator)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/idrive-theme-m-home.jpg" alt="iDrive with the BMW M theme (emulator)" width="400"><br><sub>iDrive with the BMW M theme (emulator)</sub></td>
    <td><img src="docs/screenshots/idrive-theme-m-media.jpg" alt="BMW M theme: Media (emulator)" width="400"><br><sub>BMW M theme: Media (emulator)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/temps-target-temperatures.jpg" alt="Temps: OPTION &gt; Target temperatures" width="400"><br><sub>Temps: OPTION &gt; Target temperatures</sub></td>
    <td><img src="docs/screenshots/apps-temps.jpg" alt="Apps: Temps, with the app strip on the left (preview)" width="400"><br><sub>Apps: Temps, with the app strip on the left (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/apps-shift.jpg" alt="Apps: Shift (preview, Carbon look)" width="400"><br><sub>Apps: Shift (preview, Carbon look)</sub></td>
    <td><img src="docs/screenshots/apps-boost.jpg" alt="Apps: Boost (preview)" width="400"><br><sub>Apps: Boost (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/apps-launch.jpg" alt="Apps: Launch (preview)" width="400"><br><sub>Apps: Launch (preview)</sub></td>
    <td><img src="docs/screenshots/apps-strobe.jpg" alt="Apps: Strobe (preview)" width="400"><br><sub>Apps: Strobe (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/service-history-before.jpg" alt="Service: the service history before (preview)" width="400"><br><sub>Service: the service history before (preview)</sub></td>
    <td><img src="docs/screenshots/idrive-service-history-before.jpg" alt="Before: iDrive's own Service history page" width="400"><br><sub>Before: iDrive's own Service history page</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/service-new-entry.jpg" alt="Service: New entry, push the items to add them (preview)" width="400"><br><sub>Service: New entry, push the items to add them (preview)</sub></td>
    <td><img src="docs/screenshots/service-date-mileage.jpg" alt="Service: date, mileage (read from the car) and service number (preview)" width="400"><br><sub>Service: date, mileage (read from the car) and service number (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/service-check-and-write.jpg" alt="Service: check the entry and the exact bytes, then Write entry (preview)" width="400"><br><sub>Service: check the entry and the exact bytes, then Write entry (preview)</sub></td>
    <td><img src="docs/screenshots/service-written.jpg" alt="Service: written and checked, step by step (preview)" width="400"><br><sub>Service: written and checked, step by step (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/service-history-after.jpg" alt="Service: the new entry at the top (preview)" width="400"><br><sub>Service: the new entry at the top (preview)</sub></td>
    <td><img src="docs/screenshots/idrive-service-history-after.jpg" alt="After: iDrive's own Service history page shows the new entry" width="400"><br><sub>After: iDrive's own Service history page shows the new entry</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/idrive-service-history-items.jpg" alt="After: the new entry's items on iDrive's page" width="400"><br><sub>After: the new entry's items on iDrive's page</sub></td>
    <td><img src="docs/screenshots/service-restore.jpg" alt="Service: Restore, the copies it saved (preview)" width="400"><br><sub>Service: Restore, the copies it saved (preview)</sub></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/service-delete.jpg" alt="Service: Delete entry, only entries Service added (preview)" width="400"><br><sub>Service: Delete entry, only entries Service added (preview)</sub></td>
    <td></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/hybrid.jpg" alt="Hybrid: the hybrid battery live (preview)" width="400"><br><sub>Hybrid: the hybrid battery live (preview)</sub></td>
    <td><img src="docs/screenshots/hybrid-detail.jpg" alt="Hybrid: Battery detail (preview)" width="400"><br><sub>Hybrid: Battery detail (preview)</sub></td>
  </tr>
</table>


## Using the apps

All apps open from **My Vehicle** and fill the iDrive screen. Turn and push the iDrive controller to use them;
settings are under **OPTION**. Every app steps aside at once for reverse gear, park distance control, another
iDrive screen or a menu, and comes back when its page has the controller again.

### Boost

- Nine live gauges. **OPTION → Configure gauges** picks the reading for each of Gauge 1-9 (36 signals, such as
  boost, oil, oil pan, coolant and intake temperatures, ethanol content and AFR; on DDE7/DDE8 diesels also lambda,
  exhaust temperature before the catalyst and engine torque).
- **OPTION → Boost settings:** units for pressure, speed and temperature, gauge style (bars or round dials), alert
  mode (screen and soft chime, or screen only), and the coolant high, oil temperature high and oil pressure low
  alert levels. A gauge turns red and the bottom strip says what is wrong while an alert is active.
- Made for petrol engines; diesels with a DDE7 or DDE8 show most gauges plus the three diesel ones.

### Shift

- Rev bar with a shift light, speed and the current gear (1-8, P, R, N).
- **Rev range:** when Shift or the Apps app is ticked, the installer shows a **Shift rev range** list for the top of
  the rev dial: 0-5,000 (most diesels), 0-6,000, 0-7,000 or 0-8,000 rpm (the default). Pick the one nearest your
  engine's red line. To change it later, install Shift again.
- **OPTION → Shift light setting:** the shift point in 100 rpm steps: 5,500 to 7,000 rpm on the 0-8,000 dial,
  5,000 to 6,500 on 0-7,000, 4,000 to 5,500 on 0-6,000 and 3,000 to 4,500 on 0-5,000.
- **OPTION → Speed units:** mph or km/h, and **Real speed** or **Speed like the dial** (the speed your instrument
  cluster shows). The rev ranges and Speed like the dial are new and not tried on a car yet.

### MHDLive

- For cars flashed with **MHD**. One page with all nine controls: exhaust (OEM, Force Open, Force Closed), maps 1-4
  and Max Cooling on or off. Each tile shows what the engine reports back, so you can see the change take effect.
- Choose a tile and push to switch. Maps and cooling are also under **OPTION → MHD Maps** and **MHD Cooling**.
- **Two looks**, chosen in the installer when MHDLive is ticked: **Classic** (the tiles, the default) or **V2**: three
  columns with pictures, **ACTIVE** on the chosen options, and the 12 V battery, oil and coolant temperatures top
  right, read every 10 seconds (`--` if the car doesn't answer). To change the look, install MHDLive again.
- **Your own map names (V2 only):** the installer shows four boxes to name the map buttons, up to 10 English letters or
  numbers each. Leave a box empty to keep the usual name. To change a name later, install MHDLive again.

### Codes

- **Engine fault codes:** **Read fault codes** lists the codes with their status and description; **Next / Previous
  page** pages through them. **Clear fault codes** asks first; clear with the car parked, ignition on and engine off.
- **Battery & service:** the battery voltage.
- **Exhaust flap** (cars without MHD): Disabled (the car decides), Force Open, Force Closed or **Opens with revs**
  (opens at 2,800 rpm and closes again below 2,300 to start with). On the flap page, **OPTION** has **Change opening
  revs** (1,800, 2,000, 2,500, 2,800, 3,000 or 3,500 rpm) and **Change closing revs** (1,300, 1,500, 1,800, 2,000,
  2,300 or 2,500 rpm); the flap always closes at least 300 rpm below where it opens. A forced flap
  stays forced after you leave the page or close the app, and is put back when iDrive starts, until you choose
  **Disabled**. On a car with MHD, use MHDLive for the exhaust instead.
  - Codes works out which flap command your engine's DME accepts, remembers it and keeps a forced flap in place
    while you drive.
  - Only the B58 command has been tested in a car. The commands for other engines (S55, S58, N20, N55, N63TU,
    S63TU and other DME 8 cars) are **untested**. If you try the flap on one of those, whether it worked or not,
    please use **Get diagnostics** in the installer and email the zip it saves to
    calgondd@gmail.com.

### Service

- Shows iDrive's own service history (the list under My Vehicle), up to six entries per page, in iDrive's order.
- **Add entry:** push each item to add it (engine oil, microfilter, air cleaner element, spark plugs; push again to
  take it off), set the date, mileage and service number, then **Check and write...** shows the entry and the exact
  bytes before **Write entry**. The new entry goes to the top of the list.
- **Changing the date, mileage and service number** (**Date, km, service no...** on the New entry page):
  - **Date:** **Today** takes the date from the iDrive clock. **Day -/+**, **Month -/+** and **Year -/+** change it one
    step per push; day and month wrap round (Day + on the last day of the month goes to 1), and the year runs from
    2010 to 2099.
  - **Mileage:** six digit buttons, one per digit, read left to right. Each push raises that digit by one, and 9
    goes back to 0. **Read current** fills in the car's mileage.
  - **Units: km / Units: miles** (bottom left): push it to show and enter the mileage in km or miles, on every
    Service page. It starts on km and remembers your choice, like the date tile. The car always stores km, so an
    entry in miles is written as the nearest whole km (Check and write shows that km), and iDrive's own page shows it
    in the car's own units.
  - **Service no.:** five digit buttons that work the same way. iDrive shows the number followed by BMW.
  - **Date: UK / Date: US** (bottom right): push it to switch how Service shows every date, day.month.year (UK)
    or month/day/year (US). It starts on UK and remembers your choice (kept with Service's saved copies, also
    after a reinstall). It changes only what Service shows, never what it writes, and iDrive's own page uses the
    car's own date setting.
  - **Use these values** takes you back to the New entry page with them.
- **Delete entry:** only entries Service added can be deleted. **Restore:** Service saves a copy of the history
  before every change; restoring a copy puts the history back as it was.
- It changes the head unit's own service history, so check each entry before writing it. Its saved copies stay on
  the head unit when Service is reinstalled or removed.

### BM3

- **Needs:** a bootmod3 CustomROM flashed by bootmod3. Never use it on a car with MHD, MG Flasher or a stock tune.
  The installer asks you to tick that your car runs it, and the app asks again the first time (**Tune question...**):
  nothing is sent to the car until you answer **Yes**.
- **What it does:** reads the CustomROM's bootmod3 marker and ROM name when the page opens, then:
  - **Maps 1-4:** switches the bootmod3 map (checked by reading it back).
  - **Burbles:** Off, Level 4, 8 or 12 (read back). Needs the network (ENET) cable.
  - **Exhaust flap:** Auto, Open or Closed. Open and Closed are sent again every second while the page is open;
    leaving the page puts the flap back to Auto. If Codes is holding the flap, set it to Disabled there first.
  - **Active Sound:** on or off.
- **Your own map names:** when you tick BM3, the installer shows four boxes where you can name the Map 1-4 buttons
  yourself (for example Street, Sport, Race), up to 10 English letters or numbers each. Leave a box empty to keep
  "Map 1". To change a name later, install BM3 again.
- Maps and burbles need a ROM in BM3's list; if yours isn't listed, the page says so and only the flap and sound
  work. If no bootmod3 marker is found, nothing can be changed.
- **S55 (M3, M4, M2 Competition):** BM3 recognises these in another way. The flap and sound should work on every one.
  Maps and burbles use the S55 ROM's addresses (020000; 020001 has the same) on every S55 bootmod3 car; on S55
  software other than the one those were made for they are untested, and every change is read back to check it.
- **2017 M2 (N55 engine):** BM3 now recognises this one too. The flap and sound should work. Maps and burbles work
  only on the one M2 software BM3 knows (bootmod3 shows it as ROM 011000); on any other the page says the ROM is not
  listed.
- **Untested on a car.** Please send **Get diagnostics** (BM3 section) after trying it, working or not, with your
  ROM name.

### MGFlasher

- **Needs:** MG Flasher Custom Code 7.3 to 7.3.4. It uses the network (ENET) cable when it is plugged in, and the
  MOST fallback without it, like the other apps. Never use it on a car with MHD, bootmod3 or a stock tune.
- **First time:** **Setup...** asks "Does this car run MG Flasher Custom Code 7.3?". Answer **Yes**, then choose your
  DME generation: **Gen 1** (R0 / R1) or **Gen 2** (R4 / F4), from the first two characters of your software name.
  **No** or **Off** means nothing is ever sent.
- **What it does:** reads every setting when the page opens, then: map slot 0-4, burbles (OEM, App slider,
  Level 1-3, Off), exhaust flap (OEM, Closed, Open), Max Cooling, Valet Mode. Every change is read back to check it.
- **More** (the Antilag RPM, Ethanol Override and Radiator Flap tiles): **-** and **+** choose the antilag RPM
  (1,500-6,000 in 500s) and the ethanol override (0-100 % in 5s); only **Set** sends the value. Ethanol override on
  or off. The radiator flap is Gen 2 only.
- **Your own map names:** the installer shows a box for each map slot, up to 8 English letters or numbers each, and
  **Map buttons shown** sets how many slots the page has. Leave a box empty to keep the usual name.
- **Untested on a car.** Please send **Get diagnostics** (MGFlasher section) after trying it, working or not.

### Hybrid

- **Needs:** a plug-in hybrid (for example 330e, 530e, X5 45e, i8). Like the other apps it uses the network (ENET)
  cable when it is plugged in and the MOST fallback without it. It only reads: nothing is ever written to the car.
- **What it does:** shows the battery live while the page is open, every second, no Refresh button. Eight tiles and
  a power gauge (charging green, using amber). **Battery detail** (top right) switches the same page to the detail
  view: real charge, cell temperatures, contactors, HV interlock, insulation, the battery unit and the charge and
  discharge limits. **Back** returns.
- **OPTION:** **Choose tiles** (pick a tile, then the reading it shows), **Temperature units** (°C or °F) and
  **All back to default**.
- A reading that stops answering shows **--**. If the battery unit never answers, the page says so.
- **Untested on a car.** Please send **Get diagnostics** (Hybrid section) after trying it, working or not.

### Drive

- **Needs:** nothing special. It only reads: nothing is written to iDrive or the car. Like the other apps it uses
  the network (ENET) cable when it is plugged in and the MOST fallback without it. A value the car does not send
  shows **--**.
- One page with five buttons on the left: **G-Force**, **Dyno**, **Record**, **Health** and **Tyres**.
- **G-Force:** sideways and forward / back g-force live, a dot with a trail (braking up, accelerating down) and five
  peaks: left, right, accel, brake and combined. **Reset peaks** clears them.
- **Dyno:** power (hp), torque (Nm) and engine speed, with the peaks, your last run and a live power graph of
  the last 12 seconds. It is an estimate from the car's own torque value, not a measurement. **Reset** clears it.
- **Record:** **Start recording** saves the live values 5 times a second, whatever page is shown, until **Stop
  recording**. Up to 5 recordings are kept (2 MB, about 1.5 hours, each); the oldest goes first. **Get diagnostics**
  in the installer brings them all back. **View recordings** shows a summary of each one: length, top speed, peak power
  and torque, peak g-forces, engine speed, boost and oil temperature. **Replay** plays it back on the Dyno's graph.
- **Health:** read from the engine computer when you open it and on **Read again**: misfires per cylinder (up to 12
  cylinders), the distance driven with the engine light on, and the share of time spent at each coolant, oil and
  gearbox temperature. The figures count since the last engine software update. An engine that has none of them
  shows **Not available on this engine**.
- **Tyres:** each wheel's pressure and temperature, as iDrive itself has them, with a red frame on a wheel the car
  has flagged. The line under each temperature shows if the tyre is cold, good or hot, and the line under each
  pressure if it is good, low or high, by your own limits. Three readings you choose stand down each side of the car.
  The **Options** button, top right, opens the settings. The Tyres app shows this same page: see [Tyres](#tyres) for
  the readings and every setting.
- **OPTION:** **Tyres: change C / F**, **Tyres: change cold limit** (0-50 °C), **Tyres: change hot limit**
  (40-130 °C), **Show car's raw values** and **All back to default**.
- **Partly tested on a car:** G-Force, Dyno, Record and the tyre readings ran on an F22 M235i in test builds.
  Health, the Tyres page's Options and its side readings are **untested on a car**; the G-Force page itself still says
  "not confirmed yet". Please send **Get diagnostics** after trying it, working or not.

### Tyres

- **Needs:** nothing special. It only reads: nothing is written to iDrive or the car. A value the car does not send
  shows **--**.
- **Test version**, not a full release. It is the Tyres page from [Drive](#drive) as an app of its own, with the same
  settings. You can install it with Drive or without it.
- **What it shows:** a picture of the car with each wheel's pressure and temperature beside it, as iDrive itself
  has them, and a red frame on a wheel the car has flagged. The line under each temperature shows if the tyre is
  cold, good or hot; the line under each pressure shows if it is good, low or high. The limits in use are written
  along the bottom.
- **Side readings:** three engine readings stand down each side of the car. To start with these are Intake air, Oil
  pressure and Rail pressure on the left, and Oil temp, Coolant and Trans temp on the right. You can put any of 36
  engine readings in each of the six boxes.
- **Options** (the button top right): each push of a button moves that setting one step.
  - **Temperature:** °C or °F. **Pressure:** bar or psi. Until you choose, it follows the car's own setting.
  - **Tyre cold below:** 0-50 °C in 5 °C steps (25 °C to start with). **Tyre hot above:** 40-130 °C (80 °C).
  - **Tyre pressure low below:** 1.0-4.0 bar in 0.1 bar steps (1.8 bar). **Tyre pressure high above:** 1.5-5.0 bar
    (3.2 bar).
  - **Left 1-3** and **Right 1-3:** the reading in each of the six boxes.
  - **Change: up / down:** sets whether a push raises or lowers a value. **Back** returns to the tyres.
- **OPTION:** **Show car's raw values** and **All back to default**.
- **Partly tested on a car:** the tyre readings ran on an F22 M235i in test builds. The Options page and the side
  readings are **untested on a car**. Please send **Get diagnostics** after trying it, working or not.

### xDrive

- **Needs:** an F-series xDrive car with one known pair of modules: brake module (DSC) type `0F1860` with transfer
  case type `0F1480`. The page shows the two types it read. On any other car it says "This car's xDrive modules are
  not supported. Nothing is sent." Opening the app only reads.
- **What it changes:** it asks the brake module (DSC) to stop driving the transfer case, so only the rear wheels are
  driven. Nothing is coded into the car. It lasts until you push **xDrive** or switch the ignition off and on.
- **Read the warning first.** The **Rear-wheel drive** button stays off until you open **Warning...** and push
  **I understand** (**Not now** keeps it off). The warning says:

  > This changes how the car drives. Wheelspin and slides come more easily, worst in the wet, snow or a corner.
  > How ABS and stability control behave in this mode has not been proven. Use it only on a dry, closed area.
  > The car may store a fault or show a drivetrain warning. Wear and warranty effects are unknown.
  > It only switches in Park, standing still, with the engine running. Nothing is coded into the car:
  > switching the ignition off and on brings xDrive back.

- **Switching:** only in Park, standing still, with the engine running; the page shows **Ready to switch** or
  **Needs Park, engine running**. Push **Rear-wheel drive**, then push it again within 6 seconds. **xDrive** switches
  back with one push, under the same conditions.
- The request is sent once and never repeated. The page then shows what the transfer case itself reports. If that
  does not arrive it says "Not confirmed. Switch the ignition off and on to be sure xDrive is back."
- **Traction and stability control stay on.** The app does not touch them. In rear-wheel drive they still step in
  when a wheel slips, the same as on any rear-wheel-drive BMW, until you switch them off yourself with the car's own
  DSC button.
- **Not for long-term use yet.** The transfer case is not taken out or locked: the app only asks the car to stop
  using it. Whether the front wheels can still get some drive in this mode, and what long use does to the transfer
  case, is not known yet. Until that is checked, use it for short tests only.
- **Still a test version.** One user has reported that it switches on their car; it has not been checked on our own
  cars. Please send **Get diagnostics** (xDrive section) before and after trying it, working or not.

### DPF

- **Needs:** a diesel with a DDE 7 or DDE 8 engine computer that DPF knows. On any other engine it says "This engine
  is not supported: diesels with DDE 7 or DDE 8 only. Nothing is sent." Opening the app only reads.
- **What it shows:** the filter's state, **Soot** and **Ash** in grams, **Filter temperature** and the distance since
  the last regeneration (km and miles), read again every 10 seconds while the page is open.
  While a regeneration runs, a timer beside "Regenerating, keep driving" shows for how long; ">" before it means it was
  already running when you opened the page.
- **Start regeneration:** tells the engine computer (DDE) that a regeneration is due; the car then does it while you
  drive. Push it, then push it again within 6 seconds. It needs the engine running and at least 10 litres of fuel,
  and it refuses when the car has locked regeneration or one is already due or running. The page says:

  > It runs while you drive: about 30 minutes at a steady 90 km/h (55 mph). You can only cancel it here before it
  > starts. To stop it once it runs: park, then switch off. The car tries again later. Very hot exhaust: no dry
  > grass. Not with exhaust or filter faults.

- **Cancel request:** takes back a request made in DPF, and only before the regeneration starts.
- **New filter fitted...:** tells the engine computer (DDE) that a new particulate filter is fitted. Push
  **1. Yes, a new filter is fitted**, then **2. Reset the filter values** within 15 seconds. Its page says:

  > Only after the particulate filter was really replaced. It tells the car the filter is empty.
  > With the old filter still fitted the car would let it fill up too far: it can overheat, crack or block.
  > Cleaning the filter, a warning light or a fault code is no reason to press this.
  > Car parked, engine off, ignition on. Not for cars that take AdBlue: there it refuses.
  > The old values are saved on the car first. This app cannot put them back.

- Every request is sent once and never repeated, and only after every check was answered: a missing or odd answer
  means nothing is sent.
- **Untested on a car.** It has only been tried on a petrol car, where it refuses as it should. Please send
  **Get diagnostics** (DPF section) after trying it, working or not.

### Save Diagnostics

- **For when something goes wrong on a drive** and you have no laptop with you. Open Save Diagnostics and press
  **Save diagnostics** straight away, with the **engine running**. It takes about 2 minutes; you can leave the page.
- If Boost, Strobe or another of our apps is still working, it waits up to 15 seconds for it to stop, so their
  part is saved too. If one is still running after that, it skips only the car module checks.
- **Space:** each snapshot is at most 3 MB and it keeps the newest 5 (older ones are removed). It does not start, and
  it stops early, if the iDrive has less than 100 MB free.
- **Getting them off the car:** next time you connect the installer, choose **Get diagnostics**. The snapshots are in the zip it
  saves, in the `SaveDiag-snapshots` folder.
- **Untested on a car.** Uninstalling it clears the saved snapshots from the car (the installer keeps a copy in its uninstall backup).

### Strobe

- Exterior light patterns on five tiles: **FRONT**, **REAR**, **UK COVERT**, **CUSTOM** (front wig-wag and side
  chase together) and **STOP**. **OPTION** has more patterns (wig-wag, side chase, police, rear wig-wag) and the
  high beam and rear lamp tests.
- **This build has no Park or speed check:** the patterns run whenever you start them. Use them only off the public
  road (off-road, track or show) where that is allowed.
- **Car picture:** when Strobe or the Apps app is ticked, the installer shows a **Strobe car picture** list: M240i
  (2 Series, the default), M140i (1 Series), M3 Competition, M4 Competition, M5 Competition, M6 Competition or
  7 Series (750i). The lamps light up on that car's picture. To change it later, install Strobe again with another
  car. The Tools accent colour works on every car picture.
- **Lighting modules:** before it switches anything, Strobe reads which lighting module the car has: front and rear
  modules (FEM + REM), a body domain controller (BDC) or an older footwell module (FRM3). Each gets its own lamp
  codes. Lamps the car does not have are skipped. Some LED headlights cannot light their high beam alone; on those
  the dipped beam or the whole headlight flashes. On FRM3 cars with xenons, the high beams flash slowly (1 second
  steps), because fast flashing damages xenon bulbs; slow flashing still wears them. The two lamp tests are not
  available on FRM3 cars.
- **Only the FEM + REM setup (an F22 M240i) has been tested in a car.** BDC and FRM3 are untested. If Strobe
  does something wrong on your car, choose **Get diagnostics** in the installer and email the zip it
  saves to calgondd@gmail.com with your car model, year and iDrive version.

### Temps

- Engine oil, coolant and gearbox oil temperatures while the car warms up, with a time estimate and a rev guide.
- Gearbox temperature works with the ZF 8-speed automatic and with DCT gearboxes (M DCT, 7-speed DCT); Boost's gearbox gauge too.
- On a manual M car, which has no gearbox temperature, the third dial shows the differential oil temperature instead.
  New and not tried on a car yet; it may need the Ethernet (ENET) connection.
- **OPTION → Temperature units:** Celsius or Fahrenheit.
- **OPTION → Target temperatures:** the warmed-up target for each reading, in 5 °C steps: engine oil 60-120 °C,
  coolant 50-100 °C, gearbox 30-105 °C (defaults 85 / 75 / 40, with a button to go back to them). The dials' target
  marks and the time estimate follow your choice, and it is kept after a restart.

### Launch

- Acceleration timer. Choose a mode on the tiles at the bottom (MPH set: 0-60, 0-100, 60-130, 100-200 mph; KM/H set:
  0-60, 0-100, 0-200, 100-200 km/h). **OPTION → Units** switches between the two sets.
- Standing modes start when you pull away from a stop; rolling modes start when you pass the lower speed. The start
  tree shows waiting, ready, go and abort; slowing down, losing the speed reading or a run that takes too long
  aborts it.
- After a run: the time (gold for a new best), the split (0-30 mph in 0-60 mph mode, 0-50 km/h in 0-100 km/h
  mode), peak speed and the gap to your
  best. Best, last, previous and third times are kept per mode. Your saved times stay when Launch (or Apps) is
  removed and added again, for example to change its look; only **Remove all apps** clears them.

### Apps

- One app with Shift, Boost, Temps, Launch and Strobe on a single page. The strip of five buttons on the left
  switches between them; it always opens on Shift. Each app works as described above, and **OPTION** lists every
  option of all five, each starting with its app's name, for example **Shift: Speed units (mph / km/h)**,
  **Temps: Temperature units (C / F)**, **Boost: Settings and units** and **Launch: Units mph / km/h**.
- It replaces the five separate apps: the installer installs the Apps app **or** any of Shift, Boost, Temps, Launch and
  Strobe, never both, and swaps them in one go. Settings and saved Launch records are shared, so they stay.
- **Install everything** installs the five separate apps, not the Apps app.

### Tools

- **Effects:** 14 effects over the whole iDrive screen: Snow, Rain, Meteors, Leaves, Blossom, Fireflies, Warp speed,
  Aurora, Fog, Fireworks, Bubbles, Confetti, Fairy lights and Bats, each Light, Medium or Heavy. One at a time;
  choose **Off** to stop it.
  They hide while a camera view shows. The choice is kept: the effect comes back about 20 seconds after iDrive starts.
- **Car picture:** your own picture on My Vehicle, see [Tools: your own car picture](#tools-your-own-car-picture).
- **Accent colour:** replaces iDrive's orange highlights with another colour. Choose **Factory colour**, one of 22
  colours, or **Custom...** (36 hues in 5 strengths, then **Set this colour**). iDrive restarts by itself to show it.
  The button outlines and knob rings of our full-screen apps follow the colour, also in Apps; gauges and other
  pictures never change.
  - Safety: the factory files are saved first and every write is checked. If iDrive stops within a minute of
    starting 3 times in a row after a new colour, Tools puts factory orange back by itself.
  - Uninstalling Tools puts factory orange back first.
- **iDrive theme:** the **BMW M** look on a car without it, or **BMW**, the normal look. iDrive restarts by itself.
  The accent colour works in both themes, and your car's coding is not changed. It works on thirteen iDrive versions:
  NBTevo_M17345I, O18184I, P18362I, R19144I, S19221I, S19322I, U20083I, V20153I, X20511I, Y21432J, Y22292I, Y23236I and
  Y24073J (most of them tested on an emulator only, not on a car). On any other, Tools says so and
  changes nothing. There, **Get diagnostics** in the installer
  also saves the files we need to add your version (folder `theme`).
  - If your car already has BMW's own M theme, Tools shows **BMW M** as selected, on every iDrive version.
  - BMW M is kept after two iDrive starts in which the screen worked for a minute, or straight away if you open Tools
    once. If the screen stays blank, the normal theme comes back by itself at the third iDrive start; if it is still
    blank then, restart iDrive once more. Tools' theme page then says so, and one press sets BMW M again.
  - Uninstalling Tools puts the normal theme back first; restart iDrive afterwards.
- **More iDrive themes:** five extra looks for iDrive: **Vice**, **Stripe**, **Green Hell**, **Tokyo** and **Christmas**.
  They are kept on the car's hard disk, not on the small flash chip. Tick them in the installer on the page where you
  choose your apps and they are installed with the apps (add or remove them later with **iDrive themes**, under Tools on
  the left), then choose one on the car in Tools, **iDrive theme**. iDrive restarts by itself; the first time takes a
  minute or two.
  - Only supported on these iDrive versions: NBTevo_M17345I, O18184I, P18362I, R19144I, S19221I, S19322I, U20083I,
    V20153I, W20204I, X20511I, Y21432J, Y22292I and Y23236I (V20153I tested on a car, the others on an emulator only). On any
    other version the installer says the themes are not available yet, and nothing is changed.
  - They do not work on a car that already has BMW's own M theme. Tools says so there, and nothing is changed.
  - A theme you have not added is greyed out in Tools. Each one is a download of about 65 MB; the theme in use also
    needs about 200 MB free on the flash chip.
  - The same safety net as BMW M: if the screen stays blank, the normal theme comes back by itself.
  - The installer cannot remove the theme iDrive is showing: choose BMW in Tools first. Uninstalling Tools puts the
    normal theme back and takes the themes off the hard disk.
- **App themes:** change the look of each app on the car, without a laptop. In the installer switch on **App themes on the
  car** before you install: every look of the apps you install is then also kept on the car's hard disk. On the car open
  Tools, **App themes**, choose an app, then a look. One iDrive restart finishes it, and Tools tells you first. BM3,
  MGFlasher and Airplay have one look only.
- **Sport displays:** BMW's own Sport displays page (My Vehicle, Technology in action) in another colour, and with Drive's
  figures. In Tools open **iDrive theme**, then **Sport displays**. Everything is off to start with.
  - **Colour:** BMW's own, the same as your accent colour, or one of 22 colours. Only with the BMW and BMW M themes: the
    five extra themes have their own. iDrive restarts by itself. BMW's pictures are saved first, and uninstalling Tools
    puts them back.
  - **Dyno figures:** BMW's needles show the same hp and torque as Drive's Dyno while the engine is running. It needs the
    Drive app and one of the thirteen iDrive versions listed under **More iDrive themes**; on any other it switches itself
    off and Tools says so. It is the same estimate as the Dyno, not a measurement.
  - **Top hp** and **Top torque:** where the dials end, 300 to 1,000 hp and 400 to 1,200 Nm, or **Automatic**.
  - Tested on an emulator only, not on a car.
- **Restart iDrive:** restarts the head unit after a confirmation page (it starts on **Back**).

### Airplay

See [Airplay (iPhone screen mirroring)](#airplay-iphone-screen-mirroring) below.

## Airplay (iPhone screen mirroring)

Airplay shows your iPhone's screen on the iDrive display using the iPhone's own **Screen Mirroring**. The car
appears on the iPhone as **BMW iDrive** (or the name you choose in Settings).

- **Picture:** landscape fills the screen, YouTube too; portrait is shown in the middle at full height. Turning the phone while
  mirroring works.
- **Sound:** through the car's speakers, decoded by the car itself. The phone sets the volume, and the radio or
  other source stays paused while you mirror. The sound is usually in step with the picture (now and then up to
  about 0.8 s behind for a few seconds).
- **YouTube:** videos sent with the AirPlay button play too (at about 480p, through the phone's connection), with
  their adverts. Known issues: some adverts fail to play, and the receiver has once stopped when YouTube resumed
  after a restart.
- **Steps aside at once** for reverse gear, park distance control, another iDrive screen or a menu, and comes back
  when the Airplay page has the controller again. If the receiver stops, the app restarts it.
- **Settings** (**OPTION → Settings** on the Airplay page): **Picture earlier (+20 ms)** and **Picture later
  (-20 ms)** set the sound/picture delay for YouTube videos in 20 ms steps, up to 300 ms either way (mirroring is
  not changed). **Change receiver name** picks the name the iPhone sees from a short list: BMW iDrive, BMW, My BMW
  or Car. **Reset to defaults** puts both back. New and not tried on a car yet.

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

## Tools: your own car picture

Tools can replace the car picture on the **My Vehicle** page with your own.

### Make the picture

- A **PNG, exactly 378 × 243 pixels, with a transparent background** (8-bit RGBA, like the factory picture).
- Named exactly **`mtools-picture.png`**. Turn on file name extensions in Windows so it does not end up as
  `mtools-picture.png.png`.
- In the **root** of a USB stick (not in a folder). Use a **FAT32** stick, ideally a branded one of 32 GB or less:
  some cheap sticks cannot be read by the head unit at all. If iDrive can play music from the stick, Tools can
  read it too.

### Install it

1. Park, switch the ignition on and let iDrive start. Plug the stick in and wait a few seconds.
2. On iDrive open **My Vehicle → Tools → Car picture → Install picture from USB**.
3. Wait for *"Your picture is installed. It shows after iDrive restarts."*
4. Choose **Restart iDrive**. Your picture shows on My Vehicle when iDrive is back.

To go back to the original: **Tools → Car picture → Restore factory picture**, then **Restart iDrive**.

### Built-in safety

- Your file is checked in full and rebuilt in the factory picture's own layout before it is written; extras that
  photo editors add (colour profiles, text, EXIF) are dropped.
- The factory picture is saved first. If iDrive fails to start properly three times in a row after a picture
  change, the next start puts the factory picture back by itself, and the Car picture page says so.

### If something goes wrong

| Message | What to do |
| --- | --- |
| No mtools-picture.png in the root of the USB stick | Check the name and that it is not in a folder; give the stick a few more seconds, or try another stick. |
| mtools-picture.png must be a 378 x 243 pixel PNG with transparency | Wrong size or no transparent background: export it again. |
| Done, but restart iDrive now… | It worked: restart iDrive. |
| …did not check out… | Choose **Restore factory picture**, then try again with a freshly exported picture. |

Any message that says *Nothing changed* left the original picture in place, so it is safe to try again.

## Install

New to this? [Connecting your laptop to the car and installing the apps](docs/CONNECT_AND_INSTALL.md) walks through
everything, from the cable to buy to seeing the apps under **My Vehicle**.

**No laptop?** Use an Android phone (Android 10 or later) with an ENET cable and a USB-C Ethernet adapter: download
`ID6-App-Installer-Android.apk` from the [Releases](../../releases) page and follow the
[phone guide](docs/PHONE_GUIDE.md). On a Windows PC:

1. Download `ID6-App-Installer-Windows-x64.zip` from the [Releases](../../releases) page and unzip it.
2. Park the car, switch on the ignition and let iDrive start. Connect the computer to the OBD port with a wired
   ENET cable.
3. Enable temporary SSH on the head unit, then open **ID6 App Installer.exe**.
4. Choose **Find car**. The installer checks the car by itself. Then add the apps you want and choose **Install**.
5. Restart iDrive when the installer says the files are verified, then open the apps from **My Vehicle**.

The installer checks the head unit's firmware and system files before it changes anything, keeps a backup on the
car, and can uninstall everything again. Its **Get diagnostics** button collects read-only reports to help find
problems.

## Supported head units

NBT Evo ID6 firmware listed in [`source/installer-profiles.json`](source/installer-profiles.json). The installer
refuses to install on firmware it does not recognise. Readings depend on the car's engine and modules, so some
gauges may show "--" on other cars.

## Building from source

The built apps are not stored in git; they are attached to each release (`ID6-App-Files.zip`).
Building the native apps needs the QNX 6.5 toolchain and the head unit's own framework libraries, which are not
included. See [`source/docs/BUILD.md`](source/docs/BUILD.md).

## Safety

Use these apps only when it is safe and legal to do so. Installing changes files on the head unit: the installer
keeps a backup and can undo its own changes, but the risk of a head unit that no longer starts can never be ruled out
completely. Install and test parked. Strobe's light patterns have no
Park or speed check in this build: use them only off the public road. The MHD and flap controls change how the car
behaves: check your local rules before using them on the road. The xDrive app changes how the car drives and the DPF app changes
values in the engine computer: read their warnings first. You use this software
at your own risk.

## Suggest a change

Have an idea, or changed something on your own car that others would like? Open an issue to suggest it, or send a pull
request. For anything big, please open an issue first, so you don't spend time on something that can't be added. Every
change is checked and tested before it goes into a release, and not everything can be added. Please don't include BMW's
own files or anyone else's work. How your change may be used is in the [`LICENSE`](LICENSE).

## Licence

**Free for your own car, and you may change the apps for your own private use. Not for sale, and not for sharing changed
versions, reposting or rebranding.** The full terms are in [`LICENSE`](LICENSE) (PolyForm Strict 1.0.0 with an extra
permission for private changes, and a short summary at the top). Want to do something it does not allow? Ask first.

If you paid for these apps, or got them somewhere else, please get the current version from
[the Releases page](https://github.com/CalgonDD/Custom-ID6-Apps/releases) for free.

Versions published before this change stay under the MIT licence, which requires keeping the copyright and licence
notice. Parts made by others keep their own licences: see [`source/third-party`](source/third-party).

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
* BM3's bootmod3 requests and CustomROM table, and MGFlasher's feature table, come from iDriveDeck (MIT), which
  ported them from cauliflowermossgrape's idrive7-apps (MIT), itself from BM3 Live by ezl0l. See
  [`source/third-party/BM3-MGFlasher-NOTICE.txt`](source/third-party/BM3-MGFlasher-NOTICE.txt).
  bootmod3 and MG Flasher are trademarks of their owners; BM3 and MGFlasher are not made or supported by them.
* BMW, the BMW and M logos, M, iDrive and BMW's model names are trademarks of BMW AG. This project is not made,
  approved, endorsed or supported by BMW.
* Hybrid's idea and its list of hybrid battery readings come from iDriveDeck's HybridDeck (MIT).
* The xDrive app's requests to the brake module and the meaning of the replies come from iDriveDeck (MIT).
* UxPlay by FDH2 and contributors provides the AirPlay protocol in Airplay's receiver (GPL-3).
  [UxPlay source and license](https://github.com/FDH2/UxPlay)
* The Chinese translation of the installer is by 小白151 ([JackieZ123430](https://github.com/JackieZ123430)) (MIT).
* The installer's window uses go-webview2 and go-winloader by John Chadwick (MIT and ISC).
  [go-webview2](https://github.com/jchv/go-webview2), [go-winloader](https://github.com/jchv/go-winloader)
* The Android app uses Google's AndroidX libraries and JetBrains' Kotlin libraries (Apache 2.0). See
  [`source/third-party/Android-libraries-NOTICE.txt`](source/third-party/Android-libraries-NOTICE.txt).
