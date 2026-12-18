package main

// App downloads (docs/superpowers/specs/2026-12-14-app-downloads-design.md): the signed app pack from the latest
// GitHub release, checked, stored and chosen over the built-in apps. A test key and a local server stand in for
// the owner's key and GitHub.

import (
	"archive/zip"
	"bytes"
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io/fs"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"testing/fstest"
	"time"
)

type testPack struct {
	files   map[string][]byte // what goes in the zip
	listed  map[string][]byte // what the JSON lists (defaults to files)
	version string
	format  int
	zipHash string // overrides the real zip hash
	zipSize int64  // overrides the real zip size
	apps    []appEntry // the app list (defaults to the built-in one)
	badSig  bool
}

func sum(b []byte) string { h := sha256.Sum256(b); return hex.EncodeToString(h[:]) }

// fullPackFiles is every file this installer needs from a pack, each with small made-up contents.
func fullPackFiles(tag string) map[string][]byte {
	files := map[string][]byte{"third-party/Go-LICENSE": []byte("licence")}
	for _, p := range expectedPackFiles() {
		files[p] = []byte(tag + " " + p)
	}
	return files
}

// usePackKey makes a test key the installer's key for this test and returns its private half.
func usePackKey(t *testing.T) ed25519.PrivateKey {
	t.Helper()
	pub, priv, err := ed25519.GenerateKey(nil)
	if err != nil {
		t.Fatal(err)
	}
	old := packPublicKey
	packPublicKey = base64.StdEncoding.EncodeToString(pub)
	t.Cleanup(func() { packPublicKey = old })
	return priv
}

// serve publishes a pack the way a release does and returns the base address.
func serve(t *testing.T, key ed25519.PrivateKey, p testPack) (string, *map[string][]byte) {
	t.Helper()
	var zbuf bytes.Buffer
	zw := zip.NewWriter(&zbuf)
	for name, data := range p.files {
		w, err := zw.Create(name)
		if err != nil {
			t.Fatal(err)
		}
		w.Write(data)
	}
	zw.Close()
	listed := p.listed
	if listed == nil {
		listed = p.files
	}
	info := appPack{Format: p.format, Version: p.version, ZipSHA256: sum(zbuf.Bytes()), ZipSize: int64(zbuf.Len()),
		Files: map[string]string{}}
	if info.Format == 0 {
		info.Format = packFormat
	}
	if p.zipHash != "" {
		info.ZipSHA256 = p.zipHash
	}
	if p.zipSize != 0 {
		info.ZipSize = p.zipSize
	}
	info.Apps = p.apps
	if info.Apps == nil {
		info.Apps = builtInEntries
	}
	for name, data := range listed {
		info.Files[name] = sum(data)
	}
	js, _ := json.Marshal(info)
	sig := ed25519.Sign(key, js)
	if p.badSig {
		sig[0] ^= 1
	}
	served := map[string][]byte{packZipName: zbuf.Bytes(), packJSONName: js, packSigName: sig}
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		data, ok := served[strings.TrimPrefix(r.URL.Path, "/")]
		if !ok {
			http.NotFound(w, r)
			return
		}
		w.Write(data)
	}))
	t.Cleanup(srv.Close)
	return srv.URL + "/", &served
}

func client() *http.Client { return &http.Client{Timeout: 10 * time.Second} }

// fetchAndStore is what the Download button does: check, then download and store.
func fetchAndStore(base, dir string) (string, error) {
	info, js, sig, err := checkPack(client(), base)
	if err != nil {
		return "", err
	}
	return storePack(client(), base, info, js, sig, dir, nil)
}

func readPackFile(t *testing.T, dir, path string) string {
	t.Helper()
	fsys, _, err := loadStoredPack(dir)
	if err != nil {
		t.Fatal(err)
	}
	data, err := fs.ReadFile(fsys, path)
	if err != nil {
		t.Fatal(err)
	}
	return string(data)
}

func TestAGoodPackIsStoredAndReplacesTheOldOne(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("one"), version: "v1.9.1"})
	if v, err := fetchAndStore(base, dir); err != nil || v != "v1.9.1" {
		t.Fatalf("store = %q, %v", v, err)
	}
	if got := readPackFile(t, dir, "payload/MBoost/MBoost.xml"); got != "one payload/MBoost/MBoost.xml" {
		t.Fatalf("stored file = %q", got)
	}
	base, _ = serve(t, key, testPack{files: fullPackFiles("two"), version: "v1.9.2"})
	if v, err := fetchAndStore(base, dir); err != nil || v != "v1.9.2" {
		t.Fatalf("second store = %q, %v", v, err)
	}
	if got := readPackFile(t, dir, "payload/MBoost/MBoost.xml"); got != "two payload/MBoost/MBoost.xml" {
		t.Fatalf("stored file after update = %q", got)
	}
	if _, err := os.Stat(filepath.Join(dir, "v1.9.1")); !os.IsNotExist(err) {
		t.Fatalf("old version folder still there: %v", err)
	}
}

// Every bad pack is refused and the stored v1.9.1 stays usable.
func TestABadPackIsRefusedAndTheCurrentFilesStay(t *testing.T) {
	key := usePackKey(t)
	good := fullPackFiles("good")
	withExtra := fullPackFiles("bad")
	withExtra["payload/MBoost/extra.so"] = []byte("not listed")
	traversal := fullPackFiles("bad")
	traversal["../evil"] = []byte("x")
	wrongFile := fullPackFiles("bad")
	wrongListed := fullPackFiles("bad")
	wrongListed["payload/MBoost/MBoost.xml"] = []byte("something else")
	missing := fullPackFiles("bad")
	delete(missing, "payload/tools/"+fileOpsName)
	cases := []struct {
		name string
		pack testPack
		want error
	}{
		{"bad signature", testPack{files: good, version: "v1.9.2", badSig: true}, errPackSignature},
		{"newer format", testPack{files: good, version: "v1.9.2", format: packFormat + 1}, errPackNeedsNewerInstaller},
		{"wrong zip hash", testPack{files: good, version: "v1.9.2", zipHash: strings.Repeat("0", 64)}, errPackDamaged},
		{"file not listed", testPack{files: withExtra, listed: good, version: "v1.9.2"}, errPackDamaged},
		{"path outside the pack", testPack{files: traversal, version: "v1.9.2"}, errPackDamaged},
		{"wrong file hash", testPack{files: wrongFile, listed: wrongListed, version: "v1.9.2"}, errPackDamaged},
		{"a file this installer needs is missing", testPack{files: missing, version: "v1.9.2"}, errPackDoesNotFit},
		{"bad version name", testPack{files: good, version: "../v1"}, errPackDamaged},
		{"signed size above the limit", testPack{files: good, version: "v1.9.2", zipSize: packMaxZip + 1}, errPackDamaged},
		{"zip longer than its signed size", testPack{files: good, version: "v1.9.2", zipSize: 100}, errPackDamaged},
		{"no app this installer can use", testPack{files: good, version: "v1.9.2", apps: []appEntry{}}, errPackDoesNotFit},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			dir := t.TempDir()
			base, _ := serve(t, key, testPack{files: good, version: "v1.9.1"})
			if _, err := fetchAndStore(base, dir); err != nil {
				t.Fatal(err)
			}
			base, _ = serve(t, key, c.pack)
			if _, err := fetchAndStore(base, dir); !errors.Is(err, c.want) {
				t.Fatalf("error = %v, want %v", err, c.want)
			}
			if _, v, err := loadStoredPack(dir); err != nil || v != "v1.9.1" {
				t.Fatalf("current pack after refusal = %q, %v", v, err)
			}
			entries, _ := os.ReadDir(dir)
			for _, e := range entries {
				if strings.HasPrefix(e.Name(), "tmp") {
					t.Fatalf("temp folder left behind: %s", e.Name())
				}
			}
		})
	}
}

func TestACutOffDownloadIsRefused(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, served := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	z := (*served)[packZipName]
	(*served)[packZipName] = z[:len(z)/2]
	if _, err := fetchAndStore(base, dir); !errors.Is(err, errPackDamaged) {
		t.Fatalf("error = %v", err)
	}
	if _, _, err := loadStoredPack(dir); err == nil {
		t.Fatal("a pack was stored")
	}
}

// A stored file changed on disk after download: the pack is not used (the built-in apps are).
func TestAStoredPackIsCheckedAgainBeforeUse(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	if _, err := fetchAndStore(base, dir); err != nil {
		t.Fatal(err)
	}
	os.WriteFile(filepath.Join(dir, "v1.9.1", "payload", "MBoost", "MBoost.xml"), []byte("changed"), 0o600)
	if _, _, err := loadStoredPack(dir); !errors.Is(err, errPackDamaged) {
		t.Fatalf("error = %v", err)
	}
}

func TestNoKeyMeansNoDownloads(t *testing.T) {
	old := packPublicKey
	packPublicKey = ""
	defer func() { packPublicKey = old }()
	if _, _, _, err := checkPack(client(), "http://127.0.0.1:1/"); !errors.Is(err, errPackOff) {
		t.Fatalf("error = %v", err)
	}
}

func TestVersionsCompareAsReleases(t *testing.T) {
	for _, c := range []struct {
		a, b string
		newer bool
	}{
		{"v1.9.1", "v1.9.0", true}, {"v1.10.0", "v1.9.9", true}, {"v2.0.0", "v1.99.0", true},
		{"v1.9.0", "v1.9.0", false}, {"v1.9.0", "v1.9.1", false},
		{"v1.9.0", "v1.9.0-beta.3", true}, {"v1.9.0-beta.3", "v1.9.0", false},
		{"v1.9.0-beta.3", "v1.9.0-beta.2", true}, {"v1.9.1", "", true}, {"junk", "v1.0.0", false},
	} {
		if got := newerVersion(c.a, c.b); got != c.newer {
			t.Errorf("newerVersion(%q, %q) = %v", c.a, c.b, got)
		}
	}
}

// Windows: the downloaded pack only if it is newer than the apps built into this installer; a beta installer
// never uses downloads.
func TestWindowsUsesTheNewerOfBuiltInAndDownloaded(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	if _, err := fetchAndStore(base, dir); err != nil {
		t.Fatal(err)
	}
	builtIn := fstest.MapFS{"payload/MBoost/MBoost.xml": {Data: []byte("built in")}}
	for _, c := range []struct {
		installer, want string
	}{
		{"v1.9.0", "x payload/MBoost/MBoost.xml"}, {"v1.9.1", "built in"}, {"v1.9.2", "built in"},
		{"v1.9.0-beta.1", "built in"}, {"", "built in"},
	} {
		fsys, _ := pickApps(builtIn, c.installer, dir)
		data, err := fs.ReadFile(fsys, "payload/MBoost/MBoost.xml")
		if err != nil || string(data) != c.want {
			t.Errorf("installer %q: got %q, %v; want %q", c.installer, data, err, c.want)
		}
	}
}

// The real built-in apps have every file a pack must have, so a pack made from them is never refused.
func TestTheBuiltInAppsAreACompletePack(t *testing.T) {
	for _, p := range expectedPackFiles() {
		if _, err := fs.Stat(embeddedPayload, p); err != nil {
			t.Errorf("%s: %v", p, err)
		}
	}
}

// What the page is told after a check.
func TestTheCheckTellsThePageWhatToShow(t *testing.T) {
	key := usePackKey(t)
	newer, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	same, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.0"})
	format, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v2.0.0", format: packFormat + 1})
	forged, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1", badSig: true})
	for _, c := range []struct {
		name, base, using, state, latest string
	}{
		{"newer apps", newer, "v1.9.0", "available", "v1.9.1"},
		{"up to date", same, "v1.9.0", "current", "v1.9.0"},
		{"needs a newer installer", format, "v1.9.0", "newerinstaller", ""},
		{"not the owner's", forged, "v1.9.0", "error", ""},
		{"offline", "http://127.0.0.1:1/", "v1.9.0", "error", ""},
		{"beta installer", newer, "v1.9.0-beta.1", "off", ""},
	} {
		got := checkApps(client(), c.base, c.using)
		if got.State != c.state || got.Latest != c.latest || got.Using != c.using {
			t.Errorf("%s: %+v", c.name, got)
		}
	}
	if got := checkApps(client(), newer, "v1.9.0"); got.SizeMB < 1 {
		t.Errorf("size shown as %d MB", got.SizeMB)
	}
}

// Download: the new pack becomes the apps in use; a failure keeps the old ones and says why.
func TestDownloadAppsSwapsInTheNewPack(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("new"), version: "v1.9.1"})
	fsys, v, code := downloadApps(client(), base, "", dir, "v1.9.0", nil)
	if code != "" || v != "v1.9.1" {
		t.Fatalf("download = %q, %q", v, code)
	}
	if data, _ := fs.ReadFile(fsys, "payload/MBoost/MBoost.xml"); string(data) != "new payload/MBoost/MBoost.xml" {
		t.Fatalf("apps in use: %q", data)
	}
	bad, _ := serve(t, key, testPack{files: fullPackFiles("new"), version: "v1.9.2", zipHash: strings.Repeat("0", 64)})
	if _, _, code := downloadApps(client(), bad, "", dir, "v1.9.0", nil); code != "damaged" {
		t.Fatalf("code = %q", code)
	}
}

// Every page language has the app download lines, with the same {placeholders} as English.
func TestEveryLanguageHasTheAppDownloadLines(t *testing.T) {
	keys := map[string][]string{
		"appsCheck": nil, "appsDownload": nil, "appsAvailable": {"{latest}", "{size}", "{using}"},
		"appsNewerInstaller": nil, "appsCurrent": {"{version}"}, "appsOff": nil, "appsCheckFailed": {"{reason}"},
		"appsDownloading": {"{pct}"}, "appsFailed": {"{reason}"}, "appsDone": {"{version}"},
		"appsErr_offline": nil, "appsErr_signature": nil, "appsErr_damaged": nil, "appsErr_newerinstaller": nil,
		"appsErr_off": nil, "appsErr_nofit": nil, "appsChoose": nil, "appsUse": nil, "appsNeedsNewerApp": nil,
		"appsBuiltIn": {"{version}"}, "appsPickHint": {"{using}"},
	}
	files, _ := filepath.Glob("web/i18n/*.json")
	if len(files) < 12 {
		t.Fatalf("only %d language files", len(files))
	}
	for _, f := range files {
		raw, err := os.ReadFile(f)
		if err != nil {
			t.Fatal(err)
		}
		var strs map[string]string
		if err := json.Unmarshal(raw, &strs); err != nil {
			t.Fatalf("%s: %v", f, err)
		}
		for k, holders := range keys {
			s, ok := strs[k]
			if !ok || s == "" {
				t.Errorf("%s: no %s", f, k)
				continue
			}
			for _, h := range holders {
				if !strings.Contains(s, h) {
					t.Errorf("%s: %s lacks %s", f, k, h)
				}
			}
		}
	}
}

// Going back: a user who picks an older version keeps it, even though it is older than the installer's own
// apps, until they choose again or run a different installer.
func TestGoingBackToAnOlderVersionIsKept(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("old"), version: "v1.9.1"})
	if _, v, code := downloadApps(client(), base, "v1.9.1", dir, "v1.9.2", nil); code != "" || v != "v1.9.1" {
		t.Fatalf("download = %q, %q", v, code)
	}
	builtIn := fstest.MapFS{"payload/MBoost/MBoost.xml": {Data: []byte("built in")}}
	for installer, want := range map[string]string{"v1.9.2": "old payload/MBoost/MBoost.xml", "v1.9.3": "built in"} {
		fsys, _ := pickApps(builtIn, installer, dir)
		if data, _ := fs.ReadFile(fsys, "payload/MBoost/MBoost.xml"); string(data) != want {
			t.Errorf("installer %s uses %q, want %q", installer, data, want)
		}
	}
}

// A release that serves a different version than the one picked is refused (and nothing changes).
func TestAPackOfADifferentVersionThanPickedIsRefused(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.1"})
	if _, _, code := downloadApps(client(), base, "v1.9.0", dir, "v1.9.2", nil); code != "damaged" {
		t.Fatalf("code = %q", code)
	}
	if _, _, err := loadStoredPack(dir); err == nil {
		t.Fatal("a pack was stored")
	}
}

// "Built into this installer" removes the downloaded apps.
func TestChoosingTheBuiltInAppsRemovesTheDownloadedOnes(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	base, _ := serve(t, key, testPack{files: fullPackFiles("x"), version: "v1.9.3"})
	if _, _, code := downloadApps(client(), base, "", dir, "v1.9.2", nil); code != "" {
		t.Fatal(code)
	}
	if err := useBuiltInApps(dir); err != nil {
		t.Fatal(err)
	}
	builtIn := fstest.MapFS{"payload/MBoost/MBoost.xml": {Data: []byte("built in")}}
	if _, v := pickApps(builtIn, "v1.9.2", dir); v != "v1.9.2" {
		t.Fatalf("using %q", v)
	}
}

// The version list: full releases that have app files, newest first.
func TestTheVersionListHasOnlyReleasesWithAppFiles(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Write([]byte(`[
 {"tag_name":"v1.9.2","assets":[{"name":"ID6-App-Files.json"},{"name":"ID6-App-Files.json.sig"},{"name":"ID6-App-Files.zip"}]},
 {"tag_name":"v1.10.0","assets":[{"name":"ID6-App-Files.json"},{"name":"ID6-App-Files.json.sig"},{"name":"ID6-App-Files.zip"}]},
 {"tag_name":"v1.11.0","draft":true,"assets":[{"name":"ID6-App-Files.json"},{"name":"ID6-App-Files.json.sig"},{"name":"ID6-App-Files.zip"}]},
 {"tag_name":"v1.10.1-beta.1","prerelease":true,"assets":[{"name":"ID6-App-Files.json"},{"name":"ID6-App-Files.json.sig"},{"name":"ID6-App-Files.zip"}]},
 {"tag_name":"v1.9.0","assets":[{"name":"ID6.App.Installer.exe"}]},
 {"tag_name":"../x","assets":[{"name":"ID6-App-Files.json"},{"name":"ID6-App-Files.json.sig"},{"name":"ID6-App-Files.zip"}]}
]`))
	}))
	defer srv.Close()
	got, err := listAppVersions(client(), srv.URL)
	if err != nil || strings.Join(got, ",") != "v1.10.0,v1.9.2" {
		t.Fatalf("versions = %v, %v", got, err)
	}
}

// A newer release's list adds an app; going back to an older release takes it off the list again.
func TestAPackCanAddAnAppAndGoingBackRemovesIt(t *testing.T) {
	key := usePackKey(t)
	dir := t.TempDir()
	has := func(list []plugin, name string) bool {
		for _, a := range list {
			if a.name == name {
				return true
			}
		}
		return false
	}
	mnew := appEntry{Name: "MNew", Worker: "mnew-qnx", Slot: "230", Display: map[string]string{"en": "MNew"}}
	files := fullPackFiles("new")
	for _, f := range requiredAppFiles(mnew.plugin()) {
		files[f] = []byte("new")
	}
	newer, _ := serve(t, key, testPack{files: files, version: "v1.9.3", apps: append(append([]appEntry{}, builtInEntries...), mnew)})
	fsys, _, code := downloadApps(client(), newer, "", dir, "v1.9.2", nil)
	if code != "" || !has(packAppList(fsys), "MNew") || !has(packAppList(fsys), "MBoost") {
		t.Fatalf("newer pack: %q, %v", code, packAppList(fsys))
	}
	older, _ := serve(t, key, testPack{files: fullPackFiles("old"), version: "v1.9.1"})
	if fsys, _, code = downloadApps(client(), older, "v1.9.1", dir, "v1.9.2", nil); code != "" || has(packAppList(fsys), "MNew") {
		t.Fatalf("older pack: %q still lists MNew", code)
	}
	if list := packAppList(embeddedPayload); len(list) != len(builtInApps) {
		t.Fatalf("built-in apps: %d", len(list))
	}
}
