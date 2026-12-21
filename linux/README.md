# Linux installer for the Custom ID6 Apps

`id6-install.sh` puts the Custom ID6 Apps onto the head unit from a Linux
laptop, over an ENET cable (or a Wi-Fi ENET adapter), using plain SSH and
the release payload zip. It does the same job as the Windows installer,
with the same on-car layout, the same byte-for-byte verification, the same
MApps rules and the same iDrive restart.

Written against the installer's own source (`source/install.go`,
`source/restart_idrive.go`) and the v2.0.1 release payload.

## How it works

The official installer is a GUI around four remote operations; this script
performs the same four:

1. **Find car.** A 3 s TCP check of the ENET diagnostic gateway
   (`169.254.199.119:6801`). The car must be on the 169.254/16 network
   through the ENET cable, with the ignition on and iDrive started. The
   official installer does the same "Find car" broadcast on this port.
2. **SSH in.** The head unit's temporary root SSH (enabled by the
   Bavarian unlock tool, e.g. ssh.bavarian-aa.uk, or by the Android
   installer APK) is reached as `root@169.254.199.119`. QNX only speaks
   old SSH algorithms, so the script passes
   `HostKeyAlgorithms +ssh-rsa` / `PubkeyAcceptedAlgorithms +ssh-rsa`
   explicitly (OpenSSH ≥ 9 disabled some by default).
3. **Publish.** For each selected app, the payload files
   (`App.xml`, `App.manifest`, the image/text zips, `libApp.so`, the
   worker binary and its extras) are streamed into a transaction
   directory `AppInstaller-Backup-<hex>/new-<App>` under
   `/var/opt/hmi/data/ID5/`, and every file is read back and compared
   (SHA-1, matching the installer's read-verification step). Then one
   remote script takes the installer's lock, moves any old
   `Plugins/<App>` to `old-<App>` (kept as a backup, exactly like the
   official installer) and moves the staged folder into
   `Plugins/<App>`, verifies the manifest and worker are in place, and
   releases the lock.
4. **Restart iDrive.** With `--restart`, over SSH, using the stock,
   owner-tested command `/opt/car/bin/OnOffDSICommander appreset` with
   the MTools library environment (`LD_LIBRARY_PATH=...:/lib/graphics/omap5430`,
   `GRAPHICS_ROOT=/lib/graphics/omap5430`). Without it, hold the iDrive
   knob for ~30 s (parked).

The MApps vs. the-five rule is enforced before anything is touched:
`MApps` and any of `MShift, MBoost, MTemps, MLaunch, MStrobe` may not be
selected in one run (exit 2). Settings live in the shared `Mxxx-*`
files, so a later swap from one set to the other keeps them — the same
behaviour the official installer documents ("Install M Apps or those
five, not both").

## Prerequisites

- Linux with `bash`, `curl`, `python3`, `ssh`. `sshpass` is optional but
  avoids a password prompt per command (`sudo apt install sshpass`).
- A BMW **ENET** cable (OBD-II to RJ45 — the same cable E-Sys or
  BimmerCode use), or a Wi-Fi ENET adapter.
- Ignition on, iDrive started, car parked.
- **SSH enabled on the head unit for this session**: the
  [Bavarian SSH web tool](https://ssh.bavarian-aa.uk) (any browser, over
  the ENET network) or the `ID6-App-Installer-Android.apk` from the
  [Releases](https://github.com/CalgonDD/Custom-ID6-Apps/releases) page
  on a phone. It prints the root SSH password. SSH stays on until iDrive
  restarts.
- The release payload: `ID6-App-Files.zip` from the
  [Releases](https://github.com/CalgonDD/Custom-ID6-Apps/releases) page
  (the same `payload/` tree the Windows installer bundles).

## Usage

```bash
# 1. download the payload for the release you want
curl -LO https://github.com/CalgonDD/Custom-ID6-Apps/releases/download/v2.0.1/ID6-App-Files.zip

# 2. enable SSH on the car (Bavarian tool / Android APK), then:
./id6-install.sh --apps MShift,MBoost,MTemps,MLaunch,MStrobe \
    --payload ID6-App-Files.zip \
    --restart
```

| Flag | Meaning |
| --- | --- |
| `--apps LIST` | Comma-separated app names, e.g. `MApps`, `MBoost`, `MHDLive`, `MCodes`, `MService`, `MStrobe`, `MTemps`, `MLaunch`, `MTools`, `Airplay`, `BM3`, `MGFlasher`, `MHybrid`, `SaveDiagnostics`. `MApps` and its five constituent apps are mutually exclusive — the script refuses a mixed selection. |
| `--payload FILE` | The release `ID6-App-Files.zip`. |
| `--head IP` | Head unit SSH address. Default `169.254.199.119` (main processor). `169.254.199.99` is the J5 co-processor and has no plugins. |
| `--rootpw PASS` | Root SSH password from the unlock tool. Defaults to the community password printed by the Bavarian tool; pass it explicitly if yours differs. |
| `--restart` | Restart iDrive over SSH after publishing. Otherwise hold the iDrive knob ~30 s. |
| `--no-verify` | Skip the SHA-1 read-back (default is to verify every file). |

Example session (ENET not connected in this box, so it stops at SSH):

```
== ENET check: gateway 169.254.199.119:6801
   gateway reachable.
== extracting payload
Using default root password (override with --rootpw).
== SSH preflight
NBTevo_V20153I
---
MApps  MBoost  ...
== uploading payload dirs: MShift MBoost
   up MBoost/MBoost.manifest
   up MBoost/MBoost.xml
   ...
== publishing
published MBoost
published MShift
== verify
OK MBoost
OK MShift
== restarting iDrive
restart-rc=0
```

## What the script does not do (differences from the Windows installer)

- **No display-resolution check / XML scaling for wide screens** (G12 7
  Series, F13 M6, 1440x540). The official installer detects the screen
  and rescales the app XML; this script publishes the 1280x480 payload
  as-is. On a wide screen, use the Android installer or open an issue.
- **No MStrobe car-picture selection** (the Windows installer offers a
  dropdown). The v2.0.1 payload ships the M240i by default.
- **No uninstall / pull-diagnostics / crash-dump retrieval** — those
  remain in the Windows and Android installers.

What the script **does** check, matching the official installer:

- **Firmware gate:** reads the car's firmware
  (`/opt/sys/etc/nbt_version.txt`) and refuses to install on a version
  not listed in `source/installer-profiles.json` — the same rule the
  official installer enforces. If the profiles JSON can't be
  downloaded, the script aborts unless `--force` is passed.
- **Signed file-list check:** every payload file is verified against the
  release's `SHA256SUMS.json` before anything is uploaded, protecting
  against a damaged or tampered download.
- **Displacement rules:** installing MApps moves the five separate apps
  aside (and vice versa), and installing BM3 moves MGFlasher aside
  (and vice versa) — both kept as backups, never deleted.
- **Executable bit:** the QNX worker binaries are `chmod 755` on the
  head unit after upload; without it the app page would open but stay
  empty or hang.
- **Install lock:** created as a directory (like the official
  installer); after publishing it is removed with `rm -rf` — the lock
  is an empty marker directory, so this can't touch any real data. A
  lock left behind would make the official installer refuse to run
  until cleared by hand, so the trap also warns if removal fails.

## Safety

Same as the official installer: use these apps only when parked and
legal to do so. MStrobe's light patterns have no Park or speed check —
off-road use only. If the head unit goes black and restarts, pull
diagnostics with the Windows or Android installer (tick every box), zip
the saved folder and attach it to an issue on this repository.

## Tested

- Syntax: `bash -n`, and the MApps-vs-five exclusion tested against all
  combinations (mixed → exit 2, `MApps` alone → passes, the five alone →
  passes, `MApps` + non-constituent apps like `MTools` → passes).
- Payload handling: run against the real v2.0.1 `ID6-App-Files.zip`
  (extraction, per-file upload path verified).
- **Car test (v2.0.1, one app):** installed a single app successfully
  over an ENET cable from a Linux laptop. Four QNX quirks found during
  that test are now handled in the script:
  - QNX's `/bin/sh` has no `head`/`sha1sum` — line limiting uses
    `sed -n 'Np'` and the read-back check uses POSIX `cksum`.
  - The install lock is an empty marker directory, removed with
    `rm -rf` (and the exit trap warns if it can't be cleared).
  - Worker binaries get `chmod 755` on the head unit after upload.
