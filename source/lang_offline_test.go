package main

import (
	"net/http"
	"testing"
	"testing/fstest"
)

// The offline installer: its language comes from inside the program with no internet, checked like any download;
// other languages and other app versions still come from the release.
func TestTheOfflineInstallerCarriesItsLanguage(t *testing.T) {
	dir := t.TempDir()
	t.Setenv("APPDATA", dir)
	t.Setenv("XDG_CONFIG_HOME", dir)
	key := usePackKey(t)
	files := func(p testLang) fstest.MapFS {
		base, out := serveLang(t, key, p), fstest.MapFS{}
		zipName, jsName, sigName := langAssetNames(p.code)
		for _, name := range []string{zipName, jsName, sigName} {
			data, err := get(http.DefaultClient, base+name, 1<<20)
			if err != nil {
				t.Fatal(err)
			}
			out[name] = &fstest.MapFile{Data: data}
		}
		return out
	}
	oldURL, oldVersion := releasesURL, installerVersion
	t.Cleanup(func() { releasesURL, installerVersion, offlineLanguage, offlineFiles = oldURL, oldVersion, "", nil })
	releasesURL, installerVersion = "http://127.0.0.1:1/", "v2.0.1" // no internet
	a := &app{w: newQueueHost()}
	a.apps.version = "v2.0.1"

	if _, code := a.prepareLanguage("de"); code != "offline" {
		t.Fatalf("the normal installer without internet: %q", code)
	}
	bad := goodLang("v2.0.1")
	bad.badSig = true
	offlineLanguage, offlineFiles = "de", files(bad)
	if l, code := a.prepareLanguage("de"); code == "" || l.code != "" {
		t.Fatal("a language with a bad signature was used")
	}
	offlineFiles = files(goodLang("v2.0.1"))
	if data, err := a.bootstrap(); err != nil || data.Language != "de" {
		t.Fatalf("first start: %q %v", data.Language, err)
	}
	if err := savePreferences("light", "fr"); err != nil {
		t.Fatal(err)
	}
	if data, _ := a.bootstrap(); data.Language != "fr" {
		t.Fatalf("the picked language was not kept: %q", data.Language)
	}
	if l, code := a.prepareLanguage("de"); code != "" || l.table["Boost"] != "Ladedruck" {
		t.Fatalf("offline: %q %v", code, l.table)
	}
	if _, code := a.prepareLanguage("fr"); code == "" {
		t.Fatal("French came from nowhere")
	}
	a.apps.version = "v2.0.0"
	if _, code := a.prepareLanguage("de"); code == "" {
		t.Fatal("the language was used for other app files")
	}
}
