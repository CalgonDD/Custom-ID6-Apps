package main

// The installer updating itself (owner 2026-12-22), so a newer installer needs no new download by hand. A release
// carries ID6-Installer-Windows.json (the new exe's version, size and SHA-256) and its .sig, signed with the same
// key as the app files (appfiles.go checkSignature, tools/build_release.py). The exe is the release's own
// ID6.App.Installer.exe. Nothing is swapped in unless the signature checks out, the version is newer than this
// installer and the downloaded file has the signed size and hash; on any failure this installer stays as it is.
// Windows only (main.go turns it on); the user starts it, never the installer by itself.

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"os/exec"
	"strings"
	"time"
)

const (
	launcherJSONName = "ID6-Installer-Windows.json"
	launcherSigName  = "ID6-Installer-Windows.json.sig"
	launcherExeName  = "ID6.App.Installer.exe" // GitHub's name for the uploaded "ID6 App Installer.exe"
	launcherPlatform = "windows-x64"
	launcherMaxExe   = 1 << 30 // far above a real installer (186 MB in v1.9.0)
)

// updatedEnv tells the new installer that the old one is still closing (main.go listenPage).
const updatedEnv = "ID6_INSTALLER_UPDATED"

var (
	errLauncherNotNewer = errors.New("this installer is already the newest")
	errLauncherStart    = errors.New("the new installer did not start")

	selfUpdates   = false         // main.go (Windows) turns it on
	launcherExe   = os.Executable // the running installer's file
	quitLauncher  = func() {}     // closes this installer's window (main.go)
	startLauncher = func(exe string) error {
		c := exec.Command(exe)
		c.Env = append(os.Environ(), updatedEnv+"=1")
		if err := c.Start(); err != nil {
			return err
		}
		// One that closes at once (blocked by antivirus, or broken) counts as not started, so the old one comes back.
		gone := make(chan error, 1)
		go func() { gone <- c.Wait() }()
		select {
		case err := <-gone:
			return fmt.Errorf("it closed at once: %v", err)
		case <-time.After(3 * time.Second):
			return nil
		}
	}
)

type launcherInfo struct {
	Format    int    `json:"format"`
	Installer string `json:"installer"` // launcherPlatform; no other signed list has this field
	Version   string `json:"version"`
	ExeSHA256 string `json:"exe_sha256"`
	ExeSize   int64  `json:"exe_size"`
}

// verifyLauncherInfo checks the signature first, then that it is a full release's Windows installer newer than
// this one (have): never an older or the same version, so a replayed old release cannot take its place.
func verifyLauncherInfo(js, sig []byte, have string) (launcherInfo, error) {
	if !downloadsAllowed(have) {
		return launcherInfo{}, errPackOff
	}
	if err := checkSignature(js, sig); err != nil {
		return launcherInfo{}, err
	}
	var info launcherInfo
	if err := json.Unmarshal(js, &info); err != nil {
		return launcherInfo{}, errPackDamaged
	}
	if info.Format != 1 {
		return info, errPackNeedsNewerInstaller
	}
	if info.Installer != launcherPlatform || !packVersionName.MatchString(info.Version) || strings.Contains(info.Version, "-") ||
		info.ExeSize <= 0 || info.ExeSize > launcherMaxExe || !sha256Hex.MatchString(info.ExeSHA256) {
		return info, errPackDamaged
	}
	if !newerVersion(info.Version, have) {
		return info, errLauncherNotNewer
	}
	return info, nil
}

// checkLauncher reads the latest release's installer info (two small files) and checks it.
func checkLauncher(c *http.Client, base, have string) (launcherInfo, error) {
	if !downloadsAllowed(have) {
		return launcherInfo{}, errPackOff
	}
	js, err := get(c, base+launcherJSONName, packMaxJSON)
	if err != nil {
		return launcherInfo{}, err
	}
	sig, err := get(c, base+launcherSigName, 64)
	if err != nil {
		return launcherInfo{}, err
	}
	return verifyLauncherInfo(js, sig, have)
}

type countWriter func(n int)

func (w countWriter) Write(p []byte) (int, error) { w(len(p)); return len(p), nil }

// fetchLauncher downloads the new exe to dest and checks the file on disk against the signed size and hash, so
// what is swapped in is what was checked. On any error dest is removed.
func fetchLauncher(c *http.Client, url string, info launcherInfo, dest string, progress func(done, total int64)) (err error) {
	resp, err := c.Get(url)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("%s: %w", launcherExeName, httpStatus(resp.StatusCode))
	}
	f, err := os.OpenFile(dest, os.O_CREATE|os.O_TRUNC|os.O_WRONLY, 0o755)
	if err != nil {
		return err
	}
	defer func() {
		if err != nil {
			os.Remove(dest)
		}
	}()
	var done int64
	count := countWriter(func(n int) {
		if done += int64(n); progress != nil && done <= info.ExeSize {
			progress(done, info.ExeSize)
		}
	})
	// No more than the signed size (and one byte to notice a longer file), so a swapped file can't fill the disk.
	_, err = io.Copy(io.MultiWriter(f, count), io.LimitReader(resp.Body, info.ExeSize+1))
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return err
	}
	saved, err := os.Open(dest)
	if err != nil {
		return err
	}
	h := sha256.New()
	n, err := io.Copy(h, saved)
	saved.Close()
	if err != nil {
		return err
	}
	if n != info.ExeSize || hex.EncodeToString(h.Sum(nil)) != info.ExeSHA256 {
		return errPackDamaged
	}
	return nil
}

// swapLauncher puts the checked download (fresh) in the running installer's place and starts it. Windows lets a
// running exe be renamed but not overwritten: the old one becomes exe.old (deleted at the new one's start,
// cleanLauncherLeftovers). If any step fails the old installer is put back under its own name.
func swapLauncher(exe, fresh string, start func(string) error) error {
	old := exe + ".old"
	os.Remove(old)
	if err := os.Rename(exe, old); err != nil {
		os.Remove(fresh)
		return err
	}
	if err := os.Rename(fresh, exe); err != nil {
		os.Rename(old, exe)
		os.Remove(fresh)
		return err
	}
	if err := start(exe); err != nil {
		os.Remove(exe)
		if back := os.Rename(old, exe); back != nil {
			return back
		}
		return fmt.Errorf("%w: %v", errLauncherStart, err)
	}
	return nil
}

// updateLauncher is the Update button: the latest release's installer, checked, in the place of exe and started.
func updateLauncher(c *http.Client, base, have, exe string, progress func(done, total int64), start func(string) error) (launcherInfo, error) {
	info, err := checkLauncher(c, base, have)
	if err != nil {
		return info, err
	}
	fresh := exe + ".new"
	if err := fetchLauncher(c, base+launcherExeName, info, fresh, progress); err != nil {
		return info, err
	}
	return info, swapLauncher(exe, fresh, start)
}

// cleanLauncherLeftovers runs at start: the installer this one replaced, and a download that was never finished.
// The replaced one may still be closing, so it is tried for a few seconds.
func cleanLauncherLeftovers(exe string) {
	os.Remove(exe + ".new")
	for i := 0; i < 10 && os.Remove(exe+".old") != nil && fileExists(exe+".old"); i++ {
		time.Sleep(time.Second)
	}
}

func fileExists(name string) bool { _, err := os.Stat(name); return err == nil }

func launcherErrorCode(err error) string {
	switch {
	case errors.Is(err, errLauncherNotNewer):
		return "notnewer"
	case errors.Is(err, errLauncherStart):
		return "cantstart"
	}
	return packErrorCode(err)
}

// noteCarResult remembers that the car waits for a recovery (Clean up and install), until a car action ends well.
func (a *app) noteCarResult(r inspection) {
	if r.CanRecover {
		a.recoverPending.Store(true)
	} else if r.Problem == "" {
		a.recoverPending.Store(false)
	}
}

// announceLauncher runs before the apps check: a newer installer, if there is one, is offered first (event
// "launchercheck"). Anything else, no internet included, is left to the apps check to report.
func (a *app) announceLauncher() {
	if !selfUpdates {
		return
	}
	info, err := checkLauncher(&http.Client{Timeout: 8 * time.Second}, latestPackBase(), installerVersion)
	if err == nil {
		a.emit("launchercheck", map[string]any{"Latest": info.Version, "Using": installerVersion, "SizeMB": (info.ExeSize + (1 << 20) - 1) >> 20})
	}
}

// updateLauncherNow is the page's Update installer button (doAction "launcherupdate"). It runs as a car action,
// so never during an install and no install can start meanwhile. Answers with events "launcherprogress" and
// "launcherdone"; after a good swap the new installer is running and this one closes.
func (a *app) updateLauncherNow() (string, error) {
	started := a.withCar(func() {
		done := func(version string, err error) {
			reason := ""
			if err != nil {
				reason = launcherErrorCode(err)
			}
			a.emit("launcherdone", map[string]string{"Version": version, "Error": reason})
		}
		if !selfUpdates {
			done("", errPackOff)
			return
		}
		if a.recoverPending.Load() {
			a.emit("launcherdone", map[string]string{"Version": "", "Error": "unfinished"})
			return
		}
		exe, err := launcherExe()
		if err != nil {
			done("", err)
			return
		}
		last := -1
		info, err := updateLauncher(&http.Client{Timeout: 30 * time.Minute}, latestPackBase(), installerVersion, exe,
			func(got, total int64) {
				if pct := int(got * 100 / total); pct != last {
					last = pct
					a.emit("launcherprogress", map[string]int{"Percent": pct})
				}
			}, startLauncher)
		if err != nil {
			done("", err)
			return
		}
		done(info.Version, nil)
		quitLauncher()
	})
	if !started {
		return "err_car_busy", nil
	}
	return "", nil
}
