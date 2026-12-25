package main

import (
	"bytes"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
)

// A stored pack that is damaged is repaired by downloading the same version again (it used to be thrown away
// because "current" already named that version).
func TestADamagedPackIsRepairedByDownloadingItAgain(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	if _, err := fetchAndStore(base, dir); err != nil {
		t.Fatal(err)
	}
	if v, err := fetchAndStore(base, dir); err != nil || v != "v1.9.1" { // a good pack: nothing to do
		t.Fatalf("second store of a good pack = %q, %v", v, err)
	}
	if got := readPackFile(t, dir, "payload/MBoost/MBoost.xml"); got != "x payload/MBoost/MBoost.xml" {
		t.Fatalf("good pack after a second store = %q", got)
	}
	os.WriteFile(filepath.Join(dir, "v1.9.1", "payload", "MBoost", "MBoost.xml"), []byte("changed"), 0o600)
	if v, err := fetchAndStore(base, dir); err != nil || v != "v1.9.1" {
		t.Fatalf("store over a damaged pack = %q, %v", v, err)
	}
	if got := readPackFile(t, dir, "payload/MBoost/MBoost.xml"); got != "x payload/MBoost/MBoost.xml" {
		t.Fatalf("repaired file = %q", got)
	}
	entries, _ := os.ReadDir(dir)
	for _, e := range entries {
		if strings.HasPrefix(e.Name(), "tmp") {
			t.Fatalf("temp folder left behind: %s", e.Name())
		}
	}
}

// withoutApps makes the app list in use an older one that lacks names, for this test.
func withoutApps(t *testing.T, names ...string) {
	t.Helper()
	full := apps
	t.Cleanup(func() { setAppList(full) })
	setAppList(slices.DeleteFunc(slices.Clone(full), func(p plugin) bool { return slices.Contains(names, p.name) }))
}

func installedRecordOf(t *testing.T, dir string) []string {
	t.Helper()
	data, _ := os.ReadFile(filepath.Join(dir, filepath.Base(installedRecord)))
	return strings.Fields(string(data))
}

// An app installed from a newer app list is still removed by "Remove all apps" after going back to an older list:
// the installer keeps the names it published on the car. A folder it did not publish is never touched.
func TestRemoveAllTakesAnAppFromANewerAppList(t *testing.T) {
	dir := t.TempDir()
	for _, other := range []string{"Other", "Stranger"} { // another installer's apps
		if err := os.MkdirAll(filepath.Join(dir, "Plugins", other), 0755); err != nil {
			t.Fatal(err)
		}
	}
	for i := 0; i < 2; i++ { // twice: a name is recorded once
		if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost", "MShift")); err != nil {
			t.Fatal(err)
		}
	}
	if got := installedRecordOf(t, dir); strings.Join(got, " ") != "MBoost MShift" {
		t.Fatalf("record after install: %v", got)
	}
	// Lines that are no app name are never followed.
	record := filepath.Join(dir, filepath.Base(installedRecord))
	if err := os.WriteFile(record, []byte("MBoost\nMShift\n../Plugins/Stranger\n*\nOther Stranger\n-x\n"), 0644); err != nil {
		t.Fatal(err)
	}
	withoutApps(t, "MBoost")
	_, removed, err := uninstall(shellFixture{dir: dir}, nil)
	if err != nil || !slices.Contains(removed, "MBoost") || !slices.Contains(removed, "MShift") || len(removed) != 2 {
		t.Fatalf("removed %v, %v", removed, err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MBoost"), false)
	requireDir(t, filepath.Join(dir, "Plugins", "MShift"), false)
	requireDir(t, filepath.Join(dir, "Plugins", "Other"), true)
	requireDir(t, filepath.Join(dir, "Plugins", "Stranger"), true)
	if got := installedRecordOf(t, dir); slices.Contains(got, "MBoost") || slices.Contains(got, "MShift") {
		t.Fatalf("record after Remove all: %v", got)
	}
}

// Removing chosen apps takes them out of the record and leaves the others; apps of a newer list are not touched.
func TestRemovingChosenAppsKeepsTheOthersInTheRecord(t *testing.T) {
	dir := t.TempDir()
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost", "MShift")); err != nil {
		t.Fatal(err)
	}
	withoutApps(t, "MBoost")
	if _, removed, err := uninstall(shellFixture{dir: dir}, appsNamed(t, "MShift")); err != nil || strings.Join(removed, " ") != "MShift" {
		t.Fatal(removed, err)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MBoost"), true)
	if got := installedRecordOf(t, dir); strings.Join(got, " ") != "MBoost" {
		t.Fatalf("record after removing MShift: %v", got)
	}
}

// A failed install in another language leaves its language file in the folder too: still a half upload.
func TestInstallClearsAHalfUploadWithALanguageFile(t *testing.T) {
	dir := t.TempDir()
	half := filepath.Join(dir, backupPrefix+"0123456789abcdef")
	kept := filepath.Join(dir, backupPrefix+"fedcba9876543210")
	for _, path := range []string{filepath.Join(dir, "Plugins"), filepath.Join(half, "new-MBoost"), kept} {
		if err := os.MkdirAll(path, 0755); err != nil {
			t.Fatal(err)
		}
	}
	for _, file := range []string{filepath.Join(half, fileOpsName), filepath.Join(half, "ID6-lang.bin"), filepath.Join(kept, "old-ID6-lang.bin")} {
		if err := os.WriteFile(file, []byte("x"), 0755); err != nil {
			t.Fatal(err)
		}
	}
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, separateApps); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(half); !os.IsNotExist(err) {
		t.Fatalf("the half upload with a language file was left: %v", err)
	}
	if _, err := os.Stat(filepath.Join(kept, "old-ID6-lang.bin")); err != nil {
		t.Fatalf("a saved language file was removed: %v", err)
	}
}

// A publication of first-time apps that is rolled back leaves no fresh-<App> marker, so the next install clears
// the folder as a half upload.
func TestARolledBackFirstInstallLeavesNoFreshMarker(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "Plugins"), 0755); err != nil {
		t.Fatal(err)
	}
	tx, err := install(shellFixture{dir: dir, failMapRename: true}, "169.254.21.3", panel{1280, 480}, false, separateApps)
	if err == nil || !strings.Contains(err.Error(), "Could not publish MHDLive") {
		t.Fatalf("expected a rollback, got %v", err)
	}
	rolledBack := filepath.Join(dir, filepath.Base(tx))
	if left, _ := filepath.Glob(filepath.Join(rolledBack, "fresh-*")); len(left) != 0 {
		t.Fatalf("markers left after the rollback: %v", left)
	}
	for _, app := range separateApps {
		requireDir(t, filepath.Join(dir, "Plugins", app.name), false)
		requireDir(t, filepath.Join(rolledBack, "new-"+app.name), true)
	}
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, separateApps); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(rolledBack); !os.IsNotExist(err) {
		t.Fatalf("the rolled-back upload was left: %v", err)
	}
}

// downloadCar records which kind of command each step used.
type downloadCar struct{ calls []string }

func (c *downloadCar) run(cmd string, _ []byte, _ int) ([]byte, error) {
	c.calls = append(c.calls, "run")
	if strings.HasPrefix(cmd, "if test -e ") {
		return []byte("present\n"), nil
	}
	return []byte("/var/dump/wd_err_omap_7.log\n"), nil
}
func (c *downloadCar) runLong(string, []byte, int) ([]byte, error) {
	c.calls = append(c.calls, "long")
	return []byte("x"), nil
}
func (c *downloadCar) runDownload(string, int) ([]byte, error) {
	c.calls = append(c.calls, "download")
	return []byte("x"), nil
}
func (c *downloadCar) close() {}

// A file read back from the car gets time for its size (a 32 MB crash dump could not come back in a flat 45 s);
// the report's sections keep their 45 s.
func TestFileDownloadsGetTimeForTheirSize(t *testing.T) {
	if got := downloadTimeout(64 << 10); got != 45*time.Second {
		t.Fatalf("small file: %v, want 45s", got)
	}
	for _, limit := range []int{16 << 20, 24 << 20, 32 << 20} {
		if got := downloadTimeout(limit); got != commandTimeout(0, limit) || got <= 45*time.Second {
			t.Fatalf("%d MB: %v, want %v", limit>>20, got, commandTimeout(0, limit))
		}
	}
	car := &downloadCar{}
	if _, _, err := fetchCrashDump(car); err != nil || !slices.Contains(car.calls, "download") || slices.Contains(car.calls, "long") {
		t.Fatalf("crash dump: %v %v", car.calls, err)
	}
	car = &downloadCar{}
	if _, _, err := fetchWatchdogLogs(car); err != nil || !slices.Contains(car.calls, "download") || slices.Contains(car.calls, "long") {
		t.Fatalf("watchdog logs: %v %v", car.calls, err)
	}
	car = &downloadCar{}
	if fetchCarLibraries(car, nil); !slices.Contains(car.calls, "download") || slices.Contains(car.calls, "long") {
		t.Fatalf("car libraries: %v", car.calls)
	}
	car = &downloadCar{}
	if _, err := pullDiagnostics(car, map[string]bool{diagSections[0].key: true}); err != nil || slices.Contains(car.calls, "download") {
		t.Fatalf("a report section must keep its 45 s: %v %v", car.calls, err)
	}
	// Through the diagnostics link too, and a connection without it (a test's) still downloads.
	car = &downloadCar{}
	link := &carLink{current: car}
	if _, _, err := fetchCrashDump(link); err != nil || !slices.Contains(car.calls, "download") {
		t.Fatalf("crash dump over the link: %v %v", car.calls, err)
	}
	var closed []int
	if out, err := runDownload(&carLink{current: fakeConn{closed: &closed}}, "cat x", 1); err != nil || string(out) != "conn0:cat x" {
		t.Fatalf("download over a plain connection: %q %v", out, err)
	}
}

// deadLink: the SSH link is gone while the publication runs, so whatever it prints goes nowhere.
type deadLink struct{ shellFixture }

func (f deadLink) run(cmd string, input []byte, limit int) ([]byte, error) {
	if bytes.Contains(input, []byte("Publication received")) {
		pipe := testShellPath(f.dir) + "/dead-link"
		input = append([]byte("mkfifo "+pipe+"; : < "+pipe+" & exec 2> "+pipe+"; wait; rm -f "+pipe+"\n"), input...)
	}
	return f.shellFixture.run(cmd, input, limit)
}

// A publication that fails after the link is lost still rolls back and says it failed: printing the reason to a
// dead link must not end the shell (the uninstall script already had this).
func TestPublicationRollsBackOnADeadLink(t *testing.T) {
	dir := t.TempDir()
	old := filepath.Join(dir, "Plugins", "MBoost")
	if err := os.MkdirAll(old, 0755); err != nil {
		t.Fatal(err)
	}
	manifest := []byte("<plugin><name>MBoost</name></plugin>")
	if err := os.WriteFile(filepath.Join(old, "MBoost.manifest"), manifest, 0644); err != nil {
		t.Fatal(err)
	}
	_, err := install(deadLink{shellFixture{dir: dir, failMapRename: true}}, "169.254.21.3", panel{1280, 480}, false, separateApps)
	if err == nil || !strings.Contains(err.Error(), "publication was interrupted") {
		t.Fatalf("a failed publication on a dead link: %v", err)
	}
	if got, e := os.ReadFile(filepath.Join(old, "MBoost.manifest")); e != nil || !bytes.Equal(got, manifest) {
		t.Fatal("the app that was on the car was not put back", e)
	}
	requireDir(t, filepath.Join(dir, "Plugins", "MShift"), false)
	requireDir(t, filepath.Join(dir, "AppInstaller-install-lock"), false)
	script := string(publicationScript("/tx", separateApps, true))
	signals, pipe, lock := strings.Index(script, "HUP INT TERM"), strings.Index(script, "trap '' PIPE"), strings.Index(script, `mkdir "$lock"`)
	if pipe < signals || pipe > lock {
		t.Fatalf("the publication does not ignore a lost link before it takes the lock (%d %d %d)", signals, pipe, lock)
	}
}
