package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// MService's app diagnostics (2026-12-08): the worker log (rotated and current), the job marker and the trace lines
// come back, on a unit without ls or printf (shellFixture), and an app that was never opened says so.
func TestMServiceAppDiagnostics(t *testing.T) {
	var section diagSection
	for _, s := range diagSections {
		if s.key == "mserviceapp" {
			section = s
		}
	}
	if section.key == "" {
		t.Fatal(`no "mserviceapp" diagnostics section`)
	}
	empty := t.TempDir()
	out, err := (shellFixture{dir: empty}).run(diagnosticsScript(section), nil, 1<<20)
	if err != nil {
		t.Fatalf("script: %v\n%s", err, out)
	}
	if !strings.Contains(string(out), "MService has not been opened yet") {
		t.Fatalf("missing the not-opened note:\n%s", out)
	}

	dir := t.TempDir()
	if err := os.MkdirAll(filepath.Join(dir, "MServiceData"), 0700); err != nil {
		t.Fatal(err)
	}
	for name, text := range map[string]string{
		"MService-log.txt.previous":        "old-log-line\n",
		"MService-log.txt":                 "write: > 31 01 A0 80\n",
		"MServiceData/job.txt":             "copy c1765200000-w-1.bin\n",
		"MServiceData/c1765200000-w-1.bin": "x",
		"MServiceData/date-format":         "US\n",
		"HMI-apps-trace.txt":               "1 2 MService press=70\n1 2 MCodes tick\n",
	} {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0600); err != nil {
			t.Fatal(err)
		}
	}
	out, err = (shellFixture{dir: dir}).run(diagnosticsScript(section), nil, 1<<20)
	if err != nil {
		t.Fatalf("script: %v\n%s", err, out)
	}
	text := string(out)
	for _, want := range []string{"old-log-line", "write: > 31 01 A0 80", "copy c1765200000-w-1.bin",
		"c1765200000-w-1.bin", "MService press=70", "-- date-format (the Date: UK / US tile on the date page) --\nUS\n"} {
		if !strings.Contains(text, want) {
			t.Fatalf("missing %q:\n%s", want, text)
		}
	}
	if strings.Contains(text, "MCodes tick") {
		t.Fatalf("other apps' trace lines in the MService section:\n%s", text)
	}
}
