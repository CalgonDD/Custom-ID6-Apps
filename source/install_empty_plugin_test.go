package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

func requireNoInstallLock(t *testing.T, dir string) {
	t.Helper()
	if _, err := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(err) {
		t.Fatalf("staging failure left an owned install lock: %v", err)
	}
}

func emptyPlugin(t *testing.T, dir, app string) string {
	t.Helper()
	live := filepath.Join(dir, "Plugins", app)
	if err := os.MkdirAll(live, 0755); err != nil {
		t.Fatal(err)
	}
	return live
}

func TestInstallAfterDataWipeWithAllEmptyPluginFolders(t *testing.T) {
	dir := t.TempDir()
	for _, app := range separateApps {
		emptyPlugin(t, dir, app.name)
	}
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, separateApps); err != nil {
		t.Fatal(err)
	}
	for _, app := range separateApps {
		if _, err := os.Stat(filepath.Join(dir, "Plugins", app.name, app.name+".manifest")); err != nil {
			t.Fatalf("%s was not restored: %v", app.name, err)
		}
	}
	requireNoInstallLock(t, dir)
}

func TestEmptyPluginRecoveryOnlyTouchesSelectedApp(t *testing.T) {
	dir := t.TempDir()
	emptyPlugin(t, dir, "MBoost")
	unselected := emptyPlugin(t, dir, "MShift")
	unrelated := emptyPlugin(t, dir, "OtherApp")
	sentinel := filepath.Join(unrelated, "keep.txt")
	if err := os.WriteFile(sentinel, []byte("keep"), 0644); err != nil {
		t.Fatal(err)
	}
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]}); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(unselected); err != nil {
		t.Fatal("unselected empty app was removed", err)
	}
	if got, err := os.ReadFile(sentinel); err != nil || string(got) != "keep" {
		t.Fatal("unrelated data was changed", err)
	}
}

func TestNonemptyPluginWithoutManifestIsKept(t *testing.T) {
	for _, name := range []string{"orphan.txt", ".hidden", "..hidden"} {
		t.Run(name, func(t *testing.T) {
			dir := t.TempDir()
			live := emptyPlugin(t, dir, "MBoost")
			file := filepath.Join(live, name)
			if err := os.WriteFile(file, []byte("keep"), 0644); err != nil {
				t.Fatal(err)
			}
			_, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]})
			if err == nil || !strings.Contains(err.Error(), "MBoost.manifest is missing") {
				t.Fatalf("missing specific path error: %v", err)
			}
			if got, err := os.ReadFile(file); err != nil || string(got) != "keep" {
				t.Fatal("nonempty plugin data was removed", err)
			}
			requireNoInstallLock(t, dir)
			// Once the owner has supplied a valid existing manifest, ordinary retry
			// works without a lock-recovery action or removing the remaining data.
			testPlugin(t, dir, "MBoost")
			if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]}); err != nil {
				t.Fatalf("retry still blocked: %v", err)
			}
		})
	}
}

func TestPluginDirectorySymlinksAreKept(t *testing.T) {
	for _, danglingMember := range []bool{false, true} {
		t.Run(map[bool]string{false: "live-path", true: "dangling-member"}[danglingMember], func(t *testing.T) {
			dir := t.TempDir()
			live := emptyPlugin(t, dir, "MBoost")
			link := live
			if danglingMember {
				link = filepath.Join(live, ".link")
			} else if err := os.Remove(live); err != nil {
				t.Fatal(err)
			}
			// Use the POSIX shell to create the same kind of link seen by the
			// remote script; native Windows symlinks can require extra privileges.
			if out, err := exec.Command("sh", "-c", "ln -s missing-target '"+testShellPath(link)+"'").CombinedOutput(); err != nil {
				if runtime.GOOS == "windows" {
					t.Skipf("this Windows account cannot create symbolic links (Developer Mode off): %s", out)
				}
				t.Fatalf("create fixture symlink: %v: %s", err, out)
			}
			_, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]})
			want := "symbolic link"
			if danglingMember {
				want = "manifest is missing"
			}
			if err == nil || !strings.Contains(err.Error(), want) {
				t.Fatalf("expected preserved symlink error: %v", err)
			}
			if err := exec.Command("sh", "-c", "test -L '"+testShellPath(link)+"'").Run(); err != nil {
				t.Fatal("symlink was removed", err)
			}
			requireNoInstallLock(t, dir)
		})
	}
}

func TestConcurrentPluginFilePreventsEmptyDirectoryRemoval(t *testing.T) {
	dir := t.TempDir()
	live := emptyPlugin(t, dir, "MBoost")
	_, err := install(shellFixture{dir: dir, populateBeforeRemoval: true}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]})
	if err == nil || !strings.Contains(err.Error(), "Could not remove the empty MBoost") {
		t.Fatalf("expected atomic removal to fail: %v", err)
	}
	if got, err := os.ReadFile(filepath.Join(live, "arrived.txt")); err != nil || strings.TrimSpace(string(got)) != "arrived" {
		t.Fatal("concurrently added file was deleted", err)
	}
	requireNoInstallLock(t, dir)
}

func TestEmptyPluginRemovalFailureIsReported(t *testing.T) {
	dir := t.TempDir()
	live := emptyPlugin(t, dir, "MBoost")
	_, err := install(shellFixture{dir: dir, failPluginRemoval: true}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]})
	if err == nil || !strings.Contains(err.Error(), "Could not remove the empty MBoost") {
		t.Fatalf("empty-directory helper error was hidden: %v", err)
	}
	if _, err := os.Stat(live); err != nil {
		t.Fatal("failed removal changed the directory", err)
	}
	requireNoInstallLock(t, dir)
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]}); err != nil {
		t.Fatalf("retry after helper failure: %v", err)
	}
}

func TestStagingMkdirFailureIsDistinctAndRetryable(t *testing.T) {
	dir := t.TempDir()
	emptyPlugin(t, dir, "MBoost")
	_, err := install(shellFixture{dir: dir, failStageMkdir: true}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]})
	if err == nil || !strings.Contains(err.Error(), "could not prepare MBoost staging directory") {
		t.Fatalf("expected distinct staging error: %v", err)
	}
	requireNoInstallLock(t, dir)
	if _, err := install(shellFixture{dir: dir}, "169.254.21.3", panel{1280, 480}, false, []plugin{apps[0]}); err != nil {
		t.Fatalf("retry after mkdir failure: %v", err)
	}
}
