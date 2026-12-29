//go:build offlinelang

package main

import (
	"embed"
	"io/fs"
	"strings"
)

// The offline installer (tools/build_release.py --offline): the normal one with one language's signed download
// inside, exactly as it is in the release, for people who cannot reach GitHub.
//
//go:embed offline/ID6-Lang-*
var offlineEmbed embed.FS

func init() {
	offlineFiles, _ = fs.Sub(offlineEmbed, "offline")
	zips, _ := fs.Glob(offlineFiles, "*.zip")
	offlineLanguage = strings.TrimSuffix(strings.TrimPrefix(zips[0], "ID6-Lang-"), ".zip")
}
