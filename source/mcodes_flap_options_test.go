package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestInstallMCodesFlapOptions(t *testing.T) {
	tests := []struct {
		name     string
		choices  installChoices
		wantFile string
	}{
		{name: "defaults"},
		{name: "initial keep", choices: installChoices{FlapRestart: "keep"}, wantFile: "restart=keep\n"},
		{name: "initial release", choices: installChoices{FlapRestart: "release"}, wantFile: "restart=release\n"},
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			dir := t.TempDir()
			selected, err := selectedApps([]string{"MCodes"})
			if err != nil {
				t.Fatal(err)
			}
			if _, err := installWithOptions(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, tt.choices); err != nil {
				t.Fatal(err)
			}
			path := filepath.Join(dir, "MCodes-flap-restart")
			got, err := os.ReadFile(path)
			if tt.wantFile == "" {
				if !os.IsNotExist(err) {
					t.Fatalf("settings file = %q, err %v; want no file", got, err)
				}
			} else if err != nil || string(got) != tt.wantFile {
				t.Fatalf("settings file = %q, err %v; want %q", got, err, tt.wantFile)
			}
			if _, err := os.Stat(filepath.Join(dir, "MCodes-flap-resend")); !os.IsNotExist(err) {
				t.Fatalf("installer touched the advanced setting: %v", err)
			}
		})
	}
}

func TestMCodesUpdatePreservesFlapPreferences(t *testing.T) {
	dir := t.TempDir()
	selected, err := selectedApps([]string{"MCodes"})
	if err != nil {
		t.Fatal(err)
	}
	install := func(restart string) {
		t.Helper()
		if _, err := installWithOptions(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false,
			selected, installChoices{FlapRestart: restart}); err != nil {
			t.Fatal(err)
		}
	}
	install("keep")
	prefs := map[string]string{"MCodes-flap-restart": "restart=release\n", "MCodes-flap-resend": "resend=300\n"}
	for name, contents := range prefs {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(contents), 0644); err != nil {
			t.Fatal(err)
		}
	}
	install("keep")
	for name, contents := range prefs {
		if got, err := os.ReadFile(filepath.Join(dir, name)); err != nil || string(got) != contents {
			t.Fatalf("%s = %q, err %v; want %q", name, got, err, contents)
		}
	}
}

func TestUnknownMCodesFlapOptionIsRefusedBeforeAnything(t *testing.T) {
	selected, err := selectedApps([]string{"MCodes"})
	if err != nil {
		t.Fatal(err)
	}
	dir := t.TempDir()
	if _, err := installWithOptions(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false,
		selected, installChoices{FlapRestart: "persist"}); err == nil {
		t.Fatal("unknown restart choice accepted")
	}
	if _, err := os.Stat(filepath.Join(dir, "Plugins")); !os.IsNotExist(err) {
		t.Fatalf("unknown choice caused an install side effect: %v", err)
	}
}

func TestMCodesFlapOptionsReachTheInstall(t *testing.T) {
	out, code := buildVehicleInput(actionInput{
		Head: "169.254.1.1", Gateway: "169.254.1.2", MCodesFlapRestart: "release",
	})
	if code != "" || out.MCodesFlapRestart != "release" {
		t.Fatalf("flap restart choice not passed on: %+v %q", out, code)
	}
}
