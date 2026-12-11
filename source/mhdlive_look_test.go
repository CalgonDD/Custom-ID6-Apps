package main

import (
	"bytes"
	"testing"
)

// MHDLive's look (owner 2026-12-11): "V2" swaps in the V2 page and pack; Classic ("" or "Classic") is MHDLive as built.

func TestMHDLiveV2FilesAreStagedAndDiffer(t *testing.T) {
	for _, name := range []string{"MHDLive.xml", "MHDLive_screen.pak"} {
		v2 := readFS(t, embeddedPayload, mhdliveV2Dir+"/"+name) // the real embedded payload (tools/stage_payload.py)
		if len(v2) == 0 || bytes.Equal(v2, readFS(t, embeddedPayload, "payload/MHDLive/"+name)) {
			t.Fatalf("%s: the V2 file is missing or the same as Classic's", name)
		}
	}
}

func TestInstallMHDLiveWithALook(t *testing.T) {
	for _, look := range []string{"", "Classic", "V2"} {
		dir := t.TempDir()
		selected, err := selectedApps([]string{"MHDLive", "MBoost"})
		if err != nil {
			t.Fatal(err)
		}
		if _, err := installWithChoices(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, "", look); err != nil {
			t.Fatal(look, err)
		}
		for _, name := range []string{"MHDLive.xml", "MHDLive_screen.pak"} {
			want := embedded(t, "payload/MHDLive/"+name)
			if look == "V2" {
				want = embedded(t, mhdliveV2Dir+"/"+name)
			}
			if name == "MHDLive.xml" { // the preview card is shrunk on every screen (GitHub issue 19)
				want = scaleLayout(want, "MHDLive", panel{1280, 480})
			}
			if !bytes.Equal(installedFile(t, dir, "MHDLive", name), want) {
				t.Fatalf("look %q: MHDLive/%s is not that look's file", look, name)
			}
		}
		for _, name := range []string{"libMHDLive.so", "mhdlive-qnx", "mhdlive-screen-qnx", "MHDLive_ALL_Images.zip"} {
			if !bytes.Equal(installedFile(t, dir, "MHDLive", name), embedded(t, "payload/MHDLive/"+name)) {
				t.Fatalf("look %q: MHDLive/%s changed", look, name)
			}
		}
		if !bytes.Equal(installedFile(t, dir, "MBoost", "MBoost_screen.pak"), embedded(t, "payload/MBoost/MBoost_screen.pak")) {
			t.Fatalf("look %q: MBoost changed", look)
		}
	}
}

func TestUnknownMHDLiveLookIsRefusedBeforeAnything(t *testing.T) {
	dir := t.TempDir()
	selected, err := selectedApps([]string{"MHDLive"})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := installWithChoices(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, "", "../MHDLive"); err == nil {
		t.Fatal("an unknown look was accepted")
	}
}

func TestMHDLiveLookReachesTheInstall(t *testing.T) {
	out, code := buildVehicleInput(actionInput{Head: "169.254.1.1", Gateway: "169.254.1.2", MHDLiveLook: "V2"})
	if code != "" || out.MHDLiveLook != "V2" {
		t.Fatalf("look not passed on: %q %q", out.MHDLiveLook, code)
	}
}
