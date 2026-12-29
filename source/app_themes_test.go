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
	"time"
)

// lookCar is a car for the app-theme tests: the installer's real scripts run in the PC's shell (as hddCar), and the
// car's own program (native/mtools/src/look_tool.c, built for the PC) reads what the installer wrote. The app flash is
// car/, the hard disk car/data (the layout that program's PC build knows); read-only unless state/rw exists.
type lookCar struct {
	t      *testing.T
	dir    string
	freeMB int64
	noHdd  bool
	calls  *int
	failAt int                  // this call (counted from 1) and every later one fails: the link dropped
	before func(command string) // runs before each command
}

var lookToolExe string

func newLookCar(t *testing.T) lookCar {
	t.Helper()
	if _, err := exec.LookPath("sh"); err != nil {
		t.Skip("no sh on this host")
	}
	if lookToolExe == "" {
		dir, err := os.MkdirTemp("", "look-tool-test-")
		if err != nil {
			t.Fatal(err)
		}
		exe := filepath.ToSlash(filepath.Join(dir, "look_tool.exe"))
		out, err := exec.Command("cc", "-std=gnu99", "-O2", "-DACCENT_HOST_TEST", "-Inative/src", "-Inative/mtools/src",
			"-Inative/mtools/include", "native/mtools/src/look_tool.c", "native/src/build_id.c", "-o", exe).CombinedOutput()
		if err != nil {
			t.Fatalf("build the car's look program for the PC: %v\n%s", err, out)
		}
		lookToolExe = testShellPath(exe)
	}
	car := lookCar{t: t, dir: t.TempDir(), freeMB: 5000, calls: new(int)}
	for _, d := range []string{"car/Plugins", "car/data", "share", "state"} {
		if err := os.MkdirAll(filepath.Join(car.dir, d), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	return car
}

func (c lookCar) path(parts ...string) string {
	return filepath.Join(append([]string{c.dir}, parts...)...)
}

func (c lookCar) run(command string, input []byte, _ int) ([]byte, error) {
	*c.calls++
	if c.failAt != 0 && *c.calls >= c.failAt {
		return nil, errLostCar
	}
	if c.before != nil {
		c.before(command)
	}
	sh := testShellPath(c.dir)
	hdd := sh + "/car/data"
	if c.noHdd {
		hdd = sh + "/none"
	}
	place := strings.NewReplacer(`"`+lookTool+`"`, "LOOK_TEST_ROOT="+sh+"/car "+lookToolExe, // only where it is run
		root, sh+"/car", hddMount, hdd, "/mnt/share", sh+"/share")
	cmd, in := place.Replace(command), []byte(place.Replace(string(input)))
	if command == "/bin/sh -s" {
		in = bytes.ReplaceAll(in, []byte(`"$ops"`), []byte(hostFileOps))
	} else {
		in = input // an upload: the bytes as they are
	}
	if strings.HasSuffix(command, "/"+fileOpsName+" check") {
		cmd = hostFileOps + " check"
	}
	if strings.HasPrefix(command, "find ") { // as shellFixture: the paths as the car names them
		cmd += " | sed 's|" + sh + "/car|" + root + "|'"
	}
	if runtime.GOOS == "windows" { // as shellFixture: the PC cannot run the car's ARM programs
		cmd = strings.ReplaceAll(cmd, "test -x ", "test -f ")
		in = bytes.ReplaceAll(in, []byte("test -x "), []byte("test -f "))
	}
	fakes := fmt.Sprintf(`state=%s/state
mv() { return 126; }
mount() { echo "mount $*" >> "$state/log"; case "$3" in rw) : > "$state/rw";; ro) rm -f "$state/rw";; esac; }
test() { if [ "$1" = -w ] && [ "$2" = %s ]; then [ -e "$state/rw" ]; else [ "$@" ]; fi; }
df() { case "$1" in %s) echo "/dev/hd0t177 277192672 96717032 %d 35%% /mnt/data/";; *) echo "/dev/fs0 1000000 100000 900000 10%% /x";; esac; }
`, sh, hdd, hdd, c.freeMB*2048)
	if command == "/bin/sh -s" {
		in = append([]byte(fakes), in...)
	}
	process := exec.Command("sh", "-c", fakes+cmd)
	process.Stdin = bytes.NewReader(in)
	out, err := process.Output()
	if failure, ok := err.(*exec.ExitError); ok {
		return out, fmt.Errorf("%w: %s", err, bytes.TrimSpace(failure.Stderr))
	}
	return out, err
}

// tool runs the car's look program: its exit code and the lines it printed.
func (c lookCar) tool(args ...string) (int, []string) {
	c.t.Helper()
	cmd := exec.Command("sh", "-c", "LOOK_TEST_ROOT="+testShellPath(c.dir)+"/car "+lookToolExe+" "+strings.Join(args, " "))
	out, err := cmd.Output()
	code := 0
	if failure, ok := err.(*exec.ExitError); ok {
		code = failure.ExitCode()
	} else if err != nil {
		c.t.Fatal(err)
	}
	return code, strings.Fields(strings.ReplaceAll(strings.ReplaceAll(strings.TrimSpace(string(out)), "\r", ""), "\n", " | "))
}

func (c lookCar) lines(args ...string) string {
	code, words := c.tool(args...)
	return fmt.Sprint(code, " ", strings.Join(words, " "))
}

// readOnlyAndTidy: the hard disk is read-only again and nothing of a send is left on /mnt/share or beside the apps.
func (c lookCar) readOnlyAndTidy(what string) {
	c.t.Helper()
	for _, left := range []string{c.path("state", "rw"), c.path("share", "ID6Looks-staging"), c.path("car", "AppInstaller-looks")} {
		if _, err := os.Stat(left); err == nil {
			c.t.Fatalf("%s: left behind: %s", what, left)
		}
	}
}

// lookPayload is the tests' payload with three small looks for MBoost and MDrive, two for MApps (six look files).
func lookPayload(t *testing.T) {
	t.Helper()
	old := bundled
	t.Cleanup(func() { bundled = old })
	over := fstest.MapFS{}
	for app, looks := range map[string][]string{"MBoost": {"Neon", "Easy_Read"}, "MDrive": {"Neon", "Easy_Read"}, "MApps": {"Neon"}} {
		for _, look := range looks {
			for _, noM := range []string{"", "-noM"} {
				names := []string{app + "_screen.pak"}
				if app == "MApps" {
					names = nil
					for _, m := range mAppsMembers {
						names = append(names, "MApps_"+m+"_screen.pak")
					}
				}
				for _, name := range names {
					over[looksDir+app+"/"+look+noM+"/"+name] = &fstest.MapFile{Data: []byte(look + noM + " " + name + strings.Repeat(".", len(look)))}
				}
			}
		}
		over[looksDir+app+"/Current-noM/"+app+"_ALL_Images.zip"] = &fstest.MapFile{Data: []byte("no M " + app + " images")}
	}
	bundled = overlayFS{over, old}
}

type overlayFS struct {
	over fstest.MapFS
	base fs.FS
}

func (o overlayFS) Open(name string) (fs.File, error) {
	if f, err := o.over.Open(name); err == nil {
		return f, nil
	}
	return o.base.Open(name)
}

func (o overlayFS) ReadDir(name string) ([]fs.DirEntry, error) {
	a, _ := fs.ReadDir(o.over, name)
	b, err := fs.ReadDir(o.base, name)
	if len(a) == 0 {
		return b, err
	}
	for _, e := range b {
		if !slices.ContainsFunc(a, func(x fs.DirEntry) bool { return x.Name() == e.Name() }) {
			a = append(a, e)
		}
	}
	slices.SortFunc(a, func(x, y fs.DirEntry) int { return strings.Compare(x.Name(), y.Name()) })
	return a, nil
}

func pluginsNamed(t *testing.T, names ...string) []plugin {
	t.Helper()
	selected, err := selectedApps(names)
	if err != nil {
		t.Fatal(err)
	}
	return selected
}

var testScreen = panel{1280, 480}

// installAndStore is what the page's Install does: the apps, then their themes (or the stale ones removed).
func installAndStore(t *testing.T, car lookCar, c lookChoices, keep bool, names ...string) ([]string, error) {
	t.Helper()
	selected := pluginsNamed(t, names...)
	c.screen = testScreen
	if _, err := installWithLooks(car, "169.254.21.3", c.screen, false, selected, c.car, c.looks, c.noM, c.revTop); err != nil {
		t.Fatalf("install %v: %v", names, err)
	}
	displaced, _ := displacedApps(selected)
	stored, _, err := storeAppLooks(car, selected, displaced, c, keep, nil)
	return stored, err
}

func carFile(t *testing.T, car lookCar, parts ...string) []byte {
	t.Helper()
	data, err := os.ReadFile(car.path(parts...))
	if err != nil {
		t.Fatal(err)
	}
	return data
}

// Which apps: every app with more than one look except MHDLive, whose V2 is another page, not only pictures.
func TestWhichAppsHaveThemesToStore(t *testing.T) {
	lookPayload(t)
	var got []string
	for _, app := range apps {
		if storesLooks(app.name) {
			got = append(got, app.name)
		}
	}
	if fmt.Sprint(got) != "[MBoost MApps MDrive]" && fmt.Sprint(got) != "[MBoost MDrive MApps]" {
		t.Fatalf("apps with themes to store: %v", got)
	}
	if len(appLooks("MHDLive")) < 2 {
		t.Fatal("MHDLive has looks in the picker: it must be left out by name")
	}
}

// The switch on: every look of each installed app is on the hard disk in the car program's layout, in the picker's
// order with the standard look first and the picker's names; the car's own program accepts all of it, shows the look
// just installed as the one in use, and switching with it gives exactly the files an install of that look puts there.
func TestThemesAreStoredAndTheCarProgramSwitchesToWhatAnInstallPuts(t *testing.T) {
	lookPayload(t)
	for _, noM := range []bool{false, true} {
		car := newLookCar(t)
		c := lookChoices{noM: noM, looks: map[string]string{"MDrive": "Neon"}}
		stored, err := installAndStore(t, car, c, true, "MTools", "MBoost", "MDrive")
		if err != nil || fmt.Sprint(stored) != "[MBoost MDrive]" {
			t.Fatalf("noM %v: stored %v, err %v", noM, stored, err)
		}
		car.readOnlyAndTidy("after storing")
		hdd := testShellPath(car.dir) + "/car/data"
		if log := string(carFile(t, car, "state", "log")); !strings.HasPrefix(log, "mount -u -o rw "+hdd+"\n") || !strings.HasSuffix(log, "mount -u -o ro "+hdd+"\n") ||
			strings.Count(log, " rw ") != strings.Count(log, " ro ") {
			t.Fatalf("mounts:\n%s", log)
		}
		if got := car.lines("--verify"); !strings.HasPrefix(got, "0 ok ") {
			t.Fatalf("the car's check of what was stored: %s", got)
		}
		if got := car.lines("--list"); got != "0 app MBoost Current - Standard | app MDrive Neon - Neon" {
			t.Fatalf("apps: %s", got)
		}
		if got := car.lines("--list", "MDrive"); got != "0 look Current - Standard | look Easy_Read - Easy Read | look Neon * Neon" {
			t.Fatalf("MDrive's themes: %s", got)
		}
		if got := string(carFile(t, car, "car", "data", "ID6Looks", "index.txt")); got != "ID6LOOKS 1\napp MBoost\napp MDrive\n" {
			t.Fatalf("index: %q", got)
		}
		for _, app := range []string{"MBoost", "MDrive"} {
			for _, look := range appLooks(app) {
				other := newLookCar(t) // a second car gets this look by an install
				choice := lookChoices{noM: noM, looks: map[string]string{app: look}}
				if _, err := installAndStore(t, other, choice, false, app); err != nil {
					t.Fatal(err)
				}
				installed := c.looks[app]
				if installed == "" {
					installed = "Current"
				}
				if code, out := car.tool("--set", app, look); code != 0 && !(code == 4 && installed == look) {
					t.Fatalf("noM %v: switch %s to %s on the car: %d %v", noM, app, look, code, out)
				}
				entries, _ := os.ReadDir(other.path("car", "Plugins", app))
				for _, e := range entries {
					want, got := carFile(t, other, "car", "Plugins", app, e.Name()), carFile(t, car, "car", "Plugins", app, e.Name())
					if !bytes.Equal(got, want) {
						t.Fatalf("noM %v: %s in %s: %s is not what an install of that look puts there", noM, app, look, e.Name())
					}
				}
				if len(entries) < 7 {
					t.Fatalf("%s has %d files", app, len(entries))
				}
			}
		}
	}
}

// M Apps: its five screen files and its pictures are the look; the programs and the page never are.
func TestMAppsStoresItsFiveScreens(t *testing.T) {
	lookPayload(t)
	car := newLookCar(t)
	if _, err := installAndStore(t, car, lookChoices{}, true, "MTools", "MApps"); err != nil {
		t.Fatal(err)
	}
	entries, _ := os.ReadDir(car.path("car", "data", "ID6Looks", "MApps", "Neon"))
	var names []string
	for _, e := range entries {
		names = append(names, e.Name())
	}
	if fmt.Sprint(names) != "[MApps_ALL_Images.zip MApps_MBoost_screen.pak MApps_MLaunch_screen.pak MApps_MShift_screen.pak MApps_MStrobe_screen.pak MApps_MTemps_screen.pak]" {
		t.Fatalf("stored for M Apps: %v", names)
	}
	if got := car.lines("--set", "MApps", "Neon"); got != "0 " {
		t.Fatal(got)
	}
}

// The switch off is today's install: nothing is written to the hard disk, which is never made writable.
func TestSwitchOffWritesNothingToTheHardDisk(t *testing.T) {
	lookPayload(t)
	car := newLookCar(t)
	stored, err := installAndStore(t, car, lookChoices{}, false, "MTools", "MBoost", "MDrive")
	if err != nil || len(stored) != 0 {
		t.Fatal(stored, err)
	}
	if entries, _ := os.ReadDir(car.path("car", "data")); len(entries) != 0 {
		t.Fatalf("on the hard disk: %v", entries)
	}
	if _, err := os.Stat(car.path("state", "log")); err == nil {
		t.Fatalf("the hard disk was remounted:\n%s", carFile(t, car, "state", "log"))
	}
	if _, err := os.Stat(car.path("car", "MTools-look")); err == nil {
		t.Fatal("a note was written with the switch off")
	}
}

// Stale themes never stay: an app installed again has its stored themes built again in the same run (another M
// setting here: the car program refuses the old ones, 56), or removed when the switch is off; an app displaced by
// M Apps loses its own.
func TestAnAppInstalledAgainNeverKeepsStaleThemes(t *testing.T) {
	lookPayload(t)
	car := newLookCar(t)
	if _, err := installAndStore(t, car, lookChoices{}, true, "MTools", "MBoost", "MDrive"); err != nil {
		t.Fatal(err)
	}
	// installed again without M branding, themes not sent again: this is what stale looks like to the car
	if _, err := installWithLooks(car, "169.254.21.3", testScreen, false, pluginsNamed(t, "MDrive"), "", nil, true, 0); err != nil {
		t.Fatal(err)
	}
	if got := car.lines("--set", "MDrive", "Neon"); !strings.HasPrefix(got, "56") {
		t.Fatalf("stale themes must be refused by the car: %s", got)
	}
	// the same install through the page's path, switch on: built again in the same run
	if _, err := installAndStore(t, car, lookChoices{noM: true}, true, "MDrive"); err != nil {
		t.Fatal(err)
	}
	if got := car.lines("--set", "MDrive", "Neon"); got != "0 " {
		t.Fatalf("after the rebuild: %s", got)
	}
	if got := car.lines("--list"); got != "0 app MBoost Current - Standard | app MDrive Neon - Neon" {
		t.Fatalf("the other app's themes must stay: %s", got)
	}
	// switch off: that app's are removed, the other app's stay, and its notes go
	if _, err := installAndStore(t, car, lookChoices{noM: true}, false, "MDrive"); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(car.path("car", "data", "ID6Looks", "MDrive")); err == nil {
		t.Fatal("MDrive's stale themes are still on the hard disk")
	}
	if _, err := os.Stat(car.path("car", "MTools-look", "MDrive.look")); err == nil {
		t.Fatal("MDrive's note is still there")
	}
	if got := car.lines("--list"); got != "0 app MBoost Current - Standard" {
		t.Fatalf("after switch off for MDrive: %s", got)
	}
	car.readOnlyAndTidy("after removing")
	// M Apps takes MBoost's place: MBoost's stored themes go with it
	if _, err := installAndStore(t, car, lookChoices{noM: true}, true, "MApps"); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(car.path("car", "data", "ID6Looks", "MBoost")); err == nil {
		t.Fatal("MBoost's themes stayed after M Apps replaced it")
	}
	if got := car.lines("--list"); got != "0 app MApps Current - Standard" {
		t.Fatalf("after M Apps: %s", got)
	}
}

// Refused with the reason, and nothing written: no hard disk, Tools not on the car, not enough room.
func TestThemesAreNotStoredWithTheReason(t *testing.T) {
	lookPayload(t)
	for want, set := range map[string]func(*lookCar) []string{
		"themenohdd":   func(c *lookCar) []string { c.noHdd = true; return []string{"MTools", "MBoost"} },
		"themenotools": func(c *lookCar) []string { return []string{"MBoost"} },
		"themenoroom":  func(c *lookCar) []string { c.freeMB = 3; return []string{"MTools", "MBoost"} },
	} {
		car := newLookCar(t)
		names := set(&car)
		stored, err := installAndStore(t, car, lookChoices{}, true, names...)
		if err == nil || problemCode(err) != want || len(stored) != 0 {
			t.Fatalf("%s: stored %v, err %v", want, stored, err)
		}
		if entries, _ := os.ReadDir(car.path("car", "data")); len(entries) != 0 {
			t.Errorf("%s: on the hard disk: %v", want, entries)
		}
		if _, err := os.Stat(car.path("state", "log")); err == nil {
			t.Errorf("%s: the hard disk was remounted", want)
		}
		car.readOnlyAndTidy(want)
		if _, err := os.Stat(car.path("car", "Plugins", "MBoost", "MBoost.manifest")); err != nil {
			t.Errorf("%s: the app itself must stay installed", want)
		}
	}
}

// The link drops at every single step of a send in turn: the car program never accepts a half-stored app (its index
// is written last), the app's older themes are gone rather than stale, the hard disk is read-only again where the car
// could still be reached, and the next run stores everything.
func TestASendCutOffAtAnyStepLeavesNothingTheCarAccepts(t *testing.T) {
	lookPayload(t)
	car := newLookCar(t)
	if _, err := installAndStore(t, car, lookChoices{}, true, "MTools", "MDrive", "MBoost"); err != nil {
		t.Fatal(err)
	}
	selected := pluginsNamed(t, "MDrive")
	c := lookChoices{screen: testScreen}
	*car.calls = 0
	if _, _, err := storeAppLooks(car, selected, nil, c, true, nil); err != nil {
		t.Fatal(err)
	}
	steps := *car.calls
	if steps < 8 {
		t.Fatalf("a send is only %d commands", steps)
	}
	for at := 1; at <= steps; at++ {
		cut := car
		cut.calls, cut.failAt = new(int), at
		stored, _, err := storeAppLooks(cut, selected, nil, c, true, nil)
		if err == nil && at < steps {
			t.Fatalf("cut at %d of %d: no error", at, steps)
		}
		code, looks := car.tool("--list", "MDrive")
		whole := code == 0 && len(looks) > 0
		if !whole && len(stored) != 0 {
			t.Fatalf("cut at %d of %d: the car lists %d %v but the installer says stored %v (%v)", at, steps, code, looks, stored, err)
		}
		if whole {
			if got := car.lines("--verify"); !strings.HasPrefix(got, "0 ok ") {
				t.Fatalf("cut at %d: accepted by the car but not whole: %s", at, got)
			}
		}
		if got := car.lines("--list"); !strings.Contains(got, "app MBoost Current - Standard") {
			t.Fatalf("cut at %d: the other app's themes were lost: %s", at, got)
		}
		// the car finishes the script it was given: a writable drive is only ever left by a script that could not run
		if _, err := os.Stat(car.path("state", "rw")); err == nil {
			t.Fatalf("cut at %d of %d: the hard disk stayed writable", at, steps)
		}
		if _, _, err := storeAppLooks(car, selected, nil, c, true, nil); err != nil {
			t.Fatalf("after a cut at %d: the next run: %v", at, err)
		}
		if got := car.lines("--list", "MDrive"); !strings.HasPrefix(got, "0 look Current") {
			t.Fatalf("after a cut at %d and a new run: %s", at, got)
		}
		car.readOnlyAndTidy(fmt.Sprintf("after a cut at %d and a new run", at))
	}
}

// A file that did not arrive whole on the hard disk, each stored file in turn: the car's own check finds it, that app's
// themes are removed again and the reason is given; the other app's stay.
func TestAStoredFileThatDidNotArriveWholeIsFoundByTheCar(t *testing.T) {
	lookPayload(t)
	car := newLookCar(t)
	if _, err := installAndStore(t, car, lookChoices{}, true, "MTools", "MDrive", "MBoost"); err != nil {
		t.Fatal(err)
	}
	var files []string
	_ = filepath.WalkDir(car.path("car", "data", "ID6Looks", "MDrive"), func(p string, d fs.DirEntry, _ error) error {
		if d != nil && !d.IsDir() && d.Name() != "index.txt" {
			files = append(files, p)
		}
		return nil
	})
	if len(files) != 6 {
		t.Fatalf("%d stored files", len(files))
	}
	for _, file := range files {
		spoil := car
		spoil.before = func(command string) {
			if strings.Contains(command, "--verify") {
				data, _ := os.ReadFile(file)
				data[len(data)/2] ^= 1
				os.WriteFile(file, data, 0o644)
			}
		}
		stored, _, err := storeAppLooks(spoil, pluginsNamed(t, "MDrive"), nil, lookChoices{screen: testScreen}, true, nil)
		if err == nil || problemCode(err) != "themecopybad" || len(stored) != 0 {
			t.Fatalf("%s spoiled: stored %v, err %v", filepath.Base(file), stored, err)
		}
		if _, err := os.Stat(car.path("car", "data", "ID6Looks", "MDrive")); err == nil {
			t.Fatalf("%s spoiled: MDrive's themes were kept", filepath.Base(file))
		}
		if got := car.lines("--list"); got != "0 app MBoost Current - Standard" {
			t.Fatalf("%s spoiled: %s", filepath.Base(file), got)
		}
		car.readOnlyAndTidy("after a spoiled file")
		if _, _, err := storeAppLooks(car, pluginsNamed(t, "MDrive"), nil, lookChoices{screen: testScreen}, true, nil); err != nil {
			t.Fatal(err)
		}
	}
}

// Uninstalling an app removes its stored themes and notes; uninstalling Tools, or Remove all apps, removes the whole
// folder and every note. The hard disk is read-only afterwards.
func TestUninstallRemovesStoredThemes(t *testing.T) {
	lookPayload(t)
	for _, c := range []struct {
		remove    []string
		left, off string
	}{
		{[]string{"MDrive"}, "[MBoost index.txt]", "0 app MBoost Current - Standard"},
		{[]string{"MTools"}, "", "51 "},
		{nil, "", "51 "},
	} {
		car := newLookCar(t)
		if _, err := installAndStore(t, car, lookChoices{}, true, "MTools", "MDrive", "MBoost"); err != nil {
			t.Fatal(err)
		}
		var selected []plugin
		if c.remove != nil {
			selected = pluginsNamed(t, c.remove...)
		}
		if _, _, err := uninstall(car, selected); err != nil {
			t.Fatalf("uninstall %v: %v", c.remove, err)
		}
		entries, _ := os.ReadDir(car.path("car", "data", "ID6Looks"))
		var names []string
		for _, e := range entries {
			names = append(names, e.Name())
		}
		if got := fmt.Sprint(names); got != c.left && !(c.left == "" && got == "[]") {
			t.Errorf("uninstall %v: left on the hard disk: %v", c.remove, names)
		}
		if _, err := os.Stat(car.path("car", "data", "ID6Looks")); (err == nil) != (c.left != "") {
			t.Errorf("uninstall %v: the folder itself: %v", c.remove, err)
		}
		if got := car.lines("--list"); got != c.off {
			t.Errorf("uninstall %v: the car lists: %s", c.remove, got)
		}
		notes, _ := os.ReadDir(car.path("car", "MTools-look"))
		if c.left == "" && len(notes) != 0 || c.left != "" && (len(notes) != 1 || notes[0].Name() != "MBoost.look") {
			t.Errorf("uninstall %v: notes left: %v", c.remove, notes)
		}
		car.readOnlyAndTidy(fmt.Sprint("uninstall ", c.remove))
	}
}

// The size the page shows before anything is built is close to what is really sent.
func TestTheSizeShownIsCloseToWhatIsStored(t *testing.T) {
	lookPayload(t)
	car := newLookCar(t)
	var sent, total int64
	selected := pluginsNamed(t, "MTools", "MDrive", "MApps")
	if _, err := installWithLooks(car, "169.254.21.3", testScreen, false, selected, "", nil, false, 0); err != nil {
		t.Fatal(err)
	}
	if _, _, err := storeAppLooks(car, selected, nil, lookChoices{screen: testScreen}, true, func(done, of int64) { sent, total = done, of }); err != nil {
		t.Fatal(err)
	}
	var shown, real int64
	for _, app := range selected {
		shown += lookStoreBytes(app, false)
	}
	_ = filepath.WalkDir(car.path("car", "data", "ID6Looks"), func(p string, d fs.DirEntry, _ error) error {
		if info, err := d.Info(); err == nil && !d.IsDir() && d.Name() != "index.txt" {
			real += info.Size()
		}
		return nil
	})
	if real == 0 || shown != real || sent != real || total != real {
		t.Fatalf("shown %d, progress %d of %d, on the hard disk %d", shown, sent, total, real)
	}
	if errors.Is(nil, errLostCar) {
		t.Fatal()
	}
}

// speedCar takes each command's bytes at kbps, after 5 ms of its own.
type speedCar struct{ kbps int }

func (c speedCar) run(_ string, input []byte, _ int) ([]byte, error) {
	time.Sleep(5*time.Millisecond + time.Duration(len(input))*time.Second/time.Duration(c.kbps<<10))
	return nil, nil
}

// A fast cable has a speed too: it used to count as "not known", so the page said "Use a cable" to someone using one
// (2026-12-29).
func TestAFastCableHasASpeed(t *testing.T) {
	for _, want := range []int{4000, 40000} {
		if got := int(linkSpeedOf(speedCar{want})); got < want/2 || got > want*2 {
			t.Errorf("%d KB/s measured as %d", want, got)
		}
	}
}
