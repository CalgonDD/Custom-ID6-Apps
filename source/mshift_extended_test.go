package main

import (
	"archive/zip"
	"bytes"
	"encoding/xml"
	"fmt"
	"io"
	"os"
	"path"
	"slices"
	"strings"
	"testing"
	"testing/fstest"
)

func TestMShiftExtendedMenu(t *testing.T) {
	for _, app := range []string{"MShift", "MApps"} {
		offset := 0
		if app == "MApps" {
			offset = 6000
		}
		raw, err := os.ReadFile("native/plugin/" + app + ".xml")
		if err != nil {
			t.Fatal(err)
		}
		language := map[string]string{"7,000 RPM": "7.000 U/min", "Display redline": "Drehzahlgrenze"}
		page, err := extendShiftXML(translateXML(raw, language), app, language)
		if err != nil {
			t.Fatal(err)
		}
		dec := xml.NewDecoder(bytes.NewReader(page))
		ids, selected := map[string]int{}, map[string]string{}
		wanted := map[string]string{}
		for i := range 10 {
			wanted[fmt.Sprint(offset+120+i)] = fmt.Sprintf("%d.%03d U/min", (7100+100*i)/1000, (7100+100*i)%1000)
		}
		for i := range 11 {
			wanted[fmt.Sprint(offset+130+i)] = fmt.Sprintf("%d.%03d U/min", (7000+100*i)/1000, (7000+100*i)%1000)
		}
		wanted[fmt.Sprint(offset+47)] = "Drehzahlgrenze"
		for {
			item, e := dec.Token()
			if e == io.EOF {
				break
			}
			if e != nil {
				t.Fatal(e)
			}
			if tag, ok := item.(xml.StartElement); ok {
				attrs := map[string]string{}
				for _, a := range tag.Attr {
					attrs[a.Name.Local] = a.Value
				}
				if tag.Name.Local == "raAction" || tag.Name.Local == "hmiAction" {
					ids[attrs["id"]]++
				}
				if tag.Name.Local == "button" {
					selected[attrs["action"]] = attrs["text"]
				}
			}
		}
		for action, text := range wanted {
			if selected[action] != text || ids[action] != 1 {
				t.Errorf("%s, action %s: %q (%d), want %q", app, action, selected[action], ids[action], text)
			}
		}
	}
}

func TestMShiftExtendedLooks(t *testing.T) {
	// Release inputs are generated or obtained separately from the Git checkout.
	name := os.Getenv("MSHIFT_TEST_RELEASE")
	if name == "" {
		t.Skip("set MSHIFT_TEST_RELEASE to the official app archive")
	}
	archive, err := zip.OpenReader(name)
	if err != nil {
		t.Fatal(err)
	}
	defer archive.Close()
	old := bundled
	defer func() { bundled = old }()
	bundled = archive
	extra := fstest.MapFS{}
	for _, name := range []string{"MShift", "MApps"} {
		for _, look := range appLooks(name) {
			for _, brand := range []string{"", "-noM"} {
				file := path.Join(looksDir, name, look+brand, "MShift_extended.pak")
				raw, err := os.ReadFile("native/plugin/" + strings.TrimPrefix(file, "payload/"))
				if err != nil {
					t.Fatal(err)
				}
				extra[file] = &fstest.MapFile{Data: raw}
			}
		}
	}
	for _, name := range []string{"MShift", "MApps"} {
		app := pluginsNamed(t, name)[0]
		pack := "MShift_screen.pak"
		if name == "MApps" {
			pack = "MApps_MShift_screen.pak"
		}
		bundled = archive
		looks := appLooks(name)
		if len(looks) != 35 {
			t.Fatalf("%s: got %d looks", name, len(looks))
		}
		for _, look := range looks {
			for _, noM := range []bool{false, true} {
				bundled = archive
				stock, e := appFiles(app, "", testScreen, "", look, noM, 8000, appLanguage{})
				if e != nil {
					t.Fatal(e)
				}
				bundled = overlayFS{extra, archive}
				got, e := appFiles(app, "", testScreen, "", look, noM, 8000, appLanguage{})
				if e != nil {
					t.Fatalf("%s %s noM=%v: %v", name, look, noM, e)
				}
				if string(got["MShift-extended"]) != "1\n" || !bytes.Contains(got[name+".xml"], []byte("7,600 RPM")) {
					t.Fatalf("%s %s: missing settings", name, look)
				}
				before, _, _, stockIndex, e := packPictures(stock[pack])
				if e != nil {
					t.Fatal(e)
				}
				after, _, _, index, e := packPictures(got[pack])
				if e != nil {
					t.Fatal(e)
				}
				records := map[uint32][]uint32{}
				for _, v := range index {
					records[v[0]] = after[v[5] : v[5]+v[6]]
				}
				for _, v := range stockIndex {
					if !slices.Equal(before[v[5]:v[5]+v[6]], records[v[0]]) {
						t.Fatal("stock picture changed")
					}
				}
				for id := uint32(56030); id <= 56040; id++ {
					if len(records[id]) < 5 {
						t.Fatal("missing redline picture", id)
					}
				}
			}
		}
		bundled = overlayFS{extra, archive}
		for _, top := range []int{5000, 6000, 7000} {
			got, e := appFiles(app, "", testScreen, "", "Current", false, top, appLanguage{})
			if e != nil || got["MShift-extended"] != nil || bytes.Contains(got[name+".xml"], []byte("Display redline")) {
				t.Fatalf("%s lower dial %d: %v", name, top, e)
			}
		}
	}
	bundled = overlayFS{extra, archive}
	for _, app := range []string{"MShift", "MApps"} {
		car := newLookCar(t)
		choice := lookChoices{revTop: 8000, noM: app == "MApps"}
		stored, err := installAndStore(t, car, choice, true, "MTools", app)
		if err != nil || !slices.Contains(stored, app) {
			t.Fatalf("%s looks: %v %v", app, stored, err)
		}
		if got := car.lines("--verify"); !strings.HasPrefix(got, "0 ok ") {
			t.Fatalf("%s looks verification: %s", app, got)
		}
		for _, look := range []string{"Track", "Neon", "Current"} {
			if got := car.lines("--set", app, look); got != "0 " {
				t.Fatalf("%s switch to %s: %s", app, look, got)
			}
			if string(carFile(t, car, "car", "Plugins", app, "MShift-extended")) != "1\n" ||
				!bytes.Contains(carFile(t, car, "car", "Plugins", app, app+".xml"), []byte("7,600 RPM")) {
				t.Fatalf("%s lost its extended settings after switching to %s", app, look)
			}
		}
	}
}
