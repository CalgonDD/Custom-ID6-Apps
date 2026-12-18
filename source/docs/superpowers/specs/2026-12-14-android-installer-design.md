# ID6 App Installer for Android: design

Date: 2026-12-14. Status: draft for the owner's approval. Step 0's first half passed (see Owner decisions).

## Intent

Users keep asking for a way to install the apps without a Windows laptop, and point at NBTApps. The owner wants
**our own Android phone app** that does what the Windows ID6 App Installer does, so a user with only a phone, an
ENET cable and a USB Ethernet adapter can install, update and remove the apps.

The owner's requirement: **phone-only from the start** (no laptop at any step).

## Prior art (facts, read 2026-12-14)

- **NBTApps** (nbtapps.com, github.com/tom-pryor/nbtapps, PolyForm Strict): Android app plus an "Agent" on the head
  unit; the phone installs over Bluetooth after a 6-digit pairing code shown on iDrive. It does **not** turn SSH on
  itself: its guide starts from a root shell and points to Bavarian's installer at ssh.bavarian-aa.uk, which works
  on an Android phone over an ENET cable with a USB Ethernet adapter and can switch SSH on.
- **NBT-AAD** (PolyForm Noncommercial) and NBTApps are reference only: no code copied from either.

## Goals

1. An Android app with the same features as the Windows installer: Find car, Connect (SSH host-key fingerprint
   trust), Check compatibility, Install / Uninstall / Uninstall selected / Recover / Delete backups, MStrobe car
   choice, MHDLive look, BM3/MGFlasher warning, accent re-apply, Pull diagnostics, restart note.
2. The same safety as the PC: firmware profile check, install lock, backups, rollback, verified readback.
3. The same screens and translations as the PC installer.

## Non-goals

- Turning SSH on. Users do that first with Bavarian's phone installer; our app says so and links to it.
- A Bluetooth or Wi-Fi link, or any always-running helper on the car (possible later, on top of this).
- iPhone. Play Store listing (see Distribution).

## Anti-goals (failure even if it "works")

- A second copy of the install logic that can drift from the PC one.
- Any weaker check than the PC installer (firmware, lock, backups, fingerprint, hashes).
- Changing the car's firewall or any security setting.
- Storing the root password unencrypted on the phone.

## Approaches considered

- **A. Same Go core inside an Android app (chosen by the owner).** The installer core (Go) is built for Android and
  the existing web page (`source/web/`) runs in an Android WebView. One codebase for PC and phone.
- B. Native Android rewrite: rejected; duplicates ~2,200 lines of install/backup/rollback code that protects cars.
- C. Bluetooth helper first (NBTApps style): rejected for now; needs a new always-running program on every car
  before anything works. Could follow A later.

## How it works (decided)

### Structure

- **No core move (my call, revised 2026-12-14 while planning):** the installer stays in `package main` and is
  built for Android as a shared library (`go build -buildmode=c-shared`, Android NDK), with a small JNI file.
  Moving it into its own package for `gomobile` would break the embedded `payload/`, `web/` and
  `installer-profiles.json` paths and about 20 tests that read `native/...` relative to `source/`. Windows-only
  files get build tags (`main.go`, `dpapi.go`); the Windows exe and the whole Go test suite stay unchanged.
- **The page bridge:** today `main.go` binds nine functions (`goBootstrap`, `goSetTheme`, `goSetLanguage`,
  `goClearRemembered`, `goFindCar`, `goConnect`, `goDoAction`, `goPullDiagnostics`, `goQuit`) and Go sends events
  with `window.__ipcEvent(kind, payload)`. The core gets a small host interface (emit an event, quit) instead of a
  direct WebView2 handle. On Android a JavaScript shim defines the same nine `window.goX` functions (returning
  Promises) and forwards to Go through one JSON call; Go events come back through `evaluateJavascript`. `app.js` is
  not changed.
- **Install keeps running in the background (my call, from the anti-goals):** the Go core runs in an Android
  foreground service (a notification shows while it works), with a wake lock, so leaving the app, a locked screen
  or a phone call can't stop an install or rollback halfway and leave the install lock on the car. The page
  reconnects to a job that is still running when the app is opened again.
- **Android shell (Kotlin, my call):** one Activity with a WebView. Pages load through `WebViewAssetLoader`
  (an https origin, so the page's saved theme/language keep working), never from the internet.

### Platform parts that change on Android

| Today (Windows) | Android |
|---|---|
| Password encrypted with DPAPI (`dpapi.go`, `persist.go`) | Encrypted with an Android Keystore key; same "remember" choice |
| Settings in `os.UserConfigDir()` | The app's private files folder, passed in from Kotlin |
| Diagnostics folder on the Desktop (`vehicle_actions.go`) | Saved in the app, then offered with Android's Share sheet (and Save to Downloads) |
| Action log path (`actionlog.go`) | App private folder; still copied into pulls; still never holds the password |
| Network: PC's ENET adapter (`enet.go` discover, broadcast, `enetDial` binding the local address) | The phone's USB Ethernet network; the app binds its sockets to that network (not Wi-Fi or mobile data) |
| `goQuit` closes the window | Closes the Activity |

### Connection (the unproven part)

The phone uses a USB-C (or micro-USB OTG) to Ethernet adapter plus the ENET cable. Unknown until tested:
whether Android gives the adapter an address the car answers (the car side is 169.254.x link-local), whether the
app can bind to that network, and whether gateway discovery broadcasts work there. The installer only accepts a
169.254 address on the computer's side (`usableIP` in `enet.go`, used by discover, broadcast and enetDial), and
stock Android normally asks for an address (DHCP) rather than making up a 169.254 one. A normal app can choose
which network to use but cannot set the adapter's address. **Step 0 is a throwaway test app** on the owner's phone
that only finds the car and opens SSH. If it fails, stop and report before anything else is built.
(Owner's answer on fallbacks: see "Owner decisions".)

### Payload and releases

- **Apps inside the APK (my call):** the same payload the PC exe embeds (about 171 MB today) is in the app, so it
  works in a car park with no signal. APK roughly 180-200 MB.
- **Distribution (my call):** the APK is a GitHub release asset next to the Windows zip, listed in
  `SHA256SUMS.json`. Signed with a release key that only the owner holds (never in git). Users update by
  installing the newer APK. No Play Store (Google's review of an app that modifies cars is an open risk).
- `tools/build_release.py` gains an Android step; private files rules unchanged (nothing private in git).

### Phone support (my call)

Android 10 or later, arm64 only. Layout uses the page's existing narrow-screen mode (min width 480 today; check it
on a 360-wide phone).

## Testing

- Go: the whole existing suite, plus tests for the new host interface and the Android-specific Go parts that run
  on the PC (path handling, bridge JSON).
- Android: build check and a small instrumented test that the bridge reaches Go and an event reaches the page.
- Car: the owner's phone on the owner's car, in this order: Step 0 test app; then Find car, Connect, Check
  compatibility; then one app install and uninstall; then Pull diagnostics.

## Order of work

0. Done: the owner's phone reached the car with Bavarian's phone installer.
1. Windows-only parts behind a small host interface; Go suite and Windows exe unchanged.
2. Android bridge and library build.
3. Android app shell; first car check = Find car + Connect from the real app (replaces the throwaway test app:
   it needs the same tools and nearly the same code).
4. Password, paths, Share; installs that survive leaving the app.
5. Release packaging (signed APK, SHA256SUMS).
6. Full car test on the owner's phone.

## Needs from the owner

- Installing the Android build tools (Android SDK, NDK, gomobile) on the build PC. Java 21 and Go 1.27 are already
  there.
- The phone (model and Android version) to test with, and USB debugging on it for test installs.
- A release signing key, created and kept by the owner.

## Owner decisions

- 2026-12-14: the owner tried Bavarian's phone installer on their phone over ENET with a USB Ethernet adapter:
  it reported "SSH connected" on the owner's car. So a phone can reach the car without root or extra hardware.
  Still unknown: which address the phone took (our `usableIP` accepts only 169.254) and whether discovery
  broadcasts work; the throwaway test app answers both. Fallback if other phones fail: not decided (no extra
  hardware or root planned).

## Left to the builder

Kotlin/Gradle project layout, exact gomobile bridge signature, Keystore details, the JS shim's code, how the
Share sheet is offered, test names.
