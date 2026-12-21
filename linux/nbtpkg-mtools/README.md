# MTools as an NBTApps package (proof of concept)

This folder proves that one of the Custom ID6 Apps can be packaged as an
`nbtapps-packages` community package (`.nbtpkg`) and installed through the
NBTApps phone app instead of the Windows/Android installer or
`linux/id6-install.sh`.

It is a proof of concept, not yet a catalogue submission.

## Why MTools

MTools is the simplest of the fourteen apps to package: it is a single
app folder with no MApps-vs-five or BM3-vs-MGFlasher conflict, and it
only *adds* files to the writable plugin folder — it does not replace
any of the head unit's own files. So this package needs no `replaces`
declarations and no system-partition writes. It exercises the plain
`${var_plugins}` install path and an HMI restart.

## What is here

- `mtools-pkg/` — the package source: the twelve MTools payload files
  (from the release `payload/MTools/` tree), plus `manifest.json`
  (the package manifest; `nbtpkg.py build` fills in `contents`).
- `author.pub` — the Ed25519 public key this build is signed with.
- `dist/com.github.calgond.mtools-0.1.0-poc.nbtpkg` — the built, signed
  archive, verified against `author.pub`.

## Rebuild / verify

The tool must sit beside its spec (the nbtapps checkout's
`headunit/tools/nbtpkg.py` reads `../spec/manifest.schema.json`):

```sh
python3 .../headunit/tools/nbtpkg.py build mtools-pkg --key <your.key> -o dist
python3 .../headunit/tools/nbtpkg.py verify \
    dist/com.github.calgond.mtools-0.1.0-poc.nbtpkg --key author.pub
```

The private key used for this build is not committed (it stays off any
repo). The archive was signed with a throwaway key; its public half is
`author.pub`, fingerprint `3d27 5222 4c07 a12b`.

## Manifest shape (the part that matters for review)

- `id`: `com.github.calgond.mtools`
- `requires.agent >= 1.6.0` — `${var_plugins}` is only known from
  agent 1.6.0, so older agents refuse it as `agent-too-old` rather
  than a bad manifest.
- `install.reboot: hmi-restart` — iDrive must restart for the plugin
  to load (the NBTApps car agent does this with
  `/opt/core/bin/OnOffDSICommander appreset`).
- Files land in `${var_plugins}/MTools/`, i.e.
  `/var/opt/hmi/data/ID5/Plugins/MTools/` — exactly where the Custom
  ID6 Apps installer puts them. Worker binaries are `0755`, data files
  `0644`.
- `logs` names `${tmp}/mtools-theme.log` so NBTApps can fetch it when a
  user asks.
- The connector id (247) and focus ids are not re-declared here: the
  NBTApps agent reads them from `MTools.manifest` / `MTools.xml`
  (`headunit/agent/hmi_ids.cpp`) and checks them against the catalogue's
  `hmi-ids.json` registry at install time.

## What is NOT in this proof of concept (and why)

- **No `conflicts`.** MTools does not conflict with anything, so none
  needed. MApps / the five / BM3 / MGFlasher packages would each need
  a `conflicts` array so the catalogue never holds both sides live.
- **No settings.** MTools keeps its settings in its own `Mxxx-*` files
  (the ones the installer already shares between the app and MApps).
  Exposing them as NBTApps `settings` options is optional and would
  duplicate the app's own OPTION page, so it is left out here.
- **No hooks.** The package is pure file placement plus an HMI restart;
  no `preInstall`/`postInstall` scripts, which keeps the review surface
  minimal.
- **Not on a car yet.** This verifies the archive format, signature and
  manifest pass `nbtpkg.py verify`; it has not been installed through
  a real NBTApps agent on a head unit. That is the next step and the
  one that proves the `${var_plugins}` + hmi-restart path works for
  these QNX plugins on this firmware.

## To become a real catalogue package

1. Sign with a keypair you keep (`nbtpkg.py keygen`).
2. Publish the archive as a GitHub release asset
   (`<id>-<version>.nbtpkg` + an `nbtpkg-record.json`), so the
   catalogue's hourly bot can propose later versions from your releases.
3. Open the first PR to `nbtapps-packages` with `listing.json`,
   `author.pub`, the version record, and the archive's https URL.
