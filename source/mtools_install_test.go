package main

import (
	"errors"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func mtoolsApp(t *testing.T) plugin {
	t.Helper()
	for _, app := range apps {
		if app.name == "MTools" {
			return app
		}
	}
	t.Fatal("MTools is not in the installer's app list")
	return plugin{}
}

// MTools (2026-11-27): connector 204, the snow program as worker, the picture tool as an extra, and
// its snow setting removed (which hides snow) when it is uninstalled.
func TestMToolsIsAnInstallerApp(t *testing.T) {
	app := mtoolsApp(t)
	if app.worker != "mtools-snow-qnx" || app.connector != "204" || !slices.Equal(app.extras, []string{"mtools-picture-qnx", "dash-screen-qnx", "MTools_screen.pak", "mtools-accent-qnx", "accent-apps.map", "mtools-theme-qnx", "mtools-look-qnx"}) {
		t.Fatalf("unexpected MTools entry: %+v", app)
	}
	for _, other := range apps {
		if other.name != "MTools" && other.connector == "204" {
			t.Fatalf("%s also uses connector 204", other.name)
		}
	}
	flags := []string{"MTools-effect-level"}
	for _, mode := range []string{"snow", "rain", "meteor", "leaves", "blossom", "fireflies", "warp", "aurora", "fog",
		"fireworks", "bubbles", "confetti", "lights", "bats"} {
		flags = append(flags, "MTools-"+mode+".on")
	}
	for _, flag := range flags {
		if !slices.Contains(appExtraFiles["MTools"], flag) {
			t.Fatalf("uninstalling MTools must take its %s flag away", flag)
		}
	}
	if displayName("MTools") == "MTools" {
		t.Fatal("MTools should have a describing display name")
	}
}

// Uninstalling MTools puts the factory car picture back BEFORE the app folder is moved away, refuses to continue
// if that fails, and leaves the factory picture backup in place. Other apps' uninstalls never run it.
func TestMToolsUninstallRestoresTheFactoryPictureFirst(t *testing.T) {
	script := string(uninstallScript("/var/opt/hmi/data/ID5/tx", []plugin{mtoolsApp(t)}, true))
	restore := strings.Index(script, `"$tool" --restore`)
	move := strings.Index(script, `"$ops" move "$live" "$tx/removed-$app"`)
	if restore < 0 || move < 0 || restore > move {
		t.Fatalf("the picture restore must come before the app is removed (restore at %d, move at %d)", restore, move)
	}
	for _, want := range []string{`if test -d "$root/MTools-picture"`, "0|17) ;;", "MTools was kept installed"} {
		if !strings.Contains(script, want) {
			t.Fatalf("uninstall script lacks %q", want)
		}
	}
	if strings.Contains(script, "MTools-picture\"") && strings.Contains(script, `move "$root/MTools-picture"`) {
		t.Fatal("the factory picture backup must be kept")
	}
	// The step only runs when MTools is among the apps being removed (the same guard as MCodes' flap release).
	guard := strings.Index(script, `case " $apps " in
    *" MTools "*)`)
	end := strings.Index(script[max(guard, 0):], ";;")
	if guard < 0 || end < 0 || !strings.Contains(script[guard:guard+end], `"$tool" --restore`) {
		t.Fatal("the picture restore must sit inside the MTools-only case")
	}
	if other := string(uninstallScript("/var/opt/hmi/data/ID5/tx", []plugin{apps[0]}, true)); !strings.Contains(other, "apps='"+apps[0].name+"'") {
		t.Fatal("another app's uninstall must not list MTools")
	}
}

// The generated uninstall script (with MTools) must be valid shell.
func TestMToolsUninstallScriptParses(t *testing.T) {
	sh, err := exec.LookPath("sh")
	if err != nil {
		t.Skip("no sh on this host")
	}
	path := filepath.Join(t.TempDir(), "uninstall.sh")
	if err := os.WriteFile(path, uninstallScript("/var/opt/hmi/data/ID5/tx", nil, true), 0o644); err != nil {
		t.Fatal(err)
	}
	if out, err := exec.Command(sh, "-n", path).CombinedOutput(); err != nil {
		t.Fatalf("uninstall script does not parse: %v\n%s", err, out)
	}
}

// Accent colour (2026-12-07): uninstalling MTools puts factory orange back (iDrive's files and our apps' buttons)
// BEFORE the colour tool is removed, inside the MTools-only case, and refuses to continue if that fails.
func TestMToolsUninstallRestoresTheAccentFirst(t *testing.T) {
	script := string(uninstallScript("/var/opt/hmi/data/ID5/tx", []plugin{mtoolsApp(t)}, true))
	restore := strings.Index(script, `"$accent" --restore`)
	move := strings.Index(script, `"$ops" move "$live" "$tx/removed-$app"`)
	if restore < 0 || move < 0 || restore > move {
		t.Fatalf("the accent restore must come before the app is removed (restore at %d, move at %d)", restore, move)
	}
	guard := strings.Index(script, `case " $apps " in
    *" MTools "*)`)
	if guard < 0 || restore < guard || !strings.Contains(script, `if test -d "$root/MTools-accent"`) ||
		!strings.Contains(script, "Choose Accent colour > Factory colour in MTools") {
		t.Fatal("the accent restore must sit inside the MTools-only case, guarded and failing safe")
	}
	if gauge := strings.Index(script, `rm -f "$root/MTools-accent/gauge"`); gauge < 0 || gauge > restore {
		t.Fatal("the Sport displays' own colour must go before the accent restore, which would keep it")
	}
}

// iDrive theme (2026-12-16): uninstalling MTools puts the normal theme back before the theme tool is removed. That is
// also the way back from the laptop when the screen stays blank. 4 = already normal, 18 = a software update replaced it.
func TestMToolsUninstallPutsTheNormalThemeBackFirst(t *testing.T) {
	script := string(uninstallScript("/var/opt/hmi/data/ID5/tx", []plugin{mtoolsApp(t)}, true))
	off := strings.Index(script, `"$theme" --off --brand "${HMI_BRAND:-00}"`)
	move := strings.Index(script, `"$ops" move "$live" "$tx/removed-$app"`)
	if off < 0 || move < 0 || off > move {
		t.Fatalf("the normal theme must come back before the app is removed (off at %d, move at %d)", off, move)
	}
	for _, want := range []string{`if test -d "$root/MTools-theme"`, "0|4|17|18) ;;", "could not put the normal iDrive theme back"} {
		if !strings.Contains(script, want) {
			t.Fatalf("uninstall script lacks %q", want)
		}
	}
}

// Full review S1: the three MTools tools print a line per file. Their output goes to a log in the transaction folder,
// never to the script's output: stderr is capped at 2048 bytes (an overflow made a finished uninstall report
// "interrupted") and stdout is read back as the list of removed apps.
func TestMToolsUninstallToolsLogToTheTransaction(t *testing.T) {
	script := string(uninstallScript("/var/opt/hmi/data/ID5/tx", []plugin{mtoolsApp(t)}, true))
	for _, call := range []string{`"$tool" --restore`, `"$accent" --restore`, `"$theme" --off`} {
		found := false
		for _, line := range strings.Split(script, "\n") {
			if !strings.Contains(line, call) {
				continue
			}
			found = true
			if !strings.Contains(line, `>>"$tx/mtools-tools.log" 2>&1`) {
				t.Fatalf("%s must log to the transaction folder: %s", call, line)
			}
		}
		if !found {
			t.Fatalf("uninstall script lacks %s", call)
		}
	}
}

type recordRunner struct{ cmds []string }

func (r *recordRunner) run(cmd string, _ []byte, _ int) ([]byte, error) {
	r.cmds = append(r.cmds, cmd)
	return nil, nil
}

// After an install of an app whose buttons follow the accent, the saved colour is put back (--apps); other apps
// never run the colour tool.
func TestInstallReappliesTheAccentToOurApps(t *testing.T) {
	byName := map[string]plugin{}
	for _, app := range apps {
		byName[app.name] = app
	}
	for _, name := range []string{"MCodes", "MHDLive", "MLaunch", "MStrobe", "MTools"} {
		r := &recordRunner{}
		reapplyAccent(r, []plugin{byName[name]})
		if len(r.cmds) != 1 || !strings.Contains(r.cmds[0], `"$tool" --apps`) ||
			!strings.Contains(r.cmds[0], "/MTools-accent/colour") {
			t.Fatalf("%s: expected one guarded --apps run, got %q", name, r.cmds)
		}
	}
	for _, name := range []string{"MBoost", "MShift", "MTemps", "Airplay"} {
		r := &recordRunner{}
		reapplyAccent(r, []plugin{byName[name]})
		if len(r.cmds) != 0 {
			t.Fatalf("%s must not run the colour tool", name)
		}
	}
	sh, err := exec.LookPath("sh")
	if err != nil {
		t.Skip("no sh on this host")
	}
	if out, err := exec.Command(sh, "-n", "-c", reapplyAccentScript).CombinedOutput(); err != nil {
		t.Fatalf("--apps script does not parse: %v\n%s", err, out)
	}
}

// Issue 20 (a 750Li, accent FF00FF): installing the new MStrobe re-applied the accent with the car's older MTools,
// which wrote its saved copy of the OLD MStrobe screen over the new one (27 pictures instead of 120: blank buttons).
// The saved copies of the apps just installed are removed before --apps, so no MTools version can write them back.
func TestReapplyAccentForgetsTheInstalledAppsSavedCopiesFirst(t *testing.T) {
	byName := map[string]plugin{}
	for _, app := range apps {
		byName[app.name] = app
	}
	r := &recordRunner{}
	reapplyAccent(r, []plugin{byName["MStrobe"], byName["MBoost"], byName["MHDLive"]})
	if len(r.cmds) != 1 {
		t.Fatalf("expected one script, got %q", r.cmds)
	}
	script := r.cmds[0]
	tool := strings.Index(script, `"$tool" --apps`)
	for _, name := range []string{"MStrobe", "MHDLive"} {
		at := strings.Index(script, `rm -rf '`+root+`/MTools-accent/apps/`+name+`'`)
		if at < 0 || at > tool {
			t.Fatalf("%s's saved copy must be removed before --apps:\n%s", name, script)
		}
	}
	if strings.Contains(script, "apps/MBoost") || strings.Contains(script, "apps/MCodes") {
		t.Fatalf("only the installed accent apps' copies are removed:\n%s", script)
	}
	sh, err := exec.LookPath("sh")
	if err != nil {
		t.Skip("no sh on this host")
	}
	if out, err := exec.Command(sh, "-n", "-c", script).CombinedOutput(); err != nil {
		t.Fatalf("script does not parse: %v\n%s", err, out)
	}
}

// deadAfterAccent: the car's SSH connection is lost while the accent colour tool runs (its 8 s limit closes the
// socket), so every later command fails too.
type deadAfterAccent struct {
	shellFixture
	dead *bool
}

func (f deadAfterAccent) run(command string, input []byte, limit int) ([]byte, error) {
	if *f.dead {
		return nil, errors.New("connection lost")
	}
	if strings.Contains(command, "mtools-accent-qnx") {
		*f.dead = true
		return nil, errors.New("remote command exited without exit status or exit signal")
	}
	return f.shellFixture.run(command, input, limit)
}

// GitHub issue 19 (2026-12-11, 440i with a saved accent colour): "Installed and verified", then Restart iDrive and
// the next install both stopped on the install lock. The best-effort accent step ran before the lock was released;
// when it lost the connection, the release failed silently. The lock must be gone before that step runs.
func TestAccentStepCannotLeaveTheInstallLock(t *testing.T) {
	dir := t.TempDir()
	selected, err := selectedApps([]string{"MHDLive", "MBoost"})
	if err != nil {
		t.Fatal(err)
	}
	dead := false
	if _, err := installWithChoices(deadAfterAccent{shellFixture{dir: dir}, &dead}, "169.254.21.3", panel{1280, 480}, false, selected, "", ""); err != nil {
		t.Fatal(err)
	}
	if !dead {
		t.Fatal("the accent step did not run")
	}
	if _, err := os.Stat(filepath.Join(dir, "AppInstaller-install-lock")); !os.IsNotExist(err) {
		t.Fatalf("install lock left behind: %v", err)
	}
}

// Effects (2026-12-18): a pull shows which effects are on and the level, read only.
func TestMToolsDiagnosticsShowEffects(t *testing.T) {
	var script string
	for _, sec := range diagSections {
		if sec.key == "processes" {
			script = sec.script
		}
	}
	if !strings.Contains(script, "MTools-*.on") || !strings.Contains(script, "MTools-effect-level") || strings.Contains(script, "rm ") {
		t.Fatalf("processes section must list the MTools effect flags and level:\n%s", script)
	}
}
