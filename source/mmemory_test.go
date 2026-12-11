package main

// M Memory (preview, design docs/superpowers/specs/2026-12-11-mmemory-design.md): staged like the other full-screen
// apps, its log removed on uninstall and collected by Pull diagnostics, never part of the empty "all apps" choice
// (F-series M car testers only), and Pull diagnostics never starts its worker.

import (
	"slices"
	"strings"
	"testing"
)

func TestMMemoryStaged(t *testing.T) {
	app := appsNamed(t, "MMemory")[0]
	if app.worker != "mmemory-qnx" || app.connector != "245" ||
		!slices.Contains(app.extras, "dash-screen-qnx") || !slices.Contains(app.extras, "MMemory_screen.pak") {
		t.Fatalf("MMemory row: %+v", app)
	}
	if d := displayName("MMemory"); !strings.HasPrefix(d, "M Memory (preview)") || !strings.Contains(d, "F-series M cars") {
		t.Fatalf("MMemory display name: %q", d)
	}
}

func TestMMemoryUninstallFiles(t *testing.T) {
	for _, f := range []string{"MMemory-log.txt", "MMemory-log.txt.previous"} {
		if !slices.Contains(appExtraFiles["MMemory"], f) {
			t.Fatalf("MMemory uninstall misses %s: %v", f, appExtraFiles["MMemory"])
		}
	}
}

func TestMMemoryDiagnostics(t *testing.T) {
	var title, script string
	for _, s := range diagSections {
		if s.key == "mmemory" {
			title, script = s.label, s.script
		}
	}
	if title != "M Memory: M Drive recording (read-only)" {
		t.Fatalf(`no "mmemory" diagnostics section, or its title is %q`, title)
	}
	if !strings.Contains(script, "MMemory-log.txt.previous") || !strings.Contains(script, "/MMemory-log.txt;") {
		t.Fatalf("log files missing:\n%s", script)
	}
	if strings.Contains(script, "mmemory-qnx --") || strings.Contains(script, `"$worker"`) {
		t.Fatalf("diagnostics runs the worker:\n%s", script)
	}
}

func TestMMemoryNotInAllApps(t *testing.T) {
	all, err := selectedApps(nil)
	if err != nil {
		t.Fatal(err)
	}
	for _, app := range all {
		if app.name == "MMemory" {
			t.Fatal("MMemory is in the empty (all apps) choice")
		}
	}
	if _, err := selectedApps([]string{"MMemory"}); err != nil {
		t.Fatalf("MMemory cannot be ticked: %v", err)
	}
}
