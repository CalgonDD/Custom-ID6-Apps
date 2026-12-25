// packkey makes the owner's app-files signing key and the signed app files for a release (app downloads,
// docs/superpowers/specs/2026-12-14-app-downloads-design.md).
//
//	go run ./tools/packkey new KEYFILE      once: writes the private key (keep it outside git, never share it)
//	                                        and prints the line for appfiles_key.go
//	go run ./tools/packkey pack TAG OUTDIR  each release (tools/build_release.py): ID6-App-Files.zip/.json/.json.sig
//	                                        from payload/ and third-party/, signed with the key file named in the
//	                                        environment variable ID6_PACK_KEY
//	go run ./tools/packkey sign FILE        each release: FILE.sig for a language download's list
//	                                        (native/tools/make_lang_pack.py), same key
package main

import (
	"archive/zip"
	"bytes"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"
)

func main() {
	var err error
	switch {
	case len(os.Args) == 3 && os.Args[1] == "new":
		err = newKey(os.Args[2], os.Stdout)
	case len(os.Args) == 4 && os.Args[1] == "pack":
		var priv ed25519.PrivateKey
		if priv, err = readKey(os.Getenv("ID6_PACK_KEY")); err == nil {
			err = makePack(".", os.Args[2], priv, os.Args[3])
		}
	case len(os.Args) == 3 && os.Args[1] == "sign":
		var priv ed25519.PrivateKey
		if priv, err = readKey(os.Getenv("ID6_PACK_KEY")); err == nil {
			err = signFile(os.Args[2], priv)
		}
	default:
		err = errors.New("usage: packkey new KEYFILE | packkey pack TAG OUTDIR | packkey sign FILE (key file in ID6_PACK_KEY)")
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "packkey:", err)
		os.Exit(1)
	}
}

// signFile writes file.sig: the Ed25519 signature of the file's exact bytes.
func signFile(file string, priv ed25519.PrivateKey) error {
	data, err := os.ReadFile(file)
	if err != nil {
		return err
	}
	return os.WriteFile(file+".sig", ed25519.Sign(priv, data), 0o644)
}

// newKey writes a new private key to keyFile (never over an existing file) and prints only the public key.
func newKey(keyFile string, out io.Writer) error {
	pub, priv, err := ed25519.GenerateKey(rand.Reader)
	if err != nil {
		return err
	}
	f, err := os.OpenFile(keyFile, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0o600)
	if err != nil {
		return fmt.Errorf("not overwriting %s: %w", keyFile, err)
	}
	if _, err := f.WriteString(base64.StdEncoding.EncodeToString(priv.Seed()) + "\n"); err != nil {
		f.Close()
		return err
	}
	if err := f.Close(); err != nil {
		return err
	}
	_, err = fmt.Fprintf(out, "Private key written to %s. Keep it safe and outside git.\n"+
		"Put this line in source/appfiles_key.go:\nvar packPublicKey = %q\n", keyFile, base64.StdEncoding.EncodeToString(pub))
	return err
}

func readKey(keyFile string) (ed25519.PrivateKey, error) {
	if keyFile == "" {
		return nil, errors.New("no key file (set ID6_PACK_KEY)")
	}
	data, err := os.ReadFile(keyFile)
	if err != nil {
		return nil, err
	}
	seed, err := base64.StdEncoding.DecodeString(strings.TrimSpace(string(data)))
	if err != nil || len(seed) != ed25519.SeedSize {
		return nil, errors.New("not a packkey key file: " + keyFile)
	}
	return ed25519.NewKeyFromSeed(seed), nil
}

// makePack zips root's payload/ and third-party/ (paths relative to root, forward slashes), lists every file's
// SHA-256 and root's apps.json (the app list, source/applist.go) and signs the list. It refuses an app list that
// names a file payload/ does not have.
func makePack(root, tag string, priv ed25519.PrivateKey, outDir string) error {
	var names []string
	for _, top := range []string{"payload", "third-party"} {
		err := filepath.WalkDir(filepath.Join(root, top), func(p string, d fs.DirEntry, err error) error {
			if err != nil || d.IsDir() {
				return err
			}
			rel, err := filepath.Rel(root, p)
			names = append(names, filepath.ToSlash(rel))
			return err
		})
		if err != nil {
			return err
		}
	}
	// The looks' pictures for the installer's page travel with the apps, so an installer older than the apps still
	// has a picture of every look (v2.1.0 with the v2.1.1 apps showed 24 grey cards).
	from := map[string]string{}
	pictures, _ := filepath.Glob(filepath.Join(root, "web", "looks", "*.jpg"))
	for _, p := range pictures {
		name := "payload/look-previews/" + filepath.Base(p)
		names, from[name] = append(names, name), p
	}
	sort.Strings(names)
	appList, err := checkedAppList(root, names)
	if err != nil {
		return err
	}
	files := map[string]string{}
	var zbuf bytes.Buffer
	zw := zip.NewWriter(&zbuf)
	for _, name := range names {
		src := from[name]
		if src == "" {
			src = filepath.Join(root, filepath.FromSlash(name))
		}
		data, err := os.ReadFile(src)
		if err != nil {
			return err
		}
		w, err := zw.Create(name)
		if err != nil {
			return err
		}
		if _, err := w.Write(data); err != nil {
			return err
		}
		h := sha256.Sum256(data)
		files[name] = hex.EncodeToString(h[:])
	}
	if err := zw.Close(); err != nil {
		return err
	}
	zh := sha256.Sum256(zbuf.Bytes())
	js, err := json.MarshalIndent(map[string]any{"format": 1, "version": tag, "zip_sha256": hex.EncodeToString(zh[:]),
		"zip_size": zbuf.Len(), "files": files, "apps": appList}, "", " ")
	if err != nil {
		return err
	}
	if err := os.MkdirAll(outDir, 0o755); err != nil {
		return err
	}
	for name, data := range map[string][]byte{"ID6-App-Files.zip": zbuf.Bytes(), "ID6-App-Files.json": js,
		"ID6-App-Files.json.sig": ed25519.Sign(priv, js)} {
		if err := os.WriteFile(filepath.Join(outDir, name), data, 0o644); err != nil {
			return err
		}
	}
	return nil
}

// checkedAppList is root's apps.json, as is, once every app's files are among names. (The installer checks each
// entry again; this only stops a release from listing an app it does not carry.)
func checkedAppList(root string, names []string) (json.RawMessage, error) {
	data, err := os.ReadFile(filepath.Join(root, "apps.json"))
	if err != nil {
		return nil, err
	}
	var entries []struct {
		Name, Worker string
		Extras       []string
	}
	if err := json.Unmarshal(data, &entries); err != nil {
		return nil, fmt.Errorf("apps.json: %w", err)
	}
	have := map[string]bool{}
	for _, n := range names {
		have[n] = true
	}
	for _, e := range entries {
		for _, f := range append([]string{e.Name + ".manifest", e.Name + ".xml", e.Name + "_ALL_Images.zip",
			e.Name + "_ALL_Texts.zip", "lib" + e.Name + ".so", e.Worker}, e.Extras...) {
			if !have["payload/"+e.Name+"/"+f] {
				return nil, fmt.Errorf("apps.json lists %s but payload/%s/%s is missing", e.Name, e.Name, f)
			}
		}
	}
	return json.RawMessage(data), nil
}
