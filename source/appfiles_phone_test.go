package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// noBuiltInApps makes this test run as the Android app does: no apps inside the installer.
func noBuiltInApps(t *testing.T, installer string) {
	t.Helper()
	oldB, oldV := carriesApps, installerVersion
	carriesApps, installerVersion = false, installer
	t.Cleanup(func() { carriesApps, installerVersion = oldB, oldV })
}

func TestWithoutBuiltInAppsAnyStoredPackIsUsed(t *testing.T) {
	key := usePackKey(t)
	noBuiltInApps(t, "v1.9.0")
	dir := t.TempDir()
	if _, v := pickApps(embeddedPayload, "v1.9.0", dir); v != "" {
		t.Fatalf("no pack yet: using %q", v)
	}
	base, _ := serve(t, key, testPack{files: fullPackFiles("old"), version: "v1.8.9"})
	if _, err := fetchAndStore(base, dir); err != nil {
		t.Fatal(err)
	}
	if _, v := pickApps(embeddedPayload, "v1.9.0", dir); v != "v1.8.9" {
		t.Fatalf("older stored pack: using %q", v)
	}
}

func TestWithoutBuiltInAppsTheCheckOffersTheApps(t *testing.T) {
	key := usePackKey(t)
	noBuiltInApps(t, "v1.9.0")
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.0"})
	if got := checkApps(client(), base, ""); got.State != "available" || got.Latest != "v1.9.0" {
		t.Fatalf("no apps yet: %+v", got)
	}
	installerVersion = "v1.9.0-beta.1"
	if got := checkApps(client(), base, ""); got.State != "off" {
		t.Fatalf("beta app: %+v", got)
	}
}

func TestWithoutAppsAnInstallIsRefused(t *testing.T) {
	noBuiltInApps(t, "v1.9.0")
	a := &app{w: newQueueHost()}
	if code, _ := a.doAction("install", actionInput{}); code != "err_no_apps" {
		t.Fatalf("code = %q", code)
	}
}

func TestEveryLanguageHasThePhoneAppLines(t *testing.T) {
	keys := map[string][]string{"appsNone": {"{latest}", "{size}"}, "errNoApps": nil}
	files, _ := filepath.Glob("web/i18n/*.json")
	for _, f := range files {
		raw, _ := os.ReadFile(f)
		var strs map[string]string
		if err := json.Unmarshal(raw, &strs); err != nil {
			t.Fatalf("%s: %v", f, err)
		}
		for k, holders := range keys {
			if strs[k] == "" {
				t.Errorf("%s: no %s", f, k)
			}
			for _, h := range holders {
				if !strings.Contains(strs[k], h) {
					t.Errorf("%s: %s lacks %s", f, k, h)
				}
			}
		}
	}
}

// On the phone the diagnostics folder is in the app's private storage, which the user can't browse: the message
// names the copy in Downloads instead.
func TestThePhoneNamesTheDiagnosticsCopyInDownloads(t *testing.T) {
	dir := filepath.Join("x", "Desktop", "ID6-App-Installer-diagnostics-2026-12-14_18-00-00")
	if got := diagnosticsSavedWhere(dir); got != dir+".zip" {
		t.Fatalf("PC: %q", got)
	}
	old := phoneDiagnosticsInDownloads
	phoneDiagnosticsInDownloads = true
	defer func() { phoneDiagnosticsInDownloads = old }()
	if got := diagnosticsSavedWhere(dir); got != "your Downloads folder as ID6-App-Installer-diagnostics-2026-12-14_18-00-00.zip" {
		t.Fatalf("phone: %q", got)
	}
}

// The phone has no built-in apps to fall back on: downloaded apps that fail their re-check before an install leave
// it with no apps (the install stops, the user is told to get them again), instead of installing from nothing.
func TestOnThePhoneAFailedRecheckLeavesNoApps(t *testing.T) {
	noBuiltInApps(t, "v1.9.0")
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	t.Setenv("APPDATA", t.TempDir())
	oldBundled := bundled // the recheck swaps the app files every install test uses
	t.Cleanup(func() { bundled = oldBundled })
	a := &app{w: newQueueHost()}
	a.apps.version, a.apps.downloaded = "v1.9.0", true // the stored files are gone (damaged)
	if a.recheckApps() {
		t.Fatal("recheck passed with no stored apps")
	}
	if a.hasApps() {
		t.Fatal("still says it has apps")
	}
}

// The phone has no built-in version to switch back to: an empty choice is refused, not downloaded.
func TestOnThePhoneAnEmptyVersionIsRefused(t *testing.T) {
	noBuiltInApps(t, "v1.9.0")
	a := &app{w: newQueueHost()}
	if code, _ := a.useAppVersion(""); code != "err_bad_version" {
		t.Fatalf("code = %q", code)
	}
}

// Launcher audit 2026-12-22: the phone's apps are always a download, also when their version is the installer's
// own, so the check before an install must not be skipped for them.
func TestThePhonesAppsAreCheckedAgainBeforeAnInstall(t *testing.T) {
	key := usePackKey(t)
	noBuiltInApps(t, "v1.9.0")
	t.Setenv("APPDATA", t.TempDir())
	oldBundled := bundled
	t.Cleanup(func() { bundled = oldBundled; setAppList(builtInApps) })
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.0"})
	if _, err := fetchAndStore(base, packDir()); err != nil {
		t.Fatal(err)
	}
	a := &app{w: newQueueHost()}
	a.useStartupApps()
	if a.apps.version != "v1.9.0" || !a.apps.downloaded {
		t.Fatalf("the stored apps are not treated as a download: version %q downloaded %v", a.apps.version, a.apps.downloaded)
	}
}
