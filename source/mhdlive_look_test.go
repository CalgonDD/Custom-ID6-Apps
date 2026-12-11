package main

import (
	"bytes"
	"regexp"
	"strings"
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

// GitHub issue 19 (2026-12-11): in V2, MHD Maps / MHD Cooling from the iDrive options menu left the page without
// its V2 drawing. V2 already has all nine controls on its one page, so its options menu is empty; Classic keeps both.
func TestMHDLiveV2HasNoOptionMenu(t *testing.T) {
	option := regexp.MustCompile(`(?s)<optionComponents>(.*?)</optionComponents>`)
	v2 := option.FindSubmatch(readFS(t, embeddedPayload, mhdliveV2Dir+"/MHDLive.xml"))
	if v2 != nil && strings.Contains(string(v2[1]), "<button") {
		t.Fatalf("V2 still has options menu entries:%s", v2[1])
	}
	classic := option.FindSubmatch(readFS(t, embeddedPayload, "payload/MHDLive/MHDLive.xml"))
	if classic == nil || !strings.Contains(string(classic[1]), `text="MHD Maps"`) {
		t.Fatal("Classic lost its options menu")
	}
}
