# App downloads (Windows and Android): design

Date: 2026-12-14. Status: draft for owner approval.

## Intent

Today every app fix means users download a whole new installer (Windows zip, and in the Android plan a new APK).
The owner wants the installer to fetch the latest app files itself, so a release of app fixes reaches users with
one tap and no reinstall, on both the Windows installer and the Android app.

## Goals

- The installer checks the owner's latest GitHub release for newer app files and downloads them on request.
- Downloaded files are kept on the PC/phone and used for installs, so the car itself needs no internet.
- Nothing reaches a car unless it is exactly what the owner published (signed by a key only the owner holds).
- A failed, partial or tampered download never leaves the user worse off than before.
- Releasing stays one script run plus the usual upload; the Windows zip stays as it is.

## Non-goals

- Updating the installer program itself by download (new installer code still needs a new exe/APK; downloading
  code to run on the phone is against Play rules and unsafe). The app only *tells* users a newer installer exists.
- Per-app partial updates (whole pack per release; revisit only if size hurts).
- Beta packs. Only GitHub's "latest" full release is offered; pre-releases (e.g. M Memory beta) never download.
- Any upload, account, or telemetry. The installer only downloads public release files.

## Anti-goals (failure even if it "works")

- Installing anything on a car that was not verified against the owner's signature.
- Swapping files mid-install, or an update breaking an install that was already running.
- A user ending up with no usable apps because a download failed.
- Checking for updates slowing down or blocking Find car / Connect.

## Approaches considered

1. **Whole app pack per release, signed list (chosen).** One zip of the payload plus a signed file list per
   release. Simple, matches the release flow, one verification path.
2. Only changed apps per release: smaller updates, more release bookkeeping. Not worth it yet.
3. Keep apps built in and add updates on top (everywhere): Android APK stays ~190 MB, which defeats the point.
   Used on Windows only (below), where size doesn't matter and it keeps the no-internet case working.

## How it works (decided)

### Release side

- `tools/build_release.py` additionally writes three release files:
  - `ID6-App-Files.zip`: the `payload/` folder (same files the exe embeds).
  - `ID6-App-Files.json`: `{"format": 1, "version": "<release tag>", "zip_sha256": "...",
    "files": {"<path inside payload>": "<sha256>", ...}}`.
  - `ID6-App-Files.json.sig`: Ed25519 signature of the exact JSON bytes.
- The signing key is a file the owner creates once with `go run ./tools/packkey new` and keeps outside git; the
  release step reads its path from env `ID6_PACK_KEY`. Only the public key is in the source (compiled in).
  Losing the private key means a new installer release with a new public key; leaking it means the same plus a
  warning to users. (My call: the owner keeps it next to the Android signing key.)
- The release tag is stamped into the exe/APK at build time (`installerVersion`), so the installer knows which
  apps it carries and whether it is older than the latest release.

### Installer side (shared Go core, both platforms)

- Fetches from the fixed address
  `https://github.com/CalgonDD/Custom-ID6-Apps/releases/latest/download/<file>` (no GitHub API, no tokens).
  The address is compiled in; nothing from a page or file can change it.
- **When:** a quiet check of the JSON + signature when the installer opens (short timeout, ignored if offline),
  and a "Check for updates" button. The download of the zip only happens when the user taps it. Never during a
  car action; the button is disabled while busy.
- **Verify, in order:** signature of the JSON with the built-in public key → `format` is one this installer
  understands (if newer: "These apps need a newer installer" with the release link, keep current files) →
  zip SHA-256 → unpack only paths listed in the JSON (no `..`, no absolute paths, no extras) → every file's
  SHA-256. Any failure: delete the temp folder, keep the current files, show the reason.
- **Store:** unpack into a temp folder in the installer's own data folder (`%APPDATA%` / app files dir), then
  rename to `apps/<version>/` and record it as current; the previous version is deleted only after that. The
  JSON and signature are kept alongside, and the stored files are re-hashed against them before each install
  (catches disk corruption; about a second).
- **Which files an install uses:** the existing `bundled` file system is swapped for the chosen folder.
  - Windows: the downloaded pack if its version is newer than the built-in one, else the built-in apps.
  - Android: the APK no longer carries apps. With no pack yet, the page says "Get the apps first (needs
    internet)" and install buttons stay off; Find car / Connect / Check compatibility still work.
- **Network on Android:** downloads use the phone's normal internet (Wi-Fi/mobile); car sockets stay tied to
  the ENET cable as now, so both can be used at once.

### Page

One shared line in the page (web/app.js + i18n, both platforms): "Apps: v1.9.0 — Update to v1.9.1 (95 MB)
[Download]" with progress and errors, plus "A newer installer is available" when the latest release's tag is
newer than `installerVersion` and its pack needs a newer format. (The Android plan's "page files unchanged"
constraint is lifted for this.)

### Where it is built (my call)

A new branch `app-downloads` from main, in its own worktree, so Windows can ship it without the Android work.
The `android-installer` branch then merges it, and its plan changes: no payload in the APK (APK ~15-20 MB),
Task 7 (release) drops "payload in APK" and adds "pack files".

## Testing

- Go unit tests with a test key and a local test server: good pack installs; bad signature, wrong zip hash,
  wrong file hash, extra/`..` path, newer format, truncated download each refused with old files intact;
  Windows newer-of built-in vs downloaded; Android "no pack" state; check never runs while busy.
- Release script test: pack JSON lists every payload file with the right hash and verifies with the public key.
- Owner check: publish to a **draft** release first is not reachable via `latest`, so the first real test is
  the next normal release (or a pre-built pack served from this PC to a test build). Owner decides which.

## Needs from the owner

- Run `go run ./tools/packkey new` once and keep the private key file safe (never in git, chat or logs).
- Upload the three extra files with each release (the script makes them).

## Left to the builder

Exact page wording and layout, timeout values, temp-folder cleanup on start, i18n for all page languages.

## Builder check answers (my calls, 2026-12-14)

- **Pack vs installer compatibility:** besides `format`, the installer checks the pack's shape against its own
  `apps` list before using it: every file the installer expects for each app (and `mstrobe-cars`, `mhdlive-v2`,
  `tools/<fileops>`) must be present. Missing or renamed files → pack refused with "These apps need a newer
  installer", current files kept. App folders the installer doesn't know are ignored. No owner bookkeeping.
- **Scope of this branch:** `app-downloads` holds the platform-neutral core (fetch, verify, store, pick, page line)
  plus the Windows wiring. The Android wiring ("no pack yet" state, phone data folder, no built-in payload) goes
  into the Android plan after merging this branch.
- **Test address:** the address is a package variable set at link time (`-X`); release builds use the fixed
  GitHub address, test builds may point at a pack served from this PC. Still nothing at run time can change it.
  First end-to-end test: a local test build against a locally served pack, then the next real release.
- **Licences:** `third-party/` (licences and the receiver's source zip) goes into `ID6-App-Files.zip` and is
  listed in the JSON like any other file. The APK also carries `third-party/`.
- **Versions:** tags compare as semver, pre-releases older than their release. An installer stamped with a
  pre-release tag (a beta build) has downloads turned off and uses its built-in apps only.
