package main

// Firmware profiles (installer-profiles.json). Each
// entry is the SHA-256 pair of the car's libAppFramework.A.so and libCoreFramework.A.so. A car is accepted when
// both of its framework files match an approved pair, whatever firmware name it reports; "capture_only" pairs are
// recognised but not installed.

import (
	_ "embed"
	"encoding/json"
)

//go:embed installer-profiles.json
var profileData []byte

var profiles, captureOnly = readProfiles(profileData)

func readProfiles(data []byte) (map[string]frameworkPair, map[string]bool) {
	var rows map[string]struct {
		App, Core   string
		CaptureOnly bool `json:"capture_only"`
	}
	if err := json.Unmarshal(data, &rows); err != nil {
		panic(err)
	}
	pairs := make(map[string]frameworkPair, len(rows))
	pending := make(map[string]bool)
	for version, row := range rows {
		pairs[version] = frameworkPair{row.App, row.Core}
		if row.CaptureOnly {
			pending[version] = true
		}
	}
	return pairs, pending
}

// approvedFrameworkPair: two exact framework matches identify an approved ABI even when the car reports a
// different firmware label.
func approvedFrameworkPair(actual frameworkPair) bool {
	for version, pair := range profiles {
		if !captureOnly[version] && pair == actual {
			return true
		}
	}
	return false
}
