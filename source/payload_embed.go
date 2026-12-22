//go:build !android || withapps

package main

import "embed"

// The apps this installer carries (the Android app carries none: android.go).
//
//go:embed payload
var embeddedPayload embed.FS
