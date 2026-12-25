package main

// MDrive's Tyres view (MTyres until 2026-12-21, owner: "merge MTyres into MDrive"): its tyre reader ships inside MDrive,
// its units file is removed on uninstall, and Pull diagnostics runs one read-only tyre read. Since 2026-12-25 (owner:
// "As well as it being in MDrive I want a individual MTyres app") MTyres is an app again, the same view alone: it ships
// its own reader and collector and has its own settings file.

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
}

func TestMTyresIsAnAppOfItsOwn(t *testing.T) {
	app := appsNamed(t, "MTyres")[0]
	if app.worker != "mboost-collector-qnx" || app.connector != "211" ||
		!slices.Equal(app.extras, []string{"dash-screen-qnx", "MTyres_screen.pak", "mtyres-qnx"}) {
		t.Fatalf("MTyres row: %+v", app)
	}
	if !slices.Equal(appExtraFiles["MTyres"], []string{"MTyres-units", "MTyres-units.tmp"}) {
		t.Fatalf("MTyres uninstall files: %v", appExtraFiles["MTyres"])
	}
	if displayName("MTyres") == "MTyres" || !slices.Contains(accentApps, "MTyres") {
		t.Fatal("MTyres has no display name or is not an accent app")
	}
	if got := string(mBrandedName.ReplaceAll([]byte("MTyres"), []byte("$1$2"))); got != "Tyres" {
		t.Fatalf("MTyres without the M reads %q", got)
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
	if !strings.Contains(script, "Plugins/MDrive") || !strings.Contains(script, "MDrive-tyre-units") ||
		!strings.Contains(script, "Plugins/MTyres") || !strings.Contains(script, "MTyres-units") {
		t.Fatalf("the tyre section must read MDrive's or MTyres' reader and both units files:\n%s", script)
	}
	runs := regexp.MustCompile(`(?m)^\s*(?:LD_LIBRARY_PATH=\S+ )?"\$worker"[^\n]*`).FindAllString(script, -1)
	if len(runs) != 1 || !strings.HasSuffix(strings.TrimSuffix(runs[0], " 2>&1"), "--once") {
		t.Fatalf("diagnostics must run the worker only with --once: %q", runs)
	}
}
