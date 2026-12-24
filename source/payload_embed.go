//go:build !android || withapps

package main

import (
	"archive/zip"
	"bytes"
	_ "embed"
	"io/fs"
)

// The apps this installer carries (the Android app carries none: android_noapps.go), compressed: payload.zip is the
// staged payload folder as tools/stage_payload.py packs it (owner 2026-12-22: with M Apps in every look the folder
// is 519 MB). A file is unpacked each time it is read.
//
//go:embed payload.zip
var payloadZip []byte

var embeddedPayload fs.FS = openPayload()

func openPayload() fs.FS {
	archive, err := zip.NewReader(bytes.NewReader(payloadZip), int64(len(payloadZip)))
	if err != nil {
		panic("this installer's app files are damaged (payload.zip: " + err.Error() + "); download the installer again")
	}
	return archive
}
