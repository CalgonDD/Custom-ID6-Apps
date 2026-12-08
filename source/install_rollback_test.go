package main

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

type disconnectAfterUninstall struct {
	base      shellFixture
	done      bool
	followups int
}

func (r *disconnectAfterUninstall) run(command string, input []byte, limit int) ([]byte, error) {
	if r.done {
		r.followups++
		return nil, errors.New("simulated SSH disconnect after uninstall script success")
	}
	out, err := r.base.run(command, input, limit)
	if command == "/bin/sh -s" && strings.Contains(string(input), "Uninstall received a stop signal") {
		r.done = true
	}
	return out, err
}

func TestSelectiveUninstallFinishesBeforeAnyFollowupSSH(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MBoost")
	testPlugin(t, dir, "MShift")
	r := &disconnectAfterUninstall{base: shellFixture{dir: dir}}
	tx, removed, err := uninstall(r, []plugin{apps[0]})
	if err != nil || strings.Join(removed, " ") != "MBoost" {
		t.Fatal(tx, removed, err)
	}
	if !r.done || r.followups != 0 {
		t.Fatal("uninstall still requires a follow-up SSH command", r.followups)
	}
	if _, err := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(err) {
		t.Fatal("completed uninstall left the lock", err)
	}
	if _, err := os.Stat(filepath.Join(dir, "Plugins", "MShift", "MShift.manifest")); err != nil {
		t.Fatal("unrelated app was changed", err)
	}
	localTx := strings.Replace(tx, root, dir, 1)
	if _, err := os.Stat(filepath.Join(localTx, "complete")); err != nil {
		t.Fatal("retention was not finalized before disconnect", err)
	}
}

func TestUninstallReportsFailureIfRemoteUnlockFails(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MBoost")
	_, removed, err := uninstall(shellFixture{dir: dir, failUnlock: true}, []plugin{apps[0]})
	if err == nil || !strings.Contains(err.Error(), "Could not release the uninstall lock") {
		t.Fatal(removed, err)
	}
	if _, err := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); err != nil {
		t.Fatal("failed unlock lost its inspection marker", err)
	}
}

func testPlugin(t *testing.T, dir, name string) {
	t.Helper()
	live := filepath.Join(dir, "Plugins", name)
	if err := os.MkdirAll(live, 0755); err != nil {
		t.Fatal(err)
	}
	manifest, err := os.ReadFile(filepath.Join("native", "plugin", name+".manifest"))
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(live, name+".manifest"), manifest, 0644); err != nil {
		t.Fatal(err)
	}
}

func TestRetentionPreservesOtherAppsAndUnfinishedTransactions(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MHDLive")
	older := filepath.Join(dir, backupPrefix+"1111111111111111")
	unfinished := filepath.Join(dir, backupPrefix+"2222222222222222")
	for _, p := range []string{filepath.Join(older, "old-MBoost"), filepath.Join(older, "old-MHDLive"), filepath.Join(unfinished, "old-MHDLive")} {
		if err := os.MkdirAll(p, 0755); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.WriteFile(filepath.Join(older, "complete"), nil, 0644); err != nil {
		t.Fatal(err)
	}
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[2]}); err != nil {
		t.Fatal(err)
	}
	for _, p := range []string{filepath.Join(older, "old-MBoost"), filepath.Join(unfinished, "old-MHDLive")} {
		if _, err := os.Stat(p); err != nil {
			t.Fatalf("unrelated or unfinished backup was removed: %s: %v", p, err)
		}
	}
	if _, err := os.Stat(filepath.Join(older, "old-MHDLive")); !os.IsNotExist(err) {
		t.Fatal("superseded selected-app backup was not pruned", err)
	}
}

func TestUninstallRestoresEarlierAppsAfterMoveFailure(t *testing.T) {
	dir := t.TempDir()
	for _, app := range []string{"MBoost", "MHDLive"} {
		testPlugin(t, dir, app)
	}
	tx, progress, err := uninstall(shellFixture{dir: dir, failUninstallRename: true}, []plugin{apps[0], apps[2]})
	if err == nil || tx == "" || !strings.Contains(strings.Join(progress, " "), "MBoost") {
		t.Fatal("expected retained progress and rollback error", tx, progress, err)
	}
	for _, app := range []string{"MBoost", "MHDLive"} {
		if _, err := os.Stat(filepath.Join(dir, "Plugins", app, app+".manifest")); err != nil {
			t.Fatal("rollback did not restore", app, err)
		}
	}
	if _, err := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(err) {
		t.Fatal("successful rollback retained the lock", err)
	}
}

func TestUninstallBacksUpOnlySelectedSettings(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MBoost")
	for _, p := range []string{"MBoost-color", "MShift-shift-light"} {
		if err := os.WriteFile(filepath.Join(dir, p), []byte("3\n"), 0644); err != nil {
			t.Fatal(err)
		}
	}
	tx, _, err := uninstall(shellFixture{dir: dir}, []plugin{apps[0]})
	if err != nil {
		t.Fatal(err)
	}
	backup := strings.Replace(tx, root, dir, 1)
	for _, p := range []string{filepath.Join(backup, "settings-MBoost", "MBoost-color"), filepath.Join(dir, "MShift-shift-light")} {
		if _, err := os.Stat(p); err != nil {
			t.Fatal("missing selected backup or unrelated setting", p, err)
		}
	}
}

func TestUninstallKeepsMCodesWhenFlapReleaseIsUnconfirmed(t *testing.T) {
	dir := t.TempDir()
	testPlugin(t, dir, "MCodes")
	worker := filepath.Join(dir, "Plugins", "MCodes", "mcodes-qnx")
	if err := os.WriteFile(worker, []byte("#!/bin/sh\necho 'P E NRC 22'\necho DONE\n"), 0755); err != nil {
		t.Fatal(err)
	}
	if _, err := (shellFixture{dir: dir}).run("chmod 755 "+root+"/Plugins/MCodes/mcodes-qnx", nil, 128); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, "MCodes-flap-mode"), []byte("1\n"), 0644); err != nil {
		t.Fatal(err)
	}
	_, _, err := uninstall(shellFixture{dir: dir}, []plugin{apps[3]})
	if err == nil || !strings.Contains(err.Error(), "release was not confirmed") {
		t.Fatal("expected unconfirmed release to keep the plugin", err)
	}
	if _, err := os.Stat(worker); err != nil {
		t.Fatal("release worker was removed", err)
	}
	if mode, err := os.ReadFile(filepath.Join(dir, "MCodes-flap-mode")); err != nil || string(mode) != "1\n" {
		t.Fatal("ownership marker was lost", string(mode), err)
	}
}

func TestInterruptedUninstallIsNotOfferedAsStagedOnlyRecovery(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "AppInstaller-install-lock"), 0755); err != nil {
		t.Fatal(err)
	}
	tx := filepath.Join(dir, backupPrefix+"1111111111111111")
	for _, app := range apps {
		if err := os.MkdirAll(filepath.Join(tx, "new-"+app.name), 0755); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.Mkdir(filepath.Join(tx, "removed-MCodes"), 0755); err != nil {
		t.Fatal(err)
	}
	state, report, err := inspectInstallLock(shellFixture{dir: dir}, "")
	if err != nil || state != "review" || !strings.Contains(report, "removed-MCodes: directory") {
		t.Fatal(state, report, err)
	}
}

// The owner's car, 2026-11-18: the laptop was locked mid-install. Every app was still live, one
// transaction had staged only new-MBoost, and the previous install's transaction held old-* for every app.
func TestInstallInterruptedWhileUploadingIsRecoverable(t *testing.T) {
	for _, finished := range []bool{true, false} { // with and without the best-effort "complete" marker
		dir := t.TempDir()
		lock := filepath.Join(dir, "AppInstaller-install-lock")
		if err := os.Mkdir(lock, 0755); err != nil {
			t.Fatal(err)
		}
		previous := filepath.Join(dir, backupPrefix+"8c608358c2a17043")
		for _, app := range apps {
			testPlugin(t, dir, app.name)
			if err := os.MkdirAll(filepath.Join(previous, "old-"+app.name), 0755); err != nil {
				t.Fatal(err)
			}
		}
		if finished {
			if err := os.WriteFile(filepath.Join(previous, "complete"), nil, 0644); err != nil {
				t.Fatal(err)
			}
		}
		staged := filepath.Join(dir, backupPrefix+"58ca35e9b715ad1b", "new-MBoost")
		if err := os.MkdirAll(staged, 0755); err != nil {
			t.Fatal(err)
		}
		fixture := shellFixture{dir: dir}
		state, report, err := inspectInstallLock(fixture, "")
		if err != nil || state != "staged-only" {
			t.Fatal(finished, state, report, err)
		}
		_, err = install(fixture, "169.254.21.3", panel{1280, 480}, false, separateApps)
		if blocked, ok := err.(*blockedInstall); !ok || !blocked.canRecover {
			t.Fatalf("expected the Recover offer: %v", err)
		}
	}
}

func TestPublicationStoppedBetweenAppsStillNeedsReview(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "AppInstaller-install-lock"), 0755); err != nil {
		t.Fatal(err)
	}
	tx := filepath.Join(dir, backupPrefix+"3333333333333333")
	for _, p := range []string{"old-MBoost", "new-MShift"} { // MBoost swapped, MShift not yet
		if err := os.MkdirAll(filepath.Join(tx, p), 0755); err != nil {
			t.Fatal(err)
		}
	}
	if state, _, err := inspectInstallLock(shellFixture{dir: dir}, ""); err != nil || state != "review" {
		t.Fatal(state, err)
	}
	// A lone empty lock with nothing staged is not explained either.
	if err := os.RemoveAll(tx); err != nil {
		t.Fatal(err)
	}
	if state, _, err := inspectInstallLock(shellFixture{dir: dir}, ""); err != nil || state != "review" {
		t.Fatal(state, err)
	}
}
