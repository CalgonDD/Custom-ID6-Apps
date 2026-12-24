package main

// MDrive's Tyres view (MTyres until 2026-12-21, owner: "merge MTyres into MDrive"): its tyre reader ships inside MDrive,
// its units file is removed on uninstall, and Pull diagnostics runs one read-only tyre read. MTyres is no app of its own.

import (
	"regexp"
	"slices"
	"strings"
	"testing"
)

func TestMDriveShipsTheTyreReader(t *testing.T) {
	app := appsNamed(t, "MDrive")[0]
	if !slices.Contains(app.extras, "mtyres-qnx") {
		t.Fatalf("MDrive must ship mtyres-qnx: %+v", app)
	}
	for _, f := range []string{"MDrive-tyre-units", "MDrive-tyre-units.tmp"} {
		if !slices.Contains(appExtraFiles["MDrive"], f) {
			t.Fatalf("MDrive uninstall misses %s: %v", f, appExtraFiles["MDrive"])
		}
	}
	if _, err := selectedApps([]string{"MTyres"}); err == nil {
		t.Fatal("MTyres is a page of MDrive now, not an app")
	}
}

func TestMDriveTyreDiagnosticsOnlyReadsOnce(t *testing.T) {
	var script string
	for _, s := range diagSections {
		if s.key == "mtyres" {
			script = s.script
		}
	}
	if script == "" {
		t.Fatal(`no "mtyres" diagnostics section`)
	}
	if !strings.Contains(script, "Plugins/MDrive") || !strings.Contains(script, "MDrive-tyre-units") {
		t.Fatalf("the tyre section must read MDrive's reader and units:\n%s", script)
	}
	runs := regexp.MustCompile(`(?m)^\s*(?:LD_LIBRARY_PATH=\S+ )?"\$worker"[^\n]*`).FindAllString(script, -1)
	if len(runs) != 1 || !strings.HasSuffix(strings.TrimSuffix(runs[0], " 2>&1"), "--once") {
		t.Fatalf("diagnostics must run the worker only with --once: %q", runs)
	}
}
