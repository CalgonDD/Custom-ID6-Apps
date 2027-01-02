package main

import (
	"bytes"
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"encoding/xml"
	"errors"
	"fmt"
	"io/fs"
	"net"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"time"

	"golang.org/x/crypto/ssh"
)

var bundled fs.FS = embeddedPayload

const (
	root        = "/var/opt/hmi/data/ID5"
	installLock = root + "/AppInstaller-install-lock"
	// backupPrefix names each run's backup/staging folder (plus 16 hex digits).
	backupPrefix = "AppInstaller-Backup-"
	fileOpsName  = "appinstaller-fileops"
	// airplayReceiverDir: where the Airplay app's receiver keeps its log (outside Plugins, so iDrive never loads it).
	airplayReceiverDir = root + "/AirPlayReceiver"
)

// writableCheck mirrors the check inspect() uses to decide whether the live
// Plugins folder can actually be published to. It does NOT require Plugins
// to already exist: on a car that has never had any HMI plugin installed,
// it simply isn't there yet, and install() creates it on demand - only
// root (ID5) itself needs to be writable so that creation can happen.
const writableCheck = "test -w " + root + " && { test ! -e " + root + "/Plugins || { test -d " + root + "/Plugins && test -w " + root + "/Plugins; }; }"

// remountCandidates are tried from most to least specific: NBT Evo units
// commonly mount /var (or a sub-path of it) read-only by default, and the
// exact mount point varies by firmware/variant, so this just tries each
// plausible one rather than requiring the car's own `mount` output format
// to be parsed.
var remountCandidates = []string{root, "/var/opt/hmi/data", "/var/opt/hmi", "/var/opt", "/var"}

// remountWritable tries to remount whichever filesystem backs the Plugins
// folder as read-write. It is only ever run when the user explicitly asks
// for it (a tick box), never automatically during inspect/install, since
// flipping a read-only safety mount on a real vehicle is a deliberate
// choice, not something to do silently.
//
// If every candidate fails, the returned error carries real diagnostics
// pulled from the car (the mount table and each directory's permissions)
// instead of just "it didn't work" - the exact mount point and remount
// syntax vary enough across NBT Evo firmware/variants that guessing twice
// isn't worth another round trip.
func remountWritable(r remoteRunner) (string, error) {
	isWritable := func() bool {
		_, err := r.run(writableCheck, nil, 128)
		return err == nil
	}
	if isWritable() {
		return "", nil
	}
	var attempts []string
	for _, mountpoint := range remountCandidates {
		if _, err := r.run("mount -uw "+mountpoint, nil, 2048); err != nil {
			attempts = append(attempts, mountpoint+": "+err.Error())
			continue
		}
		if isWritable() {
			return mountpoint, nil
		}
		attempts = append(attempts, mountpoint+": remounted but still not writable")
	}
	diagnostics, diagErr := r.run(remountDiagnosticsScript, nil, 16384)
	if diagErr != nil {
		return "", fmt.Errorf("none of the remounts worked (%s); could not collect diagnostics: %w", strings.Join(attempts, "; "), diagErr)
	}
	return "", fmt.Errorf("none of the remounts worked:\n%s\n\n%s", strings.Join(attempts, "\n"), strings.TrimSpace(string(diagnostics)))
}

const remountDiagnosticsScript = `echo '--- mount ---'
mount
echo '--- permissions ---'
for p in /var /var/opt /var/opt/hmi /var/opt/hmi/data /var/opt/hmi/data/ID5 /var/opt/hmi/data/ID5/Plugins; do
    ls -ld "$p" 2>&1
done
`

// diagSection is one tick-box in the Diagnostics panel: a read-only shell
// snippet whose output becomes part of the report.
type diagSection struct {
	key, label, script string
}

// diagSections are the selectable parts of "Pull diagnostics". Every snippet
// only reads; none changes anything on the car.
var diagSections = []diagSection{
	// 2026-11-28: CarPlay goes black after AirPlay; no pull so far could see CarPlay's picture side at all. Read-only:
	// every mm-renderer context (state, input, output), the push devices, the LayerManager scene and the surfaces
	// CarPlay (1280), the AirPlay picture window (1311) and backing (1306) use, and CarPlay's own system-log lines.
	// Meant to be pulled while CarPlay is black, with Airplay closed. Location (GPS) lines are left out.
	// First in the list (18:31 pull: run ~70 s in, it missed the screen it was meant to see). Lists every screen,
	// layer and surface (CarPlay's layer is 0x800d0000, its decoder draws into a window in group cpvideogrp*).
	{"carplaypic", "CarPlay picture state", `echo '=== CarPlay picture state (read-only; pull while CarPlay is black) ==='
date 2>&1
echo '--- AirPlay receiver running now? (none = Airplay closed) ---'
pidin -F '%a %N' 2>&1 | grep -i airplay-receiver
echo "(grep status $?: 1 means not running)"
echo '--- mm-renderer contexts (CarPlay = cpvideoctx*, AirPlay = apmirrorctx) ---'
ctx=/pps/services/multimedia/renderer/context
ls -la "$ctx" 2>&1
for c in "$ctx"/*; do
    test -d "$c" || continue
    for f in "$c"/*; do
        echo "-- $f --"
        sed -n '1,25p' "$f" 2>&1
    done
done
echo '--- push devices ---'
ls -la /dev/name/local 2>&1
echo '--- LayerManager: every screen, layer and surface (CarPlay layer 2148335616 = 0x800d0000, surface 1280; AirPlay 1311 / 1306) ---'
lmc() { LD_LIBRARY_PATH=/opt/sys/lib:/fs/sda0/opt/sys/lib:/lib:/fs/sda0/lib:/usr/lib /opt/sys/bin/LayerManagerControl "$@" 2>&1 | sed -n '1,60p'; }
echo '-- get scene --'; lmc get scene
echo '-- get screens --'; lmc get screens
# 18:58 pull: the lists are long (76 layers, 98 surfaces) and the earlier id pipe gave an empty list on QNX, so no details
# came out; ids are taken with sed only, lists are printed whole.
lml() { LD_LIBRARY_PATH=/opt/sys/lib:/fs/sda0/opt/sys/lib:/lib:/fs/sda0/lib:/usr/lib /opt/sys/bin/LayerManagerControl "$@" 2>&1 | sed -n '1,400p'; }
echo '-- get layers --'; lml get layers
echo '-- get surfaces --'; lml get surfaces
echo '--- CarPlay processes now ---'
pidin 2>&1 | grep -iE 'Connectivity|mm-ipod|mm-renderer|acpd' | sed -n '1,80p'
echo '--- CarPlay system-log lines still in the buffer (last 200; location lines left out) ---'
sloginfo 2>&1 | grep -iE 'carplay|screenstream|mdev|cpvideo|cpvideogrp|mmr: .*(error|fail|stop|detach|attach)|LMGR.*(1280|1311|1306|2148335616|cpvideo)' | grep -viE 'NMEA|GPRMC|GPGGA|GPGSV|GPGSA|PASCD|LocationInformation|SendGPSData|mmr routing: playing' | tail -200
# Last (one LayerManagerControl call per id, about 170 calls): a slow car only loses the tail of these details.
done_l=" 2147483648 2148335616 "
done_s=" 1280 1311 1306 "
for id in 2148335616 2147483648; do echo "-- get layer $id --"; lmc get layer $id; done
for id in 1280 1311 1306; do echo "-- get surface $id --"; lmc get surface $id; done
for id in $(lml get layers | sed -n 's/^- Layer \([0-9]*\) .*/\1/p'); do
    case " $done_l " in *" $id "*) continue ;; esac
    done_l="$done_l $id"
    echo "-- get layer $id --"; lmc get layer $id
done
for id in $(lml get surfaces | sed -n 's/^- Surface \([0-9]*\) .*/\1/p'); do
    case " $done_s " in *" $id "*) continue ;; esac
    done_s="$done_s $id"
    echo "-- get surface $id --"; lmc get surface $id
done
echo
`},
	// Issue 29 (2026-12-14): what MTools' picture tool decides from (native/mtools/src/hero_path.h): the model,
	// iDrive's brand, the car-picture entries of iDrive's picture lists (file and car codes only, not the rest of
	// BMW's list) and whether each picture is there, plus MTools' own backups. Read-only.
	{"carpic", "MTools car picture: model, iDrive's car picture list and backups", `echo '=== MTools car picture (read-only: model, brand, iDrive car picture list entries, MTools backups) ==='
echo '-- car model (carplay.ini) --'
grep '^Model=' /var/opt/conn/carplay/carplay.ini 2>/dev/null || echo '(no Model= line in /var/opt/conn/carplay/carplay.ini)'
echo '-- HMI_BRAND of the running iDrive (00 = BMW) --'
brand=$(pidin -p HmiMain3D env 2>/dev/null | grep 'HMI_BRAND=')
echo "${brand:-(not found)}"
for list in /fs/sda0/opt/hmi/ID5/data/ro/*/id6l/assetDB/resources.ptr; do
    test -f "$list" || continue
    echo "-- car pictures in $list (file and car codes only) --"
    sed -n -e '/hero_myvehicle_[^"]*\/widget/,/^resourcebundle {/{' -e '/file:/p' -e '/value:/p' -e '/ariantFlag {/p' -e '}' "$list"
    echo '-- are those pictures there? --'
    for picture in $(sed -n 's/.*file: "\([^"]*hero_myvehicle_[^"]*\.png\)".*/\1/p' "$list"); do
        if test -f "/fs/sda0/opt/hmi/ID5/data/ro/$picture"; then echo "present: $picture"; else echo "missing: $picture"; fi
    done
done
echo '-- MTools picture backups and probation --'
ls -l /var/opt/hmi/data/ID5/MTools-picture 2>&1
cat /var/opt/hmi/data/ID5/MTools-picture/probation 2>/dev/null
echo
`},
	{"system", "System, display and install state", `echo '=== uname ==='
uname -a
echo
echo '=== firmware version file ==='
cat /opt/sys/etc/nbt_version.txt 2>&1
echo
echo '=== mount ==='
mount
echo
echo '=== display ==='
LD_LIBRARY_PATH=/opt/sys/lib:/fs/sda0/opt/sys/lib:/lib:/fs/sda0/lib:/usr/lib /opt/sys/bin/LayerManagerControl get layer 0x80000000 2>&1
echo
echo '=== picture size each installed app was fitted for (1280x480 fitted inside the "original size" above; another size here: touch misses the buttons) ==='
for f in /var/opt/hmi/data/ID5/Plugins/*/*.xml; do
    test -r "$f" || continue
    echo "$f: $(sed -n 's/.*<property id="9" value="\([0-9]*\)".*/\1/p' "$f" | grep -v '^379$' | sed -n 1p)x$(sed -n 's/.*<property id="10" value="\([0-9]*\)".*/\1/p' "$f" | grep -v '^334$' | sed -n 1p)"
done
echo
echo '=== touch coding ==='
for f in /var/opt/conn/carplay/carplay.ini /fs/sda1/opt/conn/carplay/carplay.ini; do
    if test -r "$f"; then echo "$f:"; sed -n '/^#Coded is:/p' "$f"; break; fi
done
echo
echo '=== directory permissions ==='
for p in /var /var/opt /var/opt/hmi /var/opt/hmi/data /var/opt/hmi/data/ID5 /var/opt/hmi/data/ID5/Plugins /opt/hmi/ID5/lib; do
    ls -ld "$p" 2>&1
done
echo
echo '=== Plugins contents ==='
ls -la /var/opt/hmi/data/ID5/Plugins 2>&1
echo
echo '=== install lock ==='
if test -e ` + installLock + ` || test -L ` + installLock + `; then echo present; ls -la ` + installLock + ` 2>&1; else echo absent; fi
echo
echo '=== staged transactions ==='
ls -ld ` + root + `/AppInstaller-Backup-???????????????? 2>&1
echo
echo '=== disk space ==='
df 2>&1
echo
`},
	{"processes", "HMI threads and app worker processes", `echo '=== HmiMain3D threads ==='
pidin -p HmiMain3D -F "%a %b %N %J %B" 2>&1
echo
echo '=== HmiMain3D memory map (library load addresses) ==='
pidin -p HmiMain3D mem 2>&1
echo
echo '=== plugin worker processes ==='
pidin 2>&1 | grep -iE 'collector|mhdlive-qnx|mhd-qnx|mshift|mhdlive-worker|mshift-worker|appinstaller-fileops|mcodes|mservice|airplay|screen-qnx|mtools|mtemp|mlaunch'
echo
echo '=== MTools snow log (/dev/shmem/mtools-snow.log: the screens it saw and the size it used) ==='
cat /dev/shmem/mtools-snow.log 2>&1
echo
echo '=== MTools effects (which are on, and the level) ==='
ls -l /var/opt/hmi/data/ID5/MTools-*.on 2>&1
cat /var/opt/hmi/data/ID5/MTools-effect-level 2>&1
echo
echo '=== MTools accent colour (saved colour, probation, last colour tool log) ==='
cat /var/opt/hmi/data/ID5/MTools-accent/colour /var/opt/hmi/data/ID5/MTools-accent/probation 2>&1
cat /dev/shmem/mtools-accent.log 2>&1
echo
echo '=== MTools iDrive theme (what is on, probation, last theme tool log) ==='
cat /var/opt/hmi/data/ID5/MTools-theme/probation /dev/shmem/mtools-theme.log 2>&1
ls -l /fs/sda0/opt/hmi/ID5/lib/libhmicoding.so /fs/sda0/opt/hmi/ID5/data/ro/bmwm/widget/variantregistry.pbvar 2>&1
echo
`},
	{"network", "Gateway routes, listeners and link state", `echo '=== interfaces ==='
ifconfig -a 2>&1
echo '=== routes ==='
netstat -rn 2>&1
echo '=== diagnostic listeners ==='
netstat -an 2>&1 | grep 6801
echo '=== saved gateways ==='
for f in ` + root + `/Plugins/*/gateway-ip.txt; do
    test -f "$f" || continue
    echo "$f"; cat "$f"
done
`},
	{"syslog", "System log (last 200 lines)", `echo '=== recent system log (last 200 lines) ==='
sloginfo 2>&1 | tail -200
echo
`},
	// Each big wd_err/wd_warn log is a dump of every thread of every process at the moment the
	// watchdog fired (process, thread, priority, state, what it is blocked on). A plain tail used
	// to start partway through another process, so HmiMain3D's own rows - what each HMI thread was
	// doing when it was killed - never reached a report. Now: the column header line and every
	// HmiMain3D row. The whole files are saved next to report.txt (fetchWatchdogLogs, which runs
	// first), so the report no longer repeats a 60-line start and a 400-line tail of each one: with
	// a dozen logs on the unit that pushed this section past its 45 s budget on 2026-11-18 and
	// took the SSH connection - and every step after it - down. `head` is not on this unit's
	// non-interactive PATH, so sed takes the header.
	{"watchdog", "Crash dump list and watchdog freeze reports", `echo '=== crash dumps ==='
ls -la /var/dump 2>&1
echo
echo '=== watchdog freeze reports ==='
for f in /var/dump/wd_err_*.log /var/dump/wd_warn_*.log; do
    test -f "$f" || continue
    echo "-- $f --"
    case "$f" in
    *_Systemload.log|*_mem.log)
        cat "$f" 2>&1
        echo
        continue;;
    esac
    echo '(first line of the file: the column header)'
    sed -n '1p' "$f" 2>&1
    echo '(every HmiMain3D line in this file: what each HMI thread was doing when the watchdog fired)'
    grep 'HmiMain3D' "$f" 2>&1
    echo "(grep status $?: 1 means no HmiMain3D line in this file)"
    echo
done
echo '(each log is also saved whole under watchdog\ in this pull folder)'
echo
`},
	{"deps", "App library dependencies", `echo '=== plugin and worker binary dependencies ==='
for bin in \
    ` + root + `/Plugins/MBoost/libMBoost.so ` + root + `/Plugins/MBoost/mboost-collector-qnx \
    ` + root + `/Plugins/MShift/libMShift.so ` + root + `/Plugins/MShift/mshift-qnx ` + root + `/Plugins/MShift/mshift-screen-qnx \
    ` + root + `/Plugins/MHDLive/libMHDLive.so ` + root + `/Plugins/MHDLive/mhdlive-qnx ` + root + `/Plugins/MHDLive/mhdlive-screen-qnx \
    ` + root + `/Plugins/MCodes/libMCodes.so ` + root + `/Plugins/MCodes/mcodes-qnx \
    ` + root + `/Plugins/MService/libMService.so ` + root + `/Plugins/MService/mservice-qnx \
    ` + root + `/Plugins/MStrobe/libMStrobe.so ` + root + `/Plugins/MStrobe/mstrobe-qnx \
    ` + root + `/Plugins/Airplay/libAirplay.so ` + root + `/Plugins/Airplay/airplay-receiver-qnx \
         ` + root + `/Plugins/MTemps/libMTemps.so ` + root + `/Plugins/MTemps/mtemp-qnx     ` + root + `/Plugins/MLaunch/libMLaunch.so ` + root + `/Plugins/MLaunch/mlaunch-qnx; do
    echo "-- $bin --"
    ldd "$bin" 2>&1
done
echo
`},
	{"mcodes", "MCodes: the car's last replies", `echo '=== MCodes: last request/reply log of each job (> sent, < received) ==='
for f in ` + root + `/MCodes-scan.txt ` + root + `/MCodes-clear.txt ` + root + `/MCodes-battery.txt ` + root + `/MCodes-flap.txt ` + root + `/MCodes-*.txt.previous; do
    test -f "$f" || continue
    echo "-- $f --"
    ls -la "$f" 2>&1
    # head isn't on this unit's PATH in a non-interactive SSH shell ("ksh:
    # head: cannot execute"), which silently dropped every trace file's
    # actual content behind just its ls -la line - dd is on every QNX image
    # this project targets and does the same 200000-byte cap. Its own exit
    # status is checked and reported below: "head" failing the same way
    # went unnoticed for a long time precisely because nothing here looked
    # at whether the capture command itself had actually worked.
    echo '(capture includes at most the first 1048576 bytes of this trace)'
    if ! dd if="$f" bs=1048576 count=1 2>/dev/null; then
        echo "(dd could not read $f)"
    fi
    echo
done
# Exhaust flap state: who holds it (0 car, 1 open, 2 closed) and which DME format worked
# (1 = 60FD x100, 2 = 60FD with hold time (S55 family), 3 = 611E regulated, 0 = none / vacuum).
# MCodes-flap-revs: 1 = "Opens with revs" chosen. MCodes-wheel: the taught steering-wheel button.
for f in ` + root + `/MCodes-flap-mode ` + root + `/MCodes-flap-variant ` + root + `/MCodes-flap-revs ` + root + `/MCodes-wheel; do
    test -f "$f" || { echo "($f not present)"; continue; }
    v=; read -r v < "$f"; echo "-- $f: $v --"
done
echo
`},
	// MService (2026-12-08): what its worker did (each request
	// and reply in hex, the history before and after), the files it keeps, the history itself and its trace lines.
	// The history holds the workshop number: notes and documents mask it.
	{"mserviceapp", "MService: its log, the service history, its copies and any unfinished job", `echo '=== MService: worker log (each job: requests, replies and the history in hex) ==='
for f in ` + root + `/MService-log.txt.previous ` + root + `/MService-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    if ! dd if="$f" bs=1048576 count=1 2>/dev/null; then
        echo "(dd could not read $f)"
    fi
    echo
done
echo '=== MService: the service history file ==='
h=/fs/sda1/opt/sys/servicehistory.bin
if test -f "$h"; then
    ls -la "$h" 2>&1
    od -A d -t x1 "$h" 2>/dev/null || echo '(od not available here: the log above has the history in hex)'
else
    echo "($h not present)"
fi
echo '=== MService: MServiceData (copies, written.bin, job marker) ==='
d=` + root + `/MServiceData
if test -d "$d"; then
    ls -la "$d" 2>/dev/null || for f in "$d"/*; do echo "$f"; done
    echo '-- job.txt (present only while a job is unfinished) --'
    if test -f "$d/job.txt"; then dd if="$d/job.txt" bs=65536 count=1 2>/dev/null; else echo '(none)'; fi
    echo '-- written.bin (every entry MService wrote) --'
    if test -f "$d/written.bin"; then od -A d -t x1 "$d/written.bin" 2>/dev/null || echo '(od not available here)'; else echo '(none)'; fi
    echo '-- date-format (the Date: UK / US tile on the date page) --'
    if test -f "$d/date-format"; then v=; read -r v < "$d/date-format"; echo "$v"; else echo '(none: UK)'; fi
else
    echo "($d not present: MService has not been opened yet)"
fi
echo '=== MService: its lines in the HMI trace ==='
for name in HMI-apps-trace.previous.txt HMI-apps-trace.txt; do
    f="` + root + `/"$name
    test -f "$f" && grep 'MService' "$f" 2>&1
done
echo '=== MService: worker running? ==='
pidin 2>&1 | grep -i mservice
echo
`},
	// BM3 and MGFlasher (2026-12-09): each worker's log (every request and reply in hex), the saved answers and the
	// apps' trace lines. Untested on a car, so this is what testers send back.
	{"tuneapps", "BM3 and MGFlasher: worker logs, saved answers and trace lines", `for app in BM3 MGFlasher; do
    echo "=== $app: worker log (requests and replies in hex) ==="
    for f in ` + root + `/$app-log.txt.previous ` + root + `/$app-log.txt; do
        test -f "$f" || { echo "($f not present)"; continue; }
        echo "-- $f --"
        if ! dd if="$f" bs=1048576 count=1 2>/dev/null; then
            echo "(dd could not read $f)"
        fi
        echo
    done
done
echo '=== Saved answers (BM3-confirmed, BM3-last, MGFlasher-profile, MGFlasher-last) ==='
for name in BM3-confirmed BM3-last MGFlasher-profile MGFlasher-last; do
    f="` + root + `/"$name
    if test -f "$f"; then v=; read -r v < "$f"; echo "$name: $v"; else echo "$name: (not present)"; fi
done
echo '=== BM3 and MGFlasher: their lines in the HMI trace ==='
for name in HMI-apps-trace.previous.txt HMI-apps-trace.txt; do
    f="` + root + `/"$name
    test -f "$f" && grep -E 'BM3|MGFlasher' "$f" 2>&1
done
echo '=== Workers running? ==='
pidin 2>&1 | grep -i -E 'bm3-qnx|mgflasher-qnx'
echo
`},
	// MHybrid (2026-12-10): read-only probe of every reading through its own worker, over OBD and over MOST, and its
	// log. Plug-in hybrids only; untested on a car, so this is what testers send back.
	{"mhybrid", "MHybrid: hybrid battery (read-only)", `echo '=== MHybrid: hybrid battery (read-only reads, no writes) ==='
dir="` + root + `/Plugins/MHybrid"
worker="$dir/mhybrid-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MHybrid is not installed, or its worker is missing - install MHybrid, then pull this section again)"
elif test -z "$gateway"; then
    echo "(MHybrid has no gateway-ip.txt: OBD probe skipped)"
else
    echo "gateway: $gateway"
    "$worker" --host "$gateway" --probe 2>&1
    echo "(OBD probe exit status $?)"
fi
if test -x "$worker"; then
    echo '--- the same through the MOST tunnel (no OBD needed; reads only) ---'
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --probe 2>&1
    echo "(MOST probe exit status $?)"
fi
for f in ` + root + `/MHybrid-log.txt.previous ` + root + `/MHybrid-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
for name in MHybrid-tiles MHybrid-units MHybrid-poll; do
    f="` + root + `/"$name
    if test -f "$f"; then v=; read -r v < "$f"; echo "$name: $v"; else echo "$name: (not present)"; fi
done
pidin 2>&1 | grep -i mhybrid-qnx
echo
`},
	// MDrive Tyres (2026-12-15 MTyres, a page of MDrive since 2026-12-21, and the MTyres app again since 2026-12-25: the reader of whichever is installed): one period of its tyre reader (plain MOST Gets of 05.00.C01/C02/C09, never a
	// Notification Set) and its saved settings.
	{"mtyres", "MDrive / MTyres: tyre reader (read-only)", `echo '=== MDrive / MTyres: one tyre read (05.00.C01/C02/C09 Gets, read-only) ==='
dir="` + root + `/Plugins/MDrive"
test -x "$dir/mtyres-qnx" || dir="` + root + `/Plugins/MTyres"
worker="$dir/mtyres-qnx"
if ! test -x "$worker"; then
    echo "(neither MDrive nor MTyres is installed, or the tyre reader is missing - install one, then pull this section again)"
else
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --once 2>&1
    echo "(tyre read exit status $?)"
fi
f="` + root + `/MDrive-tyre-units"
if test -f "$f"; then v=; read -r v < "$f"; echo "MDrive-tyre-units: $v"; else echo "MDrive-tyre-units: (not present)"; fi
f="` + root + `/MDrive-sport"
if test -f "$f"; then v=; read -r v < "$f"; echo "MDrive-sport: $v"; else echo "MDrive-sport: (not present)"; fi
f="` + root + `/MDrive-sport-top"
if test -f "$f"; then v=; read -r v < "$f"; echo "MDrive-sport-top: $v"; else echo "MDrive-sport-top: (not present)"; fi
f="` + root + `/MTyres-units"
if test -f "$f"; then v=; read -r v < "$f"; echo "MTyres-units: $v"; else echo "MTyres-units: (not present)"; fi
pidin 2>&1 | grep -i -e mtyres-qnx
echo
`},
	// MDrive recordings (2026-12-15, issue 46): the list, then the newest recording (first 1 MB). Reads only.
	{"mdrive", "MDrive recordings", `echo '=== MDrive recordings (newest first; the newest is printed whole, 2 MB at most) ==='
logs="` + root + `/MDrive-logs"
if ! test -d "$logs"; then
    echo "(no recordings yet: MDrive > Record > Start recording)"
else
    ls -lt "$logs" 2>&1
    newest=
    for f in $(ls -t "$logs"/drive-*.csv 2>/dev/null); do newest=$f; break; done   # no "head" on the unit
    if test -n "$newest"; then
        echo "-- $newest --"
        dd if="$newest" bs=1048576 count=2 2>/dev/null || echo "(dd could not read $newest)"
    fi
fi
for f in ` + root + `/MDrive-health-log.txt.previous ` + root + `/MDrive-health-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
echo
`},
	// The recordings before the newest (MDrive keeps five of 2 MB), in a section of their own: see mdrive_test.go.
	{"mdriveolder", "MDrive: older recordings", `echo '=== MDrive: older recordings (newest first; the newest is in the section above) ==='
n=0
for f in $(ls -t "` + root + `/MDrive-logs"/drive-*.csv 2>/dev/null); do
    n=$((n+1))
    test $n -gt 1 || continue
    echo "-- $f --"
    dd if="$f" bs=1048576 count=2 2>/dev/null || echo "(dd could not read $f)"
done
test $n -gt 1 || echo "(no older recordings)"
echo
`},
	// MxDrive (2026-12-15, issue 32): reads only (--status), over OBD and over MOST, then its log. Send this
	// before anyone tries the switch.
	{"mxdrive", "MxDrive: xDrive modules (read-only)", `echo '=== MxDrive: xDrive modules (read-only reads, no writes) ==='
dir="` + root + `/Plugins/MxDrive"
worker="$dir/mxdrive-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MxDrive is not installed, or its worker is missing - install MxDrive, then pull this section again)"
else
    test -n "$gateway" && "$worker" --host "$gateway" --status 2>&1
    echo '--- the same through the MOST tunnel (no OBD needed; reads only) ---'
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --status 2>&1
fi
for f in ` + root + `/MxDrive-log.txt.previous ` + root + `/MxDrive-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
f="` + root + `/MxDrive-accepted"
if test -f "$f"; then v=; read -r v < "$f"; echo "MxDrive-accepted: $v"; else echo "MxDrive-accepted: (not present)"; fi
pidin 2>&1 | grep -i mxdrive-qnx
echo
`},
	// MDPF (2026-12-16): the diesel's filter values (--status only), its log and the values saved before a new-filter reset.
	{"mdpf", "MDPF: particulate filter (read-only)", `echo '=== MDPF: particulate filter (read-only reads, no commands) ==='
dir="` + root + `/Plugins/MDPF"
worker="$dir/mdpf-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MDPF is not installed, or its worker is missing - install MDPF, then pull this section again)"
else
    test -n "$gateway" && "$worker" --host "$gateway" --status 2>&1
    echo '--- the same through the MOST tunnel (no OBD needed; reads only) ---'
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --status 2>&1
fi
for f in ` + root + `/MDPF-log.txt.previous ` + root + `/MDPF-log.txt ` + root + `/MDPF-saved.txt ` + root + `/MDPF-cancel.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
pidin 2>&1 | grep -i mdpf-qnx
echo
`},
	{"trace", "App events, model calls and worker launches (shared trace)", `echo '=== HMI trace: epoch wall time, monotonic time, PID/TID, sequence/loss and call entry/return ==='
for name in HMI-apps-trace.previous.txt HMI-apps-trace.txt; do
    f="` + root + `/"$name
    echo "=== $name ==="
    if test -f "$f"; then
        ls -la "$f" 2>&1
        if ! dd if="$f" bs=1048576 count=1 2>/dev/null; then
            echo "(dd could not read $f)"
        fi
    else
        echo "(not present - trace sink not started, no records, or no rotation yet)"
    fi
    echo
done
`},
	// The workers' own record of which transport they used (HSFZ over OBD, or the MOST tunnel) and why
	// they switched, written by diag_link_event(). The system log has the same lines but is a ring
	// buffer, so the file is the copy that survives until the next pull.
	// Read-only UDS reads (22 / 01) through MStrobe's own worker, so this car's lighting module can be
	// added as a profile. No session change, no write, no VIN. Needs OBD (HSFZ), like MStrobe itself.
	{"lighting", "MStrobe: lighting module identity (read-only)", `echo '=== MStrobe: lighting module identity (read-only UDS reads, no writes) ==='
dir="` + root + `/Plugins/MStrobe"
test -d "$dir" || dir="` + root + `/Plugins/MApps"   # M Apps carries MStrobe's worker and gateway-ip.txt
worker="$dir/mstrobe-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -d "$dir"; then
    echo "(MStrobe is not installed: install it with this installer, then pull this section again)"
    echo '-- installed plugin folders --'
    ls ` + root + `/Plugins 2>&1
elif ! test -x "$worker"; then
    echo "(MStrobe's worker is missing or not executable - reinstall MStrobe)"
    ls -la "$dir" 2>&1
elif test -z "$gateway"; then
    echo "(MStrobe has no gateway-ip.txt - reinstall MStrobe with the car connected)"
    ls -la "$dir" 2>&1
else
    echo "gateway: $gateway"
    "$worker" --host "$gateway" --identify 2>&1
    echo "(identify exit status $?; B = diagnostics busy, G = gateway not reached - is OBD plugged in?)"
fi
echo '-- lighting family the last pattern found (A FEM+REM, B BDC, D FRM3, G BDC_G05) --'
if test -f ` + root + `/MStrobe-light-family; then cat ` + root + `/MStrobe-light-family; else echo '(none yet: no pattern played since this version was installed)'; fi
if test -x "$worker"; then
    echo '--- the same, forced through the MOST tunnel (no OBD needed; reads only) ---'
    # The SSH shell lacks /opt/sys/lib, where the DSI library's dependencies live; the apps get it from
    # launch() (diagnostic_worker.h). Without it this check fails with "Library cannot be found".
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --identify 2>&1
    echo "(MOST identify exit status $?. FEM OK over MOST = MStrobe could work without OBD; DME NONE too = the tunnel itself did not work)"
fi
echo
`},
	// Read-only: which diagnostic addresses answer (22 F150, then 22 4500), to find the rear lighting
	// module for per-side rear lamps. Its own section: up to 127 x 200 ms, too long to share a 45 s budget.
	{"modules", "MStrobe: module address scan (read-only, about 30 s)", `echo '=== MStrobe: module address scan (read-only UDS reads 22 F150 / 22 4500, no writes) ==='
dir="` + root + `/Plugins/MStrobe"
test -d "$dir" || dir="` + root + `/Plugins/MApps"   # M Apps carries MStrobe's worker and gateway-ip.txt
worker="$dir/mstrobe-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MStrobe is not installed or its worker is missing: install MStrobe, then pull this section again)"
elif test -z "$gateway"; then
    echo "(MStrobe has no gateway-ip.txt - reinstall MStrobe with the car connected)"
else
    echo "gateway: $gateway"
    "$worker" --host "$gateway" --scan 2>&1
    echo "(scan exit status $?; B = diagnostics busy, G = gateway not reached - is OBD plugged in?)"
fi
echo
`},
	// The Vehicle data the V850 copies from CAN onto MOST (05.00.621 speed, 05.00.CD0 probably engine speed, ...;
	// found 2026-11-20). mstrobe-qnx --vehicle-probe: 15 s listening only (nothing sent on MOST).
	// Never --subscribe: its Notification Set rebooted an M car (issue 24). Engine speed is read over OBD once a
	// second for comparison. The DSI client's guard keeps every other request and message from being sent.
	{"vehicle", "MOST vehicle data probe (engine running, rev it gently; about 20 s)", `echo '=== MOST vehicle data probe (FBlock 05.00 from the V850; listen only) ==='
dir="` + root + `/Plugins/MStrobe"
test -d "$dir" || dir="` + root + `/Plugins/MApps"   # M Apps carries MStrobe's worker and gateway-ip.txt
worker="$dir/mstrobe-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MStrobe is not installed or its worker is missing: install MStrobe, then pull this section again)"
else
    echo "gateway: ${gateway:-none (the probe runs without the OBD comparison)}"
    if test -n "$gateway"; then set -- --host "$gateway"; else set --; fi
    # The DSI library's dependencies live in /opt/sys/lib, which the SSH shell lacks (see the lighting section).
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" "$@" --vehicle-probe 2>&1
    echo "(probe exit status $?)"
fi
echo
`},
	// Steering-wheel button step 1: which presses
	// reach our process. mcodes-qnx --wheel-probe lists the MOST registry and every message but Vehicle 05.00 for
	// 40 s; it sends nothing. Installer only (not in saveDiagPass2): someone has to press the buttons.
	{"wheel", "Steering-wheel buttons (car on, parked; about 40 s): press volume up, volume down, skip forward, skip back, phone, voice and the diamond button, each once, a few seconds apart; then hold the diamond button 2 s", `echo '=== Steering-wheel buttons on MOST (every message but 05.00; listen only) ==='
dir="` + root + `/Plugins/MCodes"
worker="$dir/mcodes-qnx"
if ! test -x "$worker"; then
    echo "(MCodes is not installed or its worker is missing: install MCodes, then pull this section again)"
else
    # The DSI library's dependencies live in /opt/sys/lib, which the SSH shell lacks (see the lighting section).
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --wheel-probe 2>&1
    echo "(wheel probe exit status $?)"
fi
echo
`},
	{"most", "MOST fallback: transport events and tunnel log", `echo '=== MOST transport events (wall time, monotonic ms, pid, worker, event) ==='
for name in MOST-events.txt.previous MOST-events.txt; do
    f="` + root + `/"$name
    echo "-- $name --"
    if test -f "$f"; then
        ls -la "$f" 2>&1
        if ! dd if="$f" bs=1048576 count=1 2>/dev/null; then
            echo "(dd could not read $f)"
        fi
    else
        echo "(not present - no worker has logged a transport event yet)"
    fi
    echo
done
echo '=== system log: every MOST/transport line still in the buffer ==='
sloginfo 2>&1 | grep -E '\[diag_link\]|\[dsi'
echo "(grep status $?: 1 means no matching lines)"
echo
echo '=== MOST tunnel prerequisites ==='
ls -la /opt/sys/lib/libsys_dsi_base.cpp-ne.so.4 2>&1
pidin 2>&1 | grep -i dsysmost
echo "(grep status $?: 1 means no DSYSMOSTServer process found)"
echo
`},
	// The Airplay app's receiver log (the receiver writes it in airplayReceiverDir), read-only.
	{"airplayrx", "AirPlay receiver: log", `echo '=== AirPlay receiver: log of the last run (read-only) ==='
dir="` + airplayReceiverDir + `"
if test -f "$dir/airplay-receiver.log"; then
    ls -la "$dir" 2>&1
    cat "$dir/airplay-receiver.log" 2>&1
else
    echo "(no receiver log: open Airplay on the iDrive first)"
fi
for old in airplay-receiver.previous.log airplay-receiver.previous2.log; do
    if test -f "$dir/$old"; then
        echo "--- $old (the run before; kept since 2026-11-28 so a restart can't wipe a failure) ---"
        cat "$dir/$old" 2>&1
    fi
done
echo '--- receiver and CarPlay processes now ---'
pidin 2>&1 | grep -iE 'airplay|mdns|Connectivity'
echo '--- random devices (OpenSSL needs one) ---'
ls -la /dev/random /dev/urandom 2>&1
echo
`},
	// Save Diagnostics (2026-12-12): the snapshots saved on the car with its button. Only the list here; the finished
	// files are copied whole into SaveDiag-snapshots\ (fetchSaveDiagSnapshots). Nothing on the car is deleted.
	{"savediag", "Saved snapshots from Save Diagnostics", `echo '=== Save Diagnostics: snapshots saved on the car (copied whole into SaveDiag-snapshots) ==='
ls -la ` + root + `/SaveDiag/snapshots 2>&1
echo
`},
	{"hashes", "Framework hashes", ""}, // computed in Go, see pullDiagnostics
}

// diagnosticsScript wraps one section's snippet as its own read-only script.
// The report is best-effort: a missing app or file must not make the whole
// section fail (the shell would otherwise exit with the last command's status).
func diagnosticsScript(section diagSection) string {
	return section.script + "exit 0\n"
}

// pullDiagnostics runs every selected section as its own bounded SSH call
// (instead of one concatenated script under one shared deadline) and, if
// chosen, appends the framework libraries' hashes. It never changes anything
// on the car.
//
// Each section gets runLong's full 45s budget rather than a share of one
// fixed deadline for the whole pull: a slow section (sloginfo, a core-dump
// ldd pass) used to eat into every other section's time, and picking more
// sections made the same shared deadline more likely to be hit by whichever
// section ran last. Running sections independently also means one section
// timing out no longer destroys the sections that already came back -
// pullDiagnostics returns everything collected so far, plus a non-nil error
// naming which section(s) did not finish, instead of discarding the whole
// report. Callers decide whether a partial report is still worth keeping.
func pullDiagnostics(r longRunner, selected map[string]bool) (string, error) {
	var report strings.Builder
	var incomplete []string
	ran := false
	for _, section := range diagSections {
		if section.key == "hashes" || !selected[section.key] {
			continue
		}
		ran = true
		fmt.Fprintf(&report, "=== %s ===\n", section.label)
		out, err := r.runLong(diagnosticsScript(section), nil, 10<<20)
		report.Write(out)
		if err != nil {
			incomplete = append(incomplete, section.label)
			fmt.Fprintf(&report, "\n(%s did not finish: %v)\n", section.label, err)
		}
		report.WriteString("\n")
	}
	if selected["hashes"] {
		ran = true
		report.WriteString("=== framework hashes ===\n")
		for _, name := range []string{appFramework, coreFramework} {
			raw, err := r.run("cat /opt/hmi/ID5/lib/"+name, nil, 4<<20)
			if err != nil {
				fmt.Fprintf(&report, "%s: could not read (%v)\n", name, err)
				incomplete = append(incomplete, "Framework hashes")
				continue
			}
			fmt.Fprintf(&report, "%s: %s\n", name, digest(raw))
		}
		report.WriteString("\n=== known-good hashes (for comparison) ===\n")
		for version, pair := range profiles {
			fmt.Fprintf(&report, "%s: app=%s core=%s\n", version, pair.app, pair.core)
		}
	}
	if !ran {
		return "", errors.New("no diagnostics sections selected")
	}
	if len(incomplete) > 0 {
		return report.String(), fmt.Errorf("some sections did not finish: %s", strings.Join(incomplete, ", "))
	}
	return report.String(), nil
}

// crashDumpCandidates are checked in order; the first one present and
// readable is downloaded. HmiMain3D.core matters most here since the HMI
// process itself faulting (not a worker hanging) points at something in
// a loaded plugin, not just a slow diagnostic request.
var crashDumpCandidates = []string{
	"/var/dump/HmiMain3D.core",
	"/var/dump/TunerApp.core",
}

// fetchCrashDump downloads the first available core dump from
// crashDumpCandidates, if any. A missing file is not an error - most
// diagnostics pulls won't have one.
func fetchCrashDump(r longRunner) (name string, data []byte, err error) {
	for _, path := range crashDumpCandidates {
		present, checkErr := r.run("if test -e "+path+"; then echo present; fi", nil, 32)
		if checkErr != nil {
			return "", nil, fmt.Errorf("could not check crash dump: %w", checkErr)
		}
		if strings.TrimSpace(string(present)) != "present" {
			continue
		}
		out, runErr := runDownload(r, "cat "+path, 32<<20)
		if runErr != nil {
			return "", nil, fmt.Errorf("could not download %s: %w", path, runErr)
		}
		if len(out) == 0 {
			return "", nil, fmt.Errorf("%s is empty", path)
		}
		return filepath.Base(path), out, nil
	}
	return "", nil, nil
}

// watchdogLogPath is what fetchWatchdogLogs will download: only the watchdog's own logs in
// /var/dump, so a listing can never steer a `cat` anywhere else.
var watchdogLogPath = regexp.MustCompile(`^/var/dump/wd_(err|warn)_[A-Za-z0-9_.-]+\.log$`)

// fetchWatchdogLogs downloads every /var/dump/wd_err_*.log and wd_warn_*.log whole. The report
// keeps only parts of them (see the "watchdog" section); the full dump of every thread of every
// process at the moment the watchdog fired is the one record of what HmiMain3D was blocked on.
// `cat` over SSH is byte-exact - it is how crash dumps already come back - so nothing here relies
// on bsdtar/gzip being on the unit's non-interactive PATH. Read-only on the car.
func fetchWatchdogLogs(r remoteRunner) (logs map[string][]byte, failed []string, err error) {
	list, err := r.run(`for f in /var/dump/wd_err_*.log /var/dump/wd_warn_*.log; do test -f "$f" && echo "$f"; done; exit 0`, nil, 64<<10)
	if err != nil {
		return nil, nil, fmt.Errorf("could not list watchdog logs: %w", err)
	}
	logs = map[string][]byte{}
	for _, p := range strings.Fields(string(list)) {
		name := strings.TrimPrefix(p, "/var/dump/")
		if !watchdogLogPath.MatchString(p) {
			failed = append(failed, name+" (unexpected name, skipped)")
			continue
		}
		out, runErr := runDownload(r, "cat "+p, 16<<20)
		if runErr != nil {
			failed = append(failed, name)
			continue
		}
		logs[name] = out
	}
	return logs, failed, nil
}

// carLibraries are the libraries HmiMain3D loads on NBTevo_V20153I, at the
// exact paths found on the car (Car Lib Grabber, 2026-11-11). They let a
// crash dump be read with the car's own code instead of the QNX SDK's.
// libc lives at /usr/lib/ldqnx.so.2 on this unit, so it is also saved as
// libc.so.3, the name the dump refers to it by.
var carLibraries = []struct{ name, path string }{
	{"ldqnx.so.2", "/usr/lib/ldqnx.so.2"},
	{"libecpp-ne.so.4", "/fs/sda0/lib/libecpp-ne.so.4"},
	{"libcpp-ne.so.4", "/fs/sda0/lib/libcpp-ne.so.4"},
	{"libstdc++.so.6", "/fs/sda0/lib/libstdc++.so.6"},
	{"libm.so.2", "/fs/sda0/lib/libm.so.2"},
	{"libsocket.so.3", "/fs/sda0/lib/libsocket.so.3"},
	{"libAppFramework.A.so", "/fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so"},
	{"libCoreFramework.A.so", "/fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so"},
	{"libBMWOTFapi.so.3", "/fs/sda0/opt/hmi/otf/libBMWOTFapi.so.3"},
	{"libDevIL.so", "/fs/sda0/opt/hmi/ID5/lib/libDevIL.so"},
	{"libEGL.so.1", "/fs/sda0/lib/libEGL.so.1"},
	{"libEGL_X.gpp.so", "/fs/sda0/opt/sys/lib/libEGL_X.gpp.so"},
	{"libGLESv2.so.1", "/fs/sda0/lib/libGLESv2.so.1"},
	{"libGLESv2_X_FORWARD.gpp.so", "/fs/sda0/opt/sys/lib/libGLESv2_X_FORWARD.gpp.so"},
	{"libILU.so", "/fs/sda0/opt/hmi/ID5/lib/libILU.so"},
	{"libIMGegl.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/libIMGegl.so"},
	{"libImgGLESv2.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/libImgGLESv2.so"},
	{"libKD.so.1", "/fs/sda0/lib/libKD.so.1"},
	{"libKD_X.gpp.so", "/fs/sda0/opt/sys/lib/libKD_X.gpp.so"},
	{"libNbtAad.so", "/fs/sda0/opt/hmi/ID5/data/ro/Plugins/NbtAad/libNbtAad.so"},
	{"libOpenCTM.so", "/fs/sda0/opt/hmi/ID5/lib/libOpenCTM.so"},
	{"libbacktrace.so.1", "/fs/sda0/lib/libbacktrace.so.1"},
	{"libboost_filesystem.so", "/fs/sda0/opt/hmi/ID5/lib/libboost_filesystem.so"},
	{"libboost_regex.so", "/fs/sda0/opt/hmi/ID5/lib/libboost_regex.so"},
	{"libboost_system.so", "/fs/sda0/opt/hmi/ID5/lib/libboost_system.so"},
	{"libcommonapi21_someip.gpp.so.7", "/fs/sda0/opt/sys/lib/libcommonapi21_someip.gpp.so.7"},
	{"libcommunication.gpp.so", "/fs/sda0/opt/sys/lib/libcommunication.gpp.so"},
	{"libcrypto.so.2", "/fs/sda0/lib/libcrypto.so.2"},
	{"libdce.so.1", "/fs/sda0/lib/libdce.so.1"},
	{"libfreetype2.so", "/fs/sda0/opt/hmi/ID5/lib/libfreetype2.so"},
	{"libfribidi.so", "/fs/sda0/opt/hmi/ID5/lib/libfribidi.so"},
	{"libglslcompiler.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/libglslcompiler.so"},
	{"libharfbuzz.so", "/fs/sda0/opt/hmi/ID5/lib/libharfbuzz.so"},
	{"libheartbeat.so.3", "/fs/sda0/lib/libheartbeat.so.3"},
	{"libhmia4a.so", "/fs/sda0/opt/hmi/ID5/data/ro/hmiplugins/libhmia4a.so"},
	{"libhmibase.so", "/fs/sda0/opt/hmi/ID5/lib/libhmibase.so"},
	{"libhmicoding.so", "/fs/sda0/opt/hmi/ID5/lib/libhmicoding.so"},
	{"libhmicom.so", "/fs/sda0/opt/hmi/ID5/lib/libhmicom.so"},
	{"libhmidb.so", "/fs/sda0/opt/hmi/ID5/lib/libhmidb.so"},
	{"libhmifwsupport.so", "/fs/sda0/opt/hmi/ID5/lib/libhmifwsupport.so"},
	{"libhmigraphicbase.so", "/fs/sda0/opt/hmi/ID5/lib/libhmigraphicbase.so"},
	{"libhmilog.so", "/fs/sda0/opt/hmi/ID5/lib/libhmilog.so"},
	{"libhmiperformancemonitor.so", "/fs/sda0/opt/hmi/ID5/lib/libhmiperformancemonitor.so"},
	{"libhmiplugin.so", "/fs/sda0/opt/hmi/ID5/lib/libhmiplugin.so"},
	{"libhmiregistry.so", "/fs/sda0/opt/hmi/ID5/lib/libhmiregistry.so"},
	{"libhmiremoting.so", "/fs/sda0/opt/hmi/ID5/data/ro/hmiplugins/libhmiremoting.so"},
	{"libhmispeechdialog.so", "/fs/sda0/opt/hmi/ID5/lib/libhmispeechdialog.so"},
	{"libhmispeechtypes.so", "/fs/sda0/opt/hmi/ID5/lib/libhmispeechtypes.so"},
	{"libhmiwebserverservice.so", "/fs/sda0/opt/hmi/ID5/lib/libhmiwebserverservice.so"},
	{"libhmizip.so", "/fs/sda0/opt/hmi/ID5/lib/libhmizip.so"},
	{"libicui18n.so", "/fs/sda0/opt/hmi/ID5/lib/libicui18n.so"},
	{"libicuuc.so", "/fs/sda0/opt/hmi/ID5/lib/libicuuc.so"},
	{"libilmClient.gpp.so.1", "/fs/sda0/opt/sys/lib/libilmClient.gpp.so.1"},
	{"libiwnn.1.6.6-r1.so", "/fs/sda0/opt/hmi/ID5/lib/libiwnn.1.6.6-r1.so"},
	{"libmemmgr.so.1", "/fs/sda0/lib/libmemmgr.so.1"},
	{"libpvr2d.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/libpvr2d.so"},
	{"libscreen.so.1", "/fs/sda0/lib/libscreen.so.1"},
	{"libsrv_um.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/libsrv_um.so"},
	{"libssl.so.2", "/fs/sda0/lib/libssl.so.2"},
	{"libsys_colibry.gpp.so.7", "/fs/sda0/opt/sys/lib/libsys_colibry.gpp.so.7"},
	{"libsys_colibry_net.gpp.so.7", "/fs/sda0/opt/sys/lib/libsys_colibry_net.gpp.so.7"},
	{"libsys_dsi_base.gpp.so.4", "/fs/sda0/opt/sys/lib/libsys_dsi_base.gpp.so.4"},
	{"libsys_dsi_colibry.gpp.so.8", "/fs/sda0/opt/sys/lib/libsys_dsi_colibry.gpp.so.8"},
	{"libsys_dsi_commonapi21.gpp.so.2", "/fs/sda0/opt/sys/lib/libsys_dsi_commonapi21.gpp.so.2"},
	{"libsys_dsi_servicebroker.gpp.so.4", "/fs/sda0/opt/sys/lib/libsys_dsi_servicebroker.gpp.so.4"},
	{"libsys_dsi_trace.gpp.so.6", "/fs/sda0/opt/sys/lib/libsys_dsi_trace.gpp.so.6"},
	{"libsys_fwthirdparty_commonapi21.so", "/fs/sda0/opt/sys/lib/libsys_fwthirdparty_commonapi21.so"},
	{"libsys_someip.gpp.so.8", "/fs/sda0/opt/sys/lib/libsys_someip.gpp.so.8"},
	{"libsys_trace_clienttrace.gpp.so.7", "/fs/sda0/opt/sys/lib/libsys_trace_clienttrace.gpp.so.7"},
	{"libtilerusr.so.1", "/fs/sda0/lib/libtilerusr.so.1"},
	{"libusc.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/libusc.so"},
	{"libz.so.2", "/fs/sda0/lib/libz.so.2"},
	{"wsegl-screen.so", "/fs/sda0/lib/graphics/omap5430_ES2_0-debug/wsegl-screen.so"},
}

// fetchCarLibraries downloads carLibraries one by one, read-only, calling
// progress(done, total, name) before each file. Missing files are skipped and
// returned in missing; the result maps file name to contents.
func fetchCarLibraries(r longRunner, progress func(done, total int, name string)) (libs map[string][]byte, missing []string) {
	libs = map[string][]byte{}
	for i, lib := range carLibraries {
		if progress != nil {
			progress(i, len(carLibraries), lib.name)
		}
		out, err := runDownload(r, "test -r "+lib.path+" && cat "+lib.path, 24<<20)
		if err != nil || len(out) == 0 {
			missing = append(missing, lib.name)
			continue
		}
		libs[lib.name] = out
		if lib.name == "ldqnx.so.2" {
			libs["libc.so.3"] = out
		}
	}
	return libs, missing
}

// deleteBackupsScript permanently removes every installer backup folder
// (AppInstaller-Backup-*). It refuses while an
// install lock exists, because an interrupted install may still need them.
// Live apps in Plugins/ are never touched. Prints one removed path per line,
// or "locked".
const deleteBackupsScript = `root=` + root + `
lock=` + installLock + `
if test -e "$lock" || test -L "$lock"; then echo locked; exit 0; fi
if ! mkdir "$lock"; then echo locked; exit 0; fi
trap 'rm -r "$lock"' 0
trap 'exit 1' HUP INT TERM
for d in "$root"/AppInstaller-Backup-????????????????; do
    if test ! -d "$d" || test -L "$d"; then continue; fi
    rm -rf "$d" && echo "$d"
done
exit 0
`

// deleteBackups runs deleteBackupsScript and checks nothing is left behind.
func deleteBackups(r remote) ([]string, error) {
	out, err := r.runLong(deleteBackupsScript, nil, 64<<10)
	if err != nil {
		return nil, err
	}
	text := strings.TrimSpace(string(out))
	if text == "locked" {
		return nil, because("backupsneeded", errors.New("an install lock is present, so the backups may still be needed. Recover or finish the install first"))
	}
	removed := strings.Fields(text)
	left, err := r.run("for d in "+root+"/AppInstaller-Backup-????????????????; do if test -d \"$d\"; then echo \"$d\"; fi; done", nil, 4096)
	if err != nil {
		return removed, err
	}
	if remaining := strings.TrimSpace(string(left)); remaining != "" {
		names := strings.Fields(remaining)
		return removed, because("backupsleft", errors.New("some backups could not be removed: "+strings.Join(names, ", ")), "count", strconv.Itoa(len(names)))
	}
	return removed, nil
}

type vehicleInput struct {
	Head, Gateway, Local, Version, Fingerprint, DisplayResolution, Password string
	Apps, UninstallApps                                                     []string
	MStrobeCar                                                              string              // mstrobeCars; "" = default
	MShiftRevTop                                                            int                 // mshiftRevRanges; 0 = 8000
	MHDLiveLook                                                             string              // mhdliveLooks; "" = Classic
	Looks                                                                   map[string]string   // app -> look (appLooks)
	NoMBranding                                                             bool                // every app without M branding
	TuneConfirmed                                                           bool                // the BM3 / MGFlasher warning ticked
	MapNames                                                                map[string]mapNames // map_names.go
	Language                                                                appLanguage         // the apps' language; zero = English
	StoreLooks                                                              bool                // the page's App themes switch (app_themes.go)
	looksProgress                                                           func(done, total int64)
}

type inspection struct {
	Version, Result, Fingerprint, Display, Touch string
	// Resolution: the size used, as the page's radio value ("1280x480"), so the page can tick it.
	Resolution        string
	Ready, CanRecover bool
	// OfferRestart: a successful install or uninstall; the page offers "Restart iDrive now" (restart_idrive.go).
	OfferRestart bool
	// Installed: which apps are on the car (installedApps), for the page's "On your car" list and swap pop-ups.
	// nil when unknown; the installer enforces the M Apps rule itself either way.
	Installed []string
	// NewerApps: apps this installer put on the car that the app list in use does not have (recordedApps): the page
	// names them, as it has no row for them.
	NewerApps []string
	// CarLanguage is the language of the apps on the car (carLanguage); "" = not known.
	CarLanguage string
	// FreeMB, TotalMB: free and total space where the apps go, for the bar under My car; 0 = unknown.
	FreeMB, TotalMB int64
	// HddFreeMB, HddTotalMB: the same for the car's hard disk, where the iDrive themes go (themes.go).
	HddFreeMB, HddTotalMB int64
	// ThemesMade: this iDrive version gets iDrive themes; ThemesOnCar: those on the hard disk already (themes.go).
	ThemesMade  bool
	ThemesOnCar []string
	// LooksStored: the apps whose themes this install stored on the hard disk (app_themes.go). LooksProblem, LooksResult:
	// why not, when the switch was on and they were not (the apps themselves are installed); LooksNote: the hard disk
	// stayed writable.
	LooksStored                            []string
	LooksProblem, LooksResult, LooksNote   string
	// Problem: why it failed, as a code the page has plain texts for; Vars fill the blanks (problem.go).
	Problem string
	Vars    map[string]string
	screen  panel
}

// installedCheck lists the plugin folders of the app list's apps that exist on the car.
func installedCheck() string {
	names := make([]string, len(apps))
	for i, p := range apps {
		names[i] = p.name
	}
	return "for a in " + strings.Join(names, " ") + "; do test -d " + root + "/Plugins/$a && echo $a; done; true"
}

// installedApps is which of the app list's apps are on the car; nil if the car could not be asked.
func installedApps(r remoteRunner) []string {
	out, err := r.run(installedCheck(), nil, 1024)
	if err != nil {
		return nil
	}
	names := []string{}
	for _, name := range strings.Fields(string(out)) {
		if slices.ContainsFunc(apps, func(p plugin) bool { return p.name == name }) {
			names = append(names, name)
		}
	}
	return names
}

// carLanguageCheck prints the first line of the apps' language file; English has no file. The car has no head.
const carLanguageCheck = "if test -f " + root + "/ID6-lang.bin; then sed -n 1p " + root + "/ID6-lang.bin; else echo 'ID6LANG1 en'; fi"

// carLanguage is the language code of the apps on the car; "" if it could not be read.
func carLanguage(r remoteRunner) string {
	out, err := r.run(carLanguageCheck, nil, 128)
	if words := strings.Fields(string(out)); err == nil && len(words) == 2 && words[0] == "ID6LANG1" {
		return words[1]
	}
	return ""
}

var firmwarePattern = regexp.MustCompile(`(?i)\bNBTevo_([a-z][0-9]{5}[a-z])\b`)

func firmwareName(text string) string {
	m := firmwarePattern.FindStringSubmatch(text)
	if len(m) == 2 {
		return "NBTevo_" + strings.ToUpper(m[1])
	}
	return ""
}

// sshConnect retries the dial+handshake once more on a transient network
// failure - the reported real-world symptom ("ssh: handshake failed: ...
// i/o timeout") on this car's USB/ENET link is often a one-off hiccup, not a
// dead link, and every install/uninstall/diagnostics action starts here.
// It never retries an authentication or host-key rejection: those are not
// transient, and silently retrying past a changed host key or a wrong
// password would hide a real security decision rather than a flaky cable.
//
// 2026-11-18: install kept failing with "handshake failed ... i/o timeout"
// while Connect, Check compatibility and Pull diagnostics worked - the same
// single connection, so the head unit was simply slow to finish the
// handshake at those moments (the SSH server runs below the HMI's busy
// threads). A handshake changes nothing on the car, so it is always safe to
// wait longer and try again: sshHandshakeLimit per try, sshAttempts tries.
const (
	sshAttempts       = 4
	sshHandshakeLimit = 20 * time.Second
)

func sshConnect(in vehicleInput) (*ssh.Client, net.Conn, string, error) {
	var client *ssh.Client
	var socket net.Conn
	var fingerprint string
	var err error
	started := time.Now()
	for attempt := 1; attempt <= sshAttempts; attempt++ {
		tried := time.Now()
		client, socket, fingerprint, err = sshConnectOnce(in)
		if err != nil {
			logAction("SSH connect %s attempt %d/%d failed after %d ms: %v", in.Head, attempt, sshAttempts, time.Since(tried).Milliseconds(), err)
		} else {
			logAction("SSH connect %s attempt %d/%d ok in %d ms", in.Head, attempt, sshAttempts, time.Since(tried).Milliseconds())
		}
		if err == nil || !transientDialError(err) {
			return client, socket, fingerprint, err
		}
		if attempt == sshAttempts {
			return client, socket, fingerprint, fmt.Errorf("%w (%d tries over %d s: %s)",
				err, sshAttempts, int(time.Since(started).Seconds()), sshRetryHint(err, in.Head))
		}
		time.Sleep(time.Duration(attempt) * time.Second)
	}
	return client, socket, fingerprint, err
}

// sshRetryHint: what to do after the last try. Issue 15: when nothing answered on port 22 at all (a dial failure), the
// usual cause is a wrong head-unit IP, not a slow head unit.
func sshRetryHint(err error, head string) string {
	if strings.Contains(err.Error(), "could not reach head unit SSH") {
		return "nothing answered on SSH port 22 at " + head + "; check the head-unit IP (the main iDrive processor is " +
			usualHead(head) + ") and that your SSH tool shows SSH as enabled"
	}
	return "the head unit accepted the connection but answered too slowly; wait until iDrive has settled, with no app open, and try again"
}

// usualHead says where the main iDrive processor usually is, seen from the network head is on.
func usualHead(head string) string {
	if _, err := usableIP(head); err != nil {
		return "at another address on the Wi-Fi adapter's network; the head unit can have two"
	}
	return "usually 169.254.199.119"
}

// transientDialError reports whether err looks like a network hiccup worth
// retrying (a timeout, reset or refused connection) rather than an auth or
// host-key rejection, which must always surface immediately.
func transientDialError(err error) bool {
	if err == nil {
		return false
	}
	msg := err.Error()
	if strings.Contains(msg, "not confirmed") || strings.Contains(msg, "SSH key changed") ||
		strings.Contains(msg, "unable to authenticate") || strings.Contains(msg, "password") {
		return false
	}
	var netErr net.Error
	if errors.As(err, &netErr) && netErr.Timeout() {
		return true
	}
	return strings.Contains(msg, "i/o timeout") || strings.Contains(msg, "connection reset") ||
		strings.Contains(msg, "connection refused") || strings.Contains(msg, "EOF") ||
		strings.Contains(msg, "could not reach head unit")
}

func sshConnectOnce(in vehicleInput) (*ssh.Client, net.Conn, string, error) {
	config := &ssh.ClientConfig{
		User: "root",
		Config: ssh.Config{
			KeyExchanges: append(append([]string{}, ssh.SupportedAlgorithms().KeyExchanges...),
				"diffie-hellman-group14-sha1", "diffie-hellman-group1-sha1"),
			Ciphers: append(append([]string{}, ssh.SupportedAlgorithms().Ciphers...), "aes128-cbc", "aes256-cbc", "3des-cbc"),
			MACs:    append(append([]string{}, ssh.SupportedAlgorithms().MACs...), "hmac-sha1", "hmac-sha1-96"),
		},
		HostKeyAlgorithms: append(append([]string{}, ssh.SupportedAlgorithms().HostKeys...), "ssh-rsa", "ssh-dss"),
	}
	if in.Fingerprint != "" {
		if in.Password == "" {
			return nil, nil, "", because("nopassword", errors.New("Enter the root SSH password for the connected head unit."))
		}
		config.Auth = []ssh.AuthMethod{ssh.Password(in.Password)}
	}
	var observed string
	config.HostKeyCallback = func(_ string, _ net.Addr, key ssh.PublicKey) error {
		observed = ssh.FingerprintSHA256(key)
		if observed != in.Fingerprint {
			return errors.New("the head unit's SSH key has not been trusted yet")
		}
		return nil
	}
	c, err := enetDial(in.Local, in.Head, "22", 4*time.Second)
	if err != nil {
		return nil, nil, "", fmt.Errorf("could not reach head unit SSH: %w", err)
	}
	_ = c.SetDeadline(time.Now().Add(sshHandshakeLimit))
	conn, channels, requests, err := ssh.NewClientConn(c, net.JoinHostPort(in.Head, "22"), config)
	if err != nil {
		c.Close()
		return nil, nil, observed, err
	}
	return ssh.NewClient(conn, channels, requests), c, observed, nil
}

type remote struct {
	client *ssh.Client
	socket net.Conn
}

type bounded struct {
	data  bytes.Buffer
	limit int
}

func (b *bounded) Write(p []byte) (int, error) {
	if b.data.Len()+len(p) > b.limit {
		return 0, fmt.Errorf("the car answered with more than the %d bytes expected; the answer was cut off. Pull "+
			"diagnostics and send them", b.limit)
	}
	return b.data.Write(p)
}

func (r remote) run(cmd string, input []byte, limit int) ([]byte, error) {
	return r.runDeadline(cmd, input, limit, commandTimeout(len(input), limit))
}

// commandTimeout: 8 s, plus 1 s per 32 KiB sent or read back. A flat 8 s cut off the 10 MB MTools screen pack on
// a slower link (2026-12-11), which SSH reports as "remote command exited without exit status or exit signal".
// 1 s per 128 KiB still cut off a phone's link at about 60 KB/s on a 1 MB read-back, shown as a lost car (2026-12-25).
func commandTimeout(input, limit int) time.Duration {
	return 8*time.Second + time.Duration((input+limit)/(32*1024))*time.Second
}

// runLong is for commands that legitimately take longer than the normal
// 8-second budget, such as the multi-part diagnostics sweep (sloginfo,
// several ldd calls, pidin, mount, df all in one session) - especially on
// a car that's already under stress from whatever is being diagnosed.
// Without this, the SSH transport's own deadline fires mid-command and
// surfaces as a generic "remote command exited without exit status or
// exit signal" error that has nothing to do with the actual problem.
func (r remote) runLong(cmd string, input []byte, limit int) ([]byte, error) {
	return r.runDeadline(cmd, input, limit, 45*time.Second)
}

// downloadTimeout is for reading a whole file back from the car: runLong's 45 s, or what run gives a file that size
// when that is more (a 32 MB crash dump cannot come back in a flat 45 s).
func downloadTimeout(limit int) time.Duration { return max(45*time.Second, commandTimeout(0, limit)) }

func (r remote) runDownload(cmd string, limit int) ([]byte, error) {
	return r.runDeadline(cmd, nil, limit, downloadTimeout(limit))
}

// runDownload reads a file of up to limit bytes back from the car (downloadTimeout); a runner without it uses runLong.
func runDownload(r remoteRunner, cmd string, limit int) ([]byte, error) {
	if d, ok := r.(interface {
		runDownload(string, int) ([]byte, error)
	}); ok {
		return d.runDownload(cmd, limit)
	}
	return runMutation(r, cmd, nil, limit)
}

// installedRecord is a file on the car with the name of every app this installer published, one a line. "Remove all
// apps" also removes the ones the app list in use does not have (installed from a newer list, then gone back to an
// older one); an app is never taken for ours by its folder name alone, as other installers share Plugins/.
const installedRecord = root + "/AppInstaller-apps"

const recordedAppsCheck = "cat " + installedRecord + " 2>/dev/null; true"

// recordedApps is installedRecord's apps that the app list in use does not have; none if it cannot be read.
func recordedApps(r remoteRunner) []string {
	out, err := r.run(recordedAppsCheck, nil, 4096)
	if err != nil {
		return nil
	}
	var names []string
	for _, name := range strings.Split(string(out), "\n") { // a whole line, or it is no name
		listed := slices.ContainsFunc(apps, func(p plugin) bool { return p.name == name })
		if appNamePattern.MatchString(name) && !listed && !slices.Contains(names, name) {
			names = append(names, name)
		}
	}
	return names
}

func (r remote) runDeadline(cmd string, input []byte, limit int, timeout time.Duration) ([]byte, error) {
	_ = r.socket.SetDeadline(time.Now().Add(timeout))
	s, err := r.client.NewSession()
	if err != nil {
		return nil, err
	}
	defer s.Close()
	out, stderr := bounded{limit: limit}, bounded{limit: 2048}
	s.Stdin = bytes.NewReader(input)
	s.Stdout, s.Stderr = &out, &stderr
	started := time.Now()
	if err = s.Run(cmd); err != nil {
		took := time.Since(started)
		limitHit := ""
		if took >= timeout-500*time.Millisecond {
			limitHit = " (reached the time limit)"
		}
		detail := strings.TrimSpace(stderr.data.String())
		// What failed, how long it ran and with how much data: enough to tell a dropped link from a car-side error.
		logAction("CAR COMMAND FAILED after %d ms of %d s%s, %d bytes sent, %d read: %q: %v; car said: %q",
			took.Milliseconds(), int(timeout.Seconds()), limitHit, len(input), out.data.Len(), firstLine([]byte(cmd)), err, detail)
		err = timeLimitError(err, limitHit != "", out.data.Len())
		if detail != "" {
			return out.data.Bytes(), fmt.Errorf("%w: %s", err, detail)
		}
		return out.data.Bytes(), err
	}
	return out.data.Bytes(), nil
}

// timeLimitError: the time ran out while the car was still sending, so the link is slow, not gone (2026-12-25).
func timeLimitError(err error, limitHit bool, read int) error {
	if limitHit && read > 0 {
		return because("slowlink", err)
	}
	return err
}

// firstLine is the first line of b, at most 160 characters, for logs and messages.
func firstLine(b []byte) string {
	line, _, _ := strings.Cut(strings.TrimSpace(string(b)), "\n")
	if len(line) > 160 {
		line = line[:160] + "…"
	}
	return line
}

const appFramework = "libAppFramework.A.so"
const coreFramework = "libCoreFramework.A.so"

type frameworkPair struct{ app, core string }

// profiles, captureOnly and approvedFrameworkPair are in profiles.go.

type remoteRunner interface {
	run(cmd string, input []byte, limit int) ([]byte, error)
}

// j5Refusal: the head unit has two QNX 6.5.0 ARM processors. iDrive and its files are on the main one (hu-omap,
// usually 169.254.199.119); the J5 co-processor (hu-jacinto, 169.254.199.99) has none of them. Two reports on
// 2026-12-09 (Y21432J, Q18491I) had the installer on the J5, and a test car gives the same error on .99. Every
// action except Pull diagnostics stops here on the J5, before anything (even the remount) is done.
// j5Address is the J5 co-processor on the car's 169.254 network: never the gateway (issue 66, a saved gateway-ip.txt held it).
const j5Address = "169.254.199.99"

func j5Refusal(r remoteRunner, head string) (string, bool) {
	info, err := r.run("uname -a", nil, 1024)
	if err != nil {
		return "", false
	}
	text := string(info)
	if !strings.Contains(text, "hu-jacinto") && !strings.Contains(text, "J5_Evo") {
		return "", false
	}
	return "This address (" + head + ") is the head unit's J5 co-processor (hu-jacinto), not the main iDrive processor, " +
		"so iDrive's files are not there. Set the head-unit IP to the main processor's address (" + usualHead(head) + ") " +
		"and check again. If SSH is refused there, your SSH tool has opened SSH on the J5 only.", true
}

func inspect(r remoteRunner, in vehicleInput, gatewayCheck func(string, string) (string, error)) inspection {
	result := inspection{Fingerprint: in.Fingerprint}
	versionFile, _ := r.run("cat /opt/sys/etc/nbt_version.txt", nil, 1024)
	detected := firmwareName(string(versionFile))
	entered := firmwareName(in.Version)
	// The car's own version file fills the version in; it is not always readable over SSH, so a typed one still works.
	if in.Version == "" && detected != "" {
		entered, in.Version = detected, detected
	}
	// No version at all (China cars show none, issue 108) is fine: the framework files below decide.
	if in.Version != "" && !strings.EqualFold(in.Version, entered) {
		result.Problem = "badversion"
		result.Result = "Enter the full NBTevo code shown on iDrive."
		return result
	}
	if detected != "" && entered != "" && entered != detected {
		result.Version = detected
		result.Problem, result.Vars = "wrongversion", vars("version", detected)
		result.Result = "The entered version differs from the version reported over SSH."
		return result
	}
	result.Version = entered
	if msg, onJ5 := j5Refusal(r, in.Head); onJ5 {
		result.Problem = "wrongpart"
		result.Result = msg
		return result
	}
	info, err := r.run("uname -a", nil, 1024)
	platform := strings.Fields(string(info))
	if err != nil || len(platform) < 4 || platform[0] != "QNX" || platform[2] != "6.5.0" || platform[len(platform)-1] != "armle" {
		result.Problem = "notidrive"
		if err != nil && connectionLost(err) {
			result.Problem = "readfail"
		}
		result.Result = "The head unit must report QNX 6.5.0 ARM."
		return result
	}
	// Accept the car when both framework files match an approved pair (profiles.go), whatever
	// firmware name it reports.
	var actual frameworkPair
	for _, framework := range []struct {
		name string
		hash *string
	}{{appFramework, &actual.app}, {coreFramework, &actual.core}} {
		raw, err := r.run("cat /opt/hmi/ID5/lib/"+framework.name, nil, 4<<20)
		if err != nil {
			// Show the car's own reason (a Y21432J report, 2026-12-09: SSH and uname worked, only this read failed).
			result.Problem = "readfail"
			result.Result = "Could not read " + framework.name + " over SSH (" + err.Error() + "). Check the head-unit IP and temporary SSH access."
			return result
		}
		*framework.hash = digest(raw)
	}
	if !approvedFrameworkPair(actual) {
		profile, listed := profiles[result.Version]
		switch {
		case result.Version == "":
			result.Problem = "noversion"
			result.Result = "Could not read the iDrive version from the car, and its framework files are not an approved pair. Installation is disabled."
		case listed && actual == profile && captureOnly[result.Version]:
			result.Problem, result.Vars = "untested", vars("version", result.Version)
			result.Result = result.Version + " matches submitted framework fingerprints but has not been checked to run these apps yet. Installation is disabled."
		case listed:
			name := coreFramework
			if actual.app != profile.app {
				name = appFramework
			}
			result.Problem, result.Vars = "otherfiles", vars("version", result.Version)
			result.Result = "The on-car framework fingerprint for " + name + " differs from the listed profile for " + result.Version + ". Installation is disabled."
		default:
			result.Problem, result.Vars = "unsupported", vars("version", result.Version)
			result.Result = result.Version + " has no approved framework pair. Installation is disabled."
		}
		return result
	}
	display, err := r.run(screenCommand, nil, 8192)
	if result.screen = readPanel(display); result.screen == (panel{}) {
		logAction("screen size not known: %v: %s", err, firstLine(display))
	}
	result.Display = result.screen.String()
	// A tested size the car reports is used as it is; any other size the user picks, as it is experimental.
	if in.DisplayResolution == "" && result.screen.automatic() {
		in.DisplayResolution = fmt.Sprintf("%dx%d", result.screen.width, result.screen.height)
	}
	if in.DisplayResolution != "" {
		selected := manualPanel(in.DisplayResolution)
		if !selected.supported() {
			result.Problem = "badscreen"
			result.Result = "Choose a supported manual resolution. Custom layouts require 800–1920 pixels wide, 480–720 high, and an aspect ratio between 5:3 and 3:1."
			return result
		}
		if result.screen != (panel{}) && result.screen != selected {
			result.Problem, result.Vars = "wrongscreen", vars("screen", result.Display)
			result.Result = "The chosen resolution differs from the active iDrive resolution (" + result.Display + "). Choose that resolution."
			return result
		}
		result.screen = selected
		result.Resolution = in.DisplayResolution
		result.Display = result.screen.String()
		if !selected.automatic() {
			result.Display += " · Experimental layout"
		}
	} else {
		result.Problem = "screen"
		result.Result = "Choose the iDrive display resolution, then check compatibility again."
		return result
	}
	coding, _ := r.run(`for f in /var/opt/conn/carplay/carplay.ini /fs/sda1/opt/conn/carplay/carplay.ini; do if test -r "$f"; then sed -n '/^#Coded is:/p' "$f"; break; fi; done`, nil, 1024)
	result.Touch = "Touch coding unknown. Use the iDrive controller to navigate."
	if touchCoding.Match(coding) {
		result.Touch = "Touch coded for factory CarPlay. Tap behavior in the gauge menus needs a parked check."
	}
	// Without a gateway address the car's apps find the gateway themselves (gatewayForCar).
	if in.Gateway != "" {
		if _, err := carAddr(in.Gateway); err != nil || in.Gateway == in.Head {
			result.Problem = "gateway"
			result.Result = "Enter separate head unit and diagnostic gateway ENET addresses, or leave the gateway empty."
			return result
		}
		if in.Gateway == j5Address {
			result.Problem = "gateway"
			result.Result = "The gateway address (" + j5Address + ") is the head unit's J5 co-processor, not the diagnostic gateway. Use Find car or leave the gateway empty."
			return result
		}
		hu, err := gatewayCheck(in.Local, in.Gateway)
		if err != nil {
			result.Problem = "gateway"
			result.Result = "Could not reach the diagnostic gateway on port 6801. Check the gateway IP and the ENET cable or Wi-Fi connection, or leave the gateway empty."
			return result
		}
		// Outside the car's own 169.254 network this can be the J5's address, and j5Refusal has checked the processor.
		if _, err := usableIP(in.Head); err == nil && hu != "" && hu != in.Head {
			result.Problem = "gateway"
			result.Result = "The gateway reports a different head unit IP. Check the ENET cable or Wi-Fi connection."
			return result
		}
	}
	if _, err := r.run(writableCheck, nil, 128); err != nil {
		result.Problem = "readonly"
		if connectionLost(err) {
			result.Problem = "readfail"
		}
		result.Result = "The ID5 folder is not writable, so plugins cannot be installed."
		return result
	}
	result.Installed = installedApps(r)
	result.NewerApps = recordedApps(r)
	result.CarLanguage = carLanguage(r)
	result.FreeMB, result.TotalMB = carSpace(r)
	result.HddFreeMB, result.HddTotalMB = spaceOf(r, hddSpaceScript)
	result.ThemesMade, result.ThemesOnCar = slices.Contains(themeIDrives, result.Version), themesOnCar(r)
	// Full review M3a: a leftover lock is shown at Check, not only after Install is pressed.
	if lock, err := r.run(installLockCheck, nil, 512); err == nil && strings.TrimSpace(string(lock)) == "locked" {
		if state, report, err := inspectInstallLock(r, ""); err == nil {
			result.CanRecover = state == "staged-only"
			result.Problem = "leftoverbig" // the page shows a box only for a Problem; the apps can still be chosen (Ready)
			if result.CanRecover {
				result.Problem = "leftover"
			}
			result.Result = lockAdvice(result.CanRecover) + "\n\n" + report
			result.Ready = true
			return result
		}
	}
	result.Result = "Frameworks matched. MCodes, MBoost, MHDLive, MShift and MStrobe are ready for a parked preview."
	result.Ready = true
	return result
}

func digest(b []byte) string { sum := sha256.Sum256(b); return hex.EncodeToString(sum[:]) }

// mAppsMembers are the apps M Apps holds. The car has M Apps or any of these, never both (2026-12-07):
// installing one side moves the other side's plugin folders aside in the same publication (displacedApps). Their
// settings files (appExtraFiles) are the same paths for both sides, so they stay where they are.
var mAppsMembers = []string{"MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"}

// tuneApps change a tune's live settings: a car runs one tune, so installing one moves the other tune apps' plugin
// folders aside (displacedApps, oneTuneApps), and two together are refused. They are installed only when the user ticked the warning
// "Needs a bootmod3 CustomROM / MG Flasher Custom Code 7.3-7.3.4..." (design 5.5).
var tuneApps = []string{"BM3", "MGFlasher"}

// oneTuneApps are each for another tune (2026-12-27): MHDLive joins the "one per car" half of the rule above.
// Not the warning tick, whose text is about bootmod3 and MG Flasher, and not "Install everything", which keeps MHDLive.
var oneTuneApps = []string{"MHDLive", "BM3", "MGFlasher"}

// oneTuneApp refuses more than one of oneTuneApps, naming them, and returns the one chosen ("" = none).
func oneTuneApp(selected []plugin) (string, error) {
	var chosen []string
	for _, app := range selected {
		if slices.Contains(oneTuneApps, app.name) {
			chosen = append(chosen, app.name)
		}
	}
	switch len(chosen) {
	case 0:
		return "", nil
	case 1:
		return chosen[0], nil
	case 2:
		return "", errors.New(chosen[0] + " and " + chosen[1] + " can't both be installed: a car runs one tune. Choose the app for your car's tune")
	}
	return "", errors.New(strings.Join(chosen[:len(chosen)-1], ", ") + " and " + chosen[len(chosen)-1] +
		" can't all be installed: a car runs one tune. Choose the app for your car's tune")
}

// tuneAppsAllowed refuses more than one of oneTuneApps, and BM3 or MGFlasher without the confirmation tick.
func tuneAppsAllowed(selected []plugin, confirmed bool) error {
	chosen, err := oneTuneApp(selected)
	if err != nil {
		return err
	}
	if slices.Contains(tuneApps, chosen) && !confirmed {
		return errors.New(chosen + " needs the tune warning ticked to confirm: it is only for a car with that tune")
	}
	return nil
}

// displacedApps are the installed plugin folders an install of selected replaces: the five for M Apps, M Apps for
// any of the five, the other two of oneTuneApps for one of them. Choosing both sides is refused.
func displacedApps(selected []plugin) ([]string, error) {
	mapps, member := false, false
	for _, app := range selected {
		if app.name == "MApps" {
			mapps = true
		} else if slices.Contains(mAppsMembers, app.name) {
			member = true
		}
	}
	var displaced []string
	switch {
	case mapps && member:
		return nil, errors.New("M Apps already contains MShift, MBoost, MTemps, MLaunch and MStrobe: choose M Apps or those apps, not both")
	case mapps:
		displaced = append(displaced, mAppsMembers...)
	case member:
		displaced = append(displaced, "MApps")
	}
	// A car runs one tune: installing one of oneTuneApps moves the other two aside.
	chosen, err := oneTuneApp(selected)
	if err != nil {
		return nil, err
	}
	for _, name := range oneTuneApps {
		if chosen != "" && name != chosen {
			displaced = append(displaced, name)
		}
	}
	return displaced, nil
}

type manifest struct {
	Name      string `xml:"name"`
	Connector string `xml:"config>dependencies>pluginAppConnector>id"`
}

var pluginPath = regexp.MustCompile(`^/var/opt/hmi/data/ID5/Plugins/[A-Za-z0-9_.+/-]+\.manifest$`)

// checkConnectors refuses when another plugin already uses the connector of an app being installed. Only the
// chosen apps are checked: a clash with an app we are not installing is not this install's problem (2026-12-09).
func checkConnectors(r remoteRunner, selected []plugin) error {
	list, err := r.run("find "+root+"/Plugins -name '*.manifest' -type f", nil, 32768)
	if err != nil {
		return fmt.Errorf("could not list the apps already on the car (looking for *.manifest in %s/Plugins): %w. "+
			"Restart iDrive and try again; if it repeats, pull diagnostics", root, err)
	}
	for _, path := range strings.Fields(string(list)) {
		if !pluginPath.MatchString(path) || strings.Contains(path, "..") {
			return fmt.Errorf("the car has an app file at an unexpected place: %q (only %s/Plugins/<App>/<App>.manifest is "+
				"expected). Nothing was changed; remove that folder or pull diagnostics and send them", path, root)
		}
		raw, err := r.run("cat "+path, nil, 65536)
		if err != nil {
			return err
		}
		var m manifest
		if err = xml.Unmarshal(raw, &m); err != nil {
			return because("damagedapp", fmt.Errorf("the app file %s on the car is damaged or not an app manifest (%v). Nothing was changed; "+
				"remove that app with Uninstall everything, or pull diagnostics and send them", path, err), "other", strings.TrimSuffix(path[strings.LastIndex(path, "/")+1:], ".manifest"))
		}
		if slices.ContainsFunc(selected, func(a plugin) bool { return m.Name == a.name && path == root+"/Plugins/"+a.name+"/"+a.name+".manifest" }) {
			continue // this install replaces it, and with it its slot
		}
		for _, app := range selected {
			if strings.TrimSpace(m.Connector) == app.connector {
				return because("clash", fmt.Errorf("%s cannot be installed: another app on the car (%s, name %q) already uses its iDrive "+
					"slot %s. Uninstall that app first, then install %s again", displayName(app.name), path, m.Name,
					app.connector, displayName(app.name)), "app", displayName(app.name), "other", m.Name)
			}
		}
	}
	return nil
}

// selectedApps filters the known app list down to the names the user
// checked in the UI. An empty selection means "all apps" (keeps old
// clients and the recover flow, which never sends Apps, working as before);
// that is the five separate apps, not M Apps (2026-12-07).
func selectedApps(names []string) ([]plugin, error) {
	if len(names) == 0 {
		var all []plugin
		for _, app := range apps {
			if app.name != "MApps" && !slices.Contains(tuneApps, app.name) && !app.needsNewerInstaller() {
				all = append(all, app)
			}
		}
		return all, nil
	}
	wanted := make(map[string]bool, len(names))
	for _, name := range names {
		wanted[name] = true
	}
	var selected []plugin
	for _, app := range apps {
		if wanted[app.name] {
			if app.needsNewerInstaller() {
				return nil, because("newerinstaller", fmt.Errorf("%s needs a newer installer", displayName(app.name)), "app", displayName(app.name))
			}
			selected = append(selected, app)
			delete(wanted, app.name)
		}
	}
	if len(wanted) != 0 {
		var unknown []string
		for name := range wanted {
			unknown = append(unknown, name)
		}
		slices.Sort(unknown)
		return nil, because("newerinstaller", fmt.Errorf("this installer has no app called %s; untick it or download the newest installer",
			strings.Join(unknown, ", ")), "app", strings.Join(unknown, ", "))
	}
	if len(selected) == 0 {
		return nil, errors.New("choose at least one app to install")
	}
	return selected, nil
}

// installLockCheck prints "locked" while an install or uninstall lock exists.
const installLockCheck = "if test -e " + installLock + " || test -L " + installLock + "; then echo locked; fi"

// lockAdvice says what a leftover lock means and the way out, at Check and when Install is refused.
func lockAdvice(canRecover bool) string {
	if canRecover {
		return "An earlier install or uninstall left its lock behind without leaving any app half-changed. " +
			"Press \"Clean up and install\" (below this report) to clean up and install."
	}
	return "An earlier install or uninstall stopped part way and needs review before anything else is changed " +
		"(no automatic recovery for this case). The way out is Uninstall: it takes the lock over, puts back what " +
		"it can and keeps the removed apps and their settings in a backup folder on the car. Then install again."
}

// publishedUnchecked: the apps were published (live), but the read-back after it did not finish (full review M3d).
type publishedUnchecked struct{ err error }

func (e *publishedUnchecked) Error() string {
	return "The apps were installed, but the final check of the installed files did not finish (" + e.err.Error() +
		"). Press Install again to check them; nothing needs to be undone."
}
func (e *publishedUnchecked) Unwrap() error { return e.err }

type blockedInstall struct {
	report     string
	canRecover bool
}

func (e *blockedInstall) Error() string {
	return "The install lock already exists.\n\n" + e.report
}

// The lock remains held through staging, publication and final readback.
func claimLock(r remoteRunner) error {
	_, err := r.run("mkdir "+installLock, nil, 512)
	return err
}
func releaseLock(r remoteRunner) {
	_, _ = r.run(`lock=`+installLock+`
if test ! -e "$lock" && test ! -L "$lock"; then exit 0; fi
test -d "$lock" && test ! -L "$lock" || exit 1
for p in "$lock"/* "$lock"/.[!.]* "$lock"/..?*; do
    if test -e "$p" || test -L "$p"; then exit 1; fi
done
rm -r "$lock"`, nil, 512)
}

// mtoolsBusyCheck prints "busy" while one of MTools' tools that change iDrive's files runs (Restart's check too).
const mtoolsBusyCheck = "if pidin 2>/dev/null | grep -qE '" + mtoolsToolsPattern + "'; then echo busy; fi"
const mtoolsToolsPattern = "mtools-picture-qnx|mtools-accent-qnx|mtools-theme-qnx|mtools-look-qnx"

// runLonger is for the uninstall script: MTools' three restore tools can outrun runLong's 45 s (full review S3).
func runLonger(r remoteRunner, command string, input []byte, limit int) ([]byte, error) {
	if long, ok := r.(interface {
		runDeadline(string, []byte, int, time.Duration) ([]byte, error)
	}); ok {
		return long.runDeadline(command, input, limit, 120*time.Second)
	}
	return runMutation(r, command, input, limit)
}

func runMutation(r remoteRunner, command string, input []byte, limit int) ([]byte, error) {
	if long, ok := r.(interface {
		runLong(string, []byte, int) ([]byte, error)
	}); ok {
		return long.runLong(command, input, limit)
	}
	return r.run(command, input, limit)
}

// Retention only prunes an older app backup when this transaction replaces it.
// In-progress folders have no complete marker and are never cleanup candidates.
func backupRetentionScript(tx string, selected []plugin) []byte {
	if len(selected) == 0 {
		selected = apps
	}
	var body strings.Builder
	fmt.Fprintf(&body, "tx=%s\n: > \"$tx/complete\" || exit 1\n", tx)
	body.WriteString("for d in " + root + "/AppInstaller-Backup-????????????????; do\n")
	body.WriteString(`test "$d" = "$tx" && continue
test -d "$d" && test ! -L "$d" && test -f "$d/complete" || continue
`)
	for _, app := range selected {
		fmt.Fprintf(&body, `if test -d "$tx/old-%[1]s" || test -d "$tx/removed-%[1]s"; then
    rm -rf "$d/old-%[1]s" "$d/removed-%[1]s" "$d/settings-%[1]s"
fi
`, app.name)
	}
	body.WriteString(`keep=0
for p in "$d"/old-* "$d"/removed-* "$d"/settings-*; do
    if test -e "$p" || test -L "$p"; then keep=1; fi
done
if test "$keep" = 0; then rm -rf "$d"; fi
done
`)
	return []byte(body.String())
}

// clearHalfUploadsScript removes other transactions that never reached publication: they hold nothing but new-*
// folders, the staged language file and the helper (full review S2: every failed upload used to stay for ever). Run
// only while this install holds the lock, so no other install can be staging into one of them.
func clearHalfUploadsScript(tx string) []byte {
	return []byte(`tx=` + tx + `
for d in ` + root + `/AppInstaller-Backup-????????????????; do
    test "$d" = "$tx" && continue
    test -d "$d" && test ! -L "$d" || continue
    only=1
    for p in "$d"/* "$d"/.[!.]* "$d"/..?*; do
        test -e "$p" || test -L "$p" || continue
        case "${p##*/}" in new-*|ID6-lang.bin|` + fileOpsName + `) ;; *) only=0;; esac
    done
    if test "$only" = 1; then rm -rf "$d"; fi
done
`)
}

// freeSpaceScript prints the free and the total KB where the apps go, or nothing. QNX df, as savediag reads it: one
// line in 512-byte blocks ending total, used, available, capacity, mount.
const freeSpaceScript = `set -- $(df ` + root + spaceScriptTail

const spaceScriptTail = ` 2>/dev/null)
test $# -ge 5 || exit 0
while test $# -gt 5; do shift; done
case "$1$3" in ''|*[!0-9]*) exit 0;; esac
echo $(($3 / 2)) $(($1 / 2))
`

// carSpace is the car's free and total MB for the page's bar under My car; 0, 0 when df can't be read.
func carSpace(r remoteRunner) (freeMB, totalMB int64) { return spaceOf(r, freeSpaceScript) }

// spaceOf runs freeSpaceScript or the hard disk's (themes.go hddSpaceScript).
func spaceOf(r remoteRunner, script string) (freeMB, totalMB int64) {
	out, err := r.run(script, nil, 128)
	f := strings.Fields(string(out))
	if err != nil || len(f) != 2 {
		return 0, 0
	}
	free, err1 := strconv.ParseInt(f[0], 10, 64)
	total, err2 := strconv.ParseInt(f[1], 10, 64)
	if err1 != nil || err2 != nil {
		return 0, 0
	}
	return free / 1024, total / 1024
}

// roomCheck refuses an install the car has no room for (full review S2). The old apps are moved aside, not copied,
// so the extra space needed is the new apps once, plus 10 MB to spare. A df that cannot be read lets it go ahead.
func roomCheck(r remoteRunner, selected []plugin) error {
	out, err := r.run(freeSpaceScript, nil, 128)
	f := strings.Fields(string(out))
	if err != nil || len(f) == 0 {
		return nil
	}
	freeKB, convErr := strconv.ParseInt(f[0], 10, 64)
	if convErr != nil {
		return nil
	}
	var size int64
	for _, app := range selected {
		files, _ := fs.ReadDir(bundled, "payload/"+app.name)
		for _, file := range files {
			if info, err := file.Info(); err == nil {
				size += info.Size()
			}
		}
	}
	needKB := size/1024 + 10*1024
	if freeKB < needKB {
		return because("space", fmt.Errorf("not enough free space on the car: %d MB free, about %d MB needed. Press Delete backups "+
			"or uninstall apps you do not use, then try again", freeKB/1024, needKB/1024+1), "free", strconv.FormatInt(freeKB/1024, 10), "need", strconv.FormatInt(needKB/1024+1, 10))
	}
	return nil
}

func pruneBackups(r remoteRunner, tx string, selected []plugin) {
	_, _ = runMutation(r, "/bin/sh -s", backupRetentionScript(tx, selected), 2048)
}

// mstrobeCars are the car pictures MStrobe can draw (2026-12-09): users can change the
// picture depending on what car they have, but the M240i picture stays as the default. The default is
// MStrobe as built; each other car has its own three files in payload/mstrobe-cars/<car>/
// (native/tools/make_mstrobe_cars.py), swapped in for MStrobe's and M Apps' own.
var mstrobeCars = []string{"M240i", "M140i", "M2_Competition", "M3_Competition", "M4_Competition", "M5_Competition",
	"M6_Competition", "7_Series_750i"}

// mstrobeBadge is what MStrobe's Morse Badge pattern spells for the chosen car (plan 2026-12-12-mstrobe-patterns):
// written as MStrobe-badge next to MStrobe's and M Apps' mstrobe-qnx, like gateway-ip.txt.
func mstrobeBadge(car string) string {
	switch car {
	case "", "M240i":
		return "M240I"
	case "7_Series_750i":
		return "750I"
	}
	return strings.ToUpper(strings.TrimSuffix(car, "_Competition"))
}

const mstrobeCarsDir = "payload/mstrobe-cars"

// mstrobeCarFiles swaps the chosen car's pictures into an app's files: MStrobe's images zip and pack, or M Apps'
// MStrobe pack; with noM the same car's files without the M (native/tools/make_nom_current.py). In another look only
// the car's pictures change, in the look's own pack. Other apps, and the default car ("" or "M240i"), are left as they are.
func mstrobeCarFiles(app, car, look string, noM bool, files map[string][]byte) error {
	if car == "" || car == mstrobeCars[0] {
		return nil
	}
	if !slices.Contains(mstrobeCars, car) {
		return errors.New("unknown MStrobe car picture: " + car)
	}
	var names []string
	switch app {
	case "MStrobe":
		names = []string{"MStrobe_ALL_Images.zip", "MStrobe_screen.pak"}
		if customLook(look) {
			names = names[:1]
			patch, err := fs.ReadFile(bundled, looksDir+"mstrobe-cars/"+car+"/"+look+"_patch.pak")
			if err == nil {
				files["MStrobe_screen.pak"], err = swapPictures(files["MStrobe_screen.pak"], patch)
			}
			if err != nil {
				return because("badinstaller", fmt.Errorf("MStrobe: the %s car picture for the %s look is missing or damaged in this installer (%w); download the installer again", car, look, err))
			}
		}
	case "MApps":
		names = []string{"MApps_MStrobe_screen.pak"}
	default:
		return nil
	}
	dir := mstrobeCarsDir
	if noM {
		dir = looksDir + "mstrobe-cars"
	}
	for _, name := range names {
		if _, ok := files[name]; !ok {
			return because("badinstaller", fmt.Errorf("MStrobe's %s is missing from this installer; download the installer again", name))
		}
		data, err := fs.ReadFile(bundled, dir+"/"+car+"/"+name)
		if err != nil {
			return fmt.Errorf("MStrobe car picture %s: %w", car, err)
		}
		files[name] = data
	}
	return nil
}

// mhdliveLooks are MHDLive's full-screen looks (2026-12-11):
// Classic is MHDLive as built; V2 swaps in its page and picture pack from payload/mhdlive-v2/
// (native/tools/make_mhd_v2.py) before the page is scaled.
var mhdliveLooks = []string{"Classic", "V2"}

const mhdliveV2Dir = "payload/mhdlive-v2"

// Looks for every app (2026-12-20): payload/looks/<App>/<Look>/ holds the files a look swaps in
// (native/tools/make_design_pack.py), and <Look>-noM/ the same without M branding; Current-noM/ is the app as built
// without the M logo (native/tools/make_nom_current.py). appLooks is what the installer offers: "Current" first.
const looksDir = "payload/looks/"

func appLooks(app string) []string {
	if app == "MHDLive" {
		return mhdliveLooks
	}
	looks := []string{"Current"}
	entries, _ := fs.ReadDir(bundled, looksDir+app)
	for _, e := range entries {
		if n := e.Name(); e.IsDir() && n != "Current" && !strings.HasSuffix(n, "-noM") {
			looks = append(looks, n)
		}
	}
	if len(looks) == 1 {
		return nil
	}
	return looks
}

// payloadPath is where an app's file comes from: the chosen look's folder (without M branding: its -noM folder,
// then the app's Current-noM folder) when it has the file, MHDLive's V2 folder for its page and pack, else the app's
// payload folder.
func payloadPath(app, name, look string, noM bool) string {
	if app == "MHDLive" && look == "V2" && (name == "MHDLive.xml" || name == "MHDLive_screen.pak") {
		return mhdliveV2Dir + "/" + name
	}
	var dirs []string
	custom := look != "" && look != "Current" && app != "MHDLive"
	if custom && noM {
		dirs = append(dirs, look+"-noM")
	}
	if custom {
		dirs = append(dirs, look) // before Current-noM: a menu app's -noM folder only has a patch for the look's screen
	}
	if noM {
		dirs = append(dirs, "Current-noM")
	}
	for _, d := range dirs {
		if _, err := fs.Stat(bundled, looksDir+app+"/"+d+"/"+name); err == nil {
			return looksDir + app + "/" + d + "/" + name
		}
	}
	return "payload/" + app + "/" + name
}

// mBrandedName matches our apps' names with the M (MBoost...) as whole words; noMBrandingXML drops the M from them in
// every text of an app's iDrive pages (the My Vehicle entry, titles, buttons). BMW's own names (M Drive, M1) stay.
var mBrandedName = regexp.MustCompile(`\bM ?(Boost|Shift|Temps|Launch|Strobe|Codes|Service|Tools|Hybrid|Apps)\b|\bM(Drive|xDrive|DPF|Tyres)\b`)
var xmlText = regexp.MustCompile(`text="[^"]*"`)

func noMBrandingXML(data []byte) []byte {
	return xmlText.ReplaceAllFunc(data, func(attr []byte) []byte { return mBrandedName.ReplaceAll(attr, []byte("$1$2")) })
}

func install(r remoteRunner, gateway string, screen panel, recoverLock bool, selected []plugin) (string, error) {
	return installWithChoices(r, gateway, screen, recoverLock, selected, "", "")
}

// installWithCar is install with MStrobe's car picture chosen in the installer (mstrobeCars; "" = the default).
func installWithCar(r remoteRunner, gateway string, screen panel, recoverLock bool, selected []plugin,
	car string) (string, error) {
	return installWithChoices(r, gateway, screen, recoverLock, selected, car, "")
}

// gatewayForCar is the gateway address to save for the car's own apps. They only know the car's 169.254 network, so a
// Wi-Fi adapter's own range (issue 66) means nothing to them: keep an address saved earlier over the cable, or save
// none, and the apps look for the gateway themselves or use MOST (diagnostic_worker.h, installed_gateway).
func gatewayForCar(r remoteRunner, gateway string) string {
	if _, err := usableIP(gateway); err == nil && gateway != j5Address {
		return gateway
	}
	saved, _ := r.run("cat "+root+"/Plugins/*/gateway-ip.txt 2>/dev/null", nil, 4096)
	for _, line := range strings.Fields(string(saved)) {
		if _, err := usableIP(line); err == nil && line != j5Address {
			return line
		}
	}
	return ""
}

// installWithChoices is install with MStrobe's car picture and MHDLive's look (mhdliveLooks; "" = Classic).
func installWithChoices(r remoteRunner, gateway string, screen panel, recoverLock bool, selected []plugin,
	car, look string) (string, error) {
	return installWithLooks(r, gateway, screen, recoverLock, selected, car, map[string]string{"MHDLive": look}, false, 0)
}

// installWithLooks is install with MStrobe's car picture, each app's look (appLooks; "" = the first), with noM
// every app without M branding, and MShift's rev range (mshiftRevRanges; 0 = 8000, as built).
func installWithLooks(r remoteRunner, gateway string, screen panel, recoverLock bool, selected []plugin,
	car string, looks map[string]string, noM bool, revTop int) (string, error) {
	return installWithLanguage(r, gateway, screen, recoverLock, selected, car, looks, noM, revTop, appLanguage{})
}

// appFiles are the files an install sends for one app, by name, with every choice made in the installer put in: the
// look, M branding, MStrobe's car, MShift's rev range and the language.
func appFiles(app plugin, gateway string, screen panel, car, look string, noM bool, revTop int, lang appLanguage) (map[string][]byte, error) {
	files, err := fs.ReadDir(bundled, "payload/"+app.name)
	if err != nil {
		return nil, because("", err, "app", displayName(app.name))
	}
	filesData := map[string][]byte{"gateway-ip.txt": []byte(gateway + "\n")}
	froms := map[string]string{} // file name -> where it was read from
	for _, file := range files {
		name := file.Name()
		switch name {
		case app.name + ".manifest", app.name + ".xml", app.name + "_ALL_Images.zip", app.name + "_ALL_Texts.zip", "lib" + app.name + ".so", app.worker:
		default:
			if !slices.Contains(app.extras, name) {
				return nil, because("badinstaller", fmt.Errorf("%s: this installer has a file it does not expect (%s); nothing was published. "+
					"Download the installer again", app.name, name), "app", displayName(app.name))
			}
		}
		from := payloadPath(app.name, name, look, noM)
		data, err := fs.ReadFile(bundled, from)
		if err != nil {
			return nil, because("badinstaller", fmt.Errorf("%s: could not read %s from this installer (%w); download the installer again", app.name, from, err), "app", displayName(app.name))
		}
		froms[name] = from
		if name == app.name+".xml" {
			data = scaleLayout(data, app.name, screen)
			// Translated before the M is dropped: the language's texts are the M-branded English ones.
			data = translateXML(data, lang.table)
			if noM {
				data = noMBrandingXML(data)
			}
		}
		filesData[name] = data
	}
	if len(filesData) != 7+len(app.extras) {
		return nil, because("badinstaller", fmt.Errorf("%s: this installer has %d of its %d files; nothing was published. Download the "+
			"installer again", app.name, len(filesData)-1, 6+len(app.extras)), "app", displayName(app.name))
	}
	if err := mstrobeCarFiles(app.name, car, look, noM, filesData); err != nil {
		return nil, because("", err, "app", displayName(app.name))
	}
	if err := lookPictures(app.name, look, noM, filesData); err != nil {
		return nil, because("", err, "app", displayName(app.name))
	}
	// Language first: the rev range then swaps in its own dial, which a language patch of the 8,000 dial must not cover.
	if err := languageScreens(app.name, look, noM, froms, filesData, lang); err != nil {
		return nil, err
	}
	if err := mshiftRangeFiles(app.name, look, noM, revTop, filesData, lang); err != nil {
		return nil, because("", err, "app", displayName(app.name))
	}
	shiftPack := map[string]string{"MShift": "MShift_screen.pak", "MApps": "MApps_MShift_screen.pak"}[app.name]
	if err := mshiftExtendedFiles(app.name, froms[shiftPack], revTop, filesData, lang); err != nil {
		return nil, because("", err, "app", displayName(app.name))
	}
	if err := picturesFit(app.name, filesData); err != nil {
		return nil, because("", err, "app", displayName(app.name))
	}
	if app.name == "MStrobe" || app.name == "MApps" {
		filesData["MStrobe-badge"] = []byte(mstrobeBadge(car) + "\n")
	}
	return filesData, nil
}

// installWithLanguage is installWithLooks with the apps' language (applang_pack.go; the zero value is English): its
// car file, its menus' texts and its letters and word pictures in the screen files.
func installWithLanguage(r remoteRunner, gateway string, screen panel, recoverLock bool, selected []plugin,
	car string, looks map[string]string, noM bool, revTop int, lang appLanguage) (string, error) {
	return installWithNames(r, gateway, screen, recoverLock, selected, car, looks, noM, revTop, lang, nil)
}

// installWithNames is installWithLanguage with the user's names for the tune apps' map buttons (map_names.go).
func installWithNames(r remoteRunner, gateway string, screen panel, recoverLock bool, selected []plugin,
	car string, looks map[string]string, noM bool, revTop int, lang appLanguage, names map[string]mapNames) (string, error) {
	for app, in := range names { // a bad name stops the install before anything is touched
		if _, err := mapNamesFile(app, in); err != nil {
			return "", err
		}
	}
	if revTop != 0 && !slices.Contains(mshiftRevRanges, revTop) {
		return "", fmt.Errorf("unknown MShift rev range: %d (this installer has %v)", revTop, mshiftRevRanges)
	}
	if car != "" && !slices.Contains(mstrobeCars, car) {
		return "", errors.New("unknown MStrobe car picture: " + car)
	}
	for app, look := range looks {
		if look != "" && !slices.Contains(appLooks(app), look) {
			return "", fmt.Errorf("unknown %s look: %q (this installer has %s)", app, look,
				strings.Join(append([]string{"none"}, appLooks(app)...), ", "))
		}
	}
	if gateway != "" {
		if _, err := carAddr(gateway); err != nil {
			return "", err
		}
	}
	displaced, err := displacedApps(selected)
	if err != nil {
		return "", err
	}
	if !screen.supported() {
		return "", because("badscreen", fmt.Errorf("the screen size %dx%d is not one the apps can be laid out for; open Advanced and pick "+
			"1280 x 480, 1440 x 540 or 800 x 480, or enter the size iDrive's screen really has", screen.width, screen.height))
	}
	lock, err := r.run(installLockCheck, nil, 512)
	if err != nil {
		return "", fmt.Errorf("install lock check failed: %w", err)
	}
	locked := strings.TrimSpace(string(lock)) == "locked"
	if locked {
		state, report, err := inspectInstallLock(r, "")
		if err != nil {
			return "", fmt.Errorf("could not inspect the existing install lock: %w", err)
		}
		if !recoverLock || state != "staged-only" {
			return "", &blockedInstall{report: report, canRecover: state == "staged-only"}
		}
	} else if len(bytes.TrimSpace(lock)) != 0 {
		return "", fmt.Errorf("the install-lock check got an answer it does not know: %q. Nothing was changed; restart "+
			"iDrive and try again, or pull diagnostics", firstLine(lock))
	}
	releaseOwned := false
	defer func() {
		if releaseOwned {
			releaseLock(r)
		}
	}()
	if !locked {
		if err := claimLock(r); err != nil {
			return "", fmt.Errorf("install lock: %w", err)
		}
		releaseOwned = true
	}
	// A car that has never had any HMI plugin installed simply doesn't have
	// this folder yet; create it (ID5 itself must already be writable, per
	// writableCheck) before checkConnectors or anything else looks inside it.
	if _, err := r.run("test -d "+root+"/Plugins || { umask 022 && mkdir "+root+"/Plugins; }", nil, 512); err != nil {
		return "", fmt.Errorf("could not create the Plugins folder: %w", err)
	}
	if err := checkConnectors(r, selected); err != nil {
		return "", err
	}
	var nonce [8]byte
	if _, err := rand.Read(nonce[:]); err != nil {
		return "", err
	}
	tx := root + "/" + backupPrefix + hex.EncodeToString(nonce[:])
	if _, err := r.run("umask 077; mkdir "+tx+" && chmod 755 "+tx, nil, 512); err != nil {
		return "", err
	}
	if err := stageFileOps(r, tx); err != nil {
		return tx, err
	}
	if locked {
		state, report, err := inspectInstallLock(r, tx)
		if err != nil {
			return tx, fmt.Errorf("could not recover the existing install lock: %w", err)
		}
		if state != "cleared" {
			return tx, &blockedInstall{report: report}
		}
		if err := claimLock(r); err != nil {
			return tx, fmt.Errorf("install lock: %w", err)
		}
		releaseOwned = true
	}
	_, _ = runMutation(r, "/bin/sh -s", clearHalfUploadsScript(tx), 1024)
	if err := roomCheck(r, selected); err != nil {
		_, _ = r.run("rm -rf "+tx, nil, 512) // only the helper is in it yet
		return "", err
	}
	gateway = gatewayForCar(r, gateway)
	if err := stageLanguageFile(r, tx, lang); err != nil {
		return tx, err
	}
	verifyFiles := make(map[string][]byte)
	for _, app := range selected {
		stage := tx + "/new-" + app.name
		live := root + "/Plugins/" + app.name
		if _, err := r.run("/bin/sh -s", preparePluginPathScript(live, tx+"/"+fileOpsName, app.name), 2048); err != nil {
			return tx, because("", fmt.Errorf("could not prepare %s plugin path: %w", app.name, err), "app", displayName(app.name))
		}
		if _, err := r.run("umask 022 && mkdir "+stage, nil, 512); err != nil {
			return tx, because("", fmt.Errorf("could not prepare %s staging directory: %w", app.name, err), "app", displayName(app.name))
		}
		filesData, err := appFiles(app, gateway, screen, car, looks[app.name], noM, revTop, lang)
		if err != nil {
			return tx, err
		}
		if err := mapNamesFiles(app.name, looks[app.name], names, filesData); err != nil {
			return tx, because("badinstaller", err, "app", displayName(app.name))
		}
		for name, data := range filesData {
			path := stage + "/" + name
			if _, err := r.run("umask 022; set -C; cat > "+path, data, 512); err != nil {
				return tx, because("", fmt.Errorf("could not copy %s (%d KB) to the car: %w. Nothing was published; usual causes: the "+
					"ENET cable or Wi-Fi dropped, the ignition went off, or the car ran out of space (Delete backups frees it)",
					name, len(data)/1024, err), "app", displayName(app.name))
			}
			read, err := r.run("cat "+path, nil, len(data)+1)
			if err != nil {
				return tx, because("", fmt.Errorf("upload verification failed for %s: reading it back failed after %d of %d bytes: %w", name, len(read), len(data), err), "app", displayName(app.name))
			}
			if !bytes.Equal(read, data) {
				return tx, because("copybad", fmt.Errorf("upload verification failed for %s: read back %d of %d bytes, not the same", name, len(read), len(data)), "app", displayName(app.name))
			}
			verifyFiles[live+"/"+name] = data
		}
		for _, program := range append([]string{app.worker}, app.extras...) {
			if program != app.worker && !strings.HasSuffix(program, "-qnx") {
				continue
			}
			if _, err := r.run("chmod 755 "+stage+"/"+program, nil, 512); err != nil {
				return tx, because("", fmt.Errorf("could not set execute permission on %s: %w", program, err), "app", displayName(app.name))
			}
		}
	}
	// Keep the lock and rollback in one QNX shell. Pass the script over stdin
	// so SSH only has to execute a short, fixed command.
	releaseOwned = false // The shell retains the lock if rollback fails or SSH is lost.
	if _, err := runMutation(r, "/bin/sh -s", publicationScript(tx, selected, true), 1024); err != nil {
		return tx, because(whenLost("switchstop", err), fmt.Errorf("publication was interrupted: %w", err))
	}
	releaseOwned = true
	for path, expected := range verifyFiles {
		actual, err := r.run("cat "+path, nil, len(expected)+1)
		if err != nil {
			return tx, &publishedUnchecked{fmt.Errorf("could not read back published file %s: %w", path, err)}
		}
		if !bytes.Equal(actual, expected) {
			return tx, &publishedUnchecked{fmt.Errorf("published file differs from staged data: %s", path)}
		}
	}
	// Released before the best-effort steps below: one that loses the SSH connection must not strand the lock
	// (GitHub issue 19: the accent colour tool outran its 8 s limit, and Restart iDrive then refused).
	releaseOwned = false
	releaseLock(r)
	// Every successful install/upgrade leaves its previous version behind as
	// old-<App> inside this transaction's own folder, for manual recovery.
	// Without this, repeated installs accumulate one of these per run
	// indefinitely. Keep only the one just created; this is best-effort and
	// never fails the install itself if cleanup doesn't fully succeed.
	pruned := append([]plugin{}, selected...)
	for _, app := range apps {
		if slices.Contains(displaced, app.name) {
			pruned = append(pruned, app)
		}
	}
	pruneBackups(r, tx, pruned)
	reapplyAccent(r, selected)
	return tx, nil
}

// stageLanguageFile puts the language's car file in the transaction folder and reads it back; English has none.
func stageLanguageFile(r remoteRunner, tx string, lang appLanguage) error {
	if lang.bin == nil {
		return nil
	}
	path := tx + "/ID6-lang.bin"
	what := appLanguageNames[lang.code] + " language file"
	if _, err := r.run("umask 022; set -C; cat > "+path, lang.bin, 512); err != nil {
		return because("", fmt.Errorf("could not copy the %s (%d KB) to the car: %w. Nothing was published", what,
			len(lang.bin)/1024, err), "app", what)
	}
	read, err := r.run("cat "+path, nil, len(lang.bin)+1)
	if err != nil {
		return because("", fmt.Errorf("upload verification failed for the %s: %w", what, err), "app", what)
	}
	if !bytes.Equal(read, lang.bin) {
		return because("copybad", fmt.Errorf("upload verification failed for the %s: read back %d of %d bytes, not the same",
			what, len(read), len(lang.bin)), "app", what)
	}
	return nil
}

// languageScreens puts the language's word pictures (one patch: the custom look's patch when the look has one, else
// the one made for the screen file read, which may be the look's own) and then its letters into each screen file sent,
// each only if made from exactly the app files' unmodified file (langPart).
func languageScreens(app, look string, noM bool, froms map[string]string, files map[string][]byte, lang appLanguage) error {
	if lang.code == "" {
		return nil
	}
	for name, from := range froms {
		if !strings.HasSuffix(name, "_screen.pak") {
			continue
		}
		key := from
		if customLook(look) && name == app+"_screen.pak" {
			patch := looksDir + app + "/" + look
			if noM {
				patch += "-noM"
			}
			patch += "/" + app + "_patch.pak"
			if _, err := fs.Stat(bundled, patch); err == nil { // lookPictures put it in: its pictures are the ones shown
				key = patch
			}
		}
		for _, step := range []struct {
			base string
			part []byte
			put  func(screen, part []byte) ([]byte, error)
		}{{key, lang.pictures[key], langPictures}, {from, lang.letters[from], addLetters}} {
			var err error
			if files[name], err = langPart(lang, step.base, step.part, files[name], step.put); err != nil {
				return langMismatch(app, name, lang, err)
			}
		}
	}
	return nil
}

// langPart puts a language's part for the app files' pack base (its word pictures or letters; nil: nothing to change)
// into data. The download lists every pack of the app files it was made for (make_lang_pack.py), so a pack it does not
// list, or lists with another hash, means it was made for other app files: refused, never sent half in English.
func langPart(lang appLanguage, base string, part, data []byte, put func(data, part []byte) ([]byte, error)) ([]byte, error) {
	if lang.code == "" {
		return data, nil
	}
	want, listed := lang.bases[base]
	original, err := fs.ReadFile(bundled, base)
	switch {
	case err != nil:
	case !listed:
		return nil, errors.New("it has nothing for " + base)
	case digest(original) != want:
		return nil, errors.New("made from another version of " + base)
	case part == nil:
		return data, nil
	default:
		return put(data, part)
	}
	return nil, err
}

func langMismatch(app, name string, lang appLanguage, err error) error {
	language := appLanguageNames[lang.code]
	return because("langbad", fmt.Errorf("%s: the %s download does not match these app files (%s: %w); nothing "+
		"was published. Pick %s again under Language for the apps to download it again, or pick English",
		app, language, name, err, language), "app", displayName(app), "language", language)
}

// reapplyAccentScript puts the saved accent colour back on our apps' buttons after an install has published fresh
// (factory orange) pictures. Only when MTools and its colour tool are installed and a colour was ever chosen; the
// tool itself does nothing for Factory colour and leaves files of other versions alone.
const reapplyAccentScript = `tool="` + root + `/Plugins/MTools/mtools-accent-qnx"
if test -x "$tool" && test -f "` + root + `/MTools-accent/colour"; then
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "$tool" --apps 2>&1 | sed -n '1,20p'
fi
`

// reapplyAccent runs after the read-back check (the published files are exactly the staged ones by then). Best
// effort: a failure leaves the buttons factory orange, never fails the install.
// Issue 20 (2026-12-12): MTools keeps each app's uncoloured files in MTools-accent/apps/<app>/; after an install those
// copies are of the OLD version, and an MTools from before v1.8.7 wrote them back over the new files (a 750Li got the
// old MStrobe screen, blank buttons). They are removed first: the freshly installed files are the new originals.
func reapplyAccent(r remoteRunner, selected []plugin) {
	forget := ""
	for _, app := range selected {
		if slices.Contains(accentApps, app.name) {
			forget += "rm -rf '" + root + "/MTools-accent/apps/" + app.name + "'\n"
		}
	}
	if forget != "" {
		_, _ = runMutation(r, forget+reapplyAccentScript, nil, 4096) // recolouring every app can take longer than 8 s
	}
}

// An interrupted storage reset can leave an empty live plugin directory without
// its manifest. Only an empty directory is removable here: the staged helper's
// unlock operation calls rmdir atomically, so a concurrent new file is preserved.
// The paths and app name are generated from the fixed root, nonce and app list.
func preparePluginPathScript(live, ops, app string) []byte {
	return []byte(fmt.Sprintf(`live='%s'
ops='%s'
app='%s'
fail() { echo "$1" >&2; exit 1; }
test ! -L "$live" || fail "$app plugin path is a symbolic link; it was kept."
test -e "$live" || exit 0
test -d "$live" || fail "$app plugin path is not a directory; it was kept."
test ! -f "$live/$app.manifest" || exit 0
for member in "$live"/* "$live"/.[!.]* "$live"/..?*; do
    if test -e "$member" || test -L "$member"; then
        fail "$app plugin folder is not empty but $app.manifest is missing; its contents were kept."
    fi
done
"$ops" unlock "$live" || fail "Could not remove the empty $app plugin folder; it may have changed or be unwritable."
`, live, ops, app))
}

func stageFileOps(r remoteRunner, tx string) error {
	data, err := fs.ReadFile(bundled, "payload/tools/"+fileOpsName)
	if err != nil {
		return err
	}
	path := tx + "/" + fileOpsName
	if _, err := r.run("umask 077; set -C; cat > "+path, data, 512); err != nil {
		return fmt.Errorf("could not upload the file operations helper: %w", err)
	}
	actual, err := r.run("cat "+path, nil, len(data)+1)
	if err != nil {
		return fmt.Errorf("could not read back the file operations helper: %w", err)
	}
	if !bytes.Equal(actual, data) {
		return because("copybad", fmt.Errorf("the install helper read back from the car differs from what was sent (%d of %d bytes); the "+
			"connection or the car's storage changed it. Nothing was published; try again, and pull diagnostics if it "+
			"repeats", len(actual), len(data)), "app", "the install helper")
	}
	if _, err := r.run("chmod 700 "+path+" && "+path+" check", nil, 512); err != nil {
		return fmt.Errorf("the head unit could not run the bundled file operations helper: %w", err)
	}
	return nil
}

func inspectInstallLock(r remoteRunner, recoveryTx string) (string, string, error) {
	var script bytes.Buffer
	fmt.Fprintf(&script, "root=%s\nlock=%s\ncurrent=%s\nops=\"$current/%s\"\napps='", root, installLock, recoveryTx, fileOpsName)
	for _, app := range apps {
		fmt.Fprintf(&script, "%s ", app.name)
	}
	script.WriteString(`'
exists() { test -e "$1" || test -L "$1"; }
lock_empty() {
    for member in "$lock"/* "$lock"/.[!.]* "$lock"/..?*; do
        if exists "$member"; then return 1; fi
    done
    return 0
}
any() {
    for member in "$@"; do
        if exists "$member"; then return 0; fi
    done
    return 1
}
# Safe to clear: an empty lock left by an install that stopped while uploading, before publication touched
# any app (e.g. the laptop was locked mid-install, 2026-11-18). Every transaction must be one of:
#   finished  - has "complete" (written after a successful install or uninstall), or holds only old-* /
#               fresh-* (fully published; the lock was just never released);
#   staging   - holds only new-* (publication never started: no app was moved).
# A transaction with both new-* and old-* / fresh-* (publication stopped between apps), or removed-* /
# settings-* without "complete" (an uninstall that stopped), needs a person. An empty lock with only finished
# transactions, or none, is also safe (issue #7, 2026-12-09: every app installed, the lock never released, and
# no button to clear it). The live apps do not matter here: staging never touches them.
staged_only() {
    test -d "$lock" && test ! -L "$lock" && lock_empty || return 1
    for tx in "$root"/AppInstaller-Backup-????????????????; do
        if test "$tx" = "$current" || ! exists "$tx"; then continue; fi
        test -d "$tx" && test ! -L "$tx" || return 1
        if test -f "$tx/complete" && test ! -L "$tx/complete"; then continue; fi
        if any "$tx"/removed-* "$tx"/settings-*; then return 1; fi
        if any "$tx"/new-*; then
            if any "$tx"/old-* "$tx"/fresh-*; then return 1; fi
        fi
    done
    return 0
}
if staged_only; then
    if test -n "$current"; then
        "$ops" unlock "$lock" || exit 1
        echo cleared
        exit 0
    fi
    echo staged-only
else
    echo review
fi
show_path() {
    if test -L "$1"; then state=symlink
    elif test -d "$1"; then state=directory
    elif test -f "$1"; then state=file
    elif test -e "$1"; then state=other
    else state=missing
    fi
    echo "$2: $state"
}
echo "Install lock: $lock"
show_path "$lock" 'Lock type'
if test -d "$lock" && test ! -L "$lock"; then
    if lock_empty; then echo 'Lock contents: empty'; else echo 'Lock contents: nonempty'; fi
fi
echo
echo 'Live app paths:'
for app in $apps; do
    show_path "$root/Plugins/$app" "$app"
done
for tx in "$root"/AppInstaller-Backup-????????????????; do
    if test ! -d "$tx" || test -L "$tx"; then continue; fi
    echo
    echo "Transaction $tx"
    for app in $apps; do
        for prefix in new old fresh removed settings; do
            marker="$prefix-$app"
            show_path "$tx/$marker" "$marker"
        done
    done
done
`)
	out, err := r.run("/bin/sh -s", script.Bytes(), 16384)
	if err != nil {
		return "", "", err
	}
	state, report, _ := strings.Cut(string(out), "\n")
	switch state {
	case "cleared", "staged-only", "review":
		return state, strings.TrimSpace(report), nil
	default:
		return "", "", fmt.Errorf("the install recovery check got an answer it does not know: %q. Nothing was changed; "+
			"pull diagnostics and send them", firstLine(out))
	}
}

func publicationScript(tx string, selected []plugin, held ...bool) []byte {
	var script bytes.Buffer
	names := make([]string, 0, len(selected))
	for _, app := range selected {
		names = append(names, app.name+":"+app.worker)
	}
	fmt.Fprintf(&script, "root=%s\ntx=%s\nops=\"$tx/%s\"\napps='%s'\n", root, tx, fileOpsName, strings.Join(names, " "))
	displaced, _ := displacedApps(selected) // install already refused a mixed selection
	fmt.Fprintf(&script, "swap='%s'\n", strings.Join(displaced, " "))
	prelocked := 0
	if len(held) > 0 && held[0] {
		prelocked = 1
	}
	fmt.Fprintf(&script, "prelocked=%d\n", prelocked)
	// Issue 20 / full review M3d: the old uncoloured accent copies are forgotten in this same shell, before it reports
	// success, so a link lost afterwards cannot leave them to be written back over the new files.
	forget := ""
	for _, app := range selected {
		if slices.Contains(accentApps, app.name) {
			forget += "rm -rf '" + root + "/MTools-accent/apps/" + app.name + "'\n"
		}
	}
	script.WriteString(`lock="` + installLock + `"
fail() { echo "$1" >&2; exit 1; }
paths() {
    live="$root/Plugins/$app"
    old="$tx/old-$app"
    stage="$tx/new-$app"
    fresh="$tx/fresh-$app"
}
cleanup() {
    if test "$locked" = 0; then return; fi
    rollback_failed=0
    if test "$done_ok" = 0; then
        for entry in $apps; do
	            app=${entry%%:*}
            paths
            if test -d "$old" || test -f "$fresh"; then
                if test ! -e "$stage" && test -d "$live"; then
                    "$ops" move "$live" "$stage" || rollback_failed=1
                fi
                # A first-time app that is off the car again is no longer published: without its marker the folder is a half upload.
                if test -f "$fresh" && test ! -e "$live" && test ! -L "$live"; then rm -f "$fresh"; fi
                if test -d "$old"; then
                    if test -e "$live" || test -L "$live"; then
                        rollback_failed=1
                    else
                        "$ops" move "$old" "$live" || rollback_failed=1
                    fi
                fi
            fi
        done
        # Apps moved aside for this one (M Apps <-> its five): back where they were.
        for app in $swap; do
            paths
            if test -d "$old"; then
                if test -e "$live" || test -L "$live"; then
                    rollback_failed=1
                else
                    "$ops" move "$old" "$live" || rollback_failed=1
                fi
            fi
        done
        if test "$lang_new" = 1; then "$ops" move "$lang" "$tx/ID6-lang.bin" || rollback_failed=1; fi
        if test "$lang_old" = 1; then "$ops" move "$tx/old-ID6-lang.bin" "$lang" || rollback_failed=1; fi
    fi
    if test "$rollback_failed" = 1; then
        echo 'Rollback needs inspection. The install lock and backups were kept.' >&2
    else
        if test "$prelocked" = 1 && test "$done_ok" = 1; then return; fi
        if ! "$ops" unlock "$lock"; then
            trap - 0
            fail 'Could not release the install lock.'
        fi
    fi
}
locked=0
done_ok=0
lang_old=0
lang_new=0
trap cleanup 0
trap 'fail "Publication received a stop signal."' HUP INT TERM
trap '' PIPE   # a lost SSH link must not stop it half way: it finishes, rolls back or keeps the lock (as the uninstall script)
if test "$prelocked" != 1 && ! mkdir "$lock"; then
    if test -e "$lock" || test -L "$lock"; then
        fail 'The install lock already exists. Check for an active or interrupted install before retrying.'
    fi
    fail 'Could not create the install lock.'
fi
locked=1
# An install: the staged language file goes in, the old one aside; none staged (English) only moves the old one aside.
lang="$root/ID6-lang.bin"
if test "$prelocked" = 1; then
    if test -e "$lang" || test -L "$lang"; then
        "$ops" move "$lang" "$tx/old-ID6-lang.bin" || fail 'Could not move the old language file aside.'
        lang_old=1
    fi
    if test -f "$tx/ID6-lang.bin"; then
        "$ops" move "$tx/ID6-lang.bin" "$lang" || fail 'Could not publish the language file.'
        lang_new=1
    fi
fi
# M Apps and its five apps are never live together: move the other side aside first (its settings stay).
for app in $swap; do
    paths
    test ! -L "$live" || fail "$app plugin path is a symbolic link."
    if test -e "$live"; then
        test -d "$live" || fail "$app plugin path cannot be moved aside."
        "$ops" move "$live" "$old" || fail "Could not move $app aside."
    fi
done
for entry in $apps; do
    app=${entry%%:*}
    worker=${entry#*:}
    paths
    test ! -L "$live" || fail "$app plugin path is a symbolic link."
    if test -e "$live"; then
        test -d "$live" && test -f "$live/$app.manifest" || fail "$app plugin path cannot be replaced."
        "$ops" move "$live" "$old" || fail "Could not back up $app."
    else
        : > "$fresh" || fail "Could not record the new $app install."
    fi
    "$ops" move "$stage" "$live" || fail "Could not publish $app."
    test -f "$live/$app.manifest" && test -x "$live/$worker" || fail "Published $app is missing its manifest or executable worker."
done
`)
	// Every app just published goes into installedRecord, once. Best effort: a name that could not be written only
	// means "Remove all apps" under an older app list does not know that app, as before.
	script.WriteString(forget + `installed="` + installedRecord + `"
if test ! -L "$installed"; then
    for entry in $apps; do
        app=${entry%%:*}
        known=0
        if test -f "$installed"; then
            while read -r name; do
                if test "$name" = "$app"; then known=1; fi
            done < "$installed"
        fi
        if test "$known" = 0; then echo "$app" >> "$installed"; fi
    done
fi
done_ok=1
`)
	return script.Bytes()
}

// uninstall removes the live plugin directories of selected (or, if empty,
// every) app from the car, keeping a backup of whatever it removed in a
// fresh transaction directory (nothing is deleted outright, matching the
// install path's recoverability). An empty selected also removes
// every app's own stray file outside its
// plugin folder (gateway-ip.txt lives inside each app's own plugin folder
// already, so moving that folder out takes it with it); a non-empty
// selected touches only those apps' own folder and stray files, leaving
// the rest of the install untouched.
func uninstall(r remoteRunner, selected []plugin) (string, []string, error) {
	// Uninstall always works, whatever lock is on the car (2026-12-09, issue #7: a car with every app
	// installed could neither reinstall nor uninstall). An existing lock is not deleted: it is moved into this
	// uninstall's backup folder as stale-lock, next to the plugin folders it removes, and a fresh lock is taken.
	lock, err := r.run(installLockCheck, nil, 512)
	if err != nil {
		return "", nil, fmt.Errorf("install lock check failed: %w", err)
	}
	locked := strings.TrimSpace(string(lock)) == "locked"
	if !locked && len(bytes.TrimSpace(lock)) != 0 {
		return "", nil, fmt.Errorf("the install-lock check got an answer it does not know: %q. Nothing was changed; "+
			"restart iDrive and try again, or pull diagnostics", firstLine(lock))
	}
	// Full review S3: a first Uninstall that ran out of time can leave MTools' tools still putting iDrive's files back.
	// A second one must not take the lock over and start them again at the same time (Restart already waits).
	if locked {
		if busy, _ := r.run(mtoolsBusyCheck, nil, 512); strings.TrimSpace(string(busy)) == "busy" {
			return "", nil, because("toolsbusy", errors.New("MTools is still putting iDrive's files back from the last uninstall. "+
				"Wait a minute, then press Uninstall again"))
		}
	}
	releaseOwned := false
	defer func() {
		if releaseOwned {
			releaseLock(r)
		}
	}()
	if !locked {
		if err := claimLock(r); err != nil {
			return "", nil, err
		}
		releaseOwned = true
	}
	var nonce [8]byte
	if _, err := rand.Read(nonce[:]); err != nil {
		return "", nil, err
	}
	tx := root + "/" + backupPrefix + hex.EncodeToString(nonce[:])
	if _, err := r.run("umask 077; mkdir "+tx+" && chmod 755 "+tx, nil, 512); err != nil {
		return "", nil, err
	}
	if err := stageFileOps(r, tx); err != nil {
		return tx, nil, err
	}
	if locked {
		move := "ops=\"" + tx + "/" + fileOpsName + "\"\n\"$ops\" move \"" + installLock + "\" \"" + tx + "/stale-lock\"\n"
		if _, err := r.run("/bin/sh -s", []byte(move), 512); err != nil {
			return tx, nil, fmt.Errorf("could not move the old install lock aside: %w", err)
		}
		if err := claimLock(r); err != nil {
			return tx, nil, fmt.Errorf("install lock: %w", err)
		}
		releaseOwned = true
	}
	var recorded []string
	if len(selected) == 0 {
		recorded = recordedApps(r) // read under the lock: no install can be adding to it
	}
	releaseOwned = false // A failed or interrupted script owns rollback and lock retention.
	out, err := runLonger(r, "/bin/sh -s", uninstallAllScript(tx, selected, recorded, true), 4096)
	if err != nil {
		return tx, strings.Fields(string(out)), because(whenLost("removelost", err), fmt.Errorf("uninstall interrupted; inspect %s for the outcome and any rollback: %w", tx, err))
	}
	// Verification, retention and unlock completed in that same remote shell.
	// There must be no follow-up SSH call needed to finish a successful removal.
	return tx, strings.Fields(string(out)), nil
}

// uninstallNames is every plugin folder Uninstall removes for this
// selection: the selected apps alone, or, if selected is empty, every app
// and recorded (recordedApps: this installer's apps the app list lacks).
func uninstallNames(selected []plugin, recorded []string) []string {
	if len(selected) == 0 {
		names := make([]string, 0, len(apps)+len(recorded))
		for _, app := range apps {
			names = append(names, app.name)
		}
		return append(names, recorded...)
	}
	names := make([]string, len(selected))
	for i, app := range selected {
		names[i] = app.name
	}
	return names
}

func uninstallScript(tx string, selected []plugin, held ...bool) []byte {
	return uninstallAllScript(tx, selected, nil, held...)
}

// uninstallAllScript is uninstallScript; "Remove all apps" (no selected) also removes recorded.
func uninstallAllScript(tx string, selected []plugin, recorded []string, held ...bool) []byte {
	clean := selected
	if len(clean) == 0 {
		clean = apps
	}
	var script bytes.Buffer
	prelocked := 0
	if len(held) > 0 && held[0] {
		prelocked = 1
	}
	fmt.Fprintf(&script, "root=%s\ntx=%s\nops=\"$tx/%s\"\napps='%s'\nprelocked=%d\n", root, tx, fileOpsName, strings.Join(uninstallNames(selected, recorded), " "), prelocked)
	script.WriteString(`lock="` + installLock + `"
fail() { echo "$1" >&2; exit 1; }
cleanup() {
    test "$locked" = 1 || return
    failed=0
    if test "$done_ok" != 1; then
        for app in $apps; do
            if test -d "$tx/removed-$app"; then
                "$ops" move "$tx/removed-$app" "$root/Plugins/$app" || failed=1
            fi
            if test -d "$tx/settings-$app"; then
                for file in "$tx/settings-$app"/*; do
                    test -e "$file" || continue
                    "$ops" move "$file" "$root/${file##*/}" || failed=1
                done
            fi
        done
    fi
    if test "$failed" = 1; then
        echo 'Rollback incomplete; lock and backups retained.' >&2
    else
        if ! "$ops" unlock "$lock"; then
            trap - 0
            fail 'Could not release the uninstall lock; retained for inspection.'
        fi
    fi
}
locked=0
done_ok=0
trap cleanup 0
trap 'fail "Uninstall received a stop signal."' HUP INT TERM
trap '' PIPE   # a lost SSH link must not stop it half way: it finishes, rolls back or keeps the lock (full review S3)
if test "$prelocked" != 1 && ! mkdir "$lock"; then fail 'The install lock already exists.'; fi
locked=1
case " $apps " in
    *" MCodes "*)
        mode="$root/MCodes-flap-mode"
        if test -f "$mode" && test "$(cat "$mode")" != 0; then
            worker="$root/Plugins/MCodes/mcodes-qnx"
            test -x "$worker" || fail 'Disable the MCodes flap override before uninstalling: its release worker is missing.'
            gateway=$(cat "$root/Plugins/MCodes/gateway-ip.txt" 2>/dev/null)
            if ! released=$("$worker" --host "$gateway" --release); then
                # Earlier workers only understand --flap 0.
                released=$("$worker" --host "$gateway" --flap 0) || fail 'The flap release worker failed; MCodes was kept installed.'
            fi
            echo "$released" | grep '^P [EP] OK$' >/dev/null || fail 'Flap release was not confirmed; disable it in MCodes before uninstalling.'
        fi
        ;;
esac
case " $apps " in
    *" MTools "*)
        # MTools can replace the My vehicle car picture on the system partition. Put the factory picture back
        # BEFORE removing the app, or nothing would be left to undo it (review 2026-11-27). Only if MTools ever
        # saved a factory copy (it does so before its first write). 0 = restored or already factory,
        # 17 = restored but the partition stayed writable (a restart fixes it). The backup folder is kept.
        # Without the app itself only its kept folder is left: nothing to put back, never a reason to stop.
        tool="$root/Plugins/MTools/mtools-picture-qnx"
        if test -d "$root/MTools-picture" && test -d "$root/Plugins/MTools"; then
            test -x "$tool" || fail 'MTools changed the car picture but its picture tool is missing; MTools was kept installed.'
            LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "$tool" --restore --brand "${HMI_BRAND:-00}" >>"$tx/mtools-tools.log" 2>&1
            code=$?
            case $code in
                0|17) ;;
                *) fail "MTools could not put the factory car picture back (code $code); MTools was kept installed. Use Car picture > Restore factory picture in MTools, then uninstall again." ;;
            esac
        fi
        # The same for the accent colour: factory orange back on iDrive's own files and our apps' buttons before
        # the colour tool goes. 0 = done or already factory, 17 = done, partition stayed writable.
        accent="$root/Plugins/MTools/mtools-accent-qnx"
        if test -d "$root/MTools-accent" && test -d "$root/Plugins/MTools"; then
            test -x "$accent" || fail 'MTools changed the accent colour but its colour tool is missing; MTools was kept installed.'
            rm -f "$root/MTools-accent/gauge"   # the Sport displays' own colour goes too: --restore would keep it
            LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "$accent" --restore --brand "${HMI_BRAND:-00}" >>"$tx/mtools-tools.log" 2>&1
            code=$?
            case $code in
                0|17) ;;
                *) fail "MTools could not put the factory accent colour back (code $code); MTools was kept installed. Choose Accent colour > Factory colour in MTools, then uninstall again." ;;
            esac
        fi
        # And the normal iDrive theme: also the way back from the laptop if the screen stays blank with the M theme.
        # 0 = done, 4 = already normal, 17 = done, partition stayed writable, 18 = a software update replaced it.
        theme="$root/Plugins/MTools/mtools-theme-qnx"
        if test -d "$root/MTools-theme" && test -d "$root/Plugins/MTools"; then
            test -x "$theme" || fail 'MTools changed the iDrive theme but its theme tool is missing; MTools was kept installed.'
            # --purge: the unpacked theme (2026-12-26) goes too once the normal theme is back; an older tool says 2
            LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "$theme" --off --purge --brand "${HMI_BRAND:-00}" >>"$tx/mtools-tools.log" 2>&1
            code=$?
            if test $code = 2; then
                LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "$theme" --off --brand "${HMI_BRAND:-00}" >>"$tx/mtools-tools.log" 2>&1
                code=$?
            fi
            case $code in
                0|4|17|18) ;;
                *) fail "MTools could not put the normal iDrive theme back (code $code); MTools was kept installed. Choose iDrive theme > BMW in MTools, then uninstall again." ;;
            esac
        fi
        # The theme packs on the hard disk (themes.go) go with the app that uses them. BMW keeps that drive read-only:
        # writable only for the delete, and only if it was not. Never a reason to keep MTools.
        if test -d ` + themesDir + `; then
            hdd_rw=0
            if ! test -w ` + hddMount + `; then mount -u -o rw ` + hddMount + ` >>"$tx/mtools-tools.log" 2>&1 && hdd_rw=1; fi
            rm -r ` + themesDir + ` >>"$tx/mtools-tools.log" 2>&1
            if test $hdd_rw = 1; then mount -u -o ro ` + hddMount + ` >>"$tx/mtools-tools.log" 2>&1; fi
        fi
        ;;
esac
for app in $apps; do
    live="$root/Plugins/$app"
    test ! -L "$live" || fail "$app plugin path is a symbolic link."
    if test -e "$live"; then
        test -d "$live" || fail "$app plugin path is not a directory."
        "$ops" move "$live" "$tx/removed-$app" || fail "Could not remove $app."
        echo "$app"
    fi
done
`)
	for _, app := range clean {
		fmt.Fprintf(&script, "mkdir \"$tx/settings-%s\" || fail 'Could not back up settings.'\n", app.name)
		for _, name := range appExtraFiles[app.name] {
			// MLaunch's saved times stay when chosen apps are removed (2026-12-23: a look changed by removing
			// and adding again reset the times); "Remove all apps" takes them like every setting.
			if len(selected) != 0 && strings.HasPrefix(name, "MLaunch.") && name != "MLaunch.mode" {
				continue
			}
			fmt.Fprintf(&script, `if test -e "$root/%[1]s" || test -L "$root/%[1]s"; then
    test ! -L "$root/%[1]s" || fail 'Settings path is a symlink.'
    "$ops" move "$root/%[1]s" "$tx/settings-%[2]s/%[1]s" || fail 'Could not back up settings.'
fi
`, name, app.name)
		}
	}
	script.WriteString(`for app in $apps; do
    if test -e "$root/Plugins/$app" || test -L "$root/Plugins/$app"; then
        fail "$app is still present after uninstall."
    fi
done
done_ok=1
# The app themes stored on the hard disk (app_themes.go) go with their app, and all of them with MTools, the app that
# switches them; the notes on the app flash too. Writable only for the delete, and only if it was not.
looks=` + looksStore + `
notes="` + lookNotes + `"
looks_all=0
case " $apps " in *" MTools "*) looks_all=1;; esac
if test -d "$notes" && test ! -L "$notes"; then
    if test $looks_all = 1; then rm -rf "$notes"; else for app in $apps; do rm -f "$notes/$app.look" "$notes/$app.pending"; done; fi
fi
if test -d $looks; then
    looks_gone=""
    for app in $apps; do if test -d "$looks/$app"; then looks_gone="$looks_gone $app"; fi; done
    if test $looks_all = 1 || test -n "$looks_gone"; then
        hdd_rw=0
        if ! test -w ` + hddMount + `; then mount -u -o rw ` + hddMount + ` >>"$tx/mtools-tools.log" 2>&1 && hdd_rw=1; fi
        if test $looks_all = 1; then rm -r $looks >>"$tx/mtools-tools.log" 2>&1
        else for app in $looks_gone; do rm -r "$looks/$app" >>"$tx/mtools-tools.log" 2>&1; done; fi
        if test $hdd_rw = 1; then mount -u -o ro ` + hddMount + ` >>"$tx/mtools-tools.log" 2>&1; fi
    fi
fi
# The removed apps leave installedRecord, so a folder of that name another installer makes later is never taken for ours.
installed="` + installedRecord + `"
if test -f "$installed" && test ! -L "$installed"; then
    : > "$tx/installed"
    while read -r name; do
        case " $apps " in *" $name "*) ;; *) echo "$name" >> "$tx/installed";; esac
    done < "$installed"
    cat "$tx/installed" > "$installed"
    rm -f "$tx/installed"
fi
(
`)
	script.Write(backupRetentionScript(tx, selected))
	script.WriteString(") || echo 'Backup cleanup did not complete; existing backups retained where possible.' >&2\n")
	return script.Bytes()
}

func displayNames(names []string) []string {
	out := make([]string, len(names))
	for i, name := range names {
		out[i] = displayName(name)
	}
	return out
}
