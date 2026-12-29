package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strings"
	"testing"
	"time"
)

const saveDiagGolden = "native/plugin/savediag-snapshot.sh"

func TestSaveDiagScriptIsTheGoldenFile(t *testing.T) {
	got := saveDiagScript(diagSections, saveDiagWorkers())
	if os.Getenv("UPDATE_SAVEDIAG") == "1" {
		if err := os.WriteFile(saveDiagGolden, []byte(got), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	want, err := os.ReadFile(saveDiagGolden)
	if err != nil {
		t.Fatalf("%v (run UPDATE_SAVEDIAG=1 go test -run SaveDiagScriptIsTheGoldenFile .)", err)
	}
	if string(want) != got {
		t.Fatalf("%s is out of date: the pull's sections changed. Run UPDATE_SAVEDIAG=1 go test -run SaveDiagScriptIsTheGoldenFile .", saveDiagGolden)
	}
}

func TestSaveDiagCoversEveryPullSectionButHashes(t *testing.T) {
	var want, got []string
	for _, s := range diagSections {
		if s.key != "hashes" && s.key != "savediag" && s.key != "wheel" && s.key != "mdriveolder" { // wheel: someone must press the buttons; mdriveolder: too big
			want = append(want, s.key)
		}
	}
	seen := map[string]bool{}
	for _, k := range append(append([]string{}, saveDiagPass1...), saveDiagPass2...) {
		if seen[k] {
			t.Errorf("%s is in the snapshot twice", k)
		}
		seen[k] = true
		got = append(got, k)
	}
	sort.Strings(want)
	sort.Strings(got)
	if strings.Join(want, ",") != strings.Join(got, ",") {
		t.Fatalf("snapshot sections %v, pull sections %v", got, want)
	}
}

func TestPullVehicleProbeNeverSubscribes(t *testing.T) {
	for _, s := range diagSections {
		if s.key == "vehicle" && strings.Contains(s.script, "--subscribe") {
			t.Fatal("Pull diagnostics sends the 05.00 Notification Set (--subscribe), which rebooted M cars (issue 24)")
		}
	}
}

func TestSaveDiagNeverSubscribes(t *testing.T) {
	script := saveDiagScript(diagSections, saveDiagWorkers())
	if strings.Contains(script, "--subscribe") {
		t.Fatal("the snapshot sends the 05.00 Notification Set (--subscribe), which rebooted M cars (issue 24)")
	}
	if !strings.Contains(script, "--vehicle-probe") {
		t.Fatal("the vehicle section is missing")
	}
}

func TestSaveDiagWaitsForCarWorkersOnly(t *testing.T) {
	w := strings.Join(saveDiagWorkers(), " ")
	for _, name := range []string{"mboost-collector-qnx", "mstrobe-qnx", "mhybrid-qnx", "mtyres-qnx", "mdrive-health-qnx"} {
		if !strings.Contains(w, name) {
			t.Errorf("%s missing from %q", name, w)
		}
	}
	for _, name := range []string{"airplay-receiver-qnx", "mtools-snow-qnx", "savediag-snapshot.sh"} {
		if strings.Contains(w, name) {
			t.Errorf("%s should not hold up the module checks", name)
		}
	}
}

// saveDiagHost runs a snapshot script built from fake sections on the PC.
type saveDiagHost struct {
	t    *testing.T
	sh   string
	root string
	env  []string
}

func newSaveDiagHost(t *testing.T) *saveDiagHost {
	sh, err := exec.LookPath("sh")
	if err != nil {
		t.Skip("no sh")
	}
	root := t.TempDir()
	return &saveDiagHost{t: t, sh: sh, root: root, env: []string{"SAVEDIAG_ROOT=" + root, "SAVEDIAG_FREE_KB=500000", "SAVEDIAG_PS=true"}}
}

func (h *saveDiagHost) run(sections []diagSection, workers []string, extra ...string) string {
	h.t.Helper()
	script := filepath.Join(h.t.TempDir(), "s.sh")
	if err := os.WriteFile(script, []byte(saveDiagScript(sections, workers)), 0o755); err != nil {
		h.t.Fatal(err)
	}
	cmd := exec.Command(h.sh, script)
	cmd.Env = append(append(os.Environ(), h.env...), extra...)
	out, err := cmd.CombinedOutput()
	if err != nil {
		h.t.Fatalf("script failed: %v\n%s", err, out)
	}
	return string(out)
}

func (h *saveDiagHost) files(pattern string) []string {
	m, _ := filepath.Glob(filepath.Join(h.root, "SaveDiag", "snapshots", pattern))
	return m
}

var saveDiagSmall = []diagSection{
	{"syslog", "", "echo 'syslog line'\n"},
	{"lighting", "", "echo 'module line'\n"},
}

func TestSaveDiagHostRunWritesOneSnapshotWithHeader(t *testing.T) {
	h := newSaveDiagHost(t)
	out := h.run(saveDiagSmall, nil)
	if !regexp.MustCompile(`(?m)^DONE snapshot-\d{8}-\d{6}\.txt \d+$`).MatchString(out) {
		t.Fatalf("no DONE line:\n%s", out)
	}
	if !strings.Contains(out, "P syslog\n") || !strings.Contains(out, "P lighting\n") {
		t.Fatalf("progress lines missing:\n%s", out)
	}
	txt, part := h.files("snapshot-*.txt"), h.files("*.part")
	if len(txt) != 1 || len(part) != 0 {
		t.Fatalf("txt %v part %v", txt, part)
	}
	body, _ := os.ReadFile(txt[0])
	for _, want := range []string{"=== Save Diagnostics snapshot", "-- installed apps --", "syslog line", "module line"} {
		if !strings.Contains(string(body), want) {
			t.Errorf("snapshot lacks %q:\n%s", want, body)
		}
	}
}

func TestSaveDiagHostCapsASnapshotAt3MB(t *testing.T) {
	h := newSaveDiagHost(t)
	big := []diagSection{{"syslog", "", "dd if=/dev/zero bs=1024 count=51200 2>/dev/null\n"}, {"trace", "", "echo after\n"}}
	out := h.run(big, nil)
	if !strings.Contains(out, "\nF\n") || !strings.Contains(out, "DONE ") {
		t.Fatalf("want F and DONE:\n%s", out)
	}
	st, err := os.Stat(h.files("snapshot-*.txt")[0])
	if err != nil {
		t.Fatal(err)
	}
	if st.Size() > 3*1024*1024 {
		t.Fatalf("snapshot is %d bytes, over 3 MB", st.Size())
	}
}

func TestSaveDiagHostKeepsFiveAndCleansParts(t *testing.T) {
	h := newSaveDiagHost(t)
	dir := filepath.Join(h.root, "SaveDiag", "snapshots")
	if err := os.MkdirAll(dir, 0o755); err != nil {
		t.Fatal(err)
	}
	for _, n := range []string{"snapshot-20260101-000001.txt", "snapshot-20260101-000002.txt", "snapshot-20260101-000003.txt",
		"snapshot-20260101-000004.txt", "snapshot-20260101-000005.txt", "snapshot-20260101-000006.txt.part"} {
		os.WriteFile(filepath.Join(dir, n), []byte("old"), 0o644)
	}
	h.run(saveDiagSmall, nil)
	txt := h.files("snapshot-*.txt")
	if len(txt) != 5 || len(h.files("*.part")) != 0 {
		t.Fatalf("txt %v part %v", txt, h.files("*.part"))
	}
	if filepath.Base(txt[0]) != "snapshot-20260101-000002.txt" {
		t.Fatalf("the oldest was not the one deleted: %v", txt)
	}
}

func TestSaveDiagHostRefusesWithLittleSpace(t *testing.T) {
	h := newSaveDiagHost(t)
	out := h.run(saveDiagSmall, nil, "SAVEDIAG_FREE_KB=50000")
	if strings.TrimSpace(out) != "E space" || len(h.files("*")) != 0 {
		t.Fatalf("out %q files %v", out, h.files("*"))
	}
}

func TestSaveDiagHostStopsWhenSpaceRunsLow(t *testing.T) {
	h := newSaveDiagHost(t)
	free := filepath.Join(t.TempDir(), "free")
	os.WriteFile(free, []byte("500000\n"), 0o644)
	low := []diagSection{{"syslog", "", "echo first; echo 50000 > \"$SAVEDIAG_FREE_KB_FILE\"\n"}, {"trace", "", "echo second\n"}}
	out := h.run(low, nil, "SAVEDIAG_FREE_KB_FILE="+free)
	if !strings.Contains(out, "\nL\n") || !strings.Contains(out, "DONE ") || strings.Contains(out, "P trace") {
		t.Fatalf("want L, DONE and no trace section:\n%s", out)
	}
}

func TestSaveDiagHostSkipsModuleChecksWhileAWorkerRuns(t *testing.T) {
	h := newSaveDiagHost(t)
	out := h.run(saveDiagSmall, []string{"mhybrid-qnx"}, "SAVEDIAG_PS=echo /var/opt/hmi/data/ID5/Plugins/MHybrid/mhybrid-qnx", "SAVEDIAG_WAIT_S=1")
	if !strings.Contains(out, "W mhybrid-qnx\n") || !strings.Contains(out, "K mhybrid-qnx\n") || strings.Contains(out, "P lighting") {
		t.Fatalf("want W, K and no module section:\n%s", out)
	}
	if !strings.Contains(out, "DONE ") {
		t.Fatalf("no DONE:\n%s", out)
	}
}

func TestSaveDiagHostRefusesASecondSave(t *testing.T) {
	h := newSaveDiagHost(t)
	lock := filepath.Join(h.root, "SaveDiag", "saving")
	os.MkdirAll(lock, 0o755)
	pid, err := exec.Command(h.sh, "-c", "sleep 20 >/dev/null 2>&1 & echo $!").Output() // a save still running
	if err != nil {
		t.Fatal(err)
	}
	os.WriteFile(filepath.Join(lock, "pid"), pid, 0o644)
	out := h.run(saveDiagSmall, nil)
	if strings.TrimSpace(out) != "E busy" {
		t.Fatalf("out %q", out)
	}
	os.WriteFile(filepath.Join(lock, "pid"), []byte("999999\n"), 0o644) // a save cut off by a restart
	if out := h.run(saveDiagSmall, nil); !strings.Contains(out, "DONE ") {
		t.Fatalf("a stale lock blocked saving:\n%s", out)
	}
}

func TestSaveDiagHostQuickSectionsDoNotWaitForTheTimeLimit(t *testing.T) {
	h := newSaveDiagHost(t)
	started := time.Now()
	h.run([]diagSection{{"syslog", "", "echo a\n"}, {"trace", "", "echo b\n"}, {"most", "", "echo c\n"}}, nil)
	if d := time.Since(started); d > 10*time.Second {
		t.Fatalf("three quick sections took %v: something holds a section's output open", d)
	}
}

func TestSaveDiagHostCutsOffAHungSection(t *testing.T) {
	h := newSaveDiagHost(t)
	started := time.Now()
	out := h.run([]diagSection{{"syslog", "", "echo before; sleep 30; echo never\n"}, {"trace", "", "echo after\n"}}, nil, "SAVEDIAG_SECTION_S=2")
	if d := time.Since(started); d > 15*time.Second {
		t.Fatalf("a hung section held the save for %v", d)
	}
	if !strings.Contains(out, "P trace") || !strings.Contains(out, "DONE ") {
		t.Fatalf("the save did not carry on after the hung section:\n%s", out)
	}
}

// Review fixes (2026-12-13).

// Every app keeps a "<worker> --hmi-trace" trace sink running: it is not a busy worker.
func TestSaveDiagHostIgnoresTheTraceSink(t *testing.T) {
	h := newSaveDiagHost(t)
	out := h.run(saveDiagSmall, []string{"mstrobe-qnx"}, "SAVEDIAG_PS=echo 12 /x/Plugins/MStrobe/mstrobe-qnx --hmi-trace", "SAVEDIAG_WAIT_S=1")
	if strings.Contains(out, "W ") || !strings.Contains(out, "P lighting\n") {
		t.Fatalf("the trace sink held back the module checks:\n%s", out)
	}
}

// Launched with arguments (for example as a trace sink) the script does nothing.
func TestSaveDiagScriptIgnoresArguments(t *testing.T) {
	h := newSaveDiagHost(t)
	script := filepath.Join(t.TempDir(), "s.sh")
	if err := os.WriteFile(script, []byte(saveDiagScript(saveDiagSmall, nil)), 0o755); err != nil {
		t.Fatal(err)
	}
	cmd := exec.Command(h.sh, script, "--hmi-trace")
	cmd.Env = append(os.Environ(), h.env...)
	out, err := cmd.CombinedOutput()
	if err != nil || len(out) != 0 || len(h.files("*")) != 0 {
		t.Fatalf("err %v out %q files %v", err, out, h.files("*"))
	}
}

// QNX df (no -k, 512-byte blocks, as in real pulls): the free space is read from the end of its line.
func TestSaveDiagHostReadsThePlainDfLine(t *testing.T) {
	h := newSaveDiagHost(t)
	out := h.run(saveDiagSmall, nil, "SAVEDIAG_FREE_KB=", "SAVEDIAG_DF=echo /dev/hd0t177 277192672 96717032 180475640 35% /mnt/data/")
	if !strings.Contains(out, "DONE ") {
		t.Fatalf("plenty of space refused:\n%s", out)
	}
	out = h.run(saveDiagSmall, nil, "SAVEDIAG_FREE_KB=", "SAVEDIAG_DF=echo /dev/hd0t177 277192672 96717032 150000 99% /mnt/data/")
	if strings.TrimSpace(out) != "E space" {
		t.Fatalf("75 MB free (150000 blocks) was not refused:\n%s", out)
	}
	out = h.run(saveDiagSmall, nil, "SAVEDIAG_FREE_KB=", "SAVEDIAG_DF=false")
	if strings.TrimSpace(out) != "E space" {
		t.Fatalf("no df output was not refused:\n%s", out)
	}
}

// A module check cut off by the time limit may leave its worker running: no further section starts next to it.
func TestSaveDiagHostStopsAfterACutOffLeavesAWorker(t *testing.T) {
	h := newSaveDiagHost(t)
	ps := filepath.Join(t.TempDir(), "ps")
	os.WriteFile(ps, nil, 0o644)
	sections := []diagSection{
		{"syslog", "", "echo 'syslog line'\n"},
		{"lighting", "", "echo mstrobe-qnx > '" + filepath.ToSlash(ps) + "'; sleep 20\n"},
		{"modules", "", "echo 'module line'\n"},
	}
	out := h.run(sections, []string{"mstrobe-qnx"}, "SAVEDIAG_PS=cat "+filepath.ToSlash(ps), "SAVEDIAG_SECTION_S=1", "SAVEDIAG_WAIT_S=1")
	if strings.Contains(out, "P modules") || !strings.Contains(out, "DONE ") {
		t.Fatalf("a section started next to a cut-off worker:\n%s", out)
	}
}

// Only reading flags ever reach a worker, and the always-on pass never starts one.
func TestSaveDiagWorkersOnlyRead(t *testing.T) {
	allowed := map[string]bool{"--host": true, "--most": true, "--identify": true, "--probe": true, "--scan": true, "--vehicle-probe": true,
		"--status": true, "--once": true} // MxDrive / MDPF --status and the tyre reader's --once only read (2026-12-21)
	script := saveDiagScript(diagSections, saveDiagWorkers())
	for _, line := range strings.Split(script, "\n") {
		if !strings.Contains(line, `"$worker"`) && !strings.Contains(line, "set -- --") {
			continue
		}
		for _, f := range regexp.MustCompile(`--[a-z-]+`).FindAllString(line, -1) {
			if !allowed[f] {
				t.Errorf("worker flag %s is not on the read-only list: %s", f, line)
			}
		}
	}
	for _, s := range diagSections {
		if slices.Contains(saveDiagPass1, s.key) && strings.Contains(s.script, `"$worker"`) {
			t.Errorf("pass 1 section %s starts a worker", s.key)
		}
	}
}

// The snapshot's vehicle section only listens, and its heading says so.
func TestSaveDiagVehicleHeadingSaysListenOnly(t *testing.T) {
	script := saveDiagScript(diagSections, saveDiagWorkers())
	if strings.Contains(script, "Get + Notification") || !strings.Contains(script, "listen only") {
		t.Fatal("vehicle heading still describes the pull's Get + Notification")
	}
}

// The steering-wheel button's listen test: installer only (someone must press the buttons), and it only listens.
func TestWheelSectionIsInstallerOnlyAndListens(t *testing.T) {
	for _, s := range diagSections {
		if s.key != "wheel" {
			continue
		}
		for _, want := range []string{"--wheel-probe", "LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib",
			"(MCodes is not installed or its worker is missing", "/Plugins/MCodes"} {
			if !strings.Contains(s.script, want) {
				t.Errorf("wheel section lacks %q", want)
			}
		}
		if !strings.Contains(s.label, "volume up") || !strings.Contains(s.label, "hold") {
			t.Errorf("wheel section label does not say what to press: %q", s.label)
		}
		if slices.Contains(saveDiagPass1, "wheel") || slices.Contains(saveDiagPass2, "wheel") {
			t.Fatal("the wheel section runs in iDrive's Save Diagnostics, where nobody presses the buttons")
		}
		return
	}
	t.Fatal("no Pull diagnostics section \"wheel\"")
}

// The iDrive page shows a raw key for any section or worker missing from its name tables.
func TestSaveDiagPageNamesEverySectionAndWorker(t *testing.T) {
	page, err := os.ReadFile("native/src/savediag.cpp")
	if err != nil {
		t.Fatal(err)
	}
	for _, key := range slices.Concat(saveDiagPass1, saveDiagPass2, saveDiagWorkers()) {
		if !strings.Contains(string(page), `{"`+key+`", "`) && !strings.Contains(string(page), `{"`+key+`", N_("`) {
			t.Errorf("native/src/savediag.cpp has no name for %q", key)
		}
	}
}

// The unit has no "head" on a non-interactive shell's PATH (emulator 2026-12-22: the newest MDrive recording was missing).
func TestSaveDiagScriptNeverPipesToHead(t *testing.T) {
	script, err := os.ReadFile(saveDiagGolden)
	if err != nil {
		t.Fatal(err)
	}
	if regexp.MustCompile(`\|\s*head\b`).Match(script) {
		t.Error("the snapshot script pipes to head, which the unit cannot run")
	}
}
