package main

// App downloads in the Windows installer (appfiles.go): the page's "Check for app updates" / Download line.
// Three page functions: goCheckApps(manual), goAppVersions() and goUseAppVersion(version). They answer
// through events ("appscheck", "appsversions", "appsprogress", "appsdone"), so the window never waits on the network.

import (
	"net/http"
	"os"
	"path/filepath"
	"sync"
	"time"
)

// appsState is which app files installs use: the built-in ones or a downloaded pack (set at start by pickApps,
// changed only by a download, under carBusy so never during a car action).
type appsState struct {
	mu         sync.Mutex
	version    string
	downloaded bool
}

// packDir is where downloaded app files are kept: %APPDATA%\ID6AppInstaller\apps.
func packDir() string {
	dir, err := os.UserConfigDir()
	if err != nil {
		return ""
	}
	return filepath.Join(dir, "ID6AppInstaller", "apps")
}

// useStartupApps picks the app files at start (main): a downloaded pack newer than the built-in apps, if any.
func (a *app) useStartupApps() {
	fsys, v := pickApps(embeddedPayload, installerVersion, packDir())
	bundled = fsys
	setAppList(packAppList(fsys))
	a.apps.version, a.apps.downloaded = v, v != "" && (v != installerVersion || !carriesApps) // the phone's are always a download
}

// builtInVersion is the version of the apps inside this installer: none ("") in the Android app.
func builtInVersion() string {
	if !carriesApps {
		return ""
	}
	return installerVersion
}

func (a *app) hasApps() bool {
	a.apps.mu.Lock()
	defer a.apps.mu.Unlock()
	return a.apps.version != ""
}

// recheckApps runs before an install: a downloaded pack is checked again, and if a file changed on disk since,
// the built-in apps are used instead. The phone has none: it is left with no apps and answers false (no install).
// Called inside withCar.
func (a *app) recheckApps() bool {
	a.apps.mu.Lock()
	defer a.apps.mu.Unlock()
	if !a.apps.downloaded {
		return true
	}
	if _, _, err := loadStoredPack(packDir()); err != nil {
		bundled = embeddedPayload
		if !carriesApps {
			a.apps.version, a.apps.downloaded = "", false
			return false
		}
		setAppList(builtInApps)
		a.apps.version, a.apps.downloaded = builtInVersion(), false
		a.emit("progress", map[string]string{"Text": "The downloaded apps failed their check; installing the built-in apps."})
	}
	return true
}

func (a *app) checkApps(manual bool) (string, error) {
	a.apps.mu.Lock()
	using := a.apps.version
	a.apps.mu.Unlock()
	go func() {
		a.announceLauncher()
		s := checkApps(&http.Client{Timeout: 8 * time.Second}, latestPackBase(), using)
		a.emit("appscheck", struct {
			appsStatus
			Manual bool
		}{s, manual})
	}()
	return "", nil
}

// appVersions answers "Choose app version": the releases with app files (event "appsversions").
func (a *app) appVersions() (string, error) {
	a.apps.mu.Lock()
	using := a.apps.version
	a.apps.mu.Unlock()
	go func() {
		versions, err := listAppVersions(&http.Client{Timeout: 15 * time.Second}, releasesAPI)
		code := ""
		if err != nil {
			code = packErrorCode(err)
		}
		a.emit("appsversions", map[string]any{"Using": using, "BuiltIn": builtInVersion(), "Versions": versions,
			"Error": code, "Allowed": downloadsAllowed(installerVersion)})
	}()
	return "", nil
}

// useAppVersion switches the apps installs use: version "" or this installer's own version is the built-in
// apps; any other is downloaded from that release (kept even if older: going back). Runs as a car action
// (withCar), so no install reads the app files while they are swapped. Answers with event "appsdone".
func (a *app) useAppVersion(version string) (string, error) {
	// The phone has no built-in apps, so "" (the built-in version) is not a choice there.
	if (version != "" || !carriesApps) && !packVersionName.MatchString(version) {
		return "err_bad_version", nil
	}
	started := a.withCar(func() {
		if carriesApps && (version == "" || version == installerVersion) {
			code := ""
			if err := useBuiltInApps(packDir()); err != nil {
				code = "damaged"
			} else {
				a.apps.mu.Lock()
				bundled = embeddedPayload
				setAppList(builtInApps)
				a.apps.version, a.apps.downloaded = installerVersion, false
				a.apps.mu.Unlock()
			}
			a.emit("appsdone", map[string]string{"Version": installerVersion, "Error": code})
			return
		}
		base := packBase(version)
		var size int64
		if info, _, _, err := checkPack(&http.Client{Timeout: 15 * time.Second}, base); err == nil {
			size = info.ZipSize
		}
		last := -1
		progress := func(done int64) {
			if size > 0 {
				if pct := int(done * 100 / size); pct != last && pct <= 100 {
					last = pct
					a.emit("appsprogress", map[string]int{"Percent": pct})
				}
			}
		}
		fsys, v, code := downloadApps(&http.Client{Timeout: 30 * time.Minute}, base, version, packDir(), installerVersion, progress)
		if code == "" {
			a.apps.mu.Lock()
			bundled = fsys
			setAppList(packAppList(fsys))
			a.apps.version, a.apps.downloaded = v, true
			a.apps.mu.Unlock()
		}
		a.emit("appsdone", map[string]string{"Version": v, "Error": code})
	})
	if !started {
		return "err_car_busy", nil
	}
	return "", nil
}

// prepareLanguage is the apps' language for an install: English, or the stored download made for the app files in
// use, fetched now if it is not there yet. On failure the code says why (langErrorCode); English is never put in its
// place. Called inside withCar.
func (a *app) prepareLanguage(code string) (appLanguage, string) {
	if code == "" || code == "en" {
		return appLanguage{}, ""
	}
	if _, ok := appLanguageNames[code]; !ok {
		return appLanguage{}, "badlang"
	}
	a.apps.mu.Lock()
	version := a.apps.version
	a.apps.mu.Unlock()
	if packPublicKey == "" || !packVersionName.MatchString(version) {
		return appLanguage{}, "off"
	}
	if l, err := loadLanguage(langDir(), code, version); err == nil {
		return l, ""
	}
	c, base := &http.Client{Timeout: 30 * time.Minute}, packBase(version)
	if code == offlineLanguage && version == installerVersion { // inside this installer, no internet needed
		c.Transport, base = http.NewFileTransportFS(offlineFiles), "file:///"
	}
	last := -1
	err := downloadLanguage(c, base, code, version, langDir(),
		func(done, total int64) {
			if pct := int(done * 100 / total); pct != last && pct <= 100 {
				last = pct
				a.emit("langprogress", map[string]any{"Language": code, "Percent": pct})
			}
		})
	l, lerr := appLanguage{}, err
	if err == nil {
		l, lerr = loadLanguage(langDir(), code, version)
	}
	if lerr != nil {
		return appLanguage{}, langErrorCode(lerr)
	}
	return l, ""
}

// pickAppLanguage saves the language picked for the apps and fetches it straight away (event "langdone").
func (a *app) pickAppLanguage(code string) (string, error) {
	if err := saveAppLanguage(code); err != nil {
		return "err_bad_language", nil
	}
	if !a.withCar(func() {
		_, errCode := a.prepareLanguage(code)
		a.emit("langdone", map[string]string{"Language": code, "Error": errCode})
	}) {
		return "err_car_busy", nil
	}
	return "", nil
}
