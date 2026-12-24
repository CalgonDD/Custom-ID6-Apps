package main

import (
	"os"
	"path/filepath"
	"testing"
)

// MLaunch's saved times outlive a removal (owner 2026-12-23: "changing between themes reset someone's launch history
// times"): taking MLaunch or M Apps off and adding it again, in another look or not, keeps them. Only "Remove all
// apps" takes them (into the backup folder, as every setting).
func TestLaunchTimesOutliveARemoval(t *testing.T) {
	for _, app := range []string{"MLaunch", "MApps"} {
		dir := t.TempDir()
		testPlugin(t, dir, app)
		writeSetting(t, dir, "MLaunch.records", "best\n")
		writeSetting(t, dir, "MLaunch.0-200kmh", "best\n")
		writeSetting(t, dir, "MLaunch.mode", "1\n")
		if _, _, err := uninstall(shellFixture{dir: dir}, appsNamed(t, app)); err != nil {
			t.Fatal(err)
		}
		requireDir(t, filepath.Join(dir, "Plugins", app), false)
		requireSetting(t, dir, "MLaunch.records", "best\n")
		requireSetting(t, dir, "MLaunch.0-200kmh", "best\n")
		if _, err := os.Stat(filepath.Join(dir, "MLaunch.mode")); !os.IsNotExist(err) {
			t.Fatalf("%s: the chosen mode is a setting and goes with the app: %v", app, err)
		}
	}
	dir := t.TempDir()
	testPlugin(t, dir, "MLaunch")
	writeSetting(t, dir, "MLaunch.records", "best\n")
	if _, _, err := uninstall(shellFixture{dir: dir}, nil); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(dir, "MLaunch.records")); !os.IsNotExist(err) {
		t.Fatalf("Remove all apps left the times: %v", err)
	}
}
