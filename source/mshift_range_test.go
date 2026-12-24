package main

import (
	"os"
	"bytes"
	"io/fs"
	"strings"
	"testing"
)

// The real payload (as look_pictures_test.go): these tests are about the packs the installer carries.
func mshiftFiles(t *testing.T, app string) map[string][]byte {
	t.Helper()
	if _, real := bundled.(realPayload); !real {
		old := bundled
		t.Cleanup(func() { bundled = old })
		bundled = realPayload{old}
	}
	files := map[string][]byte{}
	for _, name := range []string{app + ".xml", map[string]string{"MShift": "MShift_screen.pak", "MApps": "MApps_MShift_screen.pak"}[app]} {
		data, err := fs.ReadFile(bundled, "payload/"+app+"/"+name)
		if err != nil {
			t.Fatal(err)
		}
		files[name] = data
	}
	return files
}

// Each rev range installs the dial drawn for it (the chosen look's, with or without the M), the shift points of that
// range on the settings page, and the file the app reads its range from. 8000 changes nothing. The installer carries
// only the pictures a range changes (the whole pack per range and look made it 48 MB bigger).
func TestMShiftRevRangePicksItsFiles(t *testing.T) {
	for _, top := range []int{0, 8000} {
		files := mshiftFiles(t, "MShift")
		before := string(files["MShift.xml"])
		if err := mshiftRangeFiles("MShift", "", false, top, files, appLanguage{}); err != nil {
			t.Fatal(err)
		}
		if _, has := files["MShift-rev-range"]; has || string(files["MShift.xml"]) != before || len(files) != 2 {
			t.Fatalf("range %d must leave MShift as built", top)
		}
	}
	mshiftFiles(t, "MShift")
	looks := append([]string{""}, appLooks("MShift")[1:]...)
	if len(looks) < 11 {
		t.Fatalf("MShift's looks: %v", looks)
	}
	for _, top := range []int{5000, 6000, 7000} {
		for _, look := range looks {
			for _, noM := range []bool{false, true} {
				files := mshiftFiles(t, "MShift")
				// as install does first: the look's own pack, without M that one
				files["MShift_screen.pak"], _ = fs.ReadFile(bundled, payloadPath("MShift", "MShift_screen.pak", look, noM))
				built := files["MShift_screen.pak"]
				if err := mshiftRangeFiles("MShift", look, noM, top, files, appLanguage{}); err != nil {
					t.Fatalf("%d %q noM=%v: %v", top, look, noM, err)
				}
				dir := "Current"
				if look != "" {
					dir = look
				}
				part, err := fs.ReadFile(bundled, looksDir+"MShift/"+dir+"/MShift_screen_"+thousandsPlain(top)+".pak")
				if err != nil {
					t.Fatal(err)
				}
				if words, _, _, changed, err := packPictures(part); err != nil || words[3] != 0 || len(changed) == 0 {
					t.Fatalf("%d %q: the range's file must hold its changed pictures only (%v)", top, look, err)
				}
				before, _, _, was, _ := packPictures(built)
				after, _, _, now, err := packPictures(files["MShift_screen.pak"])
				if err != nil || len(now) != len(was) || after[3] != before[3] || bytes.Equal(files["MShift_screen.pak"], built) {
					t.Fatalf("%d %q noM=%v: the look's pack must stay whole and get the range's dial (%v)", top, look, noM, err)
				}
				if noM {
					with := map[string][]byte{"MShift.xml": mshiftFiles(t, "MShift")["MShift.xml"]}
					with["MShift_screen.pak"], _ = fs.ReadFile(bundled, payloadPath("MShift", "MShift_screen.pak", look, false))
					if err := mshiftRangeFiles("MShift", look, false, top, with, appLanguage{}); err != nil || bytes.Equal(with["MShift_screen.pak"], files["MShift_screen.pak"]) {
						t.Fatalf("%d %q: without M the range's dial must not bring the M back (%v)", top, look, err)
					}
				}
				if string(files["MShift-rev-range"]) != thousandsPlain(top)+"\n" {
					t.Fatalf("range file: %q", files["MShift-rev-range"])
				}
				page, first := string(files["MShift.xml"]), mshiftFirstShiftPoint(top)
				for i := 0; i < 16; i++ {
					if strings.Count(page, `text="`+thousands(first+100*i)+` RPM"`) != 1 {
						t.Fatalf("%d: shift point %s is not on the settings page once", top, thousands(first+100*i))
					}
				}
				if strings.Contains(page, `text="`+thousands(first+1600)+` RPM"`) || strings.Contains(page, `text="7,000 RPM"`) {
					t.Fatalf("%d: a shift point outside the range is still on the settings page", top)
				}
			}
		}
	}
}

func thousandsPlain(n int) string { return strings.ReplaceAll(thousands(n), ",", "") }

// M Apps carries MShift too: its MShift pack, settings page and range file follow the same choice.
func TestMShiftRevRangeReachesMApps(t *testing.T) {
	files := mshiftFiles(t, "MApps")
	if err := mshiftRangeFiles("MApps", "", false, 5000, files, appLanguage{}); err != nil {
		t.Fatal(err)
	}
	built := mshiftFiles(t, "MApps")["MApps_MShift_screen.pak"]
	if _, _, _, was, _ := packPictures(built); bytes.Equal(files["MApps_MShift_screen.pak"], built) || len(was) == 0 {
		t.Fatal("M Apps did not get MShift's 0-5,000 dial")
	}
	if _, _, _, now, err := packPictures(files["MApps_MShift_screen.pak"]); err != nil || len(now) == 0 {
		t.Fatal("M Apps: the pack with the 0-5,000 dial is damaged", err)
	}
	if string(files["MShift-rev-range"]) != "5000\n" || !strings.Contains(string(files["MApps.xml"]), `text="3,000 RPM"`) {
		t.Fatal("M Apps: range file or shift points missing")
	}
}

// M Apps in another look (issue 99) gets that look's dial for the range, not the standard look's.
func TestMShiftRevRangeFollowsMAppsLook(t *testing.T) {
	mshiftFiles(t, "MApps")
	looks := appLooks("MApps")
	if len(looks) < 13 {
		t.Fatalf("M Apps' looks: %v", looks)
	}
	for _, look := range looks[1:] {
		for _, noM := range []bool{false, true} {
			for _, top := range []int{5000, 6000, 7000} {
				base, err := fs.ReadFile(bundled, payloadPath("MApps", "MApps_MShift_screen.pak", look, noM))
				if err != nil {
					t.Fatal(err)
				}
				got := map[string][]byte{"MApps.xml": mshiftFiles(t, "MApps")["MApps.xml"], "MApps_MShift_screen.pak": base}
				if err := mshiftRangeFiles("MApps", look, noM, top, got, appLanguage{}); err != nil {
					t.Fatalf("%d %q noM=%v: %v", top, look, noM, err)
				}
				part, err := fs.ReadFile(bundled, looksDir+"MApps/"+look+"/MApps_MShift_screen_"+thousandsPlain(top)+".pak")
				if err != nil {
					t.Fatal(err)
				}
				want, err := swapPictures(base, part)
				if plain, missing := fs.ReadFile(bundled, looksDir+"MApps/"+look+"-noM/MApps_MShift_screen_"+thousandsPlain(top)+".pak"); noM && missing == nil && err == nil {
					want, err = swapPictures(want, plain)
				}
				if err != nil || !bytes.Equal(got["MApps_MShift_screen.pak"], want) || bytes.Equal(want, base) {
					t.Fatalf("%d %q noM=%v: M Apps must get this look's dial for the range (%v)", top, look, noM, err)
				}
			}
		}
	}
}

// M Apps in another look also gets that look's page pictures (what iDrive's own page shows while our screen comes
// up), with and without the M, and its images file stays under the size iDrive reads.
func TestMAppsLookBringsItsPagePictures(t *testing.T) {
	mshiftFiles(t, "MApps")
	for _, look := range appLooks("MApps")[1:] {
		for _, noM := range []bool{false, true} {
			card := "web/looks/MApps-" + look + map[bool]string{true: "-noM"}[noM] + ".jpg"
			if _, err := os.Stat(card); err != nil {
				t.Fatalf("the installer has no picture to show for this look: %v", err)
			}
			name := "MApps_ALL_Images.zip"
			built, err := fs.ReadFile(bundled, payloadPath("MApps", name, look, noM))
			if err != nil {
				t.Fatal(err)
			}
			files := map[string][]byte{name: built}
			if err := lookPictures("MApps", look, noM, files); err != nil {
				t.Fatalf("%q noM=%v: %v", look, noM, err)
			}
			if bytes.Equal(files[name], built) || len(files[name]) >= 1000000 {
				t.Fatalf("%q noM=%v: the look's page pictures must be put in (%d bytes)", look, noM, len(files[name]))
			}
		}
	}
}

func TestMShiftRevRangeRefusesOthers(t *testing.T) {
	files := mshiftFiles(t, "MShift")
	if err := mshiftRangeFiles("MShift", "", false, 5500, files, appLanguage{}); err == nil {
		t.Fatal("a range the installer does not have must be refused")
	}
	other := map[string][]byte{"MBoost.xml": []byte("x")}
	if err := mshiftRangeFiles("MBoost", "", false, 5000, other, appLanguage{}); err != nil || len(other) != 1 {
		t.Fatal("other apps must be left alone", err)
	}
}
