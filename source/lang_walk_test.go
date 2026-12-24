package main

// Owner 2026-12-22: "We need to make sure it actually puts everything correctly for the settings selected in the
// launcher." Every app in every look, with and without M branding, and MShift / M Apps in every rev range, is installed
// with a language download that has something for every screen file the installer carries; every screen file sent
// must come out with the language's letters and its word pictures (the rev range's dial included).

import (
	"bytes"
	"encoding/json"
	"io/fs"
	"maps"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"testing"
)

const langMark, langLetter = 0x4B52414D, 0xE000 // a stand-in picture's first word ("MARK"), a letter no font has

// markPatch is a pictures-only pack with one picture in place of picture e (number, x, y, width, height): its record
// starts with langMark and n, so the installed file shows which download part put it there.
func markPatch(e []uint32, n int) []byte {
	rec := []uint32{langMark, uint32(n), 0, 0, 0}
	w := append([]uint32{packMagic, 2, 0xFF000000, 0, 0, 1}, rec...)
	tail := uint32(len(w))
	return u32bytes(append(w, e[0], e[1], e[2], e[3], e[4], 6, uint32(len(rec)), tail, tail, 1, packIndexMagic))
}

// everyScreenLanguage: a download made for this installer's app files with letters for every screen file and a word
// picture for every pack, as make_lang_pack.py lists them (every pack has a base). parts[n] is the path of part n.
func everyScreenLanguage(t *testing.T) (appLanguage, []string) {
	t.Helper()
	lang := germanForInstall(t)
	lang.letters, lang.pictures, lang.bases = map[string][]byte{}, map[string][]byte{}, map[string]string{}
	var parts []string
	err := fs.WalkDir(embeddedPayload, "payload", func(path string, d fs.DirEntry, err error) error {
		if err != nil || !strings.HasSuffix(path, ".pak") {
			return err
		}
		data, err := fs.ReadFile(embeddedPayload, path)
		if err != nil {
			return err
		}
		words, tail, end, index, err := packPictures(data)
		if err != nil || len(index) == 0 {
			return nil // not a screen pack (none in the payload today)
		}
		lang.bases[path] = sum(data)
		lang.pictures[path] = markPatch(index[len(index)-1], len(parts))
		parts = append(parts, path)
		// letters as make_lang_letters.py makes them: for each screen file with fonts, and MHDLive's (its own letter
		// pictures: the installer adds a font 1); a pictures-only file (version 1) draws no text and gets none
		font, letters := uint32(1), strings.Contains(strings.ToLower(path), "mhdlive")
		if fonts, _, _, err := packFonts(words[tail:end]); err == nil && len(fonts) > 0 {
			font, letters = fonts[0].id, true
		}
		if letters && strings.HasSuffix(path, "_screen.pak") {
			lang.letters[path] = u32bytes([]uint32{lettersMagic, 1, 1, font, 1, langLetter, 6, 0, 0, 1, 1, 1, 0, 1, 0xFF000000})
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	return lang, parts
}

// marks: which download parts' pictures are in an installed screen file.
func marks(t *testing.T, pack []byte) (n []int) {
	t.Helper()
	words, _, _, index, err := packPictures(pack)
	if err != nil {
		t.Fatal(err)
	}
	for _, e := range index {
		if rec := words[e[5] : e[5]+e[6]]; rec[0] == langMark {
			n = append(n, int(rec[1]))
		}
	}
	return n
}

func TestEveryLauncherSettingGetsTheLanguageOnEveryScreen(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	bundled = realPayload{old}
	lang, parts := everyScreenLanguage(t)
	screens := 0
	check := func(app plugin, car, look string, noM bool, top int) {
		where := app.name + " look " + look + " car " + car + " noM " + strconv.FormatBool(noM) + " range " + strconv.Itoa(top)
		files, err := appFiles(app, "169.254.21.3", panel{1280, 480}, car, look, noM, top, lang) // what installWithLanguage sends
		if err != nil {
			t.Errorf("%s: %v", where, err)
			return
		}
		for name, pak := range files {
			if !strings.HasSuffix(name, "_screen.pak") {
				continue
			}
			screens++
			from := payloadPath(app.name, name, look, noM)
			if _, letters := lang.letters[from]; !letters {
				if base := embedded(t, from); base[4] != 1 { // the only screen files without letters: pictures only
					t.Errorf("%s: no letters for %s, a screen file with text", where, from)
				}
			} else if !slices.ContainsFunc(slices.Collect(maps.Values(fontCodes(t, pak))), func(c []uint32) bool { return slices.Contains(c, langLetter) }) {
				t.Errorf("%s: the language's letters are missing in %s", where, name)
			}
			got := marks(t, pak)
			if len(got) == 0 {
				t.Errorf("%s: no word picture of the language in %s", where, name)
			}
			dial := map[string]string{"MShift": "MShift_screen.pak", "MApps": "MApps_MShift_screen.pak"}[app.name]
			if top == 0 || name != dial {
				continue
			}
			dir := looksDir + app.name + "/Current"
			if customLook(look) {
				dir = looksDir + app.name + "/" + look
			}
			if noM {
				if _, err := fs.Stat(bundled, dir+"-noM/"+strings.TrimSuffix(dial, ".pak")+"_"+strconv.Itoa(top)+".pak"); err == nil {
					dir += "-noM"
				}
			}
			rangePack := dir + "/" + strings.TrimSuffix(dial, ".pak") + "_" + strconv.Itoa(top) + ".pak"
			if !slices.ContainsFunc(got, func(n int) bool { return parts[n] == rangePack }) {
				t.Errorf("%s: the dial went in without the language's pictures for it (%s)", where, rangePack)
			}
		}
	}
	for _, app := range apps {
		looks := appLooks(app.name)
		if len(looks) == 0 {
			looks = []string{""}
		}
		cars, tops := []string{""}, []int{0}
		if app.name == "MStrobe" || app.name == "MApps" {
			cars = append(cars, mstrobeCars[1:]...)
		}
		if app.name == "MShift" || app.name == "MApps" {
			tops = mshiftRevRanges
		}
		for _, look := range looks {
			for _, noM := range []bool{false, true} {
				for _, top := range tops {
					if top == 8000 {
						top = 0 // as built
					}
					check(app, "", look, noM, top)
				}
				for _, car := range cars[1:] {
					check(app, car, look, noM, 0)
				}
			}
		}
	}
	t.Logf("%d screen files checked", screens)
	if screens < 1000 {
		t.Fatalf("only %d screen files: the real looks are missing", screens)
	}

	// One whole install: what appFiles made is what is on the car.
	dir := t.TempDir()
	looks := map[string]string{"MShift": "Brass", "MBoost": "Brass"}
	selected := appsNamed(t, "MShift", "MBoost")
	if _, err := installWithLanguage(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, selected, "", looks, true, 6000, lang); err != nil {
		t.Fatal(err)
	}
	for _, app := range selected {
		files, err := appFiles(app, "169.254.21.3", panel{1280, 480}, "", "Brass", true, 6000, lang)
		if err != nil {
			t.Fatal(err)
		}
		for _, name := range []string{app.name + ".xml", app.name + "_screen.pak"} {
			if !bytes.Equal(installedFile(t, dir, app.name, name), files[name]) {
				t.Errorf("%s on the car is not the prepared one", name)
			}
		}
	}
	// A download without the chosen dial is refused with the language's reason, not a damaged installer.
	delete(lang.bases, looksDir+"MShift/Brass/MShift_screen_6000.pak")
	_, err := appFiles(selected[slices.IndexFunc(selected, func(p plugin) bool { return p.name == "MShift" })], "", panel{1280, 480}, "", "Brass", false, 6000, lang)
	if err == nil {
		t.Fatal("a download without the 0-6,000 dial was accepted")
	}
	if code, _ := problemOf(err); code != "langbad" {
		t.Fatalf("a download without the 0-6,000 dial: %q %v", code, err)
	}
}

// A download that has nothing listed for a screen file the installer sends was made for other app files (or is
// missing a step): refused, never installed half in English.
func TestInstallRefusesALanguageWithoutAScreenFile(t *testing.T) {
	langPayload(t)
	for _, look := range []string{"", "Clean"} {
		lang := germanForInstall(t)
		delete(lang.bases, screenFrom)
		delete(lang.letters, screenFrom)
		delete(lang.pictures, screenFrom)
		dir := t.TempDir()
		_, err := installWithLanguage(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost"), "",
			map[string]string{"MBoost": look}, false, 0, lang)
		if err == nil {
			t.Fatalf("look %q: installed with a screen file the download has nothing for", look)
		}
		if code, vars := problemOf(err); code != "langbad" || vars["app"] != "MBoost" {
			t.Fatalf("look %q: %q %v %v", look, code, vars, err)
		}
		requireDir(t, filepath.Join(dir, "Plugins", "MBoost"), false)
	}
	// Listed with nothing to change (no words, no new letters): installed as it is.
	lang := germanForInstall(t)
	delete(lang.letters, screenFrom)
	delete(lang.pictures, screenFrom)
	if _, err := installWithLanguage(shellFixture{dir: t.TempDir()}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost"), "",
		nil, false, 0, lang); err != nil {
		t.Fatal(err)
	}
}

// M branding off works on the translated menus (translateXML runs first): every translation keeps our apps' names as
// they are in English, so noMBrandingXML finds each and leaves no M. And no translation touches MShift's shift points
// ("5,500 RPM"...), which the rev range rewrites after the translation.
func TestMBrandingOffAndTheRevRangeWorkInEveryLanguage(t *testing.T) {
	files, _ := filepath.Glob(filepath.Join("native", "i18n", "*.json"))
	shiftPoint := regexp.MustCompile(`^\d,\d00 RPM$`)
	n := 0
	for _, path := range files {
		if base := filepath.Base(path); base == "strings.json" || base == "picture_words.json" {
			continue
		}
		data, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		var table map[string]string
		if err := json.Unmarshal(data, &table); err != nil {
			t.Fatal(path, err)
		}
		n++
		for english, tr := range table {
			if shiftPoint.MatchString(english) {
				t.Errorf("%s translates the shift point %q", path, english)
			}
			want := mBrandedName.FindAllString(english, -1)
			if len(want) == 0 {
				continue
			}
			if got := mBrandedName.FindAllString(tr, -1); !slices.Equal(slices.Sorted(slices.Values(got)), slices.Sorted(slices.Values(want))) {
				t.Errorf("%s: %q -> %q names %v, English %v", path, english, tr, got, want)
			}
			if left := mBrandedName.Find(noMBrandingXML([]byte(`text="` + tr + `"`))); left != nil {
				t.Errorf("%s: %q keeps %s with M branding off", path, tr, left)
			}
		}
	}
	if n != len(appLanguageNames)-1 {
		t.Fatalf("%d languages", n)
	}
}
