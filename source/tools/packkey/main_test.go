package main

import (
	"archive/zip"
	"bytes"
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func write(t *testing.T, root, rel, data string) {
	t.Helper()
	p := filepath.Join(root, filepath.FromSlash(rel))
	os.MkdirAll(filepath.Dir(p), 0o700)
	if err := os.WriteFile(p, []byte(data), 0o600); err != nil {
		t.Fatal(err)
	}
}

// new writes the private key once (never over an existing file) and prints the public key line.
func TestNewKeyIsWrittenOnceAndPrintsThePublicKey(t *testing.T) {
	keyFile := filepath.Join(t.TempDir(), "pack.key")
	var out bytes.Buffer
	if err := newKey(keyFile, &out); err != nil {
		t.Fatal(err)
	}
	priv, err := readKey(keyFile)
	if err != nil {
		t.Fatal(err)
	}
	pub := base64.StdEncoding.EncodeToString(priv.Public().(ed25519.PublicKey))
	if !strings.Contains(out.String(), `var packPublicKey = "`+pub+`"`) {
		t.Fatalf("printed %q", out.String())
	}
	if strings.Contains(out.String(), base64.StdEncoding.EncodeToString(priv.Seed())) {
		t.Fatal("the private key was printed")
	}
	if err := newKey(keyFile, io.Discard); err == nil {
		t.Fatal("an existing key file was overwritten")
	}
}

// pack writes the three release files: the zip of payload/ and third-party/, the list and its signature.
func TestPackWritesASignedListOfEveryFile(t *testing.T) {
	root, out := t.TempDir(), t.TempDir()
	write(t, root, "apps.json", testAppList)
	for _, f := range []string{"MBoost.manifest", "MBoost.xml", "MBoost_ALL_Images.zip", "MBoost_ALL_Texts.zip",
		"libMBoost.so", "mboost-qnx", "MBoost_screen.pak"} {
		write(t, root, "payload/MBoost/"+f, "xml")
	}
	write(t, root, "payload/tools/appinstaller-fileops", "ops")
	write(t, root, "third-party/Go-LICENSE", "licence")
	write(t, root, "source.go", "not packed")
	write(t, root, "web/looks/MBoost-Clean.jpg", "picture") // look pictures travel with the apps
	write(t, root, "web/app.js", "not packed")
	keyFile := filepath.Join(t.TempDir(), "pack.key")
	if err := newKey(keyFile, io.Discard); err != nil {
		t.Fatal(err)
	}
	priv, _ := readKey(keyFile)
	if err := makePack(root, "v1.9.1", priv, out); err != nil {
		t.Fatal(err)
	}
	js, _ := os.ReadFile(filepath.Join(out, "ID6-App-Files.json"))
	sig, _ := os.ReadFile(filepath.Join(out, "ID6-App-Files.json.sig"))
	z, _ := os.ReadFile(filepath.Join(out, "ID6-App-Files.zip"))
	if !ed25519.Verify(priv.Public().(ed25519.PublicKey), js, sig) {
		t.Fatal("signature does not verify")
	}
	var info struct {
		Format    int               `json:"format"`
		Version   string            `json:"version"`
		ZipSHA256 string            `json:"zip_sha256"`
		ZipSize   int64             `json:"zip_size"`
		Files     map[string]string `json:"files"`
		Apps      []map[string]any  `json:"apps"`
	}
	if err := json.Unmarshal(js, &info); err != nil {
		t.Fatal(err)
	}
	h := sha256.Sum256(z)
	if info.Format != 1 || info.Version != "v1.9.1" || info.ZipSHA256 != hex.EncodeToString(h[:]) || info.ZipSize != int64(len(z)) {
		t.Fatalf("list = %+v", info)
	}
	if len(info.Apps) != 1 || info.Apps[0]["name"] != "MBoost" || info.Apps[0]["slot"] != "224" {
		t.Fatalf("apps = %v", info.Apps)
	}
	want := map[string]string{"payload/tools/appinstaller-fileops": "ops", "third-party/Go-LICENSE": "licence",
		"payload/look-previews/MBoost-Clean.jpg": "picture"}
	for _, f := range []string{"MBoost.manifest", "MBoost.xml", "MBoost_ALL_Images.zip", "MBoost_ALL_Texts.zip",
		"libMBoost.so", "mboost-qnx", "MBoost_screen.pak"} {
		want["payload/MBoost/"+f] = "xml"
	}
	if len(info.Files) != len(want) {
		t.Fatalf("files = %v", info.Files)
	}
	zr, _ := zip.NewReader(bytes.NewReader(z), int64(len(z)))
	if len(zr.File) != len(want) {
		t.Fatalf("zip has %d files", len(zr.File))
	}
	for _, f := range zr.File {
		rc, _ := f.Open()
		data, _ := io.ReadAll(rc)
		rc.Close()
		fh := sha256.Sum256(data)
		if string(data) != want[f.Name] || info.Files[f.Name] != hex.EncodeToString(fh[:]) {
			t.Errorf("%s: %q, listed %s", f.Name, data, info.Files[f.Name])
		}
	}
}

const testAppList = `[{"name": "MBoost", "worker": "mboost-qnx", "slot": "224", "extras": ["MBoost_screen.pak"],
 "display": {"en": "MBoost"}}]`

// pack refuses a release whose app list names a file that is not in payload/, so no pack lists an app it lacks.
func TestPackRefusesAnAppWhoseFilesAreMissing(t *testing.T) {
	root, out := t.TempDir(), t.TempDir()
	write(t, root, "apps.json", testAppList)
	write(t, root, "payload/MBoost/MBoost.xml", "xml")
	write(t, root, "payload/tools/appinstaller-fileops", "ops")
	write(t, root, "third-party/Go-LICENSE", "licence")
	priv := ed25519.NewKeyFromSeed(make([]byte, ed25519.SeedSize))
	err := makePack(root, "v1.9.1", priv, out)
	if err == nil || !strings.Contains(err.Error(), "payload/MBoost/MBoost.manifest is missing") {
		t.Fatalf("err = %v", err)
	}
	if _, statErr := os.Stat(filepath.Join(out, "ID6-App-Files.json")); statErr == nil {
		t.Fatal("a pack was written")
	}
}

// sign (app languages, 2026-12-21): a language download's list (native/tools/make_lang_pack.py) gets its signature
// beside it, made with the same key as the app files.
func TestSignWritesTheFilesSignature(t *testing.T) {
	dir := t.TempDir()
	keyFile := filepath.Join(dir, "pack.key")
	if err := newKey(keyFile, io.Discard); err != nil {
		t.Fatal(err)
	}
	priv, _ := readKey(keyFile)
	list := filepath.Join(dir, "ID6-Lang-de.json")
	if err := os.WriteFile(list, []byte(`{"format":1}`), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := signFile(list, priv); err != nil {
		t.Fatal(err)
	}
	sig, err := os.ReadFile(list + ".sig")
	if err != nil || !ed25519.Verify(priv.Public().(ed25519.PublicKey), []byte(`{"format":1}`), sig) {
		t.Fatalf("signature %x, %v", sig, err)
	}
}
