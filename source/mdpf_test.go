package main

// MDPF (design docs/superpowers/specs/2026-12-16-mdpf-design.md): staged like the other full-screen apps, the values
// saved before a new-filter reset survive an uninstall, and Pull diagnostics only ever reads.

import (
	"regexp"
	"slices"
	"strings"
	"testing"
)

func TestMDPFStaged(t *testing.T) {
	app := appsNamed(t, "MDPF")[0]
	if app.worker != "mdpf-qnx" || app.connector != "209" || !slices.Contains(app.extras, "dash-screen-qnx") ||
		!slices.Contains(app.extras, "MDPF_screen.pak") {
		t.Fatalf("MDPF row: %+v", app)
	}
	if slices.Contains(appExtraFiles["MDPF"], "MDPF-saved.txt") {
		t.Fatal("uninstalling must keep the saved filter values")
	}
}

func TestMDPFDiagnosticsOnlyRead(t *testing.T) {
	for _, s := range diagSections {
		if s.key != "mdpf" {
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
		if strings.Contains(s.script, "--start") || strings.Contains(s.script, "--filter") || strings.Contains(s.script, "--cancel") {
			t.Fatal("diagnostics must never send a command")
		}
		return
	}
	t.Fatal(`no "mdpf" diagnostics section`)
}
