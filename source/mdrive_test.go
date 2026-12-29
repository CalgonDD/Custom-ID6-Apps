package main

// MDrive (2026-12-15): staged like the other full-screen apps, its
// own copy of MBoost's collector as its worker, its settings removed on uninstall.

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
)

func TestMDriveStaged(t *testing.T) {
	app := appsNamed(t, "MDrive")[0]
	if app.worker != "mboost-collector-qnx" || app.connector != "207" || !slices.Contains(app.extras, "dash-screen-qnx") ||
		!slices.Contains(app.extras, "MDrive_screen.pak") {
		t.Fatalf("MDrive row: %+v", app)
	}
	if displayName("MDrive") == "MDrive" {
		t.Fatal("MDrive has no display name")
	}
	for _, f := range []string{"MDrive-units", "MDrive-units.tmp", "MDrive-sport", "MDrive-sport.tmp", "MDrive-sport-top", "MDrive-sport-top.tmp", "MDrive-health-log.txt", "MDrive-health-log.txt.previous", "MDrive-logs"} {
		if !slices.Contains(appExtraFiles["MDrive"], f) {
			t.Fatalf("MDrive uninstall misses %s: %v", f, appExtraFiles["MDrive"])
		}
	}
	if err := tuneAppsAllowed(appsNamed(t, "MDrive"), false); err != nil {
		t.Fatalf("MDrive needs the tune tick: %v", err)
	}
}

func TestMDriveDiagnosticsShowRecordings(t *testing.T) {
	var script string
	for _, sec := range diagSections {
		if sec.key == "mdrive" {
			script = sec.script
		}
	}
	if !strings.Contains(script, "/MDrive-logs") || !strings.Contains(script, "bs=1048576 count=2") ||
		strings.Contains(script, "rm ") || strings.Contains(script, "$worker") {
		t.Fatalf("mdrive section must only list and print the newest recording:\n%s", script)
	}
	if !strings.Contains(script, "/MDrive-health-log.txt.previous ") || !strings.Contains(script, "/MDrive-health-log.txt;") {
		t.Fatalf("mdrive section must print the Engine Health log:\n%s", script)
	}
}

// Every kept recording comes back (2026-12-24: two were made, only the newest was in the report). The older
// ones are a section of their own: a slow line that cuts it off still leaves the newest, and Save Diagnostics'
// 3 MB snapshot does not fill up with them.
func TestDiagnosticsBringBackTheOlderMDriveRecordings(t *testing.T) {
	logs := filepath.Join(t.TempDir(), "MDrive-logs")
	run := func() string {
		for _, sec := range diagSections {
			if sec.key == "mdriveolder" {
				script := strings.ReplaceAll(sec.script, root+"/MDrive-logs", filepath.ToSlash(logs))
				out, err := exec.Command("sh", "-c", script).CombinedOutput()
				if err != nil {
					t.Fatalf("%v\n%s", err, out)
				}
				return string(out)
			}
		}
		t.Fatal("no section for the older recordings")
		return ""
	}
	if out := run(); !strings.Contains(out, "(no older recordings)") {
		t.Fatalf("no folder:\n%s", out)
	}
	if err := os.MkdirAll(logs, 0o755); err != nil {
		t.Fatal(err)
	}
	for i := 1; i <= 5; i++ {
		name := filepath.Join(logs, fmt.Sprintf("drive-%d.csv", i))
		if err := os.WriteFile(name, []byte(fmt.Sprintf("row-of-%d\n", i)), 0o644); err != nil {
			t.Fatal(err)
		}
		when := time.Unix(1_700_000_000+int64(i)*60, 0)
		if err := os.Chtimes(name, when, when); err != nil {
			t.Fatal(err)
		}
	}
	out := run()
	for i := 1; i <= 4; i++ {
		if strings.Count(out, fmt.Sprintf("row-of-%d", i)) != 1 {
			t.Fatalf("recording %d missing:\n%s", i, out)
		}
	}
	if strings.Contains(out, "row-of-5") {
		t.Fatalf("the newest is in the section before:\n%s", out)
	}
	if slices.Contains(saveDiagPass1, "mdriveolder") || slices.Contains(saveDiagPass2, "mdriveolder") {
		t.Fatal("the older recordings would fill the car's snapshot")
	}
}
