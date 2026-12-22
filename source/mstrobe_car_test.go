package main

import (
	"bytes"
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"testing"
)

// MStrobe car pictures (owner 2026-12-09): the installer swaps the chosen car's files into MStrobe and M Apps only.

func installedFile(t *testing.T, dir, app, name string) []byte {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(dir, "Plugins", app, name))
	if err != nil {
		t.Fatal(err)
	}
	return data
}

func embedded(t *testing.T, path string) []byte {
	t.Helper()
	return readFS(t, bundled, path)
}

func readFS(t *testing.T, fsys fs.FS, path string) []byte {
	t.Helper()
	data, err := fs.ReadFile(fsys, path)
	if err != nil {
		t.Fatal(err)
	}
	return data
}

// The real embedded payload (tools/stage_payload.py), not the tests' stand-in files.
func TestEveryMStrobeCarHasItsFilesAndTheyDiffer(t *testing.T) {
	seen := map[string]string{}
	for _, car := range mstrobeCars[1:] {
		for _, name := range []string{"MStrobe_ALL_Images.zip", "MStrobe_screen.pak", "MApps_MStrobe_screen.pak"} {
			data := readFS(t, embeddedPayload, mstrobeCarsDir+"/"+car+"/"+name)
			def := "payload/MStrobe/" + name
			if name == "MApps_MStrobe_screen.pak" {
				def = "payload/MApps/" + name
			}
			if bytes.Equal(data, readFS(t, embeddedPayload, def)) {
				t.Fatalf("%s %s is the default M240i file", car, name)
			}
			if other, ok := seen[digest(data)]; ok {
				t.Fatalf("%s %s is the same as %s", car, name, other)
			}
			seen[digest(data)] = car + " " + name
		}
	}
	entries, err := fs.ReadDir(embeddedPayload, mstrobeCarsDir)
	if err != nil || len(entries) != len(mstrobeCars)-1 {
		t.Fatalf("payload/mstrobe-cars has %d cars, want %d (%v)", len(entries), len(mstrobeCars)-1, err)
	}
}

func TestInstallMStrobeWithACarPicture(t *testing.T) {
	for _, car := range []string{"", "M240i", "M5_Competition"} {
		dir := t.TempDir()
		selected, err := selectedApps([]string{"MStrobe", "MBoost"})
		if err != nil {
			t.Fatal(err)
		}
		if _, err := installWithCar(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, car); err != nil {
			t.Fatal(car, err)
		}
		for _, name := range []string{"MStrobe_ALL_Images.zip", "MStrobe_screen.pak"} {
			want := embedded(t, "payload/MStrobe/"+name)
			if car == "M5_Competition" {
				want = embedded(t, mstrobeCarsDir+"/M5_Competition/"+name)
			}
			if !bytes.Equal(installedFile(t, dir, "MStrobe", name), want) {
				t.Fatalf("car %q: MStrobe/%s is not the chosen car's file", car, name)
			}
		}
		// everything else is MStrobe as built, and other apps are untouched by the choice
		for _, name := range []string{"libMStrobe.so", "mstrobe-qnx", "dash-screen-qnx"} {
			if !bytes.Equal(installedFile(t, dir, "MStrobe", name), embedded(t, "payload/MStrobe/"+name)) {
				t.Fatalf("car %q: MStrobe/%s changed", car, name)
			}
		}
		if !bytes.Equal(installedFile(t, dir, "MBoost", "MBoost_screen.pak"), embedded(t, "payload/MBoost/MBoost_screen.pak")) {
			t.Fatalf("car %q: MBoost changed", car)
		}
	}
}

func TestInstallMAppsWithACarPicture(t *testing.T) {
	dir := t.TempDir()
	selected, err := selectedApps([]string{"MApps"})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := installWithCar(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, "7_Series_750i"); err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(installedFile(t, dir, "MApps", "MApps_MStrobe_screen.pak"),
		embedded(t, mstrobeCarsDir+"/7_Series_750i/MApps_MStrobe_screen.pak")) {
		t.Fatal("M Apps' MStrobe pack is not the chosen car's")
	}
	for _, name := range []string{"MApps_ALL_Images.zip", "MApps_MBoost_screen.pak"} {
		if !bytes.Equal(installedFile(t, dir, "MApps", name), embedded(t, "payload/MApps/"+name)) {
			t.Fatalf("MApps/%s changed", name)
		}
	}
}

func TestUnknownMStrobeCarIsRefusedBeforeAnything(t *testing.T) {
	dir := t.TempDir()
	selected, err := selectedApps([]string{"MStrobe"})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := installWithCar(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, "../MStrobe"); err == nil {
		t.Fatal("an unknown car picture was accepted")
	}
	if _, err := os.Stat(filepath.Join(dir, "Plugins", "MStrobe")); !os.IsNotExist(err) {
		t.Fatal("something was installed for an unknown car picture", err)
	}
	if err := mstrobeCarFiles("MStrobe", "Z4", "", false, map[string][]byte{}); err == nil {
		t.Fatal("mstrobeCarFiles accepted an unknown car")
	}
	files := map[string][]byte{"MBoost_screen.pak": []byte("x")}
	if err := mstrobeCarFiles("MBoost", "M3_Competition", "", false, files); err != nil || string(files["MBoost_screen.pak"]) != "x" {
		t.Fatal("another app's files were changed", err)
	}
}

// The M2 Competition picture (plan 2026-12-12-mstrobe-patterns Task 7) and Morse Badge's badge file: written into
// MStrobe's and M Apps' plugin folders (next to their mstrobe-qnx, like gateway-ip.txt), one line for the chosen car.
func TestMStrobeBadgeFileFollowsTheCar(t *testing.T) {
	if !slices.Contains(mstrobeCars, "M2_Competition") {
		t.Fatal("M2_Competition is not an MStrobe car choice")
	}
	for car, want := range map[string]string{"": "M240I\n", "M240i": "M240I\n", "M2_Competition": "M2\n",
		"M140i": "M140I\n", "M4_Competition": "M4\n", "7_Series_750i": "750I\n"} {
		for _, app := range []string{"MStrobe", "MApps"} { // one or the other: the installer refuses both
			dir := t.TempDir()
			selected, err := selectedApps([]string{app, "MHDLive"})
			if err != nil {
				t.Fatal(err)
			}
			if _, err := installWithCar(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, car); err != nil {
				t.Fatal(car, err)
			}
			if got := string(installedFile(t, dir, app, "MStrobe-badge")); got != want {
				t.Fatalf("car %q: %s/MStrobe-badge = %q, want %q", car, app, got, want)
			}
			if _, err := os.Stat(filepath.Join(dir, "Plugins", "MHDLive", "MStrobe-badge")); err == nil {
				t.Fatalf("car %q: MHDLive got a badge file", car)
			}
		}
	}
	embedded(t, mstrobeCarsDir+"/M2_Competition/MStrobe_screen.pak") // staged (fails if missing)
}
