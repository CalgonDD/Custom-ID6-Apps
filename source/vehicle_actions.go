package main

// Pure vehicle-side logic, with no UI toolkit dependency: used first by the
// lxn/walk UI, now by the WebView2 UI in webapp.go. Nothing here changed in
// the redesign - only how it's called did.

import (
	"archive/zip"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"

	"golang.org/x/crypto/ssh"
)

// longRunner is what the diagnostics steps need: a short and a long command.
type longRunner interface {
	remoteRunner
	runLong(cmd string, input []byte, limit int) ([]byte, error)
}

// carLink is the SSH connection a diagnostics pull uses. A step that times out leaves the
// socket's deadline expired and the SSH transport unusable, so without this every later step
// failed at once ("i/o timeout") - in practice losing the crash dump and logs behind one slow
// section. After a step breaks the link, the next step reconnects first; if reconnecting also
// fails (e.g. the head unit is frozen), the remaining steps fail straight away instead of each
// waiting out its own timeouts. A command that merely exits non-zero does not count as broken.
type carLink struct {
	current  linkConn
	dial     func() (linkConn, bool)
	progress func(string)
	broken   bool
	dead     bool
}

// linkConn is one SSH connection (remote on the car, a fake in tests).
type linkConn interface {
	longRunner
	close()
}

func (r remote) close() {
	if r.client != nil {
		r.client.Close()
	}
}

func (l *carLink) run(cmd string, input []byte, limit int) ([]byte, error) {
	return l.do(func(c linkConn) ([]byte, error) { return c.run(cmd, input, limit) })
}

func (l *carLink) runLong(cmd string, input []byte, limit int) ([]byte, error) {
	return l.do(func(c linkConn) ([]byte, error) { return c.runLong(cmd, input, limit) })
}

func (l *carLink) runDownload(cmd string, limit int) ([]byte, error) {
	return l.do(func(c linkConn) ([]byte, error) { return runDownload(c, cmd, limit) })
}

// errLostCar: the link dropped mid-action and one reconnect failed. The action log has the failing command and its timing.
var errLostCar = errors.New("lost the SSH connection to the head unit and could not reconnect. Usual causes: the " +
	"ignition or iDrive went off, iDrive restarted, or the ENET cable / Wi-Fi adapter dropped. Check those, press Find " +
	"car, then run the same action again: an interrupted install is rolled back or offered for recovery")

func (l *carLink) do(step func(linkConn) ([]byte, error)) ([]byte, error) {
	if l.dead {
		return nil, errLostCar
	}
	if l.broken {
		if l.progress != nil {
			l.progress("Reconnecting to the head unit…")
		}
		l.current.close()
		next, ok := l.dial()
		if !ok {
			l.dead = true
			return nil, errLostCar
		}
		l.current, l.broken = next, false
	}
	out, err := step(l.current)
	var exit *ssh.ExitError
	if err != nil && !errors.As(err, &exit) {
		l.broken = true
	}
	return out, err
}

func (l *carLink) close() { l.current.close() }

// diagChoice is what the Diagnostics tick boxes asked for.
type diagChoice struct {
	sections  map[string]bool
	crashDump bool
	libraries bool
}

// desktopDir is where the report goes. main.go asks Windows, as OneDrive can have moved the Desktop.
var desktopDir = func() (string, error) {
	home, err := os.UserHomeDir()
	return filepath.Join(home, "Desktop"), err
}

// zipFolder packs dir into dir.zip and removes dir, so there is one file to send. On an error dir stays.
func zipFolder(dir string) (string, error) {
	name := dir + ".zip"
	out, err := os.Create(name)
	if err != nil {
		return "", err
	}
	w := zip.NewWriter(out)
	err = errors.Join(w.AddFS(os.DirFS(dir)), w.Close(), out.Close())
	if err != nil {
		_ = os.Remove(name)
		return "", err
	}
	_ = os.RemoveAll(dir)
	return name, nil
}

// phoneDiagnosticsInDownloads is set by the Android app, which has the zip in its private storage (not
// browsable) and copies it to Downloads (Share.kt) once the pull is done.
var phoneDiagnosticsInDownloads = false

// diagnosticsSavedWhere is where the message tells the user the diagnostics are.
func diagnosticsSavedWhere(dir string) string {
	if phoneDiagnosticsInDownloads {
		return "your Downloads folder as " + filepath.Base(dir) + ".zip"
	}
	return dir + ".zip"
}

// gatherDiagnostics collects what the tick boxes asked for into one new
// zip on the Desktop (ID6-App-Installer-diagnostics-<time>.zip): report.txt,
// the preferred available crash dump, and the car's libraries under lib\. Read-only on
// the car. progress reports each step to the status box.
func gatherDiagnostics(target longRunner, choice diagChoice, progress func(string)) (file, summary string, err error) {
	stamp := time.Now().Format("2006-01-02_15-04-05")
	desktop, err := desktopDir()
	if err != nil {
		return "", "", err
	}
	dir := filepath.Join(desktop, "ID6-App-Installer-diagnostics-"+stamp)
	if err := os.MkdirAll(filepath.Join(dir, "lib"), 0o755); err != nil {
		return "", "", err
	}
	var lines []string
	var report string
	// Order matters on a struggling head unit: the crash dump and the whole watchdog logs are the
	// evidence a later crash overwrites, so they come first; the report sections (which re-read
	// state that is still there next time) and the libraries come after.
	if choice.crashDump {
		progress("Looking for a crash dump…")
		if name, data, dumpErr := fetchCrashDump(target); dumpErr != nil {
			lines = append(lines, "Crash dump download failed: "+dumpErr.Error())
		} else if len(data) > 0 {
			// The car keeps one core per process until the next crash replaces it, so
			// every pull re-downloads the same file - once counted as several crashes.
			sum := digest(data)
			if when, seen := corePulledBefore(sum); seen {
				lines = append(lines, fmt.Sprintf("The crash dump %s is the same one already pulled on %s (sha256 %s): no new crash since. Not saved again.", name, when, sum[:16]))
			} else {
				if err := os.WriteFile(filepath.Join(dir, name), data, 0o644); err != nil {
					return "", "", fmt.Errorf("could not save crash dump: %w", err)
				}
				rememberCore(sum, stamp, name)
				lines = append(lines, fmt.Sprintf("Saved the crash dump %s (sha256 %s). This computer had not pulled it before; the crash itself can be old.", name, sum[:16]))
			}
		} else {
			lines = append(lines, "No crash dump on the car.")
		}
	}
	if choice.sections["watchdog"] {
		progress("Downloading the watchdog logs whole…")
		logs, failed, logErr := fetchWatchdogLogs(target)
		if logErr != nil {
			lines = append(lines, "Watchdog logs: "+logErr.Error())
		} else {
			if len(logs) > 0 {
				if err := os.MkdirAll(filepath.Join(dir, "watchdog"), 0o755); err != nil {
					return "", "", err
				}
			}
			for name, data := range logs {
				if err := os.WriteFile(filepath.Join(dir, "watchdog", name), data, 0o644); err != nil {
					return "", "", fmt.Errorf("could not save %s: %w", name, err)
				}
			}
			line := fmt.Sprintf("Saved %d whole watchdog log(s) under watchdog\\.", len(logs))
			if len(failed) > 0 {
				line += " Not downloaded: " + strings.Join(failed, ", ") + "."
			}
			lines = append(lines, line)
		}
	}
	if choice.sections["savediag"] {
		progress("Copying the snapshots saved with Save Diagnostics…")
		snaps, failed, snapErr := fetchSaveDiagSnapshots(target)
		if snapErr != nil {
			lines = append(lines, "Save Diagnostics snapshots: "+snapErr.Error())
		} else {
			if len(snaps) > 0 {
				if err := os.MkdirAll(filepath.Join(dir, "SaveDiag-snapshots"), 0o755); err != nil {
					return "", "", err
				}
			}
			for name, data := range snaps {
				if err := os.WriteFile(filepath.Join(dir, "SaveDiag-snapshots", name), data, 0o644); err != nil {
					return "", "", fmt.Errorf("could not save %s: %w", name, err)
				}
			}
			line := fmt.Sprintf("Saved %d Save Diagnostics snapshot(s) under SaveDiag-snapshots\\.", len(snaps))
			if len(failed) > 0 {
				line += " Not copied: " + strings.Join(failed, ", ") + "."
			}
			lines = append(lines, line)
		}
	}
	sectionsOn := false
	for _, on := range choice.sections {
		sectionsOn = sectionsOn || on
	}
	if sectionsOn {
		progress("Checking the iDrive theme files…")
		files, missing, supported := fetchThemeFiles(target)
		if supported {
			lines = append(lines, "M theme: MTools supports this iDrive version.")
		} else {
			if err := os.MkdirAll(filepath.Join(dir, "theme"), 0o755); err != nil {
				return "", "", err
			}
			for name, data := range files {
				if err := os.WriteFile(filepath.Join(dir, "theme", name), data, 0o644); err != nil {
					return "", "", fmt.Errorf("could not save %s: %w", name, err)
				}
			}
			line := fmt.Sprintf("M theme: MTools does not support this iDrive version yet. Saved %d file(s) needed to add it under theme\\.", len(files))
			if len(missing) > 0 {
				line += " Not downloaded: " + strings.Join(missing, ", ") + "."
			}
			lines = append(lines, line)
		}
		progress("Collecting the selected diagnostics…")
		var pullErr error
		report, pullErr = pullDiagnostics(target, choice.sections)
		// pullDiagnostics returns whatever it collected even when some
		// section didn't finish - keep and save that partial report. The
		// steps before this one may already have saved files, so even an
		// empty report is no reason to throw the folder away.
		if report != "" {
			if err := os.WriteFile(filepath.Join(dir, "report.txt"), []byte(report), 0o644); err != nil {
				return "", "", fmt.Errorf("collected diagnostics but could not save them: %w", err)
			}
		}
		switch {
		case report == "" && pullErr != nil:
			lines = append(lines, "Report not collected: "+pullErr.Error())
		case pullErr != nil:
			lines = append(lines, "Saved a partial report: "+pullErr.Error())
		default:
			lines = append(lines, "Saved the report.")
		}
	}
	if choice.libraries {
		libs, missing := fetchCarLibraries(target, func(done, total int, name string) {
			progress(fmt.Sprintf("Downloading car libraries %d / %d: %s", done+1, total, name))
		})
		for name, data := range libs {
			if err := os.WriteFile(filepath.Join(dir, "lib", name), data, 0o644); err != nil {
				return "", "", fmt.Errorf("could not save %s: %w", name, err)
			}
		}
		line := fmt.Sprintf("Saved %d car libraries.", len(libs))
		if len(missing) > 0 {
			line += " Unavailable or download failed: " + strings.Join(missing, ", ") + "."
		}
		lines = append(lines, line)
	}
	lines = append(lines, copyActionLog(dir))
	summary = "Saved to " + diagnosticsSavedWhere(dir) + "\n" + strings.Join(lines, "\n")
	// The status box is gone after the next action; keep what this pull found beside its files.
	_ = os.WriteFile(filepath.Join(dir, "pull-summary.txt"), []byte(summary+"\n"), 0o644)
	if file, err = zipFolder(dir); err != nil {
		return "", summary, err
	}
	if link, ok := target.(*carLink); ok && link.dead { // what came through before that is in the zip
		return file, summary, because("diaglost", errLostCar)
	}
	return file, summary, nil
}

// pulledCoresPath records every crash dump already downloaded (sha256, pull time, name), next to
// the installer's own settings, so the same core pulled again is recognised as an old crash.
func pulledCoresPath() (string, error) {
	settings, err := settingsPath()
	if err != nil {
		return "", err
	}
	return filepath.Join(filepath.Dir(settings), "pulled-cores.txt"), nil
}

func corePulledBefore(sum string) (when string, seen bool) {
	path, err := pulledCoresPath()
	if err != nil {
		return "", false
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return "", false
	}
	for _, line := range strings.Split(string(data), "\n") {
		fields := strings.Fields(line)
		if len(fields) >= 2 && fields[0] == sum {
			return fields[1], true
		}
	}
	return "", false
}

// rememberCore is best effort: failing to record only means a later pull of the same core
// is not flagged as already seen.
func rememberCore(sum, stamp, name string) {
	path, err := pulledCoresPath()
	if err != nil {
		return
	}
	f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
	if err != nil {
		return
	}
	defer f.Close()
	fmt.Fprintf(f, "%s %s %s\n", sum, stamp, name)
}

// doVehicleAction runs entirely off the UI goroutine: it owns the SSH
// connection for one request/response cycle, mirroring what the old local
// HTTP handler did per request.
func doVehicleAction(action string, in vehicleInput, remount bool) inspection {
	result := runVehicleAction(action, in, remount)
	// A failure without a reason still says so: the page then shows Result itself. An untrusted key is no failure.
	asksTrust := in.Fingerprint == "" && result.Fingerprint != ""
	failed := action == "inspect" && !result.Ready || (action == "install" || action == "recover") && !result.OfferRestart
	if failed && result.Problem == "" && !asksTrust {
		result.Problem = "unknown"
	}
	return result
}

func runVehicleAction(action string, in vehicleInput, remount bool) inspection {
	target, trust, ok := connectToCar(in)
	if !ok {
		return trust
	}
	defer target.client.Close()
	// On the J5 co-processor nothing here may run, not even the remount (install.go j5Refusal).
	if msg, onJ5 := j5Refusal(target, in.Head); onJ5 {
		return inspection{Problem: "wrongpart", Result: msg}
	}
	var remountNote string
	if remount {
		switch mountpoint, err := remountWritable(target); {
		case err != nil:
			remountNote = "Remount: " + err.Error() + "\n"
		case mountpoint != "":
			remountNote = "Remounted " + mountpoint + " read-write.\n"
		}
	}
	if action == "restartidrive" {
		result := restartIDrive(target)
		result.Result = remountNote + result.Result
		return result
	}
	if action == "deletebackups" {
		removed, err := deleteBackups(target)
		result := inspection{}
		switch {
		case err != nil:
			result.fail(err)
			result.Result = "Delete backups stopped. " + err.Error()
		case len(removed) == 0:
			result.Problem = "nobackups"
			result.Result = "There were no backups on the car."
		default:
			result.Result = fmt.Sprintf("Deleted %d backup folder(s): %s", len(removed), strings.Join(removed, ", "))
		}
		result.Result = remountNote + result.Result
		return result
	}
	if action == "uninstall" || action == "uninstallselected" {
		var selected []plugin
		result := inspection{}
		if action == "uninstallselected" {
			if len(in.UninstallApps) == 0 {
				// selectedApps treats an empty list as "every app" (install's
				// own "nothing ticked means unchanged" convention) - exactly
				// wrong here, where nothing ticked must mean nothing removed.
				result.Problem = "unknown"
				result.Result = remountNote + "Choose at least one app to uninstall."
				return result
			}
			var err error
			selected, err = selectedApps(in.UninstallApps)
			if err != nil {
				result.fail(err)
				result.Result = remountNote + err.Error()
				return result
			}
		}
		tx, removed, err := uninstall(target, selected)
		switch {
		case err != nil:
			result.fail(err)
			result.Result = "Uninstall stopped. " + err.Error()
			if tx != "" {
				result.Result += " Backups (if any) are at " + tx + "."
			}
		case len(removed) == 0:
			result.Problem = "nothing"
			result.Result = "Nothing was installed. There is nothing to remove."
		default:
			result.Result = "Removed: " + strings.Join(displayNames(removed), ", ") + ". A backup was kept at " + tx + ". " + restartNote("")
			result.OfferRestart = true
		}
		result.Result = remountNote + result.Result
		return result
	}
	checked := inspect(target, in, checkGateway)
	recoverLock := action == "recover"
	if (recoverLock || action == "install") && checked.Ready {
		selected, err := selectedApps(in.Apps)
		if err == nil {
			err = tuneAppsAllowed(selected, in.TuneConfirmed)
		}
		if err != nil {
			checked.fail(err)
			checked.Result = remountNote + err.Error()
			checked.Ready = false
			return checked
		}
		looks := map[string]string{}
		for app, look := range in.Looks {
			looks[app] = look
		}
		if in.MHDLiveLook != "" {
			looks["MHDLive"] = in.MHDLiveLook
		}
		backup, err := installWithNames(target, in.Gateway, checked.screen, recoverLock, selected, in.MStrobeCar,
			looks, in.NoMBranding, in.MShiftRevTop, in.Language, in.MapNames)
		if err != nil {
			checked.fail(err)
			checked.Result = "Install stopped. Leave iDrive running for recovery. " + err.Error()
			var published *publishedUnchecked
			if errors.As(err, &published) {
				checked.Problem = "unchecked"
				checked.Result = err.Error()
			}
			var blocked *blockedInstall
			if errors.As(err, &blocked) {
				checked.CanRecover = blocked.canRecover
				checked.Problem = "leftoverbig"
				if blocked.canRecover {
					checked.Problem = "leftover"
				}
				// Say which case this is in the text too, so a pasted status shows it (2026-11-18: the
				// Recover button sits below the report and was easy to miss).
				checked.Result = "Install stopped. " + lockAdvice(blocked.canRecover) + " " + err.Error()
			}
			if backup != "" {
				checked.Result += " Staging or backups are at " + backup + "."
			}
		} else {
			names := make([]string, len(selected))
			for i, app := range selected {
				names[i] = displayName(app.name)
			}
			checked.Result = "Installed and verified " + strings.Join(names, ", ") + ". " + restartNote(" After iDrive starts again, open My Vehicle.") + "\nBackup location: " + backup
			checked.OfferRestart = true
			checked.Problem = "" // a leftover lock found by the check before it was cleaned up by this install
			// The app themes (app_themes.go): stored when the switch is on, else the stale ones of these apps removed.
			// Never a reason to call the install failed: the apps are on the car and checked.
			displaced, _ := displacedApps(selected)
			stored, note, err := storeAppLooks(target, selected, displaced, lookChoices{screen: checked.screen, car: in.MStrobeCar,
				looks: looks, noM: in.NoMBranding, revTop: in.MShiftRevTop, lang: in.Language}, in.StoreLooks, in.looksProgress)
			checked.LooksStored, checked.LooksNote = stored, note
			if err != nil {
				checked.LooksProblem, _ = problemOf(err)
				checked.LooksResult = err.Error()
				checked.Result += "\nThe app themes were not stored on the car's hard disk: " + err.Error()
			} else if len(stored) != 0 {
				checked.Result += "\nApp themes stored on the car's hard disk for " + strings.Join(displayNames(stored), ", ") + "."
			}
			checked.HddFreeMB, checked.HddTotalMB = spaceOf(target, hddSpaceScript)
		}
		checked.Ready = false
	}
	checked.Result = remountNote + checked.Result
	return checked
}

// connectToCar wraps sshConnect, turning an unconfirmed or changed host key
// into the same two-step trust prompt inspect/install already use (show the
// fingerprint, wait for the user to confirm, then connect for real). ok is
// false whenever there's nothing to connect to yet and trust is what the
// caller should show instead - this lets any action, including a first-ever
// Pull diagnostics, establish the SSH connection itself rather than requiring
// Check compatibility to have already run.
func connectToCar(in vehicleInput) (target remote, trust inspection, ok bool) {
	client, socket, fingerprint, err := sshConnect(in)
	if err != nil {
		trust = inspection{Result: err.Error()}
		trust.Problem, trust.Vars = connectProblem(err)
		if fingerprint != "" && fingerprint != in.Fingerprint {
			trust.Fingerprint = fingerprint
			trust.Problem = ""
			trust.Result = "Verify the SSH fingerprint for this head unit before continuing."
			if in.Fingerprint != "" {
				trust.Fingerprint = ""
				trust.Problem = "keychanged"
				trust.Result = "The SSH key changed. Confirm that the IP still belongs to your head unit, then start again."
			}
		}
		return remote{}, trust, false
	}
	return remote{client, socket}, inspection{}, true
}

// restartNote tells the user to restart iDrive by hand; after is appended.
// (An automatic restart was tried and removed: this unit has no usable
// shutdown command reachable over SSH.)
func restartNote(after string) string {
	return "While parked, hold the volume/power knob until the iDrive screen goes dark (about 30 seconds), then release." + after
}
