package main

import (
	"archive/zip"
	"bytes"
	"io/fs"
	"slices"
	"strings"
	"testing"
)

// realPayload has the pictures, screens, names and looks the installer really carries (the other tests' payload has
// stand-ins for the pictures and no looks); the programs and scripts stay the tests' stand-ins.
type realPayload struct{ fs.FS }

func (p realPayload) Open(name string) (fs.File, error) {
	if strings.HasPrefix(name, "payload/looks") || strings.HasSuffix(name, ".xml") || strings.HasSuffix(name, ".zip") ||
		strings.HasSuffix(name, ".pak") {
		return embeddedPayload.Open(name)
	}
	return p.FS.Open(name)
}

func unzipped(t *testing.T, data []byte) (all []byte) {
	t.Helper()
	r, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		t.Fatal(err)
	}
	for _, f := range r.File {
		text, err := fs.ReadFile(r, f.Name)
		if err != nil {
			t.Fatal(err)
		}
		all = append(append(all, text...), '\n')
	}
	return all
}

// 2026-12-21: M branding switched off and then on again must bring every M back. Every app is installed on the
// same car without M branding and then with it, in the current look and in Clean; after the second install each file on
// the car is the original one.
func TestMBrandingOffThenOnPutsEveryOriginalFileBack(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	bundled = realPayload{old}
	// A car runs one tune (oneTuneApps), so the three tune apps are never in one install: MHDLive goes with the rest,
	// BM3 and MGFlasher each get a car of their own. Every app is still in exactly one selection.
	var five, rest []string
	sets := [][]string{nil, nil}
	for _, app := range apps {
		if app.name == "MApps" {
			five = append(five, app.name)
		} else if slices.Contains(tuneApps, app.name) {
			sets = append(sets, []string{app.name})
		} else {
			rest = append(rest, app.name)
		}
	}
	sets[0], sets[1] = rest, five
	screen := panel{1280, 480}
	covered := 0
	for _, names := range sets {
		covered += len(names)
		selected, err := selectedApps(names)
		if err != nil {
			t.Fatal(err)
		}
		for _, look := range []string{"", "Clean"} {
			looks := map[string]string{}
			for _, app := range selected {
				for _, l := range appLooks(app.name) {
					if l == look {
						looks[app.name] = look
					}
				}
			}
			dir := t.TempDir()
			for _, noM := range []bool{true, false} {
				if _, err := installWithLooks(shellFixture{dir: dir}, "169.254.21.3", screen, false, selected, "", looks, noM, 0); err != nil {
					t.Fatalf("look %q noM %v: %v", look, noM, err)
				}
				for _, app := range selected {
					for _, name := range []string{app.name + ".xml", app.name + "_ALL_Images.zip", app.name + "_ALL_Texts.zip"} {
						want := embedded(t, payloadPath(app.name, name, looks[app.name], false))
						if strings.HasSuffix(name, ".xml") {
							want = scaleLayout(want, app.name, screen)
						} else if stills, err := fs.ReadFile(bundled, looksDir+app.name+"/"+look+"/"+app.name+"_stills.zip"); err == nil && looks[app.name] != "" && strings.HasSuffix(name, "_ALL_Images.zip") {
							if want, err = swapStills(want, stills); err != nil { // the look's own page pictures
								t.Fatal(err)
							}
						}
						same := bytes.Equal(installedFile(t, dir, app.name, name), want)
						if noM && same && strings.HasSuffix(name, "_ALL_Images.zip") && app.name != "Airplay" && app.name != "MHDLive" {
							t.Errorf("look %q: %s still has its M pictures with M branding off", look, app.name)
						}
						if noM && strings.HasSuffix(name, "_ALL_Texts.zip") {
							// MTools' My Vehicle name is in here, not in its xml (seen on a car, 2026-12-21).
							if left := mBrandedName.Find(unzipped(t, installedFile(t, dir, app.name, name))); left != nil {
								t.Errorf("look %q: %s still says %s with M branding off", look, name, left)
							}
						}
						if !noM && !same {
							t.Errorf("look %q: %s/%s is not the original after M branding came back on", look, app.name, name)
						}
					}
					for _, name := range app.extras {
						if strings.HasSuffix(name, "_screen.pak") && !noM &&
							!bytes.Equal(installedFile(t, dir, app.name, name), embedded(t, payloadPath(app.name, name, looks[app.name], false))) {
							t.Errorf("look %q: %s/%s is not the original after M branding came back on", look, app.name, name)
						}
					}
				}
			}
		}
	}
	if covered != len(apps) {
		t.Errorf("%d of the %d apps were installed", covered, len(apps))
	}
}

// M branding off with another MStrobe car picture than the default: the car's own files must be the ones without the M
// too (they are swapped in last), and the originals when it is back on.
func TestMBrandingOffKeepsTheChosenStrobeCarWithoutTheM(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	bundled = realPayload{old}
	for app, names := range map[string][]string{
		"MStrobe": {"MStrobe_ALL_Images.zip", "MStrobe_screen.pak"},
		"MApps":   {"MApps_MStrobe_screen.pak"},
	} {
		selected, err := selectedApps([]string{app})
		if err != nil {
			t.Fatal(err)
		}
		for _, car := range mstrobeCars[1:] {
			dir := t.TempDir()
			for _, noM := range []bool{true, false} {
				if _, err := installWithLooks(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, car, nil, noM, 0); err != nil {
					t.Fatal(app, car, noM, err)
				}
				for _, name := range names {
					want := embedded(t, mstrobeCarsDir+"/"+car+"/"+name)
					got := installedFile(t, dir, app, name)
					if noM {
						if bytes.Equal(got, want) {
							t.Errorf("%s with the %s still has its M in %s", app, car, name)
						}
						want = embedded(t, looksDir+"mstrobe-cars/"+car+"/"+name)
					}
					if !bytes.Equal(got, want) {
						t.Errorf("%s with the %s, M off %v: wrong %s", app, car, noM, name)
					}
				}
			}
		}
	}
}
