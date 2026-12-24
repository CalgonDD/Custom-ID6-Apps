//go:build !android || withapps

package main

import (
	"archive/zip"
	"bytes"
	"io/fs"
	"os"
	"path/filepath"
	"testing"
)

// The installer carries its app files compressed (owner 2026-12-22: M Apps in every look took them to 519 MB):
// payload.zip, written by tools/stage_payload.py, must hold exactly the staged payload folder, compressed, and the
// installer must read files and folders from it as it did from the folder.
func TestAppFilesAreCarriedCompressed(t *testing.T) {
	archive, err := zip.NewReader(bytes.NewReader(payloadZip), int64(len(payloadZip)))
	if err != nil {
		t.Fatal(err)
	}
	var whole, files int
	for _, f := range archive.File {
		if f.Method != zip.Deflate {
			t.Fatalf("%s is not compressed", f.Name)
		}
		disk, err := os.ReadFile(filepath.FromSlash(f.Name))
		if err != nil {
			t.Fatalf("%s is in payload.zip but not staged; stage again (%v)", f.Name, err)
		}
		packed, err := fs.ReadFile(embeddedPayload, f.Name)
		if err != nil || !bytes.Equal(packed, disk) {
			t.Fatalf("%s: payload.zip differs from the staged file; stage again (%v)", f.Name, err)
		}
		whole += len(disk)
		files++
	}
	staged := 0
	_ = filepath.WalkDir("payload", func(_ string, d fs.DirEntry, _ error) error {
		if d != nil && !d.IsDir() {
			staged++
		}
		return nil
	})
	if files != staged || files < 300 {
		t.Fatalf("payload.zip holds %d files, the staged payload %d; stage again", files, staged)
	}
	if len(payloadZip) > whole*6/10 {
		t.Fatalf("payload.zip is %d MB for %d MB of app files: not worth it", len(payloadZip)>>20, whole>>20)
	}
	looks, err := fs.ReadDir(embeddedPayload, looksDir+"MApps")
	if err != nil || len(looks) < 20 {
		t.Fatalf("folders must list as before: %d, %v", len(looks), err)
	}
	if info, err := fs.Stat(embeddedPayload, "payload/MShift/MShift.xml"); err != nil || info.Size() == 0 {
		t.Fatalf("files must stat as before: %v", err)
	}
}
