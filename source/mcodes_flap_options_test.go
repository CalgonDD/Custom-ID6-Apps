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
		{name: "five minute interval and release", choices: installChoices{FlapResend: "300", FlapRestart: "release"},
			wantFile: "resend=300\nrestart=release\n"},
		{name: "release only", choices: installChoices{FlapRestart: "release"}, wantFile: "restart=release\n"},
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			dir := t.TempDir()
			selected, err := selectedApps([]string{"MCodes", "MBoost"})
			if err != nil {
				t.Fatal(err)
			}
			if _, err := installWithOptions(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, tt.choices); err != nil {
				t.Fatal(err)
			}
			path := filepath.Join(dir, "Plugins", "MCodes", "MCodes-flap-settings")
			got, err := os.ReadFile(path)
			if tt.wantFile == "" {
				if !os.IsNotExist(err) {
					t.Fatalf("settings file = %q, err %v; want no file", got, err)
				}
			} else if err != nil || string(got) != tt.wantFile {
				t.Fatalf("settings file = %q, err %v; want %q", got, err, tt.wantFile)
			}
			if _, err := os.Stat(filepath.Join(dir, "Plugins", "MBoost", "MCodes-flap-settings")); !os.IsNotExist(err) {
				t.Fatalf("settings were written to MBoost: %v", err)
			}
		})
	}
}

func TestUnknownMCodesFlapOptionIsRefusedBeforeAnything(t *testing.T) {
	selected, err := selectedApps([]string{"MCodes"})
	if err != nil {
		t.Fatal(err)
	}
	for _, choices := range []installChoices{
		{FlapResend: "../300"},
		{FlapRestart: "persist"},
	} {
		dir := t.TempDir()
		if _, err := installWithOptions(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, choices); err == nil {
			t.Fatalf("unknown choices were accepted: %+v", choices)
		}
		if _, err := os.Stat(filepath.Join(dir, "Plugins")); !os.IsNotExist(err) {
			t.Fatalf("unknown choices caused an install side effect: %v", err)
		}
	}
}

func TestMCodesFlapOptionsReachTheInstall(t *testing.T) {
	out, code := buildVehicleInput(actionInput{
		Head: "169.254.1.1", Gateway: "169.254.1.2", MCodesFlapResend: "300", MCodesFlapRestart: "release",
	})
	if code != "" || out.MCodesFlapResend != "300" || out.MCodesFlapRestart != "release" {
		t.Fatalf("flap choices not passed on: %+v %q", out, code)
	}
}
