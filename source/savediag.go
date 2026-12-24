package main

import (
	"fmt"
	"regexp"
	"strings"
)

// Save Diagnostics (docs/superpowers/specs/2026-12-12-save-diagnostics-design.md): the iDrive button runs the
// pull's own sections on the car and keeps the output as a snapshot, which the next pull collects. The script is
// built here from diagSections so the two never drift; native/plugin/savediag-snapshot.sh is its checked-in copy
// (savediag_test.go keeps them equal).

// saveDiagPass1 reads the head unit only, the logs a few minutes can overwrite first.
var saveDiagPass1 = []string{"syslog", "trace", "most", "airplayrx", "processes", "carplaypic", "carpic", "system", "network",
	"watchdog", "deps", "mcodes", "mserviceapp", "tuneapps"}

// saveDiagPass2 asks the car's modules; it never runs next to another of our workers.
var saveDiagPass2 = []string{"lighting", "mhybrid", "modules", "vehicle", "mtyres", "mdrive", "mxdrive", "mdpf"}

// saveDiagWorkers are the workers that talk to the car. AirPlay's receiver and MTools' snow don't.
func saveDiagWorkers() []string {
	var out []string
	seen := map[string]bool{"airplay-receiver-qnx": true, "mtools-snow-qnx": true, "savediag-snapshot.sh": true}
	for _, app := range apps {
		if !seen[app.worker] {
			seen[app.worker] = true
			out = append(out, app.worker)
		}
	}
	return append(out, "mtyres-qnx", "mdrive-health-qnx") // MDrive's helpers (its extras) ask the car too
}

const saveDiagHead = `#!/bin/sh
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
`

const saveDiagTail = `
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
`

func saveDiagScript(sections []diagSection, workers []string) string {
	byKey := map[string]string{}
	for _, s := range sections {
		byKey[s.key] = s.script
	}
	var b strings.Builder
	b.WriteString(saveDiagHead)
	b.WriteString("WORKERS='" + strings.Join(workers, " ") + "'\n")
	pass := func(fn string, keys []string) {
		var calls []string
		for _, k := range keys {
			script, ok := byKey[k]
			if !ok {
				continue
			}
			b.WriteString("\nsection_" + k + "() {\n" + script + "}\n")
			calls = append(calls, "    run "+k)
		}
		b.WriteString("\n" + fn + "() {\n    :\n" + strings.Join(calls, "\n") + "\n}\n")
	}
	pass("pass1", saveDiagPass1)
	pass("pass2", saveDiagPass2)
	b.WriteString("\npass1\n")
	b.WriteString(saveDiagTail)
	return b.String()
}

const saveDiagDir = root + "/SaveDiag/snapshots/"

var saveDiagName = regexp.MustCompile(`^snapshot-\d{8}-\d{6}\.txt$`)

// fetchSaveDiagSnapshots copies every finished snapshot (never a .part still being written) for the pull. Read-only.
func fetchSaveDiagSnapshots(r remoteRunner) (snaps map[string][]byte, failed []string, err error) {
	list, err := r.run(`for f in `+saveDiagDir+`*; do test -f "$f" && echo "$f"; done; exit 0`, nil, 64<<10)
	if err != nil {
		return nil, nil, fmt.Errorf("could not list Save Diagnostics snapshots: %w", err)
	}
	snaps = map[string][]byte{}
	for _, p := range strings.Split(string(list), "\n") {
		p = strings.TrimSpace(p)
		name := strings.TrimPrefix(p, saveDiagDir)
		if p == "" || strings.HasSuffix(name, ".part") {
			continue
		}
		if !strings.HasPrefix(p, saveDiagDir) || !saveDiagName.MatchString(name) {
			failed = append(failed, name+" (unexpected name, skipped)")
			continue
		}
		out, runErr := runMutation(r, "cat "+p, nil, 4<<20)
		if runErr != nil {
			failed = append(failed, name)
			continue
		}
		snaps[name] = out
	}
	return snaps, failed, nil
}
