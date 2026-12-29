#!/bin/sh
# Save Diagnostics snapshot. GENERATED from the installer's diagnostics sections by savediag.go - do not edit.
# Output, one line each: P <section>, W <worker>, K <worker>, L (low space), F (3 MB full),
# DONE <file> <bytes>, or E space|busy|write.
# Only the page's button runs it, with no arguments; started any other way (say as a trace sink) it does nothing.
test $# -eq 0 || exit 0
PATH=/bin:/usr/bin:/sbin:/usr/sbin:/proc/boot:$PATH; export PATH
LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib; export LD_LIBRARY_PATH
ROOT=${SAVEDIAG_ROOT:-/var/opt/hmi/data/ID5}
DIR="$ROOT/SaveDiag/snapshots"
LOCK="$ROOT/SaveDiag/saving"
WAIT=${SAVEDIAG_WAIT_S:-15}
CAP_KB=3072
FLOOR_KB=102400
SECTION_S=${SAVEDIAG_SECTION_S:-45}
TOTAL_S=240
start=$SECONDS

free_kb() {
    if test -n "$SAVEDIAG_FREE_KB_FILE"; then cat "$SAVEDIAG_FREE_KB_FILE"; return; fi
    if test -n "$SAVEDIAG_FREE_KB"; then echo "$SAVEDIAG_FREE_KB"; return; fi
    # QNX df, as in every pull: "device blocks used available capacity mount", in 512-byte blocks (no -k, no tail
    # on the car). Count from the end: available is third from last.
    set -- $(${SAVEDIAG_DF:-df "$ROOT"} 2>/dev/null)
    test $# -ge 3 || return
    while test $# -gt 3; do shift; done
    case "$1" in ''|*[!0-9]*) return;; esac
    echo $(($1 / 2))
}
space_ok() {
    f=$(free_kb)
    case "$f" in ''|*[!0-9]*) return 1;; esac
    test "$f" -ge $FLOOR_KB
}
running() {
    # pidin arg shows each process's arguments, so every app's always-on "<worker> --hmi-trace" sink is left out
    # (if pidin arg fails, plain pidin: then the sink counts as busy, which only skips the module checks)
    { if test -n "$SAVEDIAG_PS"; then $SAVEDIAG_PS; else pidin arg 2>/dev/null || pidin 2>/dev/null; fi; } | grep -v -e --hmi-trace
}
busy_worker() {
    list=$(running)
    for w in $WORKERS; do
        case "$list" in *"$w"*) echo "$w"; return;; esac
    done
}

mkdir -p "$DIR" 2>/dev/null
if ! mkdir "$LOCK" 2>/dev/null; then
    old=$(cat "$LOCK/pid" 2>/dev/null)
    if test -n "$old" && kill -0 "$old" 2>/dev/null; then echo "E busy"; exit 0; fi
fi
echo $$ > "$LOCK/pid"
finish() { rm -rf "$LOCK"; }

if ! space_ok; then echo "E space"; finish; exit 0; fi
rm -f "$DIR"/*.part
set -- "$DIR"/snapshot-*.txt   # a glob comes out sorted: oldest first
test -f "$1" || set --
while test $# -gt 4; do rm -f "$1"; shift; done

name=snapshot-$(date +%Y%m%d-%H%M%S).txt
part="$DIR/$name.part"
if ! { echo "=== Save Diagnostics snapshot (format 1) ==="; } > "$part" 2>/dev/null; then echo "E write"; finish; exit 0; fi
{
    echo "saved: $(date)"
    echo "-- since boot --"
    pidin info 2>&1 | grep -i boot
    echo "-- installed apps --"
    ls "$ROOT/Plugins" 2>&1
    echo
} >> "$part"

# Size in KB from ls -l (no wc on the car); unreadable counts as full, so the 3 MB cap can't be lost.
used_kb() {
    set -- $(ls -l "$part" 2>/dev/null)
    case "$5" in ''|*[!0-9]*) echo $CAP_KB;; *) echo $(($5 / 1024));; esac
}
stopped=
run() {
    test -n "$stopped" && return
    if test $((SECONDS - start)) -ge $TOTAL_S; then stopped=time; echo "(stopped: 4-minute limit; later sections not saved)" >> "$part"; return; fi
    left=$((CAP_KB - 1 - $(used_kb)))   # 1 KB kept for the closing notes
    if test $left -le 0; then stopped=full; echo F; return; fi
    if ! space_ok; then stopped=low; echo L; echo "(stopped: under 100 MB free on the iDrive)" >> "$part"; return; fi
    echo "P $1"
    # The time limit cuts off the writer, not the section: a command the section started can't hold the save
    # open (killing the section's shell would leave its children holding the pipe).
    ( section_$1 ) 2>&1 | dd obs=1024 2>/dev/null | dd bs=1024 count=$left 2>/dev/null >> "$part" &
    d=$!
    # Poll, don't wait: a shell's wait on a pipeline waits for every process in it, the hung one included.
    i=0
    while kill -0 $d 2>/dev/null; do
        if test $i -ge $SECTION_S; then
            kill -9 $d 2>/dev/null
            echo "(section $1 cut off after $SECTION_S s)" >> "$part"
            # its worker may still run: start nothing next to it
            b=$(busy_worker)
            if test -n "$b"; then stopped=cut; echo "K $b"; echo "(later sections skipped: $b was still running)" >> "$part"; fi
            break
        fi
        sleep 1
        i=$((i + 1))
    done
    if test $(used_kb) -ge $((CAP_KB - 1)); then stopped=full; echo F; echo "(stopped: 3 MB snapshot limit reached)" >> "$part"; fi
}
WORKERS='mboost-collector-qnx mshift-qnx mhdlive-qnx mcodes-qnx mstrobe-qnx mtemp-qnx mlaunch-qnx mservice-qnx bm3-qnx mgflasher-qnx mhybrid-qnx mxdrive-qnx mdpf-qnx mtyres-qnx mdrive-health-qnx'

section_syslog() {
echo '=== recent system log (last 200 lines) ==='
sloginfo 2>&1 | tail -200
echo
}

section_trace() {
echo '=== HMI trace: epoch wall time, monotonic time, PID/TID, sequence/loss and call entry/return ==='
for name in HMI-apps-trace.previous.txt HMI-apps-trace.txt; do
    f="/var/opt/hmi/data/ID5/"$name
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
}

section_most() {
echo '=== MOST transport events (wall time, monotonic ms, pid, worker, event) ==='
for name in MOST-events.txt.previous MOST-events.txt; do
    f="/var/opt/hmi/data/ID5/"$name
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
}

section_airplayrx() {
echo '=== AirPlay receiver: log of the last run (read-only) ==='
dir="/var/opt/hmi/data/ID5/AirPlayReceiver"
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
}

section_processes() {
echo '=== HmiMain3D threads ==='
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
}

section_carplaypic() {
echo '=== CarPlay picture state (read-only; pull while CarPlay is black) ==='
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
}

section_carpic() {
echo '=== MTools car picture (read-only: model, brand, iDrive car picture list entries, MTools backups) ==='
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
}

section_system() {
echo '=== uname ==='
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
if test -e /var/opt/hmi/data/ID5/AppInstaller-install-lock || test -L /var/opt/hmi/data/ID5/AppInstaller-install-lock; then echo present; ls -la /var/opt/hmi/data/ID5/AppInstaller-install-lock 2>&1; else echo absent; fi
echo
echo '=== staged transactions ==='
ls -ld /var/opt/hmi/data/ID5/AppInstaller-Backup-???????????????? 2>&1
echo
echo '=== disk space ==='
df 2>&1
echo
}

section_network() {
echo '=== interfaces ==='
ifconfig -a 2>&1
echo '=== routes ==='
netstat -rn 2>&1
echo '=== diagnostic listeners ==='
netstat -an 2>&1 | grep 6801
echo '=== saved gateways ==='
for f in /var/opt/hmi/data/ID5/Plugins/*/gateway-ip.txt; do
    test -f "$f" || continue
    echo "$f"; cat "$f"
done
}

section_watchdog() {
echo '=== crash dumps ==='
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
}

section_deps() {
echo '=== plugin and worker binary dependencies ==='
for bin in \
    /var/opt/hmi/data/ID5/Plugins/MBoost/libMBoost.so /var/opt/hmi/data/ID5/Plugins/MBoost/mboost-collector-qnx \
    /var/opt/hmi/data/ID5/Plugins/MShift/libMShift.so /var/opt/hmi/data/ID5/Plugins/MShift/mshift-qnx /var/opt/hmi/data/ID5/Plugins/MShift/mshift-screen-qnx \
    /var/opt/hmi/data/ID5/Plugins/MHDLive/libMHDLive.so /var/opt/hmi/data/ID5/Plugins/MHDLive/mhdlive-qnx /var/opt/hmi/data/ID5/Plugins/MHDLive/mhdlive-screen-qnx \
    /var/opt/hmi/data/ID5/Plugins/MCodes/libMCodes.so /var/opt/hmi/data/ID5/Plugins/MCodes/mcodes-qnx \
    /var/opt/hmi/data/ID5/Plugins/MService/libMService.so /var/opt/hmi/data/ID5/Plugins/MService/mservice-qnx \
    /var/opt/hmi/data/ID5/Plugins/MStrobe/libMStrobe.so /var/opt/hmi/data/ID5/Plugins/MStrobe/mstrobe-qnx \
    /var/opt/hmi/data/ID5/Plugins/Airplay/libAirplay.so /var/opt/hmi/data/ID5/Plugins/Airplay/airplay-receiver-qnx \
         /var/opt/hmi/data/ID5/Plugins/MTemps/libMTemps.so /var/opt/hmi/data/ID5/Plugins/MTemps/mtemp-qnx     /var/opt/hmi/data/ID5/Plugins/MLaunch/libMLaunch.so /var/opt/hmi/data/ID5/Plugins/MLaunch/mlaunch-qnx; do
    echo "-- $bin --"
    ldd "$bin" 2>&1
done
echo
}

section_mcodes() {
echo '=== MCodes: last request/reply log of each job (> sent, < received) ==='
for f in /var/opt/hmi/data/ID5/MCodes-scan.txt /var/opt/hmi/data/ID5/MCodes-clear.txt /var/opt/hmi/data/ID5/MCodes-battery.txt /var/opt/hmi/data/ID5/MCodes-flap.txt /var/opt/hmi/data/ID5/MCodes-*.txt.previous; do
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
for f in /var/opt/hmi/data/ID5/MCodes-flap-mode /var/opt/hmi/data/ID5/MCodes-flap-variant /var/opt/hmi/data/ID5/MCodes-flap-revs /var/opt/hmi/data/ID5/MCodes-wheel; do
    test -f "$f" || { echo "($f not present)"; continue; }
    v=; read -r v < "$f"; echo "-- $f: $v --"
done
echo
}

section_mserviceapp() {
echo '=== MService: worker log (each job: requests, replies and the history in hex) ==='
for f in /var/opt/hmi/data/ID5/MService-log.txt.previous /var/opt/hmi/data/ID5/MService-log.txt; do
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
d=/var/opt/hmi/data/ID5/MServiceData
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
    f="/var/opt/hmi/data/ID5/"$name
    test -f "$f" && grep 'MService' "$f" 2>&1
done
echo '=== MService: worker running? ==='
pidin 2>&1 | grep -i mservice
echo
}

section_tuneapps() {
for app in BM3 MGFlasher; do
    echo "=== $app: worker log (requests and replies in hex) ==="
    for f in /var/opt/hmi/data/ID5/$app-log.txt.previous /var/opt/hmi/data/ID5/$app-log.txt; do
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
    f="/var/opt/hmi/data/ID5/"$name
    if test -f "$f"; then v=; read -r v < "$f"; echo "$name: $v"; else echo "$name: (not present)"; fi
done
echo '=== BM3 and MGFlasher: their lines in the HMI trace ==='
for name in HMI-apps-trace.previous.txt HMI-apps-trace.txt; do
    f="/var/opt/hmi/data/ID5/"$name
    test -f "$f" && grep -E 'BM3|MGFlasher' "$f" 2>&1
done
echo '=== Workers running? ==='
pidin 2>&1 | grep -i -E 'bm3-qnx|mgflasher-qnx'
echo
}

pass1() {
    :
    run syslog
    run trace
    run most
    run airplayrx
    run processes
    run carplaypic
    run carpic
    run system
    run network
    run watchdog
    run deps
    run mcodes
    run mserviceapp
    run tuneapps
}

section_lighting() {
echo '=== MStrobe: lighting module identity (read-only UDS reads, no writes) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MStrobe"
test -d "$dir" || dir="/var/opt/hmi/data/ID5/Plugins/MApps"   # M Apps carries MStrobe's worker and gateway-ip.txt
worker="$dir/mstrobe-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -d "$dir"; then
    echo "(MStrobe is not installed: install it with this installer, then pull this section again)"
    echo '-- installed plugin folders --'
    ls /var/opt/hmi/data/ID5/Plugins 2>&1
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
if test -f /var/opt/hmi/data/ID5/MStrobe-light-family; then cat /var/opt/hmi/data/ID5/MStrobe-light-family; else echo '(none yet: no pattern played since this version was installed)'; fi
if test -x "$worker"; then
    echo '--- the same, forced through the MOST tunnel (no OBD needed; reads only) ---'
    # The SSH shell lacks /opt/sys/lib, where the DSI library's dependencies live; the apps get it from
    # launch() (diagnostic_worker.h). Without it this check fails with "Library cannot be found".
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --identify 2>&1
    echo "(MOST identify exit status $?. FEM OK over MOST = MStrobe could work without OBD; DME NONE too = the tunnel itself did not work)"
fi
echo
}

section_mhybrid() {
echo '=== MHybrid: hybrid battery (read-only reads, no writes) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MHybrid"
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
for f in /var/opt/hmi/data/ID5/MHybrid-log.txt.previous /var/opt/hmi/data/ID5/MHybrid-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
for name in MHybrid-tiles MHybrid-units MHybrid-poll; do
    f="/var/opt/hmi/data/ID5/"$name
    if test -f "$f"; then v=; read -r v < "$f"; echo "$name: $v"; else echo "$name: (not present)"; fi
done
pidin 2>&1 | grep -i mhybrid-qnx
echo
}

section_modules() {
echo '=== MStrobe: module address scan (read-only UDS reads 22 F150 / 22 4500, no writes) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MStrobe"
test -d "$dir" || dir="/var/opt/hmi/data/ID5/Plugins/MApps"   # M Apps carries MStrobe's worker and gateway-ip.txt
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
}

section_vehicle() {
echo '=== MOST vehicle data probe (FBlock 05.00 from the V850; listen only) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MStrobe"
test -d "$dir" || dir="/var/opt/hmi/data/ID5/Plugins/MApps"   # M Apps carries MStrobe's worker and gateway-ip.txt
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
}

section_mtyres() {
echo '=== MDrive / MTyres: one tyre read (05.00.C01/C02/C09 Gets, read-only) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MDrive"
test -x "$dir/mtyres-qnx" || dir="/var/opt/hmi/data/ID5/Plugins/MTyres"
worker="$dir/mtyres-qnx"
if ! test -x "$worker"; then
    echo "(neither MDrive nor MTyres is installed, or the tyre reader is missing - install one, then pull this section again)"
else
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --once 2>&1
    echo "(tyre read exit status $?)"
fi
f="/var/opt/hmi/data/ID5/MDrive-tyre-units"
if test -f "$f"; then v=; read -r v < "$f"; echo "MDrive-tyre-units: $v"; else echo "MDrive-tyre-units: (not present)"; fi
f="/var/opt/hmi/data/ID5/MDrive-sport"
if test -f "$f"; then v=; read -r v < "$f"; echo "MDrive-sport: $v"; else echo "MDrive-sport: (not present)"; fi
f="/var/opt/hmi/data/ID5/MDrive-sport-top"
if test -f "$f"; then v=; read -r v < "$f"; echo "MDrive-sport-top: $v"; else echo "MDrive-sport-top: (not present)"; fi
f="/var/opt/hmi/data/ID5/MTyres-units"
if test -f "$f"; then v=; read -r v < "$f"; echo "MTyres-units: $v"; else echo "MTyres-units: (not present)"; fi
pidin 2>&1 | grep -i -e mtyres-qnx
echo
}

section_mdrive() {
echo '=== MDrive recordings (newest first; the newest is printed whole, 2 MB at most) ==='
logs="/var/opt/hmi/data/ID5/MDrive-logs"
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
for f in /var/opt/hmi/data/ID5/MDrive-health-log.txt.previous /var/opt/hmi/data/ID5/MDrive-health-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
echo
}

section_mxdrive() {
echo '=== MxDrive: xDrive modules (read-only reads, no writes) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MxDrive"
worker="$dir/mxdrive-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MxDrive is not installed, or its worker is missing - install MxDrive, then pull this section again)"
else
    test -n "$gateway" && "$worker" --host "$gateway" --status 2>&1
    echo '--- the same through the MOST tunnel (no OBD needed; reads only) ---'
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --status 2>&1
fi
for f in /var/opt/hmi/data/ID5/MxDrive-log.txt.previous /var/opt/hmi/data/ID5/MxDrive-log.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
f="/var/opt/hmi/data/ID5/MxDrive-accepted"
if test -f "$f"; then v=; read -r v < "$f"; echo "MxDrive-accepted: $v"; else echo "MxDrive-accepted: (not present)"; fi
pidin 2>&1 | grep -i mxdrive-qnx
echo
}

section_mdpf() {
echo '=== MDPF: particulate filter (read-only reads, no commands) ==='
dir="/var/opt/hmi/data/ID5/Plugins/MDPF"
worker="$dir/mdpf-qnx"
gateway=$(cat "$dir/gateway-ip.txt" 2>/dev/null)
if ! test -x "$worker"; then
    echo "(MDPF is not installed, or its worker is missing - install MDPF, then pull this section again)"
else
    test -n "$gateway" && "$worker" --host "$gateway" --status 2>&1
    echo '--- the same through the MOST tunnel (no OBD needed; reads only) ---'
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib "$worker" --most --status 2>&1
fi
for f in /var/opt/hmi/data/ID5/MDPF-log.txt.previous /var/opt/hmi/data/ID5/MDPF-log.txt /var/opt/hmi/data/ID5/MDPF-saved.txt /var/opt/hmi/data/ID5/MDPF-cancel.txt; do
    test -f "$f" || { echo "($f not present)"; continue; }
    echo "-- $f --"
    dd if="$f" bs=1048576 count=1 2>/dev/null || echo "(dd could not read $f)"
done
pidin 2>&1 | grep -i mdpf-qnx
echo
}

pass2() {
    :
    run lighting
    run mhybrid
    run modules
    run vehicle
    run mtyres
    run mdrive
    run mxdrive
    run mdpf
}

pass1

if test -z "$stopped"; then
    busy=
    i=0
    while :; do
        b=$(busy_worker)
        if test -z "$b"; then busy=; break; fi
        if test "$b" != "$busy"; then echo "W $b"; fi
        busy=$b
        if test $i -ge $WAIT; then break; fi
        sleep 1
        i=$((i + 1))
    done
    if test -n "$busy"; then
        echo "K $busy"
        echo "=== module checks skipped: $busy was still running after ${WAIT} s ===" >> "$part"
    else
        pass2
    fi
fi
final="$DIR/$name"
mv "$part" "$final"
bytes=$(wc -c < "$final")
echo "DONE $name $((bytes + 0))"
finish
exit 0
