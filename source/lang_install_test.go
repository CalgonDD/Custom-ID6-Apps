package main

// App languages, Task 6 (docs/superpowers/plans/2026-12-21-app-languages.md): a language is its own signed download
// from the app files' release, checked like the app files, and applied to the apps at install time. A test key and a
// local server stand in for the owner's key and GitHub.

import (
	"archive/zip"
	"bytes"
	"crypto/ed25519"
	"encoding/json"
	"errors"
	"maps"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"testing/fstest"
)

type testLang struct {
	code, language, version string            // language: what the JSON says (defaults to code)
	files                   map[string][]byte // in the zip, paths under lang/<code>/
	listed                  map[string][]byte // what the JSON lists (defaults to files)
	bases                   map[string]string
	same                    map[string]string // in no zip: the same bytes as the file named
	badSig                  bool
}

const testLangBin = "ID6LANG1 de\nBoost\x00Ladedruck\x00MBoost settings\x00MBoost-Einstellungen\x00"

// serveLang publishes a language the way a release does and returns the base address.
func serveLang(t *testing.T, key ed25519.PrivateKey, p testLang) string {
	t.Helper()
	var zbuf bytes.Buffer
	zw := zip.NewWriter(&zbuf)
	for name, data := range p.files {
		w, _ := zw.Create(name)
		w.Write(data)
	}
	zw.Close()
	listed := p.listed
	if listed == nil {
		listed = p.files
	}
	info := langPack{Format: 1, Version: p.version, Language: p.language, ZipSHA256: sum(zbuf.Bytes()),
		ZipSize: int64(zbuf.Len()), Files: map[string]string{}, Bases: p.bases, Same: p.same}
	if info.Language == "" {
		info.Language = p.code
	}
	for name, data := range listed {
		info.Files[name] = sum(data)
	}
	js, _ := json.Marshal(info)
	sig := ed25519.Sign(key, js)
	if p.badSig {
		sig[0] ^= 1
	}
	zipName, jsName, sigName := langAssetNames(p.code)
	served := map[string][]byte{zipName: zbuf.Bytes(), jsName: js, sigName: sig}
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		data, ok := served[strings.TrimPrefix(r.URL.Path, "/")]
		if !ok {
			http.NotFound(w, r)
			return
		}
		w.Write(data)
	}))
	t.Cleanup(srv.Close)
	return srv.URL + "/"
}

func goodLang(version string) testLang {
	return testLang{code: "de", version: version, files: map[string][]byte{"lang/de/ID6-lang.bin": []byte(testLangBin)}}
}

func TestALanguageDownloadIsCheckedAndStored(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	if err := downloadLanguage(client(), serveLang(t, key, goodLang("v2.0.1")), "de", "v2.0.1", dir, nil); err != nil {
		t.Fatal(err)
	}
	l, err := loadLanguage(dir, "de", "v2.0.1")
	if err != nil || l.code != "de" || string(l.bin) != testLangBin || l.table["Boost"] != "Ladedruck" {
		t.Fatalf("loaded %q %q %v", l.code, l.bin, err)
	}
	// A newer version replaces the old one, which is removed only then.
	if err := downloadLanguage(client(), serveLang(t, key, goodLang("v2.0.2")), "de", "v2.0.2", dir, nil); err != nil {
		t.Fatal(err)
	}
	if _, err := loadLanguage(dir, "de", "v2.0.2"); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(dir, "de", "v2.0.1")); !os.IsNotExist(err) {
		t.Fatalf("old version still there: %v", err)
	}
	// Changed on disk after the download: refused.
	os.WriteFile(filepath.Join(dir, "de", "v2.0.2", "lang", "de", "ID6-lang.bin"), []byte("ID6LANG1 de\n"), 0o600)
	if _, err := loadLanguage(dir, "de", "v2.0.2"); !errors.Is(err, errPackDamaged) {
		t.Fatalf("changed file: %v", err)
	}
}

// A file the same as another is in the zip once; the list says which (2026-12-22: halves most downloads).
func sameLang() testLang {
	l := goodLang("v2.0.1")
	l.files["lang/de/pictures/payload/looks/MTools/Classic/MTools_screen.pak"] = []byte("translated")
	l.bases = map[string]string{"payload/looks/MTools/Classic/MTools_screen.pak": strings.Repeat("a", 64),
		"payload/looks/MTools/Dusk/MTools_screen.pak": strings.Repeat("b", 64)}
	l.same = map[string]string{"lang/de/pictures/payload/looks/MTools/Dusk/MTools_screen.pak": "lang/de/pictures/payload/looks/MTools/Classic/MTools_screen.pak"}
	return l
}

func TestALanguageFileStoredOnceIsUsedForEveryPathThatHasIt(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	if err := downloadLanguage(client(), serveLang(t, key, sameLang()), "de", "v2.0.1", dir, nil); err != nil {
		t.Fatal(err)
	}
	l, err := loadLanguage(dir, "de", "v2.0.1")
	if err != nil || string(l.pictures["payload/looks/MTools/Dusk/MTools_screen.pak"]) != "translated" {
		t.Fatalf("loaded %q %v", l.pictures, err)
	}
	unlisted, noBase, outside := sameLang(), sameLang(), sameLang()
	unlisted.same = map[string]string{"lang/de/pictures/payload/looks/MTools/Dusk/MTools_screen.pak": "lang/de/pictures/payload/x.pak"}
	delete(noBase.bases, "payload/looks/MTools/Dusk/MTools_screen.pak")
	outside.same = map[string]string{"payload/MTools/MTools.xml": "lang/de/pictures/payload/looks/MTools/Classic/MTools_screen.pak"}
	for name, lang := range map[string]testLang{"copy of an unlisted file": unlisted, "copy without a base": noBase, "copy outside the language": outside} {
		err := downloadLanguage(client(), serveLang(t, key, lang), "de", "v2.0.1", t.TempDir(), nil)
		if !errors.Is(err, errPackDamaged) {
			t.Fatalf("%s: %v", name, err)
		}
	}
}

func TestABadLanguageDownloadIsRefused(t *testing.T) {
	key := usePackKey(t)
	wrongHash := goodLang("v2.0.1")
	wrongHash.listed = map[string][]byte{"lang/de/ID6-lang.bin": []byte("something else")}
	wrongLanguage := goodLang("v2.0.1")
	wrongLanguage.language = "fr"
	badSig := goodLang("v2.0.1")
	badSig.badSig = true
	outside := goodLang("v2.0.1")
	outside.files["payload/MBoost/MBoost.xml"] = []byte("x")
	noBase := goodLang("v2.0.1")
	noBase.files["lang/de/letters/payload/MBoost/MBoost_screen.pak.letters"] = []byte("x")
	badBin := goodLang("v2.0.1")
	badBin.files["lang/de/ID6-lang.bin"] = []byte("not a language file")
	for _, c := range []struct {
		name string
		lang testLang
		want error
	}{
		{"bad signature", badSig, errPackSignature},
		{"wrong language", wrongLanguage, errPackDamaged},
		{"wrong file hash", wrongHash, errPackDamaged},
		{"version mismatch", goodLang("v2.0.0"), errLangVersion},
		{"file outside the language", outside, errPackDamaged},
		{"letters without a base", noBase, errPackDamaged},
		{"damaged car file", badBin, errPackDamaged},
	} {
		t.Run(c.name, func(t *testing.T) {
			dir := t.TempDir()
			err := downloadLanguage(client(), serveLang(t, key, c.lang), "de", "v2.0.1", dir, nil)
			if err == nil {
				_, err = loadLanguage(dir, "de", "v2.0.1")
			}
			if !errors.Is(err, c.want) {
				t.Fatalf("error = %v, want %v", err, c.want)
			}
		})
	}
	if code := langErrorCode(downloadLanguage(client(), serveLang(t, key, goodLang("v2.0.1")), "fr", "v2.0.1",
		t.TempDir(), nil)); code != "nolangfile" {
		t.Fatalf("a release without the language: %q", code)
	}
}

// screenPack is an indexed screen file with one picture (number 1, record pic) and, with font, font 7 holding 'A'.
func screenPack(pic []uint32, font bool) []byte {
	w := append([]uint32{packMagic, 2, 0xFF000000, 0, 0, 1}, pic...)
	tail := len(w)
	if font {
		w = append(w, 0, 0, 1, 7, 1, 'A', 5, 0, 0, 1, 1, 1, 0, 1, 0xFF000000)
	}
	end := len(w)
	w = append(w, 1, 0, 0, 1, 1, 6, uint32(len(pic)), uint32(tail), uint32(end), 1, packIndexMagic)
	return u32bytes(w)
}

func picture(t *testing.T, pack []byte) uint32 {
	t.Helper()
	words, _, _, index, err := packPictures(pack)
	if err != nil {
		t.Fatal(err)
	}
	return words[index[0][5]]
}

const (
	screenFrom = "payload/MBoost/MBoost_screen.pak"
	lookPatch  = looksDir + "MBoost/Clean/MBoost_patch.pak"
	lookScreen = looksDir + "MBoost/Sport/MBoost_screen.pak" // a look with a whole screen file of its own, no patch
)

// langPayload: the test apps with a real screen file for MBoost and a Clean look that swaps its picture.
func langPayload(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	m := maps.Clone(old.(fstest.MapFS))
	m[screenFrom] = &fstest.MapFile{Data: screenPack([]uint32{100, 0, 0, 0, 0}, true)}
	m[lookPatch] = &fstest.MapFile{Data: screenPack([]uint32{200, 0, 0, 0, 0}, false)}
	m[lookScreen] = &fstest.MapFile{Data: screenPack([]uint32{500, 0, 0, 0, 0}, true)}
	bundled = m
}

var testLetters = u32bytes([]uint32{lettersMagic, 1, 1, 7, 1, 0xC4, 6, 0, 0, 1, 1, 1, 0, 1, 0xFF000000}) // font 7 gets Ä

func germanForInstall(t *testing.T) appLanguage {
	t.Helper()
	_, table, err := langTable([]byte(testLangBin))
	if err != nil {
		t.Fatal(err)
	}
	return appLanguage{code: "de", bin: []byte(testLangBin), table: table,
		letters:  map[string][]byte{screenFrom: testLetters, lookScreen: testLetters},
		pictures: map[string][]byte{screenFrom: screenPack([]uint32{300, 0, 0, 0, 0}, false), lookPatch: screenPack([]uint32{400, 0, 0, 0, 0}, false),
			lookScreen: screenPack([]uint32{600, 0, 0, 0, 0}, false)},
		bases: map[string]string{screenFrom: sum(screenPack([]uint32{100, 0, 0, 0, 0}, true)), lookPatch: sum(screenPack([]uint32{200, 0, 0, 0, 0}, false)),
			lookScreen: sum(screenPack([]uint32{500, 0, 0, 0, 0}, true))}}
}

func TestInstallInALanguage(t *testing.T) {
	langPayload(t)
	for _, c := range []struct {
		look    string
		noM     bool
		title   string
		picture uint32
	}{
		{"", false, `text="MBoost-Einstellungen"`, 300},
		{"", true, `text="Boost-Einstellungen"`, 300}, // translated first, then the M dropped
		{"Clean", false, `text="MBoost-Einstellungen"`, 400},
		{"Sport", false, `text="MBoost-Einstellungen"`, 600}, // its own screen file: the patch made for that file
	} {
		dir := t.TempDir()
		_, err := installWithLanguage(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost"), "",
			map[string]string{"MBoost": c.look}, c.noM, 0, germanForInstall(t))
		if err != nil {
			t.Fatal(c.look, c.noM, err)
		}
		if bin, err := os.ReadFile(filepath.Join(dir, "ID6-lang.bin")); err != nil || string(bin) != testLangBin {
			t.Fatalf("car language file: %q %v", bin, err)
		}
		xml, _ := os.ReadFile(filepath.Join(dir, "Plugins", "MBoost", "MBoost.xml"))
		name := `text="MBoost"`
		if c.noM {
			name = `text="Boost"` // the app's own name stays a name, not the word Ladedruck
		}
		if !strings.Contains(string(xml), c.title) || !strings.Contains(string(xml), `text="Ladedruck"`) || !strings.Contains(string(xml), name) {
			t.Fatalf("look %q noM %v: menu not translated:\n%.400s", c.look, c.noM, xml)
		}
		pak, _ := os.ReadFile(filepath.Join(dir, "Plugins", "MBoost", "MBoost_screen.pak"))
		if got := fontCodes(t, pak); len(got[7]) != 2 || got[7][1] != 0xC4 {
			t.Fatalf("letters not added: %v", got)
		}
		if p := picture(t, pak); p != c.picture {
			t.Fatalf("look %q: picture %d, want %d", c.look, p, c.picture)
		}
	}
}

func TestInstallRefusesALanguageForOtherAppFiles(t *testing.T) {
	langPayload(t)
	for _, key := range []string{screenFrom, lookPatch} {
		dir := t.TempDir()
		lang := germanForInstall(t)
		lang.bases[key] = strings.Repeat("0", 64)
		_, err := installWithLanguage(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost"), "",
			map[string]string{"MBoost": "Clean"}, false, 0, lang)
		if code, vars := problemOf(err); code != "langbad" || vars["language"] != "Deutsch" || vars["app"] != "MBoost" {
			t.Fatalf("%s: %q %v %v", key, code, vars, err)
		}
		requireDir(t, filepath.Join(dir, "Plugins", "MBoost"), false)
		if _, err := os.Stat(filepath.Join(dir, "ID6-lang.bin")); !os.IsNotExist(err) {
			t.Fatalf("language file put on the car: %v", err)
		}
	}
}

// failsAtTheEnd breaks publication after its last step, so all of it has to be undone.
type failsAtTheEnd struct{ shellFixture }

func (r failsAtTheEnd) run(cmd string, input []byte, limit int) ([]byte, error) {
	if bytes.Contains(input, []byte("Publication received")) {
		input = bytes.Replace(input, []byte("done_ok=1\n"), []byte("fail 'simulated'\n"), 1)
	}
	return r.shellFixture.run(cmd, input, limit)
}

// Final review 2026-12-24: the apps' language file went back with nothing when the install itself was undone, so the
// apps still on the car showed the new language's words with the old letters.
func TestAFailedInstallPutsTheOldLanguageFileBack(t *testing.T) {
	langPayload(t)
	for _, before := range []string{"", "ID6LANG1 fr\nold"} {
		dir := t.TempDir()
		car := filepath.Join(dir, "ID6-lang.bin")
		if before != "" {
			os.WriteFile(car, []byte(before), 0o644)
		}
		_, err := installWithLanguage(failsAtTheEnd{shellFixture{dir: dir}}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost"), "",
			nil, false, 0, germanForInstall(t))
		if err == nil || !strings.Contains(err.Error(), "publication was interrupted") {
			t.Fatal(err)
		}
		if now, _ := os.ReadFile(car); string(now) != before {
			t.Fatalf("car language file %q, want %q", now, before)
		}
	}
}

func TestCarLanguage(t *testing.T) {
	for file, want := range map[string]string{"": "en", "ID6LANG1 de\nBoost\x00Ladedruck\x00": "de", "damaged": ""} {
		dir := t.TempDir()
		if file != "" {
			os.WriteFile(filepath.Join(dir, "ID6-lang.bin"), []byte(file), 0o644)
		}
		if got := carLanguage(shellFixture{dir: dir}); got != want {
			t.Fatalf("%q: %q, want %q", file, got, want)
		}
	}
}

func TestEnglishRemovesTheCarLanguageFile(t *testing.T) {
	langPayload(t)
	dir := t.TempDir()
	os.WriteFile(filepath.Join(dir, "ID6-lang.bin"), []byte(testLangBin), 0o644)
	if _, err := installWithLanguage(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, appsNamed(t, "MBoost"), "",
		nil, false, 0, appLanguage{}); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(dir, "ID6-lang.bin")); !os.IsNotExist(err) {
		t.Fatalf("language file still on the car: %v", err)
	}
	pak, _ := os.ReadFile(filepath.Join(dir, "Plugins", "MBoost", "MBoost_screen.pak"))
	if !bytes.Equal(pak, screenPack([]uint32{100, 0, 0, 0, 0}, true)) {
		t.Fatal("English changed the screen file")
	}
}

func TestTheAppLanguageIsRemembered(t *testing.T) {
	dir := t.TempDir()
	t.Setenv("APPDATA", dir)
	t.Setenv("XDG_CONFIG_HOME", dir)
	if err := saveAppLanguage("ja"); err != nil {
		t.Fatal(err)
	}
	_ = savePreferences("light", "de")
	_ = saveConnection(savedConnection{Head: "169.254.199.119"}, "")
	clearSavedConnection()
	data, err := (&app{}).bootstrap()
	if err != nil || data.AppLanguage != "ja" || data.Language != "de" {
		t.Fatalf("bootstrap: %q %q %v", data.AppLanguage, data.Language, err)
	}
	if err := saveAppLanguage("xx"); err == nil {
		t.Fatal("an unknown language was saved")
	}
}
