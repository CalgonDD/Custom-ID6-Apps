# Build and validate

Run commands from `source/`. Native changes require a licensed QNX SDP 6.5 toolchain targeting ARM GCC 4.4.2, plus the private matching BMW frameworks. The desktop interface is Windows x64 with WebView2; the release builder produces a Windows EXE and ZIP.

## Host tests

The C workers require a POSIX host C compiler and Python; the plugin state tests also require a C++ compiler. Go installer shell tests require the same POSIX environment. On the build PC this is MSYS2's POSIX toolchain: put `/c/tools/msys64/usr/bin` first on PATH (QNX's make and cc must not come first), then run `make test PYTHON=python` in `native/` and `go test ./...` in `source/` (the full native run takes about 40 minutes). The older notes below describe a Cygwin setup; on Windows, use Cygwin GCC/G++/Make/Python for native tests; use a MinGW Windows compiler for Go's race detector and set `HOST_CC` to Cygwin GCC for the POSIX file-operations test helper. Keep Cygwin's bin directory on PATH so the tests can use `sh` and `cygpath`.

On Windows, `python tools/test_windows.py --posix-bin "C:/path/to/cygwin/bin"` runs the suites below with explicit compiler selection. Install Cygwin `gcc-g++` alongside GCC. An optional `--cxx-prefix "C:/path/to/matching/cc1plus-directory"` (or `ID6_CXX_PREFIX`) lets the existing GCC driver use an isolated matching C++ frontend without modifying the Cygwin installation; the directory must contain `cc1plus.exe`. The MinGW executable is named `x86_64-w64-mingw32-gcc.exe`, not `gcc.exe`; the latter is Cygwin's POSIX compiler. The runner launches continuous-worker tests through Cygwin Bash and Cygwin Python so their parent-process guard sees a valid Cygwin parent. Launching those tests with native Windows Python can make the shift worker exit as an orphan. No production orphan guard is disabled.

The transport simulator uses the runner's native Windows Python, with Cygwin's DLL directory on its subprocess PATH. Its deliberate 30 ms reply delay overshot to roughly 41 ms under Cygwin Python in repeated measurements, violating the test's assumed pacing. The collector executable and its 215 ms timing threshold are unchanged. Other worker tests retain Cygwin Python. The Makefile exposes `TRANSPORT_PYTHON` for this choice; plain `make test` otherwise defaults to `PYTHON`. Host wall-clock results do not establish QNX head-unit timing.

```sh
go test -race ./...
go vet ./...
make -C native test
python3 -m unittest discover -s tools -p 'test_*.py'
node tools/test_trust_flow.js
node tools/test_android_shim.js
node --check web/app.js
```

The worker tests use loopback simulators. They do not exercise BMW PluginApp, MOST/RHMI rendering, real ECU timing or physical actuators. Native tests use isolated `native/build/state` ownership files; production QNX builds retain the fixed ID5 data paths.

## HMI regression checks and diagnostic trace (2026-11-16)

The native test target includes `test-hmi`: four executables compile the actual
plugin .cpp classes against `tests/stubs/bmw_list.h`, using a deterministic
clock and dispatcher. They exercise registered handlers and timers for early
clicks, focus loss/return, hiding/finalization, and per-tick budgets. MBoost and
MShift also exercise overlapping main/settings visibility. Worker launches,
preference-file access and the trace sender are stubbed. The QNX build retains
its real SDK include path; the host double is never staged. This is not a
simulation of BMW's scheduler, IPC, ABI or rendering. Host-only GCC diagnostic
exceptions cover legacy anonymous-enum linkage, intentional text truncation
and disjoint member arrays; QNX warning flags are unchanged.

The target also runs the shared deadline policy sweep, gateway fallback policy
(including repeated failed rediscovery), and two trace-sink simulator tests.
Python tool discovery includes the offline trace analyzer tests. The Go suite
executes the trace pull script against both current and rotated fixture files.

All four QNX workers accept a local-only `--hmi-trace` service mode. Plugin
initialization starts it; exclusive loopback UDP bind on port 42864 permits only
one writer. This mode never opens the diagnostic gateway. On QNX it starts
in its own session; ordinary diagnostic launches retain their existing
inheritance. The writer is designed to survive
HMI death to preserve evidence and exits after all four installed worker paths
are absent (checked at least every five seconds while idle). It deliberately
has no parent-death guard. Existing diagnostic modes keep their previous
lifecycle guards and deadlines. Installing a replacement binary does not
replace an already running trace sink; after future sink protocol changes a
controlled manual restart/relaunch strategy must be considered.

Callbacks send best-effort nonblocking datagrams instead of writing trace
files. Records include wall-clock epoch seconds, monotonic milliseconds,
PID/TID, app, sequence, sender-reported failures, instance, and call IDs.
Model calls, event handlers, ticks and diagnostic launches have entry/return
records. Startup still uses synchronous process-manager IPC; nonblocking
socket mode is not a hard real-time latency proof. The first startup packets
can precede the sink binding and be lost; no automatic restart is attempted
from a user callback if the sink dies. Missing trace data is not a clean bill
of health. Each module assumes the existing serialized-callback/single-app
instance framework contract.

The sink keeps `HMI-apps-trace.txt` and `HMI-apps-trace.previous.txt`, up to
256 KiB each. Diagnostics capture both. Sequence discontinuities and unmatched
entries require core/watchdog correlation; UDP acceptance does not guarantee
persistence. To inspect a captured report **offline**, from `source/`:

```sh
python tools/analyze_hmi_trace.py /path/to/report.txt
# Or give the rotated file first, followed by the current file:
python tools/analyze_hmi_trace.py /path/to/HMI-apps-trace.previous.txt /path/to/HMI-apps-trace.txt
```

Never use a post-restart thread snapshot to infer the crashed process's state.
Record the installed/loaded payload hashes and compare matching runtime
libraries before trusting a backtrace. The root project `UPDATE.md` describes
the current changes and target checks still required.

## ARM payload

1. Put the authorized reference framework pair in private `native/frameworks`: `libAppFramework.A.so` and `libCoreFramework.A.so`. Do not redistribute them. Set `NBTEVO_FRAMEWORKS_DIR` to use another private location.
2. Set `QNX_HOST`, `QNX_TARGET` and `QNX_CONFIGURATION` if the default SDP installation differs. The Python builder supports Windows and Linux SDP host tools and passes linker arguments directly, including the comma-containing QNX options.

   The Win32 QNX linker also rejects absolute framework arguments containing spaces. The builder copies the private framework pair into ignored `native/out/link-inputs` and passes relative names. It therefore supports project folders and framework overrides with spaces in their paths without relocating the project. These private copies are not staged or embedded in the installer.
3. If required, set `NBTEVO_RUNTIME_DIR` to the captured reference runtime directory containing `libm.so.2`, `libsocket.so.3` and `libstdc++.so.6`. These are private link inputs, not installer payload files.
4. After layout/artwork changes regenerate resources with Python/Pillow. Preserve the `native/art` images and bundled fonts.

```sh
python3 native/tools/make_bars.py
python3 native/tools/make_drive_apps.py
# copy native/ (without build, out, build_host_mtools_accent) to a folder with no spaces in its path, run "sh build.sh" there with
# QNX_HOST, QNX_TARGET, QNX_CONFIGURATION set and C:/QNX650/host/win32/x86/usr/bin first on PATH, then copy its
# out/* back into native/out
python3 tools/stage_payload.py
python3 native/tools/make_nom_current.py   # every app without M branding (plugin/looks/<App>/Current-noM)
python3 tools/stage_payload.py             # again: copies plugin/looks to payload/looks
python3 tools/stage_payload.py --check
```

## Looks and the M branding switch

The installer offers a look per app ("Current" first) and an M branding switch (install.go `appLooks`, `payloadPath`,
`noMBrandingXML`). A look is a folder `native/plugin/looks/<App>/<Look>/` with the files it swaps in; `<Look>-noM/`
is the same without M branding. `Current-noM/` is made by `native/tools/make_nom_current.py` from the staged payload
(not kept in git). With M branding off the installer also drops the M from our app names in iDrive (MBoost -> Boost).

Looks from a design (the design-to-screen tool):

```sh
# 1. draw the app with the design kit in a browser (needs the internet for the design font)
python3 native/tools/design/serve.py <design>/source <export folder>
#    open http://127.0.0.1:8790/tool/export.html?app=MTemps and again with &nom=1 (the version without M)
# 2. check against the car's limits and write the screen pack
python3 native/tools/make_design_pack.py <export folder> MTemps Clean
python3 native/tools/make_design_pack.py <export folder> MTemps Clean --nom
# 3. see it as the car draws it (the PC build of the screen program, build/dash-screen.exe)
python3 native/tools/design/render_pack.py native/plugin/looks/MTemps/Clean/MTemps_screen.pak MTemps out.png '{"texts": {"53": "Ready"}}'
```

Each app language is a download of its own, built when `payload/` is final:

```sh
python3 native/tools/make_lang_patches.py de            # word pictures of the apps' own pages (in a scratch copy of source/)
python3 native/tools/make_lang_themes.py <design> <out folder> de,ru MBoost,MTemps,MLaunch,MShift Clean,Tactical,Neon 14
python3 native/tools/make_lang_pack.py v2.2.0 dist de   # letters, texts and both kinds of pictures: ID6-Lang-de.zip/.json
```

The second one redraws the words in the looks of the gauge apps with the design kit (`tools/design/lang.js`, words in
`native/i18n/<code>.json`, shorter ones for tight places in `tools/design/short_words.json`), 14 browsers at once: about
15 minutes for every look and language. It says which words have no translation, lists in `<out folder>/report.jsonl` those
that do not fit, and refuses a look whose design no longer draws what its screen file holds. Every download holds only what a
word changes in a picture (`lang_pictures.go`); the last step refuses a look that was not redrawn.

What an app shows on the car is in `native/tools/design/apps/<App>.js`: which model ids the app sends and how each
picture is drawn with the design's own parts. A new design for an app that has such a file only needs a new design
folder; a new app needs its file. `web/looks/<App>-<Look>[-noM].jpg` is the picture the installer shows for a look.

The menu apps (MCodes, MTools, MService, MHybrid, MStrobe, SaveDiag) are drawn by their own page makers in each look's
colours, font and buttons; their looks are not kept in git (needs the internet once, for the fonts):
The main pages of MTools, MHybrid and SaveDiag have a layout of their own in each look (`tools/design/looks/redesign.js`):
export those three first, as in step 1 above, with `native/build/redesign` as the export folder and `&look=<Look>`
(the plain export only; menu_look.py makes the version without the M).

```sh
cd native
python3 tools/menu_look.py Neon MCodes    # each look, each app: the screen, and a patch with the title without the M
python3 tools/menu_look.py Neon cars      # each look: MStrobe's other car pictures, as patches
python3 tools/menu_look.py Neon stills    # each look and Clean, last: iDrive's own pages behind the screen, every app
```

`look_pictures.go` puts the patches and the page pictures into the look's files while installing.

`native/build.sh` builds every app's library and worker (with the freeze rescue), the static file-operations helper and, through `native/mtools/build_mtools.sh`, MTools' tools, with `-Wall -Wextra -Werror`. The AirPlay receiver is built separately (below). Release builds also need `ID6_RELEASE_TAG` and `ID6_PACK_KEY` (see Windows release). `ID6_BUILD_ID` puts the release's build number in every app, program and installer (unset: `dev`). Staging checks ELF architecture/type, manifests, initial and runtime-selected image IDs, archives and byte equality with the current native outputs. It will reject stale staged binaries or resources.

## Airplay receiver

`build.sh` builds the Airplay app (`libAirplay.so`) with the other apps. Its worker, `airplay-receiver-qnx`, is a
separate GPL-3 program: its complete source is `third-party/AirPlay-receiver-source.zip` (our receiver code, the
UxPlay 1.73.7 `lib/` it uses, patches, and `car_receiver/build_qnx.sh`, which builds it with OpenSSL 1.1.1w and
libplist 2.8.1 for QNX 6.5 ARMv7; the README in the zip lists the exact source downloads). Put the built program in
`native/out/` before `tools/stage_payload.py`.

## ABI and new firmware

The existing firmware hash gate is unchanged. Compare private candidate/reference frameworks with `native/tools/audit_framework_abi.py` for each of MBoost, MShift, MHDLive, MCodes and MStrobe. The tool requires pyelftools and Capstone and reports imported-symbol coverage, selected function prefixes, imported data symbols and vtables.

```sh
python3 native/tools/audit_framework_abi.py --reference-dir /private/reference --installed-dir /private/candidate --plugin native/out/libMCodes.so --report /private/mcodes-abi.json
```

Static similarity does not establish runtime compatibility. Do authorized captures and a parked load/lifecycle check. Keep ECU signal definitions separate and leave unverified values blank.

## The two signing keys: back them up

Two files cannot be replaced. Keep copies of both in two places away from the build PC (for example two USB sticks
kept apart), and check once a year that the copies still open.

- **The app-files key** (the file named in `ID6_PACK_KEY`). Every installer accepts app files, language packs and its
  own updates only when they are signed with it. If it is lost, no installer already out there can ever be updated
  again; everyone would have to download a new one by hand.
- **The Android signing key** (the keystore the phone build signs with). If it is lost, a new phone app cannot install
  over the old one; every phone user would have to remove the app first.

Neither file belongs in git (the root `.gitignore` refuses them), in a diagnostics zip or in a chat.

## macOS release

The macOS installer is a universal `x86_64`/`arm64` app that embeds the release payload. Build
`payload.zip` first on the authorized build host, then copy it to `source/payload.zip` or pass
`--payload-archive /path/to/payload.zip`:

```sh
cd source
python3 tools/stage_payload.py
python3 tools/stage_payload.py --check
./build-macos.sh
```

The builder validates MDrive, MxDrive, MDPF, MTyres, M Apps, MHDLive's alternate look, MStrobe
car variants, and the full staged payload before packaging. The Mac build does not need the QNX
SDK or private BMW frameworks. `payload.zip` and individual payload directories are build products
and must not be committed.

The resulting `dist/ID6-App-Installer-macOS.dmg` is universal. The app binds its loopback server
to `127.0.0.1`, requires a per-launch key for API requests, and validates the page Host and Origin.
Allow macOS Local Network access when prompted.

## Windows release

With the ARM outputs staged and checked, run:

```sh
python3 tools/build_release.py
```

`--offline zh-Hans "Chinese Simplified" PACKS` only builds `ID6 App Installer Chinese Simplified Offline.exe`: the same installer with that language's signed download (`ID6-Lang-zh-Hans.zip`, `.json` and `.json.sig` from the folder PACKS) inside, for people who cannot reach GitHub.

An optional argument selects the output directory. `build-release.sh` delegates to the same builder. It creates `ID6 App Installer.exe`, `ID6-App-Installer-Windows-x64.zip` and `SHA256SUMS.json` under `dist/`. The manifest includes each embedded payload file and both desktop deliverables. With `ID6_RELEASE_TAG` and `ID6_PACK_KEY` set it also writes `ID6-Installer-Windows.json` and `ID6-Installer-Windows.json.sig` (the exe's version, size and SHA-256, signed with the app files' key): upload both with every release, together with `ID6 App Installer.exe` exactly as built in that run (GitHub shows it as `ID6.App.Installer.exe`). Installers from this version on read them to offer "Update installer" (`selfupdate.go`); an exe rebuilt or changed after signing is refused by every installer as damaged. A normal Go build works on Windows only after `python3 tools/stage_payload.py` has run: the installer embeds `payload.zip`, which that step writes and git does not keep, so `go build` fails on a fresh clone. Use the release builder for a checked package. The obsolete universal macOS build is no longer advertised.

Use [the installer guide](../README.md#connect-and-install). The live folders are `/var/opt/hmi/data/ID5/Plugins/MBoost`, `MShift`, `MHDLive`, `MCodes` and `MStrobe`. Recovery must use the reported transaction folder and only the affected apps. Do not confuse a successful local build with an installation or an on-car test.
