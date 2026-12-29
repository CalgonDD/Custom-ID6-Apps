package main

import (
	"testing"
	"testing/fstest"
)

func withLooks(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	bundled = fstest.MapFS{
		"payload/MTemps/MTemps_screen.pak":                       {Data: []byte("current")},
		"payload/MTemps/MTemps_ALL_Images.zip":                   {Data: []byte("current zip")},
		"payload/looks/MTemps/Clean/MTemps_screen.pak":           {Data: []byte("clean")},
		"payload/looks/MTemps/Clean-noM/MTemps_screen.pak":       {Data: []byte("clean no M")},
		"payload/looks/MTemps/Current-noM/MTemps_screen.pak":     {Data: []byte("current no M")},
		"payload/looks/MTemps/Current-noM/MTemps_ALL_Images.zip": {Data: []byte("zip no M")},
		"payload/MCodes/MCodes_screen.pak":                       {Data: []byte("codes")},
	}
}

func TestEachAppOffersItsLooks(t *testing.T) {
	withLooks(t)
	if got := appLooks("MTemps"); len(got) != 2 || got[0] != "Current" || got[1] != "Clean" {
		t.Fatalf("MTemps looks %v, want [Current Clean]", got)
	}
	if got := appLooks("MCodes"); got != nil {
		t.Fatalf("MCodes has no other look, got %v", got)
	}
	if got := appLooks("MHDLive"); len(got) != 2 || got[1] != "V2" {
		t.Fatalf("MHDLive keeps its own looks, got %v", got)
	}
}

func TestLookAndMBrandingPickTheFiles(t *testing.T) {
	withLooks(t)
	for _, c := range []struct {
		look, name string
		noM        bool
		want       string
	}{
		{"", "MTemps_screen.pak", false, "payload/MTemps/MTemps_screen.pak"},
		{"Current", "MTemps_screen.pak", true, "payload/looks/MTemps/Current-noM/MTemps_screen.pak"},
		{"Clean", "MTemps_screen.pak", false, "payload/looks/MTemps/Clean/MTemps_screen.pak"},
		{"Clean", "MTemps_screen.pak", true, "payload/looks/MTemps/Clean-noM/MTemps_screen.pak"},
		{"Clean", "MTemps_ALL_Images.zip", false, "payload/MTemps/MTemps_ALL_Images.zip"},
		{"Clean", "MTemps_ALL_Images.zip", true, "payload/looks/MTemps/Current-noM/MTemps_ALL_Images.zip"},
		{"", "MTemps.xml", true, "payload/MTemps/MTemps.xml"},
	} {
		if got := payloadPath("MTemps", c.name, c.look, c.noM); got != c.want {
			t.Errorf("look %q noM %v %s: %s, want %s", c.look, c.noM, c.name, got, c.want)
		}
	}
}

func TestNoMBrandingRenamesOurAppsOnly(t *testing.T) {
	in := `<pluginApp text="MBoost"><hmiState text="MBoost settings"/><button text="M Drive"/><b text="MHDLive"/>` +
		`<l text="MToolsX"/><model id="MShift"/><a text="M Apps"/></pluginApp>`
	want := `<pluginApp text="Boost"><hmiState text="Boost settings"/><button text="M Drive"/><b text="MHDLive"/>` +
		`<l text="MToolsX"/><model id="MShift"/><a text="Apps"/></pluginApp>`
	if got := string(noMBrandingXML([]byte(in))); got != want {
		t.Fatalf("got  %s\nwant %s", got, want)
	}
}

func TestUnknownLookIsRefusedBeforeAnything(t *testing.T) {
	withLooks(t)
	_, err := installWithLooks(nil, "", panel{1280, 480}, false, nil, "", map[string]string{"MTemps": "../MTemps"}, false, 0)
	if err == nil {
		t.Fatal("a look the installer does not have must be refused")
	}
}
