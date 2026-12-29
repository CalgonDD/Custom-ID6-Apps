package main

// M Apps or its five apps, never both (2026-12-07).

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

// separateApps is "Install everything": every app except M Apps.
var separateApps = func() []plugin {
	all, err := selectedApps(nil)
	if err != nil {
		panic(err)
	}
	return all
}()

func appsNamed(t *testing.T, names ...string) []plugin {
	t.Helper()
	selected, err := selectedApps(names)
	if err != nil {
		t.Fatal(err)
	}
	return selected
}

func requireDir(t *testing.T, path string, want bool) {
	t.Helper()
	info, err := os.Stat(path)
	if got := err == nil && info.IsDir(); got != want {
		t.Fatalf("%s: present=%v, want %v (%v)", path, got, want, err)
	}
}

func TestInstallEverythingIsTheFiveSeparateApps(t *testing.T) {
	var names []string
	for _, app := range separateApps {
		names = append(names, app.name)
	}
	if slices.Contains(names, "MApps") {
		t.Fatal("Install everything includes M Apps")
	}
	for _, name := range mAppsMembers {
		if !slices.Contains(names, name) {
			t.Fatalf("Install everything misses %s", name)
		}
	}
	if len(separateApps) != len(apps)-1-len(tuneApps) {
		t.Fatal("Install everything should be every other app")
	}
}

func TestDisplacedApps(t *testing.T) {
	for _, c := range []struct {
		names []string
		want  string
	}{
		{[]string{"MApps"}, "MShift MBoost MTemps MLaunch MStrobe"},
		{[]string{"MApps", "MCodes", "MTools"}, "MShift MBoost MTemps MLaunch MStrobe"},
		{[]string{"MShift"}, "MApps"},
		{[]string{"MTemps", "MStrobe", "MHDLive"}, "MApps BM3 MGFlasher"}, // one tune app only (2026-12-27)
		{[]string{"MCodes", "MHDLive", "MTools", "Airplay"}, "BM3 MGFlasher"},
		{[]string{"MCodes", "MTools", "Airplay"}, ""},
	} {
		got, err := displacedApps(appsNamed(t, c.names...))
		if err != nil || strings.Join(got, " ") != c.want {
			t.Fatalf("%v: got %v %v, want %q", c.names, got, err, c.want)
		}
	}
	for _, member := range mAppsMembers {
		if _, err := displacedApps(appsNamed(t, "MApps", member)); err == nil || !strings.Contains(err.Error(), "not both") {
			t.Fatalf("M Apps with %s: %v", member, err)
		}
	}
}

// A mixed choice is refused before anything is sent to the car.
type noCarCommands struct{ t *testing.T }

func (r noCarCommands) run(cmd string, _ []byte, _ int) ([]byte, error) {
	r.t.Fatalf("command sent for a refused selection: %s", cmd)
	return nil, nil
}

func TestInstallRefusesMAppsWithItsApps(t *testing.T) {
	_, err := install(noCarCommands{t}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MApps", "MTemps"))
	if err == nil || !strings.Contains(err.Error(), "not both") {
		t.Fatal(err)
	}
}

func writeSetting(t *testing.T, dir, name, value string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(dir, name), []byte(value), 0644); err != nil {
		t.Fatal(err)
	}
}

func requireSetting(t *testing.T, dir, name, value string) {
	t.Helper()
	got, err := os.ReadFile(filepath.Join(dir, name))
	if err != nil || string(got) != value {
		t.Fatalf("setting %s: %q %v, want %q", name, got, err, value)
	}
}

func TestInstallMAppsMovesTheFiveAsideAndKeepsTheirSettings(t *testing.T) {
	dir := t.TempDir()
	for _, name := range []string{"MShift", "MTemps", "MStrobe", "MCodes"} {
		testPlugin(t, dir, name)
	}
	writeSetting(t, dir, "MTemps-temperature-unit", "F\n")
	writeSetting(t, dir, "MShift-shift-rpm", "6500\n")
	tx, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MApps"))
	if err != nil {
		t.Fatal(err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MApps"), true)
	for _, name := range []string{"MShift", "MTemps", "MStrobe"} {
		requireDir(t, filepath.Join(dir, "Plugins", name), false)
		requireDir(t, filepath.Join(dir, filepath.Base(tx), "old-"+name), true) // the backup of what it replaced
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MCodes"), true) // not one of the five: untouched
	requireSetting(t, dir, "MTemps-temperature-unit", "F\n")
	requireSetting(t, dir, "MShift-shift-rpm", "6500\n")
	for _, name := range []string{"mshift-qnx", "mapps-screen-qnx", "mboost-collector-qnx", "mtemp-qnx", "mlaunch-qnx",
		"mstrobe-qnx", "MApps_MTemps_screen.pak"} {
		if _, err := os.Stat(filepath.Join(dir, "Plugins", "MApps", name)); err != nil {
			t.Fatalf("M Apps is missing %s: %v", name, err)
		}
	}
	requireNoInstallLock(t, dir)
}

func TestInstallOneOfTheFiveMovesMAppsAside(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MApps")
	writeSetting(t, dir, "MLaunch.records", "best\n")
	tx, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MLaunch"))
	if err != nil {
		t.Fatal(err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MLaunch"), true)
	requireDir(t, filepath.Join(dir, "Plugins", "MApps"), false)
	requireDir(t, filepath.Join(dir, filepath.Base(tx), "old-MApps"), true)
	requireSetting(t, dir, "MLaunch.records", "best\n")
	requireNoInstallLock(t, dir)
}

func TestInstallEverythingReplacesMApps(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MApps")
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, separateApps); err != nil {
		t.Fatal(err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MApps"), false)
	for _, name := range mAppsMembers {
		requireDir(t, filepath.Join(dir, "Plugins", name), true)
	}
	requireNoInstallLock(t, dir)
}

// The swap fails while publishing M Apps: the five come back where they were and M Apps is not left live.
func TestFailedMAppsSwapPutsTheFiveBack(t *testing.T) {
	dir := t.TempDir()
	for _, name := range []string{"MShift", "MBoost"} {
		testPlugin(t, dir, name)
	}
	_, err := install(shellFixture{dir: dir, failPublishApp: "MApps"}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MApps"))
	if err == nil || !strings.Contains(err.Error(), "Could not publish MApps") {
		t.Fatalf("expected the publication to fail: %v", err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MApps"), false)
	for _, name := range []string{"MShift", "MBoost"} {
		if _, err := os.Stat(filepath.Join(dir, "Plugins", name, name+".manifest")); err != nil {
			t.Fatalf("%s was not put back: %v", name, err)
		}
	}
	requireNoInstallLock(t, dir)
	// And the same install works once the failure is gone.
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MApps")); err != nil {
		t.Fatal(err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MShift"), false)
}

func TestUninstallingMAppsAloneTakesTheSharedSettings(t *testing.T) {
	for _, name := range mAppsMembers {
		for _, file := range appExtraFiles[name] {
			if !slices.Contains(appExtraFiles["MApps"], file) {
				t.Fatalf("M Apps uninstall misses %s's %s", name, file)
			}
		}
	}
	dir := t.TempDir()
	testPlugin(t, dir, "MApps")
	testPlugin(t, dir, "MCodes")
	writeSetting(t, dir, "MTemps-temperature-unit", "F\n")
	_, removed, err := uninstall(shellFixture{dir: dir}, appsNamed(t, "MApps"))
	if err != nil || strings.Join(removed, " ") != "MApps" {
		t.Fatal(removed, err)
	}
	if _, err := os.Stat(filepath.Join(dir, "MTemps-temperature-unit")); !os.IsNotExist(err) {
		t.Fatalf("the shared setting stayed after uninstalling M Apps: %v", err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MCodes"), true)
}

type installedFixture string

func (r installedFixture) run(cmd string, _ []byte, _ int) ([]byte, error) {
	if cmd != installedCheck() {
		return nil, os.ErrInvalid
	}
	return []byte(r), nil
}

func TestInstalledApps(t *testing.T) {
	// Every app on the car is listed (the new look's "On your car"), only names from the app list.
	if got := installedApps(installedFixture("MApps\nMShift\nMCodes\nNotAnApp\n")); strings.Join(got, " ") != "MApps MShift MCodes" {
		t.Fatal(got)
	}
	if got := installedApps(installedFixture("")); got == nil || len(got) != 0 {
		t.Fatal("nothing installed must be an empty list, not unknown", got)
	}
	dir := t.TempDir()
	testPlugin(t, dir, "MTemps")
	testPlugin(t, dir, "MCodes")
	if got := installedApps(shellFixture{dir: dir}); !slices.Contains(got, "MTemps") || !slices.Contains(got, "MCodes") || len(got) != 2 {
		t.Fatal(got)
	}
}
