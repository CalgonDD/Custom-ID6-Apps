package main

// App languages: the download. English is built into the apps; every other language is its own signed download
// beside the app files in the same GitHub release (ID6-Lang-<code>.zip/.json/.json.sig, made by the pack builder),
// checked like the app files (appfiles.go) and stored per version in <config>/ID6AppInstaller/languages/<code>/.

import (
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"strings"
)

// appLanguageNames are the languages the apps can be put into, each in its own name (web/app.js LANGUAGES).
var appLanguageNames = map[string]string{
	"en": "English", "bg": "Български", "cs": "Čeština", "da": "Dansk", "de": "Deutsch",
	"el": "Ελληνικά", "es": "Español", "et": "Eesti", "fi": "Suomi", "fr": "Français",
	"hr": "Hrvatski", "hu": "Magyar", "it": "Italiano", "ja": "日本語", "lt": "Lietuvių",
	"lv": "Latviešu", "nl": "Nederlands", "no": "Norsk", "pl": "Polski", "pt": "Português",
	"ro": "Română", "ru": "Русский", "sk": "Slovenčina", "sl": "Slovenščina", "sr": "Srpski",
	"sv": "Svenska", "tr": "Türkçe", "uk": "Українська", "zh-Hans": "简体中文",
}

// errLangVersion: the release has this language, but made for other app files than the ones in use.
var errLangVersion = errors.New("the language download was made for other app files")

// The offline installer (lang_offline.go) carries one language's signed download for its own app files: the code and
// the three files. Empty in the normal installer.
var (
	offlineLanguage string
	offlineFiles    fs.FS
)

type langPack struct {
	Format    int               `json:"format"`
	Version   string            `json:"version"`
	Language  string            `json:"language"`
	ZipSHA256 string            `json:"zip_sha256"`
	ZipSize   int64             `json:"zip_size"`
	Files     map[string]string `json:"files"`
	Bases     map[string]string `json:"bases"` // screen file path in the app files -> its sha256
	Same      map[string]string `json:"same"`  // file in no zip -> the listed file with the same bytes
}

// appLanguage is a checked language ready to install; the zero value is English.
type appLanguage struct {
	code     string
	bin      []byte            // the car file, ID6-lang.bin
	table    map[string]string // English text -> this language (langTable)
	letters  map[string][]byte // screen file path in the app files -> its extra letters
	pictures map[string][]byte // screen file or look patch path in the app files -> its translated word pictures
	bases    map[string]string
}

func langAssetNames(code string) (zipName, jsName, sigName string) {
	return "ID6-Lang-" + code + ".zip", "ID6-Lang-" + code + ".json", "ID6-Lang-" + code + ".json.sig"
}

// langDir is where downloaded languages are kept: %APPDATA%\ID6AppInstaller\languages.
func langDir() string {
	dir, err := os.UserConfigDir()
	if err != nil {
		return ""
	}
	return filepath.Join(dir, "ID6AppInstaller", "languages")
}

var sha256Hex = regexp.MustCompile(`^[0-9a-f]{64}$`)

// langFilePath is the app files' path a language file is for ("" for the car file), and whether the name is allowed:
// lang/<code>/ID6-lang.bin, lang/<code>/letters/<P>.letters or lang/<code>/pictures/<P>, P a plain app files path.
func langFilePath(code, name string) (string, bool) {
	rest, ok := strings.CutPrefix(name, "lang/"+code+"/")
	if !ok || !fs.ValidPath(name) || strings.ContainsAny(name, `\:`) || path.Clean(name) != name {
		return "", false
	}
	if rest == "ID6-lang.bin" {
		return "", true
	}
	if p, ok := strings.CutPrefix(rest, "letters/"); ok && strings.HasSuffix(p, ".letters") {
		p = strings.TrimSuffix(p, ".letters")
		return p, safePackPath(p)
	}
	if p, ok := strings.CutPrefix(rest, "pictures/"); ok {
		return p, safePackPath(p)
	}
	return "", false
}

// verifyLangInfo checks the signature first, then that the list is this language's and every file is allowed and
// has the base it was built against.
func verifyLangInfo(js, sig []byte, code string) (langPack, error) {
	if err := checkSignature(js, sig); err != nil {
		return langPack{}, err
	}
	var info langPack
	if err := json.Unmarshal(js, &info); err != nil {
		return langPack{}, errPackDamaged
	}
	if info.Format != 1 {
		return info, errPackNeedsNewerInstaller
	}
	if info.Language != code || !packVersionName.MatchString(info.Version) || info.ZipSize <= 0 || info.ZipSize > packMaxZip {
		return info, errPackDamaged
	}
	if _, ok := info.Files["lang/"+code+"/ID6-lang.bin"]; !ok {
		return info, errPackDamaged
	}
	for name := range info.Files {
		p, ok := langFilePath(code, name)
		if !ok || p != "" && !sha256Hex.MatchString(info.Bases[p]) {
			return info, errPackDamaged
		}
	}
	for name, from := range info.Same {
		p, ok := langFilePath(code, name)
		_, listed := info.Files[from]
		_, twice := info.Files[name]
		if !ok || p == "" || !sha256Hex.MatchString(info.Bases[p]) || !listed || twice {
			return info, errPackDamaged
		}
	}
	return info, nil
}

// downloadLanguage fetches the language made for the app files of version from base, checks it and stores it as
// dir/<code>/<version>; other versions of it are removed only after that. progress gets bytes read and the total.
func downloadLanguage(c *http.Client, base, code, version, dir string, progress func(done, total int64)) error {
	if _, ok := appLanguageNames[code]; !ok || code == "en" {
		return fmt.Errorf("unknown language %q", code)
	}
	zipName, jsName, sigName := langAssetNames(code)
	js, err := get(c, base+jsName, packMaxJSON)
	if err != nil {
		return err
	}
	sig, err := get(c, base+sigName, 64)
	if err != nil {
		return err
	}
	info, err := verifyLangInfo(js, sig, code)
	if err != nil {
		return err
	}
	if info.Version != version {
		return errLangVersion
	}
	folder := filepath.Join(dir, code)
	if err := os.MkdirAll(folder, 0o700); err != nil {
		return err
	}
	var report func(int64)
	if progress != nil {
		report = func(done int64) { progress(done, info.ZipSize) }
	}
	tmp, err := fetchZip(c, base, zipName, info.ZipSize, info.ZipSHA256, info.Files,
		func(name string) bool { _, ok := langFilePath(code, name); return ok }, folder, report)
	if err != nil {
		return err
	}
	err = os.WriteFile(filepath.Join(tmp, jsName), js, 0o600)
	if err == nil {
		err = os.WriteFile(filepath.Join(tmp, sigName), sig, 0o600)
	}
	final := filepath.Join(folder, version)
	if err == nil {
		os.RemoveAll(final) // an earlier copy of this version, or a leftover
		err = os.Rename(tmp, final)
	}
	if err != nil {
		os.RemoveAll(tmp)
		return err
	}
	entries, _ := os.ReadDir(folder)
	for _, e := range entries {
		if e.Name() != version {
			os.RemoveAll(filepath.Join(folder, e.Name()))
		}
	}
	return nil
}

// loadLanguage is the stored language for the app files of version, checked again (signature, every file's hash,
// the car file itself) so a file changed on disk since the download is never sent to a car.
func loadLanguage(dir, code, version string) (appLanguage, error) {
	if _, ok := appLanguageNames[code]; !ok || code == "en" || !packVersionName.MatchString(version) {
		return appLanguage{}, errPackOff
	}
	_, jsName, sigName := langAssetNames(code)
	folder := filepath.Join(dir, code, version)
	js, err1 := os.ReadFile(filepath.Join(folder, jsName))
	sig, err2 := os.ReadFile(filepath.Join(folder, sigName))
	if err1 != nil || err2 != nil {
		return appLanguage{}, errPackOff // not downloaded (or not completely)
	}
	info, err := verifyLangInfo(js, sig, code)
	if err != nil {
		return appLanguage{}, err
	}
	if info.Version != version {
		return appLanguage{}, errPackDamaged
	}
	l := appLanguage{code: code, letters: map[string][]byte{}, pictures: map[string][]byte{}, bases: info.Bases}
	fsys := os.DirFS(folder)
	read := map[string][]byte{}
	for name, want := range info.Files {
		data, err := fs.ReadFile(fsys, name)
		if err != nil || sum256(data) != want {
			return appLanguage{}, errPackDamaged
		}
		read[name] = data
	}
	for name, from := range info.Same {
		read[name] = read[from]
	}
	for name, data := range read {
		p, _ := langFilePath(code, name)
		switch {
		case p == "":
			l.bin = data
		case strings.HasPrefix(name, "lang/"+code+"/letters/"):
			l.letters[p] = data
		default:
			l.pictures[p] = data
		}
	}
	got, table, err := langTable(l.bin)
	if err != nil || got != code {
		return appLanguage{}, errPackDamaged
	}
	l.table = table
	return l, nil
}

// langErrorCode is why a language could not be had, as a code the page explains (appsErr_<code>, langErr_<code>).
func langErrorCode(err error) string {
	var status httpStatus
	switch {
	case errors.Is(err, errLangVersion):
		return "langversion"
	case errors.As(err, &status) && status == http.StatusNotFound:
		return "nolangfile"
	}
	return packErrorCode(err)
}
