package main

// MHybrid (design docs/superpowers/specs/2026-12-10-mhybrid-design.md): staged like the other full-screen apps,
// its files removed on uninstall, a read-only probe in Pull diagnostics, and no tune confirmation.

import (
	"regexp"
	"slices"
	"strings"
	"testing"
)

func TestMHybridStaged(t *testing.T) {
	app := appsNamed(t, "MHybrid")[0]
	if app.worker != "mhybrid-qnx" || app.connector != "244" ||
		!slices.Contains(app.extras, "dash-screen-qnx") || !slices.Contains(app.extras, "MHybrid_screen.pak") {
		t.Fatalf("MHybrid row: %+v", app)
	}
	if displayName("MHybrid") == "MHybrid" {
		t.Fatal("MHybrid has no display name")
	}
}

func TestMHybridUninstallFiles(t *testing.T) {
	for _, f := range []string{"MHybrid-tiles", "MHybrid-units", "MHybrid-poll", "MHybrid-log.txt",
		"MHybrid-tiles.tmp", "MHybrid-units.tmp", "MHybrid-poll.tmp"} {
		if !slices.Contains(appExtraFiles["MHybrid"], f) {
			t.Fatalf("MHybrid uninstall misses %s: %v", f, appExtraFiles["MHybrid"])
		}
	}
}

func TestMHybridDiagnosticsProbe(t *testing.T) {
	var script string
	for _, s := range diagSections {
		if s.key == "mhybrid" {
			script = s.script
		}
	}
	if script == "" {
		t.Fatal(`no "mhybrid" diagnostics section`)
	}
	if !strings.Contains(script, `"$worker" --host "$gateway" --probe`) || !strings.Contains(script, `"$worker" --most --probe`) ||
		!strings.Contains(script, "MHybrid-log.txt") {
		t.Fatalf("probe lines missing:\n%s", script)
	}
	// Only the two probes: no other way of running the worker from diagnostics.
	for _, m := range regexp.MustCompile(`(?m)^\s*(?:LD_LIBRARY_PATH=\S+ )?"\$worker"[^\n]*`).FindAllString(script, -1) {
		if !strings.HasSuffix(strings.TrimSuffix(m, " 2>&1"), "--probe") {
			t.Fatalf("diagnostics runs the worker another way: %s", m)
		}
	}
}

func TestMHybridNotATuneApp(t *testing.T) {
	if slices.Contains(tuneApps, "MHybrid") {
		t.Fatal("MHybrid is in tuneApps")
	}
	if err := tuneAppsAllowed(appsNamed(t, "MHybrid"), false); err != nil {
		t.Fatalf("MHybrid needs the tune tick: %v", err)
	}
}
