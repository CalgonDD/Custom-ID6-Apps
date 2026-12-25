#!/bin/sh
set -eu
cd "$(dirname "$0")"
export QNX_HOST="${QNX_HOST:-/opt/qnx650/host/linux/x86}"
export QNX_TARGET="${QNX_TARGET:-/opt/qnx650/target/qnx6}"
export QNX_CONFIGURATION="${QNX_CONFIGURATION:-/etc/qnx}"
frameworks="${NBTEVO_FRAMEWORKS_DIR:-$PWD/frameworks}"
runtime="${NBTEVO_RUNTIME_DIR:-$PWD/runtime}"
for lib in libAppFramework.A.so libCoreFramework.A.so; do
    test -f "$frameworks/$lib" || { echo "Missing private framework: $frameworks/$lib" >&2; exit 1; }
done
export PATH="$QNX_HOST/usr/bin:$PATH"
mkdir -p out
for pair in libm.so:libm.so.2 libsocket.so:libsocket.so.3 libstdc++.so:libstdc++.so.6; do
    name=${pair%:*}
    versioned=${pair#*:}
    if test -f "$runtime/$versioned"; then ln -sf "$runtime/$versioned" "out/$name"; fi
done
ntoarm-gcc -dumpversion
ntoarm-gcc -dumpmachine
c() { qcc -V4.4.2,gcc_ntoarmv7le -Wc,-std=c99 -Wall -Wextra -Werror "$@"; }
cxx() { qcc -V4.4.2,gcc_ntoarmv7le_gpp -lang-c++ -Wc,-std=gnu++98 -Wall -Wextra -Werror "$@" out/build_id.o; }
c -O2 -fPIC -DBUILD_ID="\"${ID6_BUILD_ID:-dev}\"" -c src/build_id.c -o out/build_id.o   # in every app and program
# Every worker carries the HSFZ-then-MOST link (diag_link.c + most/*.c), same
# as a shared worker() helper - including MCodes, which never calls
# into it (its jobs write to the car, so they stay on plain HSFZ, like
# other write paths). Linking it everywhere, rather
# than only where it's used, keeps collector.c's one shared signal handler
# (stop(), which clears diag_link.c's diag_running too) valid in every
# binary instead of needing a per-app exception. dlopen and pthreads are in
# QNX libc; the DSI library itself is opened only at run time, so nothing
# private is linked.
worker() { c -Isrc -O2 "$@" out/build_id.o src/diag_link.c src/most/*.c -Lout -lm -lsocket; }
# Freeze rescue for MBoost, MHDLive and MCodes (MShift has its own switch below):
#   APPS_RESCUE=1|0  on / off (default on). Car test: FREEZE_AB_TEST_RESULTS_2026-11-18.md
apps_rescue=""
if test "${APPS_RESCUE:-1}" = 1; then apps_rescue="-DHMI_RESCUE"; fi
echo "MBoost/MHDLive/MCodes rescue: ${apps_rescue:-off}"
# FAST_DRAW=1|0: MBoost and MShift tick every 100 ms / 250 ms. Unset = the source's default (owner, 2026-11-20):
# 100 ms whenever the rescue is in (and MShift is in write mode 0), else 250 ms.
fast_draw=""
if test -n "${FAST_DRAW:-}"; then fast_draw="-DHMI_FAST_DRAW=$FAST_DRAW"; fi
echo "MBoost/MShift draw: ${fast_draw:-default (100 ms with the rescue)}"
c -Isrc -O2 -fPIC -c src/gauge_core.c -o out/core.o
cxx -Isrc -Isdk -O2 -fno-strict-aliasing -fno-exceptions -fPIC -shared $apps_rescue $fast_draw src/mboost.cpp out/core.o \
    "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMBoost.so -o out/libMBoost.so
worker src/collector.c src/boost_tone.c out/core.o -o out/mboost-collector-qnx
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mhdlive.cpp \
    "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMHDLive.so -o out/libMHDLive.so
# MShift freeze test builds (Diagnostics/Crash_analysis_work/FREEZE_MITIGATION_PROPOSAL_2026-11-18.md):
#   MSHIFT_WRITE_MODE=0|1|2  normal / no screen writes / slow writes   (default 0)
#   MSHIFT_LEAN_DRAW=1|0     lean first draw / old first draw           (default 1)
#   MSHIFT_RESCUE=1|0        tHMI_App priority rescue on / off          (default on: it fixes the freeze)
mshift_flags="-DMSHIFT_WRITE_MODE=${MSHIFT_WRITE_MODE:-0} -DMSHIFT_LEAN_DRAW=${MSHIFT_LEAN_DRAW:-1}"
if test "${MSHIFT_RESCUE:-1}" = 1; then mshift_flags="$mshift_flags -DHMI_RESCUE"; fi
echo "MShift build: $mshift_flags"
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $mshift_flags $fast_draw src/mshift.cpp out/core.o \
    "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMShift.so -o out/libMShift.so
worker -DMHDLIVE_ONLY src/collector.c src/gauge_core.c -o out/mhdlive-qnx
worker -DMSHIFT_ONLY src/collector.c out/core.o -o out/mshift-qnx
# MCodes' fault titles: native/private/ (owner's build) before native/data/ (public stand-in).
cxx -Isrc -Iprivate -Idata -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mcodes.cpp \
    "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMCodes.so -o out/libMCodes.so
worker -DDIAG_ONLY src/collector.c src/most_vehicle.c src/wheel_hold.c src/gauge_core.c -o out/mcodes-qnx
# MService (2026-12-08, approved design v2): the plugin draws full-screen only; mservice-qnx does all the slow work
# (the history file, its copies, the km over MOST, the ADD / ERASE requests to 0x63). sh_request.c is C: built once.
c -Isrc -O2 -fPIC -c src/sh_request.c -o out/sh_request.o
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mservice.cpp out/sh_request.o     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libMService.so -o out/libMService.so
worker src/mservice_worker.c out/sh_request.o out/core.o -o out/mservice-qnx
# BM3 and MGFlasher (2026-12-09, design docs/superpowers/specs/2026-12-09-bm3-mgflasher-design.md): full-screen only
# (dash-screen-qnx), every request made by the one-shot workers bm3-qnx (HSFZ, MOST for map/flap/sound) and
# mgflasher-qnx (HSFZ only).
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/bm3.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libBM3.so -o out/libBM3.so
worker src/bm3_worker.c src/bm3_proto.c out/core.o -o out/bm3-qnx
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mgflasher.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libMGFlasher.so -o out/libMGFlasher.so
worker src/mgf_worker.c src/mgf_proto.c out/core.o -o out/mgflasher-qnx
# MHybrid (2026-12-10, docs/superpowers/specs/2026-12-10-mhybrid-design.md): full-screen only; mhybrid-qnx reads (22 to 07,
# 01 to the DME) over HSFZ or MOST.
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mhybrid.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libMHybrid.so -o out/libMHybrid.so
worker src/mhybrid_worker.c src/hybrid_proto.c out/core.o -o out/mhybrid-qnx
# MDrive's Tyres view (MTyres until 2026-12-21): mtyres-qnx Gets the head unit's own 05.00.C01/C02/C09 on MOST (never a
# Notification Set).
worker src/mtyres_worker.c src/most_vehicle.c out/core.o -o out/mtyres-qnx
# MDrive (2026-12-15, docs/superpowers/specs/2026-12-15-mdrive-design.md): full-screen only; listens to the car-data
# feed, its only worker is its own copy of MBoost's collector (installed as its worker).
c -Isrc -O2 -fPIC -c src/mdrive_core.c -o out/mdrive_core.o
worker src/mdrive_health_worker.c out/core.o -o out/mdrive-health-qnx   # Engine Health reads (2026-12-19)
c -Isrc -O2 -fPIC -c src/launch_timer.c -o out/launch_timer.o
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mdrive.cpp out/mdrive_core.o out/core.o     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket     -Wl,--allow-shlib-undefined -Wl,-soname,libMDrive.so -o out/libMDrive.so
# MTyres (2026-12-25): MDrive's Tyres view and its Options as an app of their own; src/mtyres.cpp is src/mdrive.cpp with
# MTYRES_APP set. It ships its own copies of mtyres-qnx and the collector (tools/stage_payload.py).
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mtyres.cpp out/mdrive_core.o out/core.o     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket     -Wl,--allow-shlib-undefined -Wl,-soname,libMTyres.so -o out/libMTyres.so
# MxDrive (2026-12-15, docs/superpowers/specs/2026-12-15-mxdrive-design.md): full-screen only; mxdrive-qnx makes every
# request and every safety check.
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mxdrive.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libMxDrive.so -o out/libMxDrive.so
worker src/mxdrive_worker.c out/core.o -o out/mxdrive-qnx
# MDPF (2026-12-16, docs/superpowers/specs/2026-12-16-mdpf-design.md): full-screen only; mdpf-qnx makes every request and
# every safety check.
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mdpf.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libMDPF.so -o out/libMDPF.so
worker src/mdpf_worker.c out/core.o -o out/mdpf-qnx
# Save Diagnostics (2026-12-12, docs/superpowers/specs/2026-12-12-save-diagnostics-design.md): full-screen only; its
# worker is the shell script native/plugin/savediag-snapshot.sh (no program to build).
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/savediag.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libSaveDiag.so -o out/libSaveDiag.so
# MStrobe: same freeze rescue switch as
# MBoost/MHDLive/MCodes. mstrobe-qnx is a
# one-shot HSFZ-only writer with a bounded connect retry (see each worker's header).
# MTemps and MLaunch (built on the freeze rules).
# mlaunch-qnx is the MShift worker run with --speed-only.
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mtemps.cpp out/core.o     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket     -Wl,--allow-shlib-undefined -Wl,-soname,libMTemps.so -o out/libMTemps.so
worker src/warm_worker.c out/core.o -o out/mtemp-qnx
c -Isrc -O2 -fPIC -c src/launch_timer.c -o out/launch_timer.o
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/mlaunch.cpp out/launch_timer.o out/core.o     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket     -Wl,--allow-shlib-undefined -Wl,-soname,libMLaunch.so -o out/libMLaunch.so
worker -DMSHIFT_ONLY src/collector.c out/core.o -o out/mlaunch-qnx
# MStrobe gates (src/mstrobe_worker.c): MSTROBE_GATES=1 restores the Park/speed checks and Track mode
# (also put the Track mode OPTION entry back into plugin/MStrobe.xml). Default 0: no checks.
mstrobe_flags="-DMSTROBE_GATES=${MSTROBE_GATES:-0}"
echo "MStrobe build: $mstrobe_flags"
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue $mstrobe_flags src/mstrobe.cpp \
    "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMStrobe.so -o out/libMStrobe.so
worker $mstrobe_flags src/mstrobe_worker.c src/most_vehicle.c out/core.o -o out/mstrobe-qnx
# M Apps (2026-12-07): MShift, MBoost, MTemps, MLaunch and MStrobe in one plugin (src/mapps.cpp), each at its
# own id range, with the same switches as the separate apps. Its workers are the separate apps' own files
# (installed into Plugins/MApps/); its full-screen window is mapps-screen-qnx with its own packs (tools/make_mapps.py).
cxx -Isrc -Isdk -O2 -fno-strict-aliasing -fno-exceptions -fPIC -shared $apps_rescue $mshift_flags $mstrobe_flags src/mapps.cpp \
    out/launch_timer.o out/core.o "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout -lm -lsocket \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMApps.so -o out/libMApps.so
# The picture programs step aside for iDrive's memory button preview (src/memory_buttons.c, issue 49).
screen() { c -Isrc -O2 "$@" out/build_id.o src/memory_buttons.c src/most/dsi_client.c src/most/dsi_bind.c -lz; }   # -lz: compressed packs (2026-12-19)
# MShift full-screen (2026-11-26): draws the page over the whole panel; libscreen is opened at run time.
screen src/mshift_screen.c -lsocket -o out/mshift-screen-qnx
# MHDLive full-screen (2026-11-27): the nine MHD controls over the whole panel, same layer code as MShift.
screen src/mhd_screen.c -lsocket -o out/mhdlive-screen-qnx
# MTemps / MBoost / MLaunch full-screen (2026-11-27): one program for the three, each with its own pack.
screen src/dash_screen.c -lsocket -o out/dash-screen-qnx
# M Apps v2 (2026-12-07): one full-screen window for its five apps; packs read on a thread.
screen src/mapps_screen.c -lsocket -o out/mapps-screen-qnx
# Airplay: the iDrive app that runs the AirPlay receiver (a separate GPL-3 program: third-party/AirPlay-receiver-source.zip)
# and tells it when its picture may show; carplay_handover.h hands CarPlay its picture back after mirroring.
cxx -Isrc -Isdk -O2 -fno-exceptions -fPIC -shared $apps_rescue src/airplay_app.cpp     "$frameworks/libAppFramework.A.so" "$frameworks/libCoreFramework.A.so" -Lout     -Wl,--allow-shlib-undefined -Wl,-soname,libAirplay.so -o out/libAirplay.so
c -O2 -static fileops.c -o out/appinstaller-fileops
