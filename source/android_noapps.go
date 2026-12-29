//go:build android && !withapps

package main

import "embed"

// The Android app carries no apps; it installs the ones it downloads (appfiles.go). A test build can carry them
// (tag withapps, payload_embed.go), to try apps on a phone before they are released.
var embeddedPayload embed.FS

func init() { carriesApps = false }
