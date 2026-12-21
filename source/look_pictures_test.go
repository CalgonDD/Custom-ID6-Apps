package main

import (
	"archive/zip"
	"bytes"
	"slices"
	"testing"
)

// pictureRecords is every picture of a screen pack, by number.
func pictureRecords(t *testing.T, pack []byte) map[uint32][]uint32 {
	t.Helper()
	words, _, _, index, err := packPictures(pack)
	if err != nil {
		t.Fatal(err)
	}
	out := map[uint32][]uint32{}
	for _, e := range index {
		out[e[0]] = words[e[5] : e[5]+e[6]]
	}
	return out
}

func zipFiles(t *testing.T, data []byte) map[string]uint32 {
	t.Helper()
	r, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		t.Fatal(err)
	}
	out := map[string]uint32{}
	for _, f := range r.File {
		if f.Flags&8 != 0 {
			t.Errorf("%s has a data descriptor", f.Name)
		}
		out[f.Name] = f.CRC32
	}
	return out
}

// Owner 2026-12-21 ("Do the menu apps", "a version with no M branding for the toggle"): an installed look has the
// look's own screen and page pictures, the title without the M when M branding is off, and MStrobe the chosen car.
func TestMenuAppLooksInstallWithTheirTitleCarAndPages(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	bundled = realPayload{old}
	names := []string{"MCodes", "MTools", "MService", "MHybrid", "MStrobe", "SaveDiag", "MTemps"}
	selected, err := selectedApps(names)
	if err != nil {
		t.Fatal(err)
	}
	for _, c := range []struct {
		look, car string
		noM       bool
	}{{"Neon", "", false}, {"Daylight", "M5_Competition", true}, {"Retro", "M140i", false}, {"Track", "M240i", true}} {
		looks := map[string]string{}
		for _, name := range names {
			looks[name] = c.look
		}
		dir := t.TempDir()
		if _, err := installWithLooks(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, c.car, looks, c.noM); err != nil {
			t.Fatalf("%+v: %v", c, err)
		}
		for _, name := range names {
			folder := looksDir + name + "/" + c.look
			if c.noM {
				folder += "-noM"
			}
			stills := zipFiles(t, embedded(t, folder+"/"+name+"_stills.zip"))
			installed := zipFiles(t, installedFile(t, dir, name, name+"_ALL_Images.zip"))
			for still, crc := range stills {
				if installed[still] != crc {
					t.Errorf("%+v: %s's page picture %s is not the look's", c, name, still)
				}
			}
			if normal := zipFiles(t, embedded(t, "payload/"+name+"/"+name+"_ALL_Images.zip")); len(installed) != len(normal) {
				t.Errorf("%+v: %s has %d page pictures, want %d", c, name, len(installed), len(normal))
			}
			if name == "MTemps" {
				continue // a gauge app: its -noM screen is a whole file of its own (looks_test.go)
			}
			want := pictureRecords(t, embedded(t, looksDir+name+"/"+c.look+"/"+name+"_screen.pak"))
			patches := []string{}
			if c.noM {
				patches = append(patches, folder+"/"+name+"_patch.pak")
			}
			if name == "MStrobe" && c.car != "" && c.car != mstrobeCars[0] {
				patches = append(patches, looksDir+"mstrobe-cars/"+c.car+"/"+c.look+"_patch.pak")
			}
			for _, p := range patches {
				for id, record := range pictureRecords(t, embedded(t, p)) {
					if slices.Equal(want[id], record) && id < 57601 {
						t.Errorf("%s changes nothing in picture %d", p, id)
					}
					want[id] = record
				}
			}
			got := pictureRecords(t, installedFile(t, dir, name, name+"_screen.pak"))
			if len(got) != len(want) {
				t.Errorf("%+v: %s has %d pictures, want %d", c, name, len(got), len(want))
			}
			for id, record := range want {
				if !slices.Equal(got[id], record) {
					t.Errorf("%+v: %s picture %d is not the chosen one", c, name, id)
				}
			}
		}
	}
}

func TestDamagedLookPicturesAreRefused(t *testing.T) {
	if _, err := swapPictures([]byte("MSP1"), []byte("x")); err == nil {
		t.Error("a damaged screen file was accepted")
	}
	if _, err := swapStills([]byte("x"), []byte("x")); err == nil {
		t.Error("a damaged images file was accepted")
	}
}
