package main

import (
	"errors"
	"os"
	"path/filepath"
	"testing"
	"testing/fstest"
	"time"
)

// v2.1.1: the installer read all 3098 downloaded files (1.3 GB) at start, before its window drew anything: a blank
// "not responding" window for a minute on a slow disk. Start checks the signed list only; the files are read by the
// check before an install (recheckApps).
func TestStartDoesNotReadEveryDownloadedFile(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	if _, err := fetchAndStore(base, dir); err != nil {
		t.Fatal(err)
	}
	file := filepath.Join(dir, "v1.9.1", "payload", "MBoost", "MBoost.xml")
	if err := os.WriteFile(file, []byte("changed on disk"), 0o600); err != nil {
		t.Fatal(err)
	}
	builtIn := fstest.MapFS{"payload/MBoost/MBoost.xml": {Data: []byte("built in")}}
	if _, v := pickApps(builtIn, "v1.9.0", dir); v != "v1.9.1" {
		t.Errorf("start read the files: using %q", v)
	}
	if _, _, err := loadStoredPack(dir); !errors.Is(err, errPackDamaged) {
		t.Errorf("the check before an install passed a changed file: %v", err)
	}
	// A changed list is still refused at start: its signature no longer fits.
	list := filepath.Join(dir, "v1.9.1", packJSONName)
	js, _ := os.ReadFile(list)
	if err := os.WriteFile(list, append(js, ' '), 0o600); err != nil {
		t.Fatal(err)
	}
	if _, v := pickApps(builtIn, "v1.9.0", dir); v != "v1.9.0" {
		t.Errorf("start used a pack whose list was changed: %q", v)
	}
}

// The page starts its next step (the removals after an install) the moment a result arrives, which is just before
// the action that sent it lets go of the car. That step must start, not be refused as "car busy".
func TestAStepStartedOnAResultIsNotRefusedAsBusy(t *testing.T) {
	a := &app{w: newQueueHost()}
	sent := make(chan struct{})
	a.withCar(func() { close(sent); time.Sleep(30 * time.Millisecond) })
	<-sent
	done := make(chan struct{})
	if !a.withCar(func() { close(done) }) {
		t.Fatal("the next step was refused as busy")
	}
	<-done
	hold := make(chan struct{})
	a.withCar(func() { <-hold })
	if a.withCar(func() {}) {
		t.Error("a second action started while the car was really busy")
	}
	close(hold)
}
