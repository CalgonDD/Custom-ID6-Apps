package main

// Save Diagnostics (docs/superpowers/specs/2026-12-12-save-diagnostics-design.md): staged like the other full-screen
// apps with the generated script as its worker, its snapshots folder removed on uninstall, and a pull tick box that
// copies the finished snapshots whole and never changes anything on the car.

import (
	"os"
	"slices"
	"strings"
	"testing"
)

func TestSaveDiagStaged(t *testing.T) {
	app := appsNamed(t, "SaveDiag")[0]
	if app.worker != "savediag-snapshot.sh" || app.connector != "203" ||
		!slices.Contains(app.extras, "dash-screen-qnx") || !slices.Contains(app.extras, "SaveDiag_screen.pak") {
		t.Fatalf("SaveDiag row: %+v", app)
	}
	if d := displayName("SaveDiag"); !strings.HasPrefix(d, "Save Diagnostics") {
		t.Fatalf("SaveDiag display name: %q", d)
	}
	all, err := selectedApps(nil)
	if err != nil {
		t.Fatal(err)
	}
	if !slices.ContainsFunc(all, func(p plugin) bool { return p.name == "SaveDiag" }) {
		t.Fatal("Save Diagnostics is not in the empty (all apps) choice")
	}
}

func TestSaveDiagUninstallRemovesTheSnapshots(t *testing.T) {
	if !slices.Contains(appExtraFiles["SaveDiag"], "SaveDiag") {
		t.Fatalf("uninstall leaves the snapshots folder: %v", appExtraFiles["SaveDiag"])
	}
}

func TestSaveDiagPullSection(t *testing.T) {
	var label, script string
	for _, s := range diagSections {
		if s.key == "savediag" {
			label, script = s.label, s.script
		}
	}
	if label != "Saved snapshots from Save Diagnostics" {
		t.Fatalf(`no "savediag" pull section, or its label is %q`, label)
	}
	if strings.Contains(script, "savediag-snapshot.sh") || strings.Contains(script, "rm ") {
		t.Fatalf("the pull section runs the snapshot or deletes:\n%s", script)
	}
	if slices.Contains(saveDiagPass1, "savediag") || slices.Contains(saveDiagPass2, "savediag") {
		t.Fatal("a snapshot must not copy older snapshots into itself")
	}
}

type snapRunner struct {
	list string
	cmds []string
}

func (r *snapRunner) run(cmd string, _ []byte, _ int) ([]byte, error) {
	r.cmds = append(r.cmds, cmd)
	if strings.HasPrefix(cmd, "cat ") {
		return []byte("contents of " + strings.TrimPrefix(cmd, "cat ")), nil
	}
	return []byte(r.list), nil
}

func TestSaveDiagFetchCopiesFinishedSnapshotsOnly(t *testing.T) {
	dir := "/var/opt/hmi/data/ID5/SaveDiag/snapshots/"
	r := &snapRunner{list: dir + "snapshot-20261212-143200.txt\n" + dir + "snapshot-20261212-150000.txt.part\n" +
		dir + "evil;rm -rf.txt\n" + dir + "snapshot-20261211-101000.txt\n"}
	got, failed, err := fetchSaveDiagSnapshots(r)
	if err != nil {
		t.Fatal(err)
	}
	if len(got) != 2 || string(got["snapshot-20261212-143200.txt"]) != "contents of "+dir+"snapshot-20261212-143200.txt" ||
		got["snapshot-20261211-101000.txt"] == nil {
		t.Fatalf("fetched %v", got)
	}
	if len(failed) != 1 || !strings.Contains(failed[0], "evil") {
		t.Fatalf("failed %v", failed)
	}
	for _, c := range r.cmds {
		if strings.Contains(c, "rm ") || strings.Contains(c, "mv ") || strings.Contains(c, ".part") && strings.HasPrefix(c, "cat ") {
			t.Fatalf("the pull changed the car or read a .part: %q", c)
		}
	}
}

func TestSaveDiagScriptIsStagedAsAShellScript(t *testing.T) {
	b, err := os.ReadFile("tools/stage_payload.py")
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(b), `("SaveDiag", "savediag-snapshot.sh", "203")`) {
		t.Fatal("stage_payload.py does not stage Save Diagnostics")
	}
}

// The snapshots are a folder: a failed uninstall must put it back like the other apps' files.
func TestSaveDiagUninstallRollbackRestoresTheFolder(t *testing.T) {
	script := string(uninstallScript("/tmp/tx", appsNamed(t, "SaveDiag")))
	if !strings.Contains(script, `test -e "$file" || continue`) || strings.Contains(script, `test -f "$file" || continue`) {
		t.Fatal("rollback skips folders kept in settings-<app>")
	}
}
