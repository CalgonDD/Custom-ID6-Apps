package main

// The installer updating itself (selfupdate.go). A test key and a local server stand in for the owner's key and
// GitHub; plain files in a temp folder stand in for the running exe, and a fake stands in for starting it.

import (
	"crypto/ed25519"
	"encoding/json"
	"errors"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

type testLauncher struct {
	exe      []byte
	version  string
	platform string // defaults to launcherPlatform
	sha      string // overrides the real hash
	size     int64  // overrides the real size
	badSig   bool
}

// serveLauncher publishes a new installer the way a release does and returns the base address.
func serveLauncher(t *testing.T, key ed25519.PrivateKey, l testLauncher) string {
	t.Helper()
	info := launcherInfo{Format: 1, Installer: launcherPlatform, Version: l.version, ExeSHA256: sum(l.exe), ExeSize: int64(len(l.exe))}
	if l.platform != "" {
		info.Installer = l.platform
	}
	if l.sha != "" {
		info.ExeSHA256 = l.sha
	}
	if l.size != 0 {
		info.ExeSize = l.size
	}
	js, _ := json.Marshal(info)
	sig := ed25519.Sign(key, js)
	if l.badSig {
		sig[0] ^= 1
	}
	served := map[string][]byte{launcherExeName: l.exe, launcherJSONName: js, launcherSigName: sig}
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		data, ok := served[r.URL.Path[strings.LastIndex(r.URL.Path, "/")+1:]]
		if !ok {
			http.NotFound(w, r)
			return
		}
		w.Write(data)
	}))
	t.Cleanup(srv.Close)
	return srv.URL + "/"
}

// oldExe is the running installer: a file in a folder with spaces in its name, like Downloads often has.
func oldExe(t *testing.T) string {
	t.Helper()
	exe := filepath.Join(t.TempDir(), "My Downloads", "ID6 App Installer (1).exe")
	if err := os.MkdirAll(filepath.Dir(exe), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(exe, []byte("old installer"), 0o700); err != nil {
		t.Fatal(err)
	}
	return exe
}

// onlyTheOldExe: nothing changed, and no half-done file was left beside it.
func onlyTheOldExe(t *testing.T, exe string) {
	t.Helper()
	if data, err := os.ReadFile(exe); err != nil || string(data) != "old installer" {
		t.Fatalf("the installer changed: %q %v", data, err)
	}
	if entries, _ := os.ReadDir(filepath.Dir(exe)); len(entries) != 1 {
		t.Fatalf("leftovers beside the installer: %v", entries)
	}
}

func started(got *string) func(string) error {
	return func(exe string) error { *got = exe; return nil }
}

func TestAVerifiedInstallerIsSwappedInAndStarted(t *testing.T) {
	key := usePackKey(t)
	base := serveLauncher(t, key, testLauncher{exe: []byte("new installer"), version: "v2.2.0"})
	exe := oldExe(t)
	var ran string
	var last int64
	info, err := updateLauncher(client(), base, "v2.1.0", exe, func(done, total int64) { last = done * 100 / total }, started(&ran))
	if err != nil {
		t.Fatal(err)
	}
	if data, _ := os.ReadFile(exe); string(data) != "new installer" || info.Version != "v2.2.0" || ran != exe || last != 100 {
		t.Fatalf("exe %q, version %q, started %q, progress %d", data, info.Version, ran, last)
	}
	if data, _ := os.ReadFile(exe + ".old"); string(data) != "old installer" {
		t.Fatalf("the old installer was not kept as .old until the new one runs: %q", data)
	}
	cleanLauncherLeftovers(exe)
	if entries, _ := os.ReadDir(filepath.Dir(exe)); len(entries) != 1 {
		t.Fatalf("leftovers after the next start: %v", entries)
	}
}

func TestABadInstallerDownloadIsRefusedAndNothingChanges(t *testing.T) {
	newer := []byte("new installer")
	for name, tc := range map[string]struct {
		l    testLauncher
		have string
		want error
	}{
		"bad signature":         {testLauncher{exe: newer, version: "v2.2.0", badSig: true}, "v2.1.0", errPackSignature},
		"wrong hash":            {testLauncher{exe: newer, version: "v2.2.0", sha: sum([]byte("another"))}, "v2.1.0", errPackDamaged},
		"longer than signed":    {testLauncher{exe: newer, version: "v2.2.0", size: 5}, "v2.1.0", errPackDamaged},
		"shorter than signed":   {testLauncher{exe: newer, version: "v2.2.0", size: 500}, "v2.1.0", errPackDamaged},
		"older version":         {testLauncher{exe: newer, version: "v2.0.0"}, "v2.1.0", errLauncherNotNewer},
		"same version":          {testLauncher{exe: newer, version: "v2.1.0"}, "v2.1.0", errLauncherNotNewer},
		"a beta":                {testLauncher{exe: newer, version: "v2.2.0-beta.1"}, "v2.1.0", errPackDamaged},
		"another platform":      {testLauncher{exe: newer, version: "v2.2.0", platform: "android"}, "v2.1.0", errPackDamaged},
		"this is a beta build":  {testLauncher{exe: newer, version: "v2.2.0"}, "v2.1.0-beta.1", errPackOff},
		"this build has no tag": {testLauncher{exe: newer, version: "v2.2.0"}, "", errPackOff},
	} {
		t.Run(name, func(t *testing.T) {
			key := usePackKey(t)
			base := serveLauncher(t, key, tc.l)
			exe := oldExe(t)
			var ran string
			_, err := updateLauncher(client(), base, tc.have, exe, nil, started(&ran))
			if !errors.Is(err, tc.want) {
				t.Fatalf("got %v, want %v", err, tc.want)
			}
			if ran != "" {
				t.Fatal("something was started")
			}
			onlyTheOldExe(t, exe)
		})
	}
}

// The app files' signed list must not pass as an installer's, though the same key signs both.
func TestAnAppFilesListIsNotAnInstallerUpdate(t *testing.T) {
	key := usePackKey(t)
	js, _ := json.Marshal(appPack{Format: 1, Version: "v2.2.0", ZipSHA256: sum([]byte("x")), ZipSize: 1})
	if _, err := verifyLauncherInfo(js, ed25519.Sign(key, js), "v2.1.0"); !errors.Is(err, errPackDamaged) {
		t.Fatalf("got %v", err)
	}
}

func TestAnInstallerThatDoesNotStartIsRolledBack(t *testing.T) {
	key := usePackKey(t)
	base := serveLauncher(t, key, testLauncher{exe: []byte("new installer"), version: "v2.2.0"})
	exe := oldExe(t)
	_, err := updateLauncher(client(), base, "v2.1.0", exe, nil, func(string) error { return errors.New("blocked") })
	if !errors.Is(err, errLauncherStart) || launcherErrorCode(err) != "cantstart" {
		t.Fatalf("got %v", err)
	}
	onlyTheOldExe(t, exe)
}

func TestAFailedSwapPutsTheOldInstallerBack(t *testing.T) {
	exe := oldExe(t)
	var ran string
	// The checked download is gone (antivirus took it): the second half of the swap fails.
	if err := swapLauncher(exe, exe+".new", started(&ran)); err == nil || ran != "" {
		t.Fatalf("err %v, started %q", err, ran)
	}
	onlyTheOldExe(t, exe)
}

// The real thing on Windows: an exe that is running is renamed aside, the new one starts, and the old file can be
// deleted once the old one has closed.
func TestARunningExeIsReplaced(t *testing.T) {
	if runtime.GOOS != "windows" || testing.Short() {
		t.Skip("Windows only, builds a small program")
	}
	dir := filepath.Join(t.TempDir(), "My Downloads")
	src := filepath.Join(t.TempDir(), "main.go")
	os.MkdirAll(dir, 0o700)
	os.WriteFile(src, []byte("package main\nimport \"time\"\nfunc main() { time.Sleep(time.Minute) }\n"), 0o600)
	exe := filepath.Join(dir, "ID6 App Installer.exe")
	if out, err := exec.Command("go", "build", "-o", exe, src).CombinedOutput(); err != nil {
		t.Fatalf("%v %s", err, out)
	}
	data, _ := os.ReadFile(exe)
	os.WriteFile(exe+".new", data, 0o700)
	running := exec.Command(exe)
	if err := running.Start(); err != nil {
		t.Fatal(err)
	}
	var fresh *exec.Cmd
	err := swapLauncher(exe, exe+".new", func(name string) error { fresh = exec.Command(name); return fresh.Start() })
	if err != nil {
		running.Process.Kill()
		t.Fatal(err)
	}
	defer func() { fresh.Process.Kill(); fresh.Wait() }()
	if !fileExists(exe) || !fileExists(exe+".old") || fileExists(exe+".new") {
		t.Fatal("after the swap: want the exe and its .old only")
	}
	running.Process.Kill() // the old installer closes
	running.Wait()
	cleanLauncherLeftovers(exe)
	if fileExists(exe + ".old") {
		t.Fatal("the old installer was not deleted")
	}
}

func TestAFolderThatCannotBeWrittenIsReportedAndNothingChanges(t *testing.T) {
	key := usePackKey(t)
	base := serveLauncher(t, key, testLauncher{exe: []byte("new installer"), version: "v2.2.0"})
	exe := oldExe(t)
	// A folder in the way of the download's name stands in for a folder Windows won't let us write to.
	if err := os.Mkdir(exe+".new", 0o700); err != nil {
		t.Fatal(err)
	}
	_, err := updateLauncher(client(), base, "v2.1.0", exe, nil, func(string) error { t.Fatal("started"); return nil })
	if launcherErrorCode(err) != "cantsave" {
		t.Fatalf("got %v (%s)", err, launcherErrorCode(err))
	}
	if data, _ := os.ReadFile(exe); string(data) != "old installer" {
		t.Fatalf("the installer changed: %q", data)
	}
}

// selfUpdateApp is the installer v2.1.0 with updates on, its releases on a local server and its exe in a temp folder.
func selfUpdateApp(t *testing.T) (*app, string) {
	t.Helper()
	key := usePackKey(t)
	base := serveLauncher(t, key, testLauncher{exe: []byte("new installer"), version: "v2.2.0"})
	exe := oldExe(t)
	oldURL, oldVersion, oldOn, oldExePath, oldStart, oldQuit := releasesURL, installerVersion, selfUpdates, launcherExe, startLauncher, quitLauncher
	t.Cleanup(func() {
		releasesURL, installerVersion, selfUpdates, launcherExe, startLauncher, quitLauncher = oldURL, oldVersion, oldOn, oldExePath, oldStart, oldQuit
	})
	releasesURL, installerVersion, selfUpdates = base, "v2.1.0", true
	launcherExe = func() (string, error) { return exe, nil }
	startLauncher = func(string) error { return nil }
	quitLauncher = func() {}
	t.Setenv("APPDATA", t.TempDir()) // the action log
	return &app{w: newQueueHost()}, exe
}

// nextEvent skips the Android app's own busy/idle events.
func nextEvent(a *app) hostEvent {
	for {
		if ev := a.w.(*queueHost).next(); ev.Kind != "busy" && ev.Kind != "idle" {
			return ev
		}
	}
}

func TestTheUpdateButtonSwapsTheInstallerThenQuits(t *testing.T) {
	a, exe := selfUpdateApp(t)
	quit := make(chan struct{})
	quitLauncher = func() { close(quit) }
	if code, _ := a.doAction("launcherupdate", actionInput{}); code != "" {
		t.Fatal(code)
	}
	<-quit
	if data, _ := os.ReadFile(exe); string(data) != "new installer" {
		t.Fatalf("exe is %q", data)
	}
	var ev hostEvent
	for ev = nextEvent(a); ev.Kind == "launcherprogress"; ev = nextEvent(a) {
	}
	if ev.Kind != "launcherdone" || string(ev.Payload) != `{"Error":"","Version":"v2.2.0"}` {
		t.Fatalf("got %q %s", ev.Kind, ev.Payload)
	}
}

func TestNoInstallerUpdateWhileACarActionRuns(t *testing.T) {
	a, exe := selfUpdateApp(t)
	a.carBusy.Lock() // an install is running
	if code, _ := a.doAction("launcherupdate", actionInput{}); code != "err_car_busy" {
		t.Fatalf("got %q", code)
	}
	onlyTheOldExe(t, exe)
}

func TestNoInstallerUpdateWhileTheCarWaitsForARecovery(t *testing.T) {
	a, exe := selfUpdateApp(t)
	a.noteCarResult(inspection{CanRecover: true, Problem: "leftover"})
	a.noteCarResult(inspection{Problem: "nolink"}) // a failed try says nothing about the car
	if code, _ := a.doAction("launcherupdate", actionInput{}); code != "" {
		t.Fatal(code)
	}
	if ev := nextEvent(a); ev.Kind != "launcherdone" || string(ev.Payload) != `{"Error":"unfinished","Version":""}` {
		t.Fatalf("got %q %s", ev.Kind, ev.Payload)
	}
	onlyTheOldExe(t, exe)
	a.noteCarResult(inspection{Ready: true}) // the car is fine again
	if a.recoverPending.Load() {
		t.Fatal("still waiting for a recovery after a good result")
	}
}

func TestANewerInstallerIsAnnouncedBeforeTheAppsCheck(t *testing.T) {
	a, _ := selfUpdateApp(t)
	a.apps.version = "v2.1.0"
	a.checkApps(false)
	if ev := nextEvent(a); ev.Kind != "launchercheck" || string(ev.Payload) != `{"Latest":"v2.2.0","SizeMB":1,"Using":"v2.1.0"}` {
		t.Fatalf("got %q %s", ev.Kind, ev.Payload)
	}
	if ev := nextEvent(a); ev.Kind != "appscheck" {
		t.Fatalf("the apps check did not follow: %q", ev.Kind)
	}
	selfUpdates = false // the Android app
	a.checkApps(false)
	if ev := nextEvent(a); ev.Kind != "appscheck" {
		t.Fatalf("got %q with updates off", ev.Kind)
	}
}
