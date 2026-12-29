package main

import (
	"bytes"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"testing"
	"testing/fstest"
)

var hostFileOps string

func TestMain(m *testing.M) {
	os.Exit(func() int {
		dir, err := os.MkdirTemp("", "gauge-fileops-test-")
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 1
		}
		defer os.RemoveAll(dir)
		hostFileOps = filepath.Join(dir, fileOpsName)
		compiler := os.Getenv("HOST_CC")
		if compiler == "" {
			compiler = "cc"
		}
		cmd := exec.Command(compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-o", filepath.ToSlash(hostFileOps), "native/fileops.c")
		if out, err := cmd.CombinedOutput(); err != nil {
			fmt.Fprintf(os.Stderr, "build file operations test helper: %v\n%s", err, out)
			return 1
		}
		hostFileOps = testShellPath(hostFileOps)
		if err := loadTestPayload(); err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 1
		}
		return m.Run()
	}())
}

// Windows tests use Cygwin's POSIX compiler and shell; the application and
// race detector still run as native Windows Go processes.
func testShellPath(path string) string {
	if runtime.GOOS != "windows" {
		return path
	}
	out, err := exec.Command("cygpath", "-u", path).Output()
	if err != nil {
		panic(err)
	}
	return strings.TrimSpace(string(out))
}

func executableOnHost(path string) bool {
	if runtime.GOOS == "windows" {
		// Windows cannot mark an ARM program executable (see shellFixture.run): a regular file is the PC's check.
		info, err := os.Stat(path)
		return err == nil && info.Mode().IsRegular()
	}
	return exec.Command("sh", "-c", "test -x "+testShellPath(path)).Run() == nil
}

func loadTestPayload() error {
	payload := fstest.MapFS{
		"payload/tools/" + fileOpsName: {Data: []byte("host-test helper")},
	}
	for _, app := range apps {
		prefix := "payload/" + app.name + "/"
		for _, name := range []string{app.name + ".manifest", app.name + ".xml"} {
			data, err := os.ReadFile(filepath.Join("native", "plugin", name))
			if err != nil {
				return err
			}
			payload[prefix+name] = &fstest.MapFile{Data: data}
		}
		for _, name := range append([]string{app.name + "_ALL_Images.zip", app.name + "_ALL_Texts.zip", "lib" + app.name + ".so", app.worker}, app.extras...) {
			payload[prefix+name] = &fstest.MapFile{Data: []byte(name)}
		}
	}
	for _, car := range mstrobeCars[1:] { // MStrobe car pictures (2026-12-09)
		for _, name := range []string{"MStrobe_ALL_Images.zip", "MStrobe_screen.pak", "MApps_MStrobe_screen.pak"} {
			payload[mstrobeCarsDir+"/"+car+"/"+name] = &fstest.MapFile{Data: []byte(car + " " + name)}
		}
	}
	v2, err := os.ReadFile(filepath.Join("native", "plugin", "mhdlive-v2", "MHDLive.xml")) // MHDLive V2 (2026-12-11)
	if err != nil {
		return err
	}
	payload[mhdliveV2Dir+"/MHDLive.xml"] = &fstest.MapFile{Data: v2}
	payload[mhdliveV2Dir+"/MHDLive_screen.pak"] = &fstest.MapFile{Data: []byte("V2 MHDLive_screen.pak")}
	bundled = payload
	return nil
}

type identifyOnly struct {
	version string
	t       *testing.T
}

func (r identifyOnly) run(cmd string, _ []byte, _ int) ([]byte, error) {
	r.t.Helper()
	if cmd != "cat /opt/sys/etc/nbt_version.txt" {
		r.t.Fatalf("unexpected command on blocked firmware: %s", cmd)
	}
	return []byte(r.version + "\r\n"), nil
}

func TestFirmwareIsApprovedByFrameworkPair(t *testing.T) {
	other := compatibilityFixture{app: []byte("other app"), core: []byte("other core"), display: "- original size: x=1280, y=480\n"}
	input := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", DisplayResolution: "1280x480"}
	reportsHead := func(_, _ string) (string, error) { return input.Head, nil }
	// Unknown names and listed names with other framework files are refused after the fingerprint check.
	for version, want := range map[string]string{"NBTevo_H16205L": "no approved framework pair",
		"NBTevo_Z24000I": "no approved framework pair", "NBTevo_M17345I": "differs from the listed profile"} {
		fixture := other
		fixture.identifyOnly = identifyOnly{version, t}
		typed := input
		typed.Version = version
		if got := inspect(fixture, typed, reportsHead); got.Ready || got.Version != version || !strings.Contains(got.Result, want) {
			t.Errorf("%s: %+v", version, got)
		}
	}
	// A capture-only profile is recognised but not installed.
	pending := other
	pending.identifyOnly = identifyOnly{"NBTevo_J16383I", t}
	saved := profiles["NBTevo_J16383I"]
	profiles["NBTevo_J16383I"] = frameworkPair{digest(pending.app), digest(pending.core)}
	input.Version = "NBTevo_J16383I"
	if got := inspect(pending, input, reportsHead); got.Ready || !strings.Contains(got.Result, "not been checked") {
		t.Error(got)
	}
	profiles["NBTevo_J16383I"] = saved
	// An approved pair is accepted under a different firmware name.
	alias := other
	alias.identifyOnly = identifyOnly{"NBTevo_Z24000I", t}
	savedV := profiles["NBTevo_V20153I"]
	profiles["NBTevo_V20153I"] = frameworkPair{digest(alias.app), digest(alias.core)}
	defer func() { profiles["NBTevo_V20153I"] = savedV }()
	input.Version = "NBTevo_Z24000I"
	if got := inspect(alias, input, reportsHead); !got.Ready {
		t.Error(got)
	}
	got := inspect(identifyOnly{"NBTevo_N18092I", t}, vehicleInput{Version: "NBTevo_Y24073J"}, checkGateway)
	if got.Ready || !strings.Contains(got.Result, "differs") {
		t.Fatal(got)
	}
}

// NBTevo_N18092I (an M235i's firmware): its listed framework pair is approved, not capture-only, and a car
// reporting N18092I with that pair passes the compatibility check.
func TestN18092IIsAccepted(t *testing.T) {
	pair := profiles["NBTevo_N18092I"]
	if pair.app == "" || pair.core == "" || captureOnly["NBTevo_N18092I"] || !approvedFrameworkPair(pair) {
		t.Fatalf("N18092I profile not approved: %+v", pair)
	}
	fixture := compatibilityFixture{app: []byte("n18 app"), core: []byte("n18 core"), display: "- original size: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"NBTevo_N18092I", t}
	defer func(saved frameworkPair) { profiles["NBTevo_N18092I"] = saved }(pair)
	profiles["NBTevo_N18092I"] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	input := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", Version: "NBTevo_N18092I", DisplayResolution: "1280x480"}
	reportsHead := func(_, _ string) (string, error) { return input.Head, nil }
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.Version != "NBTevo_N18092I" {
		t.Fatalf("N18092I refused: %+v", got)
	}
}

// onJ5 answers like the head unit's J5 co-processor (hu-jacinto, 169.254.199.99): QNX 6.5.0 ARM like the main
// processor, but without iDrive's files. Two reports on 2026-12-09 (Y21432J, Q18491I) had the installer on it.
type onJ5 struct{ compatibilityFixture }

const j5Uname = "QNX hu-jacinto 6.5.0 2015/12/01-10:59:38EST J5_Evo armle\n"

func (r onJ5) run(cmd string, input []byte, limit int) ([]byte, error) {
	if cmd == "uname -a" {
		return []byte(j5Uname), nil
	}
	if strings.HasPrefix(cmd, "cat /opt/hmi/") {
		return nil, fmt.Errorf("Process exited with status 1: %s: No such file or directory", strings.TrimPrefix(cmd, "cat "))
	}
	return r.compatibilityFixture.run(cmd, input, limit)
}

func TestJ5AddressIsNamed(t *testing.T) {
	fixture := compatibilityFixture{app: []byte("app"), core: []byte("core"), display: "- original size: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"NBTevo_Y21432J", t}
	input := vehicleInput{Head: "169.254.199.99", Gateway: "169.254.78.76", Version: "NBTevo_Y21432J", DisplayResolution: "1280x480"}
	reportsHead := func(_, _ string) (string, error) { return input.Head, nil }
	got := inspect(onJ5{fixture}, input, reportsHead)
	if got.Ready || !strings.Contains(got.Result, "J5") || !strings.Contains(got.Result, "169.254.199.99") ||
		!strings.Contains(got.Result, "169.254.199.119") || strings.Contains(got.Result, "Could not read") {
		t.Fatalf("J5 not named: %+v", got)
	}
	if msg, onJ5 := j5Refusal(onJ5{fixture}, input.Head); !onJ5 || msg != got.Result {
		t.Fatalf("j5Refusal: %v %q", onJ5, msg)
	}
	// The main processor (hu-omap) is not refused.
	if msg, onJ5 := j5Refusal(fixture, "169.254.199.119"); onJ5 || msg != "" {
		t.Fatalf("main processor refused: %q", msg)
	}
}

// Issue 66 (2026-12-18): a car's gateway-ip.txt held 169.254.199.99, the J5 co-processor. It is never the gateway.
func TestJ5IsNotTheGateway(t *testing.T) {
	fixture := compatibilityFixture{app: []byte("app"), core: []byte("core"), display: "- original size: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"NBTevo_Y21432J", t}
	defer func(saved frameworkPair) { profiles["NBTevo_Y21432J"] = saved }(profiles["NBTevo_Y21432J"])
	profiles["NBTevo_Y21432J"] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	input := vehicleInput{Head: "169.254.199.119", Gateway: "169.254.199.99", Version: "NBTevo_Y21432J", DisplayResolution: "1280x480"}
	asked := false
	check := func(_, _ string) (string, error) { asked = true; return input.Head, nil }
	got := inspect(fixture, input, check)
	if got.Ready || asked || !strings.Contains(got.Result, "J5") || !strings.Contains(got.Result, "leave the gateway empty") {
		t.Fatalf("J5 taken as the gateway (asked %v): %+v", asked, got)
	}
	if gw := gatewayForCar(shellFixture{dir: t.TempDir()}, "169.254.199.99"); gw != "" {
		t.Fatalf("J5 saved as the gateway: %q", gw)
	}
}

// lockedCar is a car with the install lock left behind: state is what the lock inspection finds.
type lockedCar struct {
	compatibilityFixture
	state string
}

func (r lockedCar) run(cmd string, input []byte, limit int) ([]byte, error) {
	if cmd == installLockCheck {
		return []byte("locked\n"), nil
	}
	if cmd == "/bin/sh -s" {
		return []byte(r.state + "\nInstall lock: report"), nil
	}
	return r.compatibilityFixture.run(cmd, input, limit)
}

// Full review M3 (a, b): Check says what the lock means before Install is pressed, and in the review case names
// Uninstall as the way out (its settings go to the backup folder) instead of only "needs review".
func TestCheckShowsALeftoverLock(t *testing.T) {
	fixture := compatibilityFixture{app: []byte("app"), core: []byte("core"), display: "- original size: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"NBTevo_Y21432J", t}
	defer func(saved frameworkPair) { profiles["NBTevo_Y21432J"] = saved }(profiles["NBTevo_Y21432J"])
	profiles["NBTevo_Y21432J"] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	input := vehicleInput{Head: "169.254.21.10", Version: "NBTevo_Y21432J", DisplayResolution: "1280x480"}
	none := func(_, _ string) (string, error) { return "", nil }
	got := inspect(lockedCar{fixture, "staged-only"}, input, none)
	if got.Problem != "leftover" || !got.Ready { // the page shows a box only for a Problem (launcher audit 2026-12-22)
		t.Fatalf("a clearable lock at Check has no box of its own: %+v", got)
	}
	if !got.CanRecover || !strings.Contains(got.Result, "Clean up and install") {
		t.Fatalf("a clearable lock is not offered at Check: %+v", got)
	}
	got = inspect(lockedCar{fixture, "review"}, input, none)
	if got.Problem != "leftoverbig" {
		t.Fatalf("the review case at Check has no box of its own: %+v", got)
	}
	if got.CanRecover || !strings.Contains(got.Result, "Uninstall") || !strings.Contains(got.Result, "settings") {
		t.Fatalf("the review case names no way out at Check: %+v", got)
	}
}

// unreadableFramework fails the framework read the way a car can (a Y21432J report, 2026-12-09: SSH and uname
// worked, only this read failed), so the message must carry the real reason instead of hiding it.
type unreadableFramework struct {
	compatibilityFixture
	name string
}

func (r unreadableFramework) run(cmd string, input []byte, limit int) ([]byte, error) {
	if cmd == "cat /opt/hmi/ID5/lib/"+r.name {
		return nil, fmt.Errorf("Process exited with status 1: cat: /opt/hmi/ID5/lib/%s: Permission denied", r.name)
	}
	return r.compatibilityFixture.run(cmd, input, limit)
}

func TestFrameworkReadErrorIsShown(t *testing.T) {
	for _, name := range []string{appFramework, coreFramework} {
		fixture := compatibilityFixture{app: []byte("app"), core: []byte("core"), display: "- original size: x=1280, y=480\n"}
		fixture.identifyOnly = identifyOnly{"NBTevo_Y21432J", t}
		input := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", Version: "NBTevo_Y21432J", DisplayResolution: "1280x480"}
		reportsHead := func(_, _ string) (string, error) { return input.Head, nil }
		got := inspect(unreadableFramework{fixture, name}, input, reportsHead)
		if got.Ready || !strings.Contains(got.Result, "Could not read "+name+" over SSH") ||
			!strings.Contains(got.Result, "Permission denied") || !strings.Contains(got.Result, "temporary SSH access") {
			t.Fatalf("%s: read error not shown: %+v", name, got)
		}
	}
}

// A car that tells no iDrive version (China cars show none either, issue 108) is judged by its framework files, as
// every car is; a typed version still counts, and a typo (digit 1 for the final letter I) is refused.
func TestVersionAndResolutionAreRequired(t *testing.T) {
	pair := profiles["NBTevo_N18092I"]
	fixture := compatibilityFixture{app: []byte("n18 app"), core: []byte("n18 core"), display: "- original size: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"", t} // the version file gives nothing
	defer func(saved frameworkPair) { profiles["NBTevo_N18092I"] = saved }(pair)
	profiles["NBTevo_N18092I"] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	reportsHead := func(_, _ string) (string, error) { return "169.254.21.10", nil }
	for _, c := range []struct{ version, display, want string }{
		{"NBTevo_N180921", "1280x480", "Enter the full NBTevo code"},
		{"N18092I", "1280x480", "Enter the full NBTevo code"},
	} {
		in := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", Version: c.version, DisplayResolution: c.display}
		if got := inspect(fixture, in, reportsHead); got.Ready || !strings.Contains(got.Result, c.want) {
			t.Errorf("%q/%q: %+v", c.version, c.display, got)
		}
	}
	in := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", Version: "nbtevo_n18092i", DisplayResolution: "1280x480"}
	if got := inspect(fixture, in, reportsHead); !got.Ready || got.Version != "NBTevo_N18092I" {
		t.Fatalf("typed version refused: %+v", got)
	}
	in.Version = ""
	if got := inspect(fixture, in, reportsHead); !got.Ready || got.Version != "" {
		t.Fatalf("approved files refused for want of a version: %+v", got)
	}
	fixture.app = []byte("other app")
	if got := inspect(fixture, in, reportsHead); got.Ready || got.Problem != "noversion" {
		t.Fatalf("unknown files without a version: %+v", got)
	}
}

// The installer fills in what the car reports: the version from nbt_version.txt and one of the three tested
// screen sizes, so nobody has to type them (2026-12-20). A typed version still has to match the car.
func TestVersionAndScreenAreDetected(t *testing.T) {
	pair := profiles["NBTevo_N18092I"]
	fixture := compatibilityFixture{app: []byte("n18 app"), core: []byte("n18 core"), display: "- original size: x=1280, y=480\n"}
	fixture.identifyOnly = identifyOnly{"NBTevo_N18092I", t}
	defer func(saved frameworkPair) { profiles["NBTevo_N18092I"] = saved }(pair)
	profiles["NBTevo_N18092I"] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	reportsHead := func(_, _ string) (string, error) { return "169.254.21.10", nil }
	in := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3"}
	got := inspect(fixture, in, reportsHead)
	if !got.Ready || got.Version != "NBTevo_N18092I" || got.screen != (panel{1280, 480}) || got.Resolution != "1280x480" {
		t.Fatalf("not detected: %+v", got)
	}
	if got.ThemesMade || !slices.Equal(got.ThemesOnCar, []string{"vice"}) { // no themes are made for N18092I
		t.Fatalf("iDrive themes not read: %+v", got)
	}
	in.Version = "NBTevo_M17345I"
	if got := inspect(fixture, in, reportsHead); got.Ready || !strings.Contains(got.Result, "differs from the version reported") {
		t.Fatalf("typed mismatch accepted: %+v", got)
	}
}

func TestFirmwareProfilesAreLoaded(t *testing.T) {
	if len(profiles) != 27 || !strings.HasPrefix(profiles["NBTevo_T22181I"].app, "48e2aa1f6abb") || profiles["NBTevo_W20204I"] != profiles["NBTevo_V20153I"] || !captureOnly["NBTevo_J16383I"] ||
		profiles["NBTevo_T24081I"] != profiles["NBTevo_Y24073J"] {
		t.Fatal(len(profiles))
	}
}

type shellFixture struct {
	dir                   string
	failMapRename         bool
	corruptStagedRead     bool
	failStagedRead        bool
	failUninstallRename   bool
	failUnlock            bool
	failPluginRemoval     bool
	populateBeforeRemoval bool
	failStageMkdir        bool
	failPublishApp        string // this app's move from new-<App> to Plugins/<App> fails (M Apps swap rollback)
	df, pidin             string // what the car's df and pidin print (full review S2, S3); "" = the PC's own
}

func (f shellFixture) run(command string, input []byte, _ int) ([]byte, error) {
	// Simulate the head unit with real local shell/filesystem semantics.
	const missingUtilities = "printf() { return 126; }\nls() { return 126; }\nrmdir() { echo 'rmdir: cannot execute - No such file or directory' >&2; return 126; }\nmv() { return 126; }\nhead() { echo 'head: cannot execute - No such file or directory' >&2; return 126; }\n"
	shellDir := testShellPath(f.dir)
	cmd := strings.ReplaceAll(command, root, shellDir)
	if f.failStageMkdir && strings.HasPrefix(command, "umask 022 && mkdir ") && strings.HasSuffix(command, "/new-MBoost") {
		return nil, fmt.Errorf("simulated staging mkdir failure")
	}
	if strings.HasSuffix(command, "/"+fileOpsName+" check") {
		start := strings.LastIndex(cmd, " && ")
		cmd = cmd[:start] + " && " + hostFileOps + " check"
	}
	if f.corruptStagedRead && strings.HasPrefix(command, "cat ") && strings.HasSuffix(command, "/new-MBoost/MBoost.xml") {
		return []byte("truncated upload"), nil
	}
	if f.failStagedRead && strings.HasPrefix(command, "cat ") && strings.HasSuffix(command, "/new-MBoost/MBoost.xml") {
		return []byte("trunc"), errors.New("remote command exited without exit status or exit signal")
	}
	if strings.HasPrefix(command, "find ") {
		cmd += " | sed 's|" + shellDir + "|" + root + "|'"
	}
	if command == "/bin/sh -s" {
		input = bytes.ReplaceAll(input, []byte(root), []byte(shellDir))
		input = bytes.ReplaceAll(input, []byte(`"$ops"`), []byte("test_fileops"))
		guard := ""
		if f.failMapRename {
			guard = `case "$1:$2:$3" in move:*/new-MHDLive:*/Plugins/MHDLive) return 1;; esac; `
		}
		if f.failUninstallRename {
			guard = `case "$1:$2:$3" in move:*/Plugins/MHDLive:*/removed-MHDLive) return 1;; esac; `
		}
		if f.failPublishApp != "" {
			guard += `case "$1:$2:$3" in move:*/new-` + f.failPublishApp + `:*/Plugins/` + f.failPublishApp + `) return 1;; esac; `
		}
		if f.failUnlock {
			guard += `if test "$1" = unlock; then return 1; fi; `
		}
		if f.failPluginRemoval {
			guard += `case "$1:$2" in unlock:*/Plugins/MBoost) return 1;; esac; `
		}
		if f.populateBeforeRemoval {
			guard += `case "$1:$2" in unlock:*/Plugins/MBoost) echo arrived > "$2/arrived.txt";; esac; `
		}
		input = append([]byte(missingUtilities+"test_fileops() { "+guard+hostFileOps+" \"$@\"; }\n"), input...)
	}
	if runtime.GOOS == "windows" {
		// Windows' POSIX shell counts a file as executable only by its extension or a #! line, never an ARM ELF
		// program, so "test -x" on an uploaded worker always fails here. On the car it is a real check; here
		// "it is there" is the closest the PC can test (2026-11-30: the 8 Windows-only install test failures).
		cmd = strings.ReplaceAll(cmd, "test -x ", "test -f ")
		input = bytes.ReplaceAll(input, []byte("test -x "), []byte("test -f "))
	}
	fakes := ""
	if f.df != "" {
		fakes += "df() { echo '" + f.df + "'; }\n"
	}
	if f.pidin != "" {
		fakes += "pidin() { echo '" + f.pidin + "'; }\n"
	}
	process := exec.Command("sh", "-c", missingUtilities+fakes+cmd)
	process.Stdin = bytes.NewReader(input)
	out, err := process.Output()
	if failure, ok := err.(*exec.ExitError); ok {
		return out, fmt.Errorf("%w: %s", err, bytes.TrimSpace(failure.Stderr))
	}
	return out, err
}

func TestInstallStagesThreeAndRestoresAfterFailedRename(t *testing.T) {
	for _, failure := range []bool{false, true} {
		t.Run(fmt.Sprint(failure), func(t *testing.T) {
			dir := t.TempDir()
			old := filepath.Join(dir, "Plugins", "MBoost")
			if err := os.MkdirAll(old, 0755); err != nil {
				t.Fatal(err)
			}
			manifest := []byte("<plugin><name>MBoost</name></plugin>")
			if err := os.WriteFile(filepath.Join(old, "MBoost.manifest"), manifest, 0644); err != nil {
				t.Fatal(err)
			}
			tx, err := install(shellFixture{dir: dir, failMapRename: failure}, "169.254.21.3", panel{1440, 540}, false, separateApps)
			if failure {
				if err == nil || !strings.Contains(err.Error(), "Could not publish MHDLive") {
					t.Fatalf("expected rollback, got %v", err)
				}
				got, e := os.ReadFile(filepath.Join(old, "MBoost.manifest"))
				if e != nil || !bytes.Equal(got, manifest) {
					t.Fatal("original plugin was not restored", e)
				}
				for _, name := range []string{"MShift", "MHDLive"} {
					if _, e := os.Stat(filepath.Join(dir, "Plugins", name)); !os.IsNotExist(e) {
						t.Fatalf("%s was published", name)
					}
				}
				if _, e := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(e) {
					t.Fatalf("rollback left an install lock: %v", e)
				}
				if _, e := install(shellFixture{dir: dir}, "169.254.21.3", panel{1440, 540}, false, separateApps); e != nil {
					t.Fatalf("retry after rollback: %v", e)
				}
				return
			}
			if err != nil {
				t.Fatal(err)
			}
			backup := filepath.Join(dir, filepath.Base(tx), "old-MBoost", "MBoost.manifest")
			got, e := os.ReadFile(backup)
			if e != nil || !bytes.Equal(got, manifest) {
				t.Fatal("backup was not preserved", e)
			}
			if _, e := os.Stat(filepath.Join(dir, "Plugins", "EngineCodes")); !os.IsNotExist(e) {
				t.Fatalf("unrelated EngineCodes menu was installed: %v", e)
			}
			for _, app := range separateApps {
				live := filepath.Join(dir, "Plugins", app.name)
				got, e := os.ReadFile(filepath.Join(live, "gateway-ip.txt"))
				if e != nil || string(got) != "169.254.21.3\n" {
					t.Fatalf("wrong gateway for %s", app.name)
				}
				xml, e := os.ReadFile(filepath.Join(live, app.name+".xml"))
				base, _ := fs.ReadFile(bundled, "payload/"+app.name+"/"+app.name+".xml")
				if e != nil || !bytes.Equal(xml, scaleLayout(base, app.name, panel{1440, 540})) {
					t.Fatalf("%s: expected the scaled wide layout: %v", app.name, e)
				}
				// Native menu-only apps have no explicit geometry
				// to scale; MBoost's canvas must actually change at this resolution.
				if app.name == "MBoost" && bytes.Equal(xml, base) {
					t.Fatal("MBoost canvas was not scaled")
				}
				if !executableOnHost(filepath.Join(live, app.worker)) {
					t.Fatalf("%s is not executable", app.worker)
				}
			}
		})
	}
}

// The car's install message says why the read-back failed (one car, 2026-12-19: no reason was shown).
func TestUploadVerificationSaysWhy(t *testing.T) {
	for _, c := range []struct {
		fixture shellFixture
		want    string
	}{
		{shellFixture{corruptStagedRead: true}, "read back 16 of "},
		{shellFixture{failStagedRead: true}, "reading it back failed after 5 of "},
		{shellFixture{failStagedRead: true}, "remote command exited without exit status"},
	} {
		dir := t.TempDir()
		c.fixture.dir = dir
		_, err := install(c.fixture, "169.254.21.3", panel{1280, 480}, false, separateApps)
		if err == nil || !strings.Contains(err.Error(), "upload verification failed for MBoost.xml") || !strings.Contains(err.Error(), c.want) {
			t.Fatalf("want %q in the reason, got %v", c.want, err)
		}
	}
}

func TestStagedReadbackMismatchLeavesLivePluginsAlone(t *testing.T) {
	dir := t.TempDir()
	live := filepath.Join(dir, "Plugins", "MBoost")
	if err := os.MkdirAll(live, 0755); err != nil {
		t.Fatal(err)
	}
	manifest := []byte("<plugin><name>MBoost</name></plugin>")
	path := filepath.Join(live, "MBoost.manifest")
	if err := os.WriteFile(path, manifest, 0644); err != nil {
		t.Fatal(err)
	}
	_, err := install(shellFixture{dir: dir, corruptStagedRead: true}, "169.254.21.3", panel{1280, 480}, false, separateApps)
	if err == nil || !strings.Contains(err.Error(), "upload verification failed for MBoost.xml") {
		t.Fatalf("expected upload verification failure, got %v", err)
	}
	actual, err := os.ReadFile(path)
	if err != nil || !bytes.Equal(actual, manifest) {
		t.Fatal("existing plugin was changed", err)
	}
	if _, err := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(err) {
		t.Fatal("publication started after a failed staged readback", err)
	}
}

func TestPublicationLeavesAnExistingLockAlone(t *testing.T) {
	dir := t.TempDir()
	lock := filepath.Join(dir, "AppInstaller-install-lock")
	if err := os.Mkdir(lock, 0755); err != nil {
		t.Fatal(err)
	}
	fixture := shellFixture{dir: dir}
	if _, err := fixture.run("/bin/sh -s", publicationScript(root+"/"+backupPrefix+"test", apps), 1024); err == nil || !strings.Contains(err.Error(), "lock already exists") {
		t.Fatalf("expected a lock error, got %v", err)
	}
	if _, err := os.Stat(lock); err != nil {
		t.Fatal(err)
	}
}

func TestBlockedInstallReportsPreviousTransactionWithoutChanges(t *testing.T) {
	dir := t.TempDir()
	lock := filepath.Join(dir, "AppInstaller-install-lock")
	tx := filepath.Join(dir, backupPrefix+"ae68da9e4a9d7ec9")
	for _, path := range []string{lock, filepath.Join(tx, "old-MBoost"), filepath.Join(tx, "new-MShift"), filepath.Join(dir, "Plugins", "MBoost")} {
		if err := os.MkdirAll(path, 0755); err != nil {
			t.Fatal(err)
		}
	}
	marker := filepath.Join(tx, "fresh-MHDLive")
	if err := os.WriteFile(marker, nil, 0644); err != nil {
		t.Fatal(err)
	}
	newTx, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, true, separateApps)
	if newTx != "" || err == nil {
		t.Fatalf("expected a read-only lock report, got %q, %v", newTx, err)
	}
	for _, line := range []string{"Lock type: directory", "Live app paths:", "MBoost: directory", backupPrefix + "ae68da9e4a9d7ec9", "old-MBoost: directory", "new-MShift: directory", "fresh-MHDLive: file"} {
		if !strings.Contains(err.Error(), line) {
			t.Fatalf("report missing %q: %v", line, err)
		}
	}
	for _, path := range []string{lock, filepath.Join(tx, "old-MBoost"), marker} {
		if _, err := os.Stat(path); err != nil {
			t.Fatal(err)
		}
	}
	transactions, err := filepath.Glob(filepath.Join(dir, backupPrefix+"????????????????"))
	if err != nil || len(transactions) != 1 || transactions[0] != tx {
		t.Fatalf("blocked attempt created another transaction: %v, %v", transactions, err)
	}
}

// lostAfterPublication drops the link at the read-back of the published files: the apps are already live.
type lostAfterPublication struct{ shellFixture }

func (f lostAfterPublication) run(command string, input []byte, limit int) ([]byte, error) {
	if strings.HasPrefix(command, "cat "+root+"/Plugins/") {
		return nil, errors.New("simulated lost link")
	}
	return f.shellFixture.run(command, input, limit)
}

// Full review M3d: a link lost after publication is not "Install stopped": the apps are installed and only the
// final check is missing. The old uncoloured accent copies (issue 20) are forgotten in the publication itself.
func TestLostLinkAfterPublicationSaysTheAppsAreInstalled(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "Plugins"), 0755); err != nil {
		t.Fatal(err)
	}
	_, err := install(lostAfterPublication{shellFixture{dir: dir}}, "169.254.21.3", panel{1280, 480}, false, separateApps)
	var published *publishedUnchecked
	if !errors.As(err, &published) || !strings.Contains(err.Error(), "installed") || !strings.Contains(err.Error(), "Install again") {
		t.Fatalf("a lost link after publication reads as a failed install: %v", err)
	}
	if _, statErr := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(statErr) {
		t.Fatalf("the lock is left behind after publication: %v", statErr)
	}
	for _, app := range apps {
		if slices.Contains(accentApps, app.name) {
			script := string(publicationScript("/tx", []plugin{app}, true))
			forget, done := strings.Index(script, "rm -rf '"+root+"/MTools-accent/apps/"+app.name+"'"), strings.LastIndex(script, "done_ok=1")
			if forget < 0 || forget > done {
				t.Fatalf("the publication of %s does not forget its old accent copies before it ends", app.name)
			}
			break
		}
	}
}

// Full review S2: a car without room for the new apps is refused before anything is uploaded (QNX df: 512-byte blocks,
// available third from last), and a df that cannot be read does not stop the install.
func TestInstallRefusesACarWithoutRoom(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "Plugins"), 0755); err != nil {
		t.Fatal(err)
	}
	_, err := install(shellFixture{dir: dir, df: "/dev/hd0t177 1000000 998000 2000 99% /var"}, "169.254.21.3",
		panel{1280, 480}, false, separateApps)
	if err == nil || !strings.Contains(err.Error(), "free space") {
		t.Fatalf("a full car was not refused: %v", err)
	}
	for _, app := range separateApps {
		if _, e := os.Stat(filepath.Join(dir, "Plugins", app.name)); !os.IsNotExist(e) {
			t.Fatalf("%s was installed on a full car", app.name)
		}
	}
	if left, _ := filepath.Glob(filepath.Join(dir, backupPrefix+"*")); len(left) != 0 {
		t.Fatalf("the refused install left folders behind: %v", left)
	}
	if _, e := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(e) {
		t.Fatalf("the refused install left its lock: %v", e)
	}
	if _, err := install(shellFixture{dir: dir, df: "df: cannot stat"}, "169.254.21.3", panel{1280, 480}, false,
		separateApps); err != nil {
		t.Fatalf("an unreadable df stopped the install: %v", err)
	}
}

// Full review S2: an install clears earlier uploads that never reached publication (only new-* and the helper), and
// keeps every real backup.
func TestInstallClearsOldHalfUploads(t *testing.T) {
	dir := t.TempDir()
	half := filepath.Join(dir, backupPrefix+"0123456789abcdef")
	kept := filepath.Join(dir, backupPrefix+"fedcba9876543210")
	for _, path := range []string{filepath.Join(dir, "Plugins"), filepath.Join(half, "new-MBoost"), filepath.Join(kept, "old-MBoost")} {
		if err := os.MkdirAll(path, 0755); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.WriteFile(filepath.Join(half, fileOpsName), []byte("helper"), 0755); err != nil {
		t.Fatal(err)
	}
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, separateApps); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(half); !os.IsNotExist(err) {
		t.Fatalf("the half upload was left: %v", err)
	}
	if _, err := os.Stat(filepath.Join(kept, "old-MBoost")); err != nil {
		t.Fatalf("a real backup was removed: %v", err)
	}
}

func TestStagedOnlyLockRecoveryInstallsAllApps(t *testing.T) {
	dir := t.TempDir()
	lock := filepath.Join(dir, "AppInstaller-install-lock")
	previous := filepath.Join(dir, backupPrefix+"0123456789abcdef")
	for _, path := range []string{lock, filepath.Join(dir, "Plugins")} {
		if err := os.Mkdir(path, 0755); err != nil {
			t.Fatal(err)
		}
	}
	for _, app := range apps {
		if err := os.MkdirAll(filepath.Join(previous, "new-"+app.name), 0755); err != nil {
			t.Fatal(err)
		}
	}
	partial := filepath.Join(dir, backupPrefix+"fedcba9876543210", "new-MBoost")
	if err := os.MkdirAll(partial, 0755); err != nil {
		t.Fatal(err)
	}
	fixture := shellFixture{dir: dir}
	_, err := install(fixture, "169.254.21.3", panel{1280, 480}, false, separateApps)
	blocked, ok := err.(*blockedInstall)
	if !ok || !blocked.canRecover {
		t.Fatalf("expected a recoverable staged transaction: %v", err)
	}
	// Recheck on confirmation. A file appearing in the lock rules out recovery.
	guard := filepath.Join(lock, ".owner")
	if err := os.WriteFile(guard, []byte("active"), 0600); err != nil {
		t.Fatal(err)
	}
	_, err = install(fixture, "169.254.21.3", panel{1280, 480}, true, separateApps)
	if blocked, ok := err.(*blockedInstall); !ok || blocked.canRecover {
		t.Fatalf("expected a nonempty lock to block recovery: %v", err)
	}
	if err := os.Remove(guard); err != nil {
		t.Fatal(err)
	}
	if _, err := install(fixture, "169.254.21.3", panel{1280, 480}, true, separateApps); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(lock); !os.IsNotExist(err) {
		t.Fatal("install lock remains", err)
	}
	// Full review S2: the earlier upload never reached publication (only new-*), so the install clears it.
	if _, err := os.Stat(previous); !os.IsNotExist(err) {
		t.Fatal("the earlier unpublished upload was left", err)
	}
	for _, app := range separateApps {
		if !executableOnHost(filepath.Join(dir, "Plugins", app.name, app.worker)) {
			t.Fatal("new worker is missing or not executable")
		}
	}
}

type compatibilityFixture struct {
	identifyOnly
	app, core []byte
	display   string
}

func (r compatibilityFixture) run(cmd string, _ []byte, _ int) ([]byte, error) {
	switch cmd {
	case "cat /opt/sys/etc/nbt_version.txt":
		return []byte(r.version), nil
	case "uname -a":
		return []byte("QNX hu-omap 6.5.0 2015/12/01 TI-OMAP5432-uEVM armle\n"), nil
	case "cat /opt/hmi/ID5/lib/" + appFramework:
		return r.app, nil
	case "cat /opt/hmi/ID5/lib/" + coreFramework:
		return r.core, nil
	case screenCommand:
		return []byte(r.display), nil
	}
	if strings.HasPrefix(cmd, "for f in ") {
		return []byte("#Coded is: def,1180_480,touch_screen\n"), nil
	}
	if strings.Contains(cmd, themesDir) {
		return []byte("vice\n"), nil
	}
	if cmd == writableCheck || cmd == installedCheck() || cmd == carLanguageCheck || cmd == installLockCheck || cmd == freeSpaceScript || cmd == hddSpaceScript || cmd == recordedAppsCheck {
		return nil, nil
	}
	r.t.Fatalf("unexpected check: %s", cmd)
	return nil, nil
}

// GitHub issue 6 (2017 F13 M6, 2026-12-09 report): "get screen 0" gave no properties, so the installer asked for
// a size and the user chose 1280x480, but iDrive draws on a 1440x540 layer (every layer's "original size"). The
// layer's size is then the car's size, as the full-screen programs and MTools' snow already read it.
func TestUnreadableScreenUsesTheIDriveLayerSize(t *testing.T) {
	const version = "NBTevo_V20153I"
	fixture := compatibilityFixture{
		identifyOnly: identifyOnly{version, t},
		app:          []byte("app framework"), core: []byte("core framework"),
		display: "layer 2147483648 (0x80000000)\n---\n- created by pid:       127006\n" +
			"- original size:        x=1440, y=540\n- destination region:   x=0, y=0, w=1440, h=540\n",
	}
	saved := profiles[version]
	profiles[version] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	defer func() { profiles[version] = saved }()
	input := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", Version: version, DisplayResolution: "1280x480"}
	reportsHead := func(_, _ string) (string, error) { return input.Head, nil }
	if got := inspect(fixture, input, reportsHead); got.Ready || !strings.Contains(got.Result, "differs") ||
		got.Display != "1440 × 540" {
		t.Fatal(got)
	}
	input.DisplayResolution = "1440x540"
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.screen != (panel{1440, 540}) {
		t.Fatal(got)
	}
	fixture.display = "LayerManagerService returned: resource was not found\n"
	input.DisplayResolution = "1280x480"
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.screen != (panel{1280, 480}) {
		t.Fatal("neither size known: the user's choice stands", got)
	}
}

func TestInspectionRequiresMatchingFrameworksAndActivePanel(t *testing.T) {
	const version = "NBTevo_V20153I"
	fixture := compatibilityFixture{
		identifyOnly: identifyOnly{version, t},
		app:          []byte("app framework"), core: []byte("core framework"),
		display: "- original size: x=1440, y=540\n",
	}
	saved := profiles[version]
	profiles[version] = frameworkPair{digest(fixture.app), digest(fixture.core)}
	defer func() { profiles[version] = saved }()
	input := vehicleInput{Head: "169.254.21.10", Gateway: "169.254.21.3", Version: version, DisplayResolution: "1440x540"}
	reportsHead := func(_, _ string) (string, error) { return input.Head, nil }
	got := inspect(fixture, input, reportsHead)
	if !got.Ready || got.screen != (panel{1440, 540}) || !strings.Contains(got.Touch, "Touch coded") {
		t.Fatal(got)
	}
	mismatch := fixture
	mismatch.core = []byte("other core")
	if got := inspect(mismatch, input, reportsHead); got.Ready || !strings.Contains(got.Result, coreFramework) {
		t.Fatal(got)
	}
	fixture.display = ""
	input.DisplayResolution = ""
	if got := inspect(fixture, input, reportsHead); got.Ready || got.Display != "Unknown" || !strings.Contains(got.Result, "Choose the iDrive display resolution") {
		t.Fatal(got)
	}
	input.DisplayResolution = "1280x480"
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.screen != (panel{1280, 480}) || got.Display != "1280 × 480" {
		t.Fatal(got)
	}
	if got := inspect(mismatch, input, reportsHead); got.Ready {
		t.Fatal(got)
	}
	fixture.display = "- original size: x=1920, y=720\n"
	if got := inspect(fixture, input, reportsHead); got.Ready || !strings.Contains(got.Result, "differs") {
		t.Fatal(got)
	}
	input.DisplayResolution = "1920x720"
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.screen != (panel{1920, 720}) || !strings.Contains(got.Display, "Experimental") {
		t.Fatal(got)
	}
	input.DisplayResolution = ""
	if got := inspect(fixture, input, reportsHead); got.Ready || got.Display != "1920 × 720" || !strings.Contains(got.Result, "Choose the iDrive display resolution") {
		t.Fatal(got)
	}
	fixture.display = ""
	input.DisplayResolution = "1600x600"
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.screen != (panel{1600, 600}) {
		t.Fatal(got)
	}
	input.DisplayResolution = "800x720"
	if got := inspect(fixture, input, reportsHead); got.Ready || !strings.Contains(got.Result, "aspect ratio") {
		t.Fatal(got)
	}
	input.DisplayResolution = "800x480"
	fixture.display = "- original size: x=800, y=480\n"
	if got := inspect(fixture, input, reportsHead); !got.Ready || got.screen != (panel{800, 480}) {
		t.Fatal(got)
	}
	if got := inspect(fixture, input, func(_, _ string) (string, error) { return "", fmt.Errorf("connection refused") }); got.Ready || !strings.Contains(got.Result, "port 6801") {
		t.Fatal(got)
	}
	if got := inspect(fixture, input, func(_, _ string) (string, error) { return "169.254.21.100", nil }); got.Ready || !strings.Contains(got.Result, "different head unit") {
		t.Fatal(got)
	}
}

// The page's free-space bar under My car (2026-12-21): free and total MB from the car's df (QNX: 512-byte
// blocks; total, used, available, capacity, mount at the end of the line); unknown (0, 0) when df can't be read.
func TestCarSpaceReadsFreeAndTotal(t *testing.T) {
	free, total := carSpace(shellFixture{dir: t.TempDir(), df: "/dev/hd0t177 277192672 96717032 180475640 35% /mnt/data/"})
	if free != 180475640/2/1024 || total != 277192672/2/1024 {
		t.Fatalf("free %d MB of %d MB", free, total)
	}
	if free, total := carSpace(shellFixture{dir: t.TempDir(), df: "df: cannot stat"}); free != 0 || total != 0 {
		t.Fatalf("an unreadable df gave %d of %d", free, total)
	}
}
