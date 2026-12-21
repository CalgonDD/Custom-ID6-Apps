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
- `author.pub` — the Ed25519 public key this build is signed with: the
  NBTApps *test* package key (fingerprint `8930 3d77 2cec c26d`). The
  archive in `dist/` is signed with its public-private half
  (`headunit/tests/keys/test-package.key` in the nbtapps repo), so the
  debug app's asset catalogue accepts it as is. For a real catalogue
  submission you sign with your own keypair instead.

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

## Local install for testing: what NBTApps actually supports

The short version: **there is no "install this local .nbtpkg" button in
the app, and the car agent trusts exactly one key — it cannot be
pointed at a local file.** But the project ships first-class test
benches that cover both ends, and this POC is signed to fit them:

- **Phone side (debug build only).** `android/app/src/debug/` has
  `AssetCatalogueSource`: instead of fetching
  `https://catalogue.nbtapps.com/v1/`, it serves a sample catalogue from
  the app's assets (`assets/catalogue/official/`: `v1/index.json` +
  `v1/details/*.json` + the `.nbtpkg` archives beside them), signed
  with the *test* keys whose private halves are public
  (`tests/keys/test-index.key`, `test-package.key` in the agent repo).
  The debug build also gets a plain-TCP link (`DebugTcpLinkConnector`,
  the agent's `--debug-tcp`) so the phone talks to a *host* build of
  `nbtagent` — i.e. you can install into a folder that stands in for
  the head unit without any car at all. The release build has neither.
- **Agent side (car, real agent).** `embedded_keys.hpp` fixes exactly
  one trusted package key: the official catalogue's
  (`d041 6126 bb84 2c92`). No flag, no config file, no second key.
  `nbtpkg.py verify --key your.pub` is a host-side check only; the
  agent on the car knows nothing about `your.pub` until the catalogue
  (or a rebuild) says otherwise. The test-bench escape hatches are
  compile-time only: `nbtagent --test-key` exists in host builds with
  `NBT_TEST_KEYS`, and the head-unit build refuses both test keys and
  the debug TCP port by design.

So "local package" testing means one of these, in increasing order of
realism:

1. **Host bench (no car):** `make agent-host` + `tools/bench.py`
   runs `nbtagent` on a folder that stands in for the head unit; the
   `NBT_TEST_KEYS` build accepts `--test-key`, so this POC's archive —
   signed with `test-package.key` — installs through `nbtctl` exactly
   like a real one: same engine, same HMI-id scan, same rollback, into
   the stand-in's `${var_plugins}` folder. This can be exercised on a
   laptop today (it needs a Docker container for the host build).
2. **Debug phone app:** build the app's debug variant, add this
   POC's `catalogue/` files to a copy of `assets/catalogue/official/`
   (see below), install the debug APK, and connect over `--debug-tcp`
   to a host `nbtagent`. The catalogue UI, the download-then-install
   split, and the whole job protocol run for real; only the "head
   unit" is a folder.
3. **Real car, no catalogue PR:** not supported. The options are
   (a) open the first `nbtapps-packages` PR so the POC is installable
   from the official catalogue, or (b) rebuild the agent with your key
   embedded (`embedded_keys.hpp` + `build.sh agent`) — which is what a
   maintainer would ask before it ever ran on a car.

## What this POC does differently because of that

`dist/com.github.calgond.mtools-0.1.0-poc.nbtpkg` is signed with the
public test key (`tests/keys/test-package.key`), not the throwaway key
the folder's `author.pub` still points at — that archive is the one
the host bench and the debug app accept. Verified:

```
signature  ok, key 8930 3d77 2cec c26d
index signature ok (against tests/keys/test-index.pub)
index package entry sha == archive sha256
```

### The `catalogue/` fixture

The three files under `catalogue/` are exactly what the debug app's
asset catalogue needs, laid out as it reads them from
`assets/catalogue/official/`:

- `index.json` + `index.json.sig` — a one-entry index (our package),
  signed with `test-index.key`. The app checks the signature with
  `AssetCatalogueSource.TEST_INDEX_KEY` before reading a byte.
- `details/com.github.calgond.mtools.json` — the details file the
  index's `details` path names.
- the archive itself (in `dist/`) — the app's `AssetCatalogueSource`
  maps an entry's `url` to the file name after the last `/`, so the
  entry's `url` names `com.github.calgond.mtools-0.1.0-poc.nbtpkg` and
  that file must sit at `assets/catalogue/official/packages/`.

To use it: build the app's debug variant, copy `catalogue/index.json`,
`catalogue/index.json.sig`, `catalogue/details/com.github.calgond.mtools.json`
into `assets/catalogue/official/v1/`, copy the archive into
`assets/catalogue/official/packages/`, rebuild. MTools then appears in
the catalogue and installs through the whole phone→agent→folder path.

## Still owed before a real catalogue submission

1. Sign with a keypair you keep (`nbtpkg.py keygen you`).
2. Publish the archive as a GitHub release asset
   (`<id>-<version>.nbtpkg`), never change it afterwards.
3. Open the first PR to `nbtapps-packages` with `author.pub`,
   `listing.json`, `versions/<version>.json` (the SHA-256 `verify`
   prints), and the archive's https URL. A maintainer then signs the
   manifest with the official key; the app checks *that* signature,
   not the author's.
