package main

import (
	"bytes"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"testing"
)

// Map names for every tune app on one mechanism (2026-12-27; mapNameSpecs): BM3 as before, MHD in its V2 look,
// MG Flasher with "how many map buttons are shown".
func TestMapNamesFile(t *testing.T) {
	for _, c := range []struct {
		app  string
		in   mapNames
		want string
	}{
		{"BM3", mapNames{Names: []string{" Street ", "", "Race Gas"}}, "Street\n\nRace Gas\n\n"},
		{"BM3", mapNames{Names: []string{"a"}, Shown: 2}, "a\n\n\n\n"}, // no count for BM3
		{"MHDLive", mapNames{Names: []string{"Street", "Race"}}, "Street\nRace\n\n\n"},
		{"MGFlasher", mapNames{Names: []string{"Street", "", "Race"}, Shown: 3}, "Street\n\nRace\n\n\nshown=3\n"},
		{"MGFlasher", mapNames{Shown: 2}, "\n\n\n\n\nshown=2\n"},
		{"MGFlasher", mapNames{Names: []string{"", "", "", "", "Kill"}}, "\n\n\n\nKill\n"},
		{"MGFlasher", mapNames{Names: []string{"12345678"}, Shown: 5}, "12345678\n\n\n\n\n"},
	} {
		if got, err := mapNamesFile(c.app, c.in); err != nil || string(got) != c.want {
			t.Errorf("%s %+v: %q %v, want %q", c.app, c.in, got, err, c.want)
		}
	}
	for _, c := range []struct {
		app string
		in  mapNames
	}{{"BM3", mapNames{}}, {"MHDLive", mapNames{Names: []string{"", " "}}}, {"MGFlasher", mapNames{}}, {"MGFlasher", mapNames{Shown: 5}}} {
		if got, err := mapNamesFile(c.app, c.in); err != nil || got != nil {
			t.Errorf("%s %+v, nothing to say: %q %v", c.app, c.in, got, err)
		}
	}
	for _, c := range []struct {
		app  string
		in   mapNames
		says string // the error names the app and the name or number
	}{
		{"BM3", mapNames{Names: []string{"12345678901"}}, `BM3 map name "12345678901"`},
		{"MHDLive", mapNames{Names: []string{"Straße"}}, `MHD map name "Straße"`},
		{"MHDLive", mapNames{Names: []string{"a", "b", "c", "d", "e"}}, "MHD has four"},
		{"MGFlasher", mapNames{Names: []string{"123456789"}}, `MG Flasher map name "123456789": use at most 8 `},
		{"MGFlasher", mapNames{Names: []string{"a\nb"}}, "MG Flasher map name"},
		{"MGFlasher", mapNames{Names: make([]string, 6)}, "MG Flasher has five"},
		{"MGFlasher", mapNames{Shown: 6}, "not 6"},
		{"MGFlasher", mapNames{Shown: -1}, "not -1"},
		{"MCodes", mapNames{Names: []string{"a"}}, "MCodes"},
	} {
		if _, err := mapNamesFile(c.app, c.in); err == nil || !strings.Contains(err.Error(), c.says) {
			t.Errorf("%s %+v: %v, want an error saying %q", c.app, c.in, err, c.says)
		}
	}
}

// MG Flasher's hidden map buttons are taken out of its page, so neither the knob nor touch reaches them.
func TestDropButtons(t *testing.T) {
	page := embedded(t, "payload/MGFlasher/MGFlasher.xml")
	has := func(xml []byte, id int, action string) bool {
		return regexp.MustCompile(`<button id="` + strconv.Itoa(id) + `" action="` + action + `"`).Match(xml)
	}
	for i, action := range []string{"20", "21", "22", "23", "24"} { // guards native/tools/make_mgflasher.py
		if !has(page, 500+i, action) {
			t.Fatalf("MGFlasher.xml: map button %d is not button %d with action %s", i, 500+i, action)
		}
	}
	out, err := dropButtons(page, 503, 505)
	if err != nil {
		t.Fatal(err)
	}
	for id, want := range map[int]bool{500: true, 501: true, 502: true, 503: false, 504: false, 505: true} {
		if got := bytes.Contains(out, []byte(`<button id="`+strconv.Itoa(id)+`"`)); got != want {
			t.Errorf("button %d there: %v, want %v", id, got, want)
		}
	}
	if a, b := bytes.Count(out, []byte("<button")), bytes.Count(out, []byte("</button>")); a != b || a != bytes.Count(page, []byte("<button"))-2 {
		t.Fatalf("%d <button, %d </button> left", a, b)
	}
	if bytes.Count(out, []byte("<hmiState ")) != bytes.Count(out, []byte("</hmiState>")) || bytes.Count(out, []byte("\n"))-bytes.Count(out, []byte("\r\n")) != 0 {
		t.Fatal("the page no longer closes its states, or its line ends changed")
	}
	big := panel{1440, 540}
	scaledFirst, _ := dropButtons(scaleLayout(page, "MGFlasher", big), 503, 505)
	if !bytes.Equal(scaledFirst, scaleLayout(out, "MGFlasher", big)) {
		t.Fatal("dropping after scaling is not scaling after dropping")
	}
	if same, err := dropButtons(page, 505, 505); err != nil || !bytes.Equal(same, page) {
		t.Fatalf("nothing to drop changed the page: %v", err)
	}
	if _, err := dropButtons(out, 503, 505); err == nil {
		t.Fatal("a page without the buttons was accepted")
	}
}

func TestMapNamesReachTheCar(t *testing.T) {
	install := func(app, other, look string, noM bool, names map[string]mapNames) (string, error) {
		dir := t.TempDir()
		_, err := installWithNames(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, app, other), "",
			map[string]string{"MHDLive": look}, noM, 0, appLanguage{}, names)
		return dir, err
	}
	in := map[string]mapNames{"MGFlasher": {Names: []string{"Street", "", "Race"}, Shown: 3}}
	dir, err := install("MGFlasher", "MBoost", "", false, in)
	if err != nil {
		t.Fatal(err)
	}
	if got := installedFile(t, dir, "MGFlasher", "MGFlasher-map-names"); string(got) != "Street\n\nRace\n\n\nshown=3\n" {
		t.Fatalf("%q", got)
	}
	want, _ := dropButtons(scaleLayout(embedded(t, "payload/MGFlasher/MGFlasher.xml"), "MGFlasher", panel{1280, 480}), 503, 505)
	if page := installedFile(t, dir, "MGFlasher", "MGFlasher.xml"); !bytes.Equal(page, want) || bytes.Contains(page, []byte(`<button id="503"`)) {
		t.Fatal("the car's MGFlasher.xml still has the hidden buttons")
	}
	if _, err := os.Stat(filepath.Join(dir, "Plugins", "MBoost", "MGFlasher-map-names")); !os.IsNotExist(err) {
		t.Fatalf("names put in another app: %v", err)
	}
	// nothing typed: no file, all five buttons
	if dir, err = install("MGFlasher", "MBoost", "", false, nil); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(dir, "Plugins", "MGFlasher", "MGFlasher-map-names")); !os.IsNotExist(err) {
		t.Fatalf("names file without names: %v", err)
	}
	if !bytes.Contains(installedFile(t, dir, "MGFlasher", "MGFlasher.xml"), []byte(`<button id="504"`)) {
		t.Fatal("a button went without being asked")
	}
	// without M branding the page is trimmed all the same
	in["MGFlasher"] = mapNames{Shown: 2}
	if dir, err = install("MGFlasher", "MBoost", "", true, in); err != nil {
		t.Fatal(err)
	}
	page := installedFile(t, dir, "MGFlasher", "MGFlasher.xml")
	plain, _ := dropButtons(noMBrandingXML(scaleLayout(embedded(t, "payload/MGFlasher/MGFlasher.xml"), "MGFlasher", panel{1280, 480})), 502, 505)
	if !bytes.Equal(page, plain) || bytes.Contains(page, []byte(`<button id="502"`)) || !bytes.Contains(page, []byte(`<button id="501"`)) {
		t.Fatal("no-M MGFlasher.xml is not the no-M page without buttons 502-504")
	}
	// a bad name or number stops the install before anything is on the car
	for _, bad := range []map[string]mapNames{{"MGFlasher": {Names: []string{"Straße"}}}, {"MGFlasher": {Shown: 9}}, {"BM3": {Names: []string{"12345678901"}}}} {
		dir, err := install("MGFlasher", "MBoost", "", false, bad)
		if err == nil {
			t.Fatalf("%v was installed", bad)
		}
		if left, _ := os.ReadDir(filepath.Join(dir, "Plugins")); len(left) != 0 {
			t.Fatalf("%v: refused, but %d apps are on the car", bad, len(left))
		}
	}
}

// MHD's names are for its V2 look only (2026-12-27): Classic gets no file, whatever was typed.
func TestMHDLiveMapNamesOnlyInV2(t *testing.T) {
	names := map[string]mapNames{"MHDLive": {Names: []string{"Street", "Race"}}}
	for _, look := range []string{"V2", "", "Classic"} {
		dir := t.TempDir()
		if _, err := installWithNames(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MHDLive", "MBoost"), "",
			map[string]string{"MHDLive": look}, false, 0, appLanguage{}, names); err != nil {
			t.Fatal(look, err)
		}
		got, err := os.ReadFile(filepath.Join(dir, "Plugins", "MHDLive", "MHDLive-map-names"))
		if look == "V2" && (err != nil || string(got) != "Street\nRace\n\n\n") {
			t.Fatalf("V2: %q %v", got, err)
		}
		if look != "V2" && !os.IsNotExist(err) {
			t.Fatalf("look %q got a names file: %q %v", look, got, err)
		}
		for _, stray := range []string{"MBoost/MHDLive-map-names", "MHDLive/BM3-map-names"} {
			if _, err := os.Stat(filepath.Join(dir, "Plugins", stray)); !os.IsNotExist(err) {
				t.Fatalf("look %q: %s: %v", look, stray, err)
			}
		}
	}
	dir := t.TempDir()
	if _, err := installWithNames(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MHDLive"), "",
		map[string]string{"MHDLive": "V2"}, false, 0, appLanguage{}, map[string]mapNames{"MHDLive": {Names: []string{"Straße"}}}); err == nil {
		t.Fatal("a name the car can't show was installed")
	}
	if left, _ := os.ReadDir(filepath.Join(dir, "Plugins")); len(left) != 0 {
		t.Fatal("refused, but something is on the car")
	}
}

func TestMapNamesReachTheInstall(t *testing.T) {
	in := map[string]mapNames{"MGFlasher": {Names: []string{"a"}, Shown: 3}}
	out, code := buildVehicleInput(actionInput{Head: "169.254.1.1", Gateway: "169.254.1.2", MapNames: in})
	if code != "" || out.MapNames["MGFlasher"].Shown != 3 || out.MapNames["MGFlasher"].Names[0] != "a" {
		t.Fatalf("names not passed on: %+v %q", out.MapNames, code)
	}
}
