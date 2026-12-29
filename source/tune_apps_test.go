package main

// BM3 and MGFlasher: staged like the other
// full-screen apps, only installed with the tune confirmation ticked, never both on one car, their files removed on
// uninstall, and never part of "Install everything".

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func TestTuneAppsStaged(t *testing.T) {
	for _, want := range []struct{ name, worker, connector, pack string }{
		{"BM3", "bm3-qnx", "251", "BM3_screen.pak"},
		{"MGFlasher", "mgflasher-qnx", "252", "MGFlasher_screen.pak"},
	} {
		var found *plugin
		for i := range apps {
			if apps[i].name == want.name {
				found = &apps[i]
			}
		}
		if found == nil {
			t.Fatalf("%s is not in apps", want.name)
		}
		if found.worker != want.worker || found.connector != want.connector ||
			!slices.Contains(found.extras, "dash-screen-qnx") || !slices.Contains(found.extras, want.pack) {
			t.Fatalf("%s row: %+v", want.name, *found)
		}
		if !strings.Contains(displayName(want.name), want.name) || displayName(want.name) == want.name {
			t.Fatalf("%s has no display name", want.name)
		}
	}
}

func TestTuneAppsNeedConfirm(t *testing.T) {
	for _, names := range [][]string{{"BM3"}, {"MGFlasher"}, {"MCodes", "BM3"}} {
		err := tuneAppsAllowed(appsNamed(t, names...), false)
		if err == nil || !strings.Contains(err.Error(), "confirm") {
			t.Fatalf("%v without the tick: %v", names, err)
		}
		if err := tuneAppsAllowed(appsNamed(t, names...), true); err != nil {
			t.Fatalf("%v with the tick: %v", names, err)
		}
	}
	if err := tuneAppsAllowed(appsNamed(t, "MCodes", "MHDLive"), false); err != nil {
		t.Fatalf("other apps need no tick: %v", err)
	}
}

func TestBM3AndMGFlasherExclusive(t *testing.T) {
	if err := tuneAppsAllowed(appsNamed(t, "BM3", "MGFlasher"), true); err == nil {
		t.Fatal("BM3 and MGFlasher together were allowed")
	}
	for _, c := range []struct{ install, aside string }{{"BM3", "MGFlasher"}, {"MGFlasher", "BM3"}} {
		displaced, err := displacedApps(appsNamed(t, c.install))
		if err != nil || !slices.Contains(displaced, c.aside) {
			t.Fatalf("installing %s moves aside %v (%v), want %s", c.install, displaced, err, c.aside)
		}
	}
	// With M Apps rules still applying alongside.
	displaced, err := displacedApps(appsNamed(t, "MApps", "BM3"))
	if err != nil || !slices.Contains(displaced, "MGFlasher") || !slices.Contains(displaced, "MShift") {
		t.Fatalf("M Apps + BM3 moves aside %v (%v)", displaced, err)
	}
}

// One tune app only (2026-12-27): MHD, BM3 and MG Flasher are each for another tune, so MHDLive joins the rule.
// It still needs no warning tick: that warning is about bootmod3 and MG Flasher.
func TestOneTuneAppOnly(t *testing.T) {
	for _, names := range [][]string{{"MHDLive", "BM3"}, {"MHDLive", "MGFlasher"}, {"BM3", "MGFlasher"}, {"MHDLive", "BM3", "MGFlasher"},
		{"MCodes", "MHDLive", "MGFlasher"}} {
		err := tuneAppsAllowed(appsNamed(t, names...), true)
		if err == nil || !strings.Contains(err.Error(), "one tune") {
			t.Fatalf("%v together: %v", names, err)
		}
		for _, name := range names {
			if (name != "MCodes") != strings.Contains(err.Error(), name) {
				t.Fatalf("%v: the message names the wrong apps: %v", names, err)
			}
		}
	}
	if err := tuneAppsAllowed(appsNamed(t, "MHDLive"), false); err != nil {
		t.Fatalf("MHDLive alone needs no tick: %v", err)
	}
	for _, c := range []struct{ install, aside string }{{"MHDLive", "BM3 MGFlasher"}, {"BM3", "MHDLive MGFlasher"}, {"MGFlasher", "MHDLive BM3"}} {
		displaced, err := displacedApps(appsNamed(t, c.install))
		if err != nil || strings.Join(displaced, " ") != c.aside {
			t.Fatalf("installing %s moves aside %v (%v), want %s", c.install, displaced, err, c.aside)
		}
	}
	if len(tuneApps) != 2 || slices.Contains(tuneApps, "MHDLive") {
		t.Fatalf("the warning tick and \"Install everything\" changed: %v", tuneApps)
	}
}

// On the car: installing one moves the other two aside, into the backup, and leaves every other app alone.
func TestInstallingOneTuneAppMovesTheOthersAside(t *testing.T) {
	for _, c := range []struct{ install, a, b string }{{"MHDLive", "BM3", "MGFlasher"}, {"BM3", "MHDLive", "MGFlasher"}, {"MGFlasher", "MHDLive", "BM3"}} {
		dir := t.TempDir()
		for _, name := range []string{c.a, c.b, "MCodes"} {
			testPlugin(t, dir, name)
		}
		tx, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, c.install))
		if err != nil {
			t.Fatal(c.install, err)
		}
		requireDir(t, filepath.Join(dir, "Plugins", c.install), true)
		for _, name := range []string{c.a, c.b} {
			requireDir(t, filepath.Join(dir, "Plugins", name), false)
			requireDir(t, filepath.Join(dir, filepath.Base(tx), "old-"+name), true)
		}
		requireDir(t, filepath.Join(dir, "Plugins", "MCodes"), true)
		requireNoInstallLock(t, dir)
	}
}

func TestInstallRefusesTwoTuneApps(t *testing.T) {
	_, err := install(noCarCommands{t}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MHDLive", "BM3"))
	if err == nil || !strings.Contains(err.Error(), "one tune") {
		t.Fatal(err)
	}
}

func TestTuneAppsUninstallFiles(t *testing.T) {
	for name, files := range map[string][]string{
		"BM3":       {"BM3-confirmed", "BM3-last"},
		"MGFlasher": {"MGFlasher-profile", "MGFlasher-last"},
	} {
		for _, f := range files {
			if !slices.Contains(appExtraFiles[name], f) {
				t.Fatalf("%s uninstall misses %s: %v", name, f, appExtraFiles[name])
			}
		}
	}
}

func TestInstallEverythingSkipsTuneApps(t *testing.T) {
	all, err := selectedApps(nil)
	if err != nil {
		t.Fatal(err)
	}
	for _, app := range all {
		if app.name == "BM3" || app.name == "MGFlasher" {
			t.Fatalf("Install everything includes %s", app.name)
		}
	}
}

// Pull diagnostics' "tuneapps" section: both workers' logs, the saved answers and the apps' trace lines, on a unit
// without ls or printf (shellFixture); a car that never opened either app says so.
func TestTuneAppsDiagnostics(t *testing.T) {
	var section diagSection
	for _, s := range diagSections {
		if s.key == "tuneapps" {
			section = s
		}
	}
	if section.key == "" {
		t.Fatal(`no "tuneapps" diagnostics section`)
	}
	empty := t.TempDir()
	out, err := (shellFixture{dir: empty}).run(diagnosticsScript(section), nil, 1<<20)
	if err != nil {
		t.Fatalf("script: %v\n%s", err, out)
	}
	if !strings.Contains(string(out), "BM3-log.txt not present") {
		t.Fatalf("missing the not-present note:\n%s", out)
	}
	dir := t.TempDir()
	for name, text := range map[string]string{
		"BM3-log.txt":                "S > 22F190\n",
		"BM3-confirmed":              "yes\n",
		"BM3-last":                   "R4C9H5V02 2 0\n",
		"MGFlasher-log.txt":          "S > 2E694701B1\n",
		"MGFlasher-profile":          "MGF73 GEN2\n",
		"HMI-apps-trace.txt":         "1 2 BM3 press=21\n1 2 MGFlasher tick\n1 2 MCodes tick\n",
		"MGFlasher-log.txt.previous": "old-mgf-line\n",
	} {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0600); err != nil {
			t.Fatal(err)
		}
	}
	out, err = (shellFixture{dir: dir}).run(diagnosticsScript(section), nil, 1<<20)
	if err != nil {
		t.Fatalf("script: %v\n%s", err, out)
	}
	text := string(out)
	for _, want := range []string{"S > 22F190", "S > 2E694701B1", "old-mgf-line", "yes", "R4C9H5V02 2 0",
		"MGF73 GEN2", "BM3 press=21", "MGFlasher tick"} {
		if !strings.Contains(text, want) {
			t.Fatalf("missing %q:\n%s", want, text)
		}
	}
	if strings.Contains(text, "MCodes tick") {
		t.Fatalf("other apps' trace lines in the section:\n%s", text)
	}
}
