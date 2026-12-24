package main

// MxDrive (design docs/superpowers/specs/2026-12-15-mxdrive-design.md): staged like the other full-screen apps, its
// accepted warning removed on uninstall, and Pull diagnostics only ever reads.

import (
	"regexp"
	"slices"
	"strings"
	"testing"
)

func TestMxDriveStaged(t *testing.T) {
	app := appsNamed(t, "MxDrive")[0]
	if app.worker != "mxdrive-qnx" || app.connector != "208" || !slices.Contains(app.extras, "dash-screen-qnx") ||
		!slices.Contains(app.extras, "MxDrive_screen.pak") {
		t.Fatalf("MxDrive row: %+v", app)
	}
	for _, f := range []string{"MxDrive-accepted", "MxDrive-accepted.tmp"} {
		if !slices.Contains(appExtraFiles["MxDrive"], f) {
			t.Fatalf("MxDrive uninstall misses %s: %v", f, appExtraFiles["MxDrive"])
		}
	}
}

func TestMxDriveDiagnosticsOnlyRead(t *testing.T) {
	for _, s := range diagSections {
		if s.key != "mxdrive" {
			continue
		}
		runs := regexp.MustCompile(`"\$worker" [^\n]*`).FindAllString(s.script, -1)
		if len(runs) != 2 {
			t.Fatalf("want the OBD and the MOST read: %q", runs)
		}
		for _, r := range runs {
			if !strings.HasSuffix(r, " --status 2>&1") {
				t.Fatalf("diagnostics must only read: %q", r)
			}
		}
		if strings.Contains(s.script, "--rear") || strings.Contains(s.script, "--xdrive") {
			t.Fatal("diagnostics must never switch")
		}
		return
	}
	t.Fatal(`no "mxdrive" diagnostics section`)
}
