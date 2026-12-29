package main

import (
	"strings"
	"testing"
)

// A diagnostics pull (2026-12-23): with M Apps there is no Plugins/MStrobe, so all three sections said "MStrobe is not
// installed" and the car's lighting modules were never read. M Apps carries the same worker and gateway-ip.txt.
func TestMStrobeDiagnosticsFindTheWorkerInsideMApps(t *testing.T) {
	seen := 0
	for _, s := range diagSections {
		if s.key != "lighting" && s.key != "modules" && s.key != "vehicle" {
			continue
		}
		seen++
		if !strings.Contains(s.script, `test -d "$dir" || dir="`+root+`/Plugins/MApps"`) {
			t.Fatalf("%s looks only in Plugins/MStrobe:\n%.300s", s.key, s.script)
		}
	}
	if seen != 3 {
		t.Fatal(seen)
	}
}
