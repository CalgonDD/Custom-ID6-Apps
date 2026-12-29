package main

import (
	"os"
	"path/filepath"
	"testing"
)

// The user's own names for BM3's Map 1-4 buttons (2026-12-23): typed in the installer, one line each in
// BM3-map-names beside the app (native/src/bm3.cpp reads it); an empty line keeps "Map 1"...
func TestBM3MapNamesFile(t *testing.T) {
	if got, err := mapNamesFile("BM3", mapNames{Names: []string{" Street ", "", "Race Gas"}}); err != nil || string(got) != "Street\n\nRace Gas\n\n" {
		t.Fatalf("%q %v", got, err)
	}
	for _, none := range [][]string{nil, {"", " ", "", ""}} {
		if got, err := mapNamesFile("BM3", mapNames{Names: none}); err != nil || got != nil {
			t.Fatalf("no names: %q %v", got, err)
		}
	}
	for _, bad := range [][]string{{"12345678901"}, {"Straße"}, {"a\nb"}, {"a", "b", "c", "d", "e"}} {
		if _, err := mapNamesFile("BM3", mapNames{Names: bad}); err == nil {
			t.Errorf("%q accepted", bad)
		}
	}
}

func TestBM3MapNamesReachTheCar(t *testing.T) {
	file := func(names []string) ([]byte, error) {
		dir := t.TempDir()
		if _, err := installWithNames(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "BM3", "MBoost"), "",
			nil, false, 0, appLanguage{}, map[string]mapNames{"BM3": {Names: names}}); err != nil {
			t.Fatal(err)
		}
		if _, err := os.Stat(filepath.Join(dir, "Plugins", "MBoost", "BM3-map-names")); !os.IsNotExist(err) {
			t.Fatalf("names put in another app: %v", err)
		}
		return os.ReadFile(filepath.Join(dir, "Plugins", "BM3", "BM3-map-names"))
	}
	if got, err := file([]string{"Street", "Race"}); err != nil || string(got) != "Street\nRace\n\n\n" {
		t.Fatalf("%q %v", got, err)
	}
	if _, err := file(nil); !os.IsNotExist(err) {
		t.Fatalf("names file without names: %v", err)
	}
	if _, err := installWithNames(shellFixture{dir: t.TempDir()}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "BM3"), "",
		nil, false, 0, appLanguage{}, map[string]mapNames{"BM3": {Names: []string{"Straße"}}}); err == nil {
		t.Fatal("a name the car can't show was installed")
	}
}
