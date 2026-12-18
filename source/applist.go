package main

// The app list (docs/superpowers/specs/2026-12-14-app-list-in-download-design.md). apps.json is the one list of
// apps, in tick-box order: folder name, worker, iDrive menu slot (connector), extra files (names ending in -qnx
// are programs, made executable), the line shown for it, its settings files outside the plugin folder (removed
// only when the app itself is uninstalled) and whether its buttons follow the MTools accent colour. A release's
// signed app files carry that release's list, so a downloaded pack can add an app with no new installer. The
// special rules stay in code, by name: M Apps and its five (mAppsMembers), the tune apps, MHDLive's looks,
// MStrobe's cars, SaveDiag's script. An app that needs new installer code says so in "needs".

import (
	_ "embed"
	"encoding/json"
	"fmt"
	"os"
	"regexp"
	"strings"
)

type appEntry struct {
	Name     string            `json:"name"`
	Worker   string            `json:"worker"`
	Slot     string            `json:"slot"`
	Extras   []string          `json:"extras,omitempty"`
	Display  map[string]string `json:"display"`
	Settings []string          `json:"settings,omitempty"`
	Accent   bool              `json:"accent,omitempty"`
	Needs    string            `json:"needs,omitempty"` // lowest installer version with the code this app needs
}

type plugin struct {
	name, worker, connector string
	extras                  []string
	display                 map[string]string
	settings                []string
	accent                  bool
	needs                   string
}

func (e appEntry) plugin() plugin {
	return plugin{name: e.Name, worker: e.Worker, connector: e.Slot, extras: e.Extras, display: e.Display,
		settings: e.Settings, accent: e.Accent, needs: e.Needs}
}

//go:embed apps.json
var builtInAppsJSON []byte

// Set by package variable initialisers, not init(): other package variables (tests' too) read apps.
var (
	builtInEntries = parseAppList(builtInAppsJSON)
	builtInApps    = entryPlugins(builtInEntries)
	// apps is the list installs use: the built-in one, or the downloaded pack's (setAppList). appExtraFiles and
	// accentApps follow it.
	apps, appExtraFiles, accentApps = appListParts(builtInApps)
)

func parseAppList(data []byte) []appEntry {
	var entries []appEntry
	if err := json.Unmarshal(data, &entries); err != nil {
		panic("apps.json: " + err.Error())
	}
	return entries
}

func entryPlugins(entries []appEntry) []plugin {
	var list []plugin
	for _, e := range entries {
		list = append(list, e.plugin())
	}
	return list
}

// setAppList makes list the apps installs use.
func setAppList(list []plugin) { apps, appExtraFiles, accentApps = appListParts(list) }

// appListParts: M Apps keeps its five apps' settings and records in the same files, so uninstalling M Apps on
// its own takes them as uninstalling the five would; a swap never runs uninstallScript.
func appListParts(list []plugin) ([]plugin, map[string][]string, []string) {
	list = append([]plugin{}, list...)
	settings := map[string][]string{}
	var accent, members []string
	for _, a := range list {
		settings[a.name] = a.settings
		if a.accent {
			accent = append(accent, a.name)
		}
	}
	for _, m := range mAppsMembers {
		members = append(members, settings[m]...)
	}
	for i := range list {
		if list[i].name == "MApps" {
			list[i].settings, settings["MApps"] = members, members
		}
	}
	return list, settings, accent
}

// displayName is the English line for an app (the name itself if unknown).
func displayName(name string) string {
	for _, a := range apps {
		if a.name == name && a.display["en"] != "" {
			return a.display["en"]
		}
	}
	return name
}

// appLabel is an app's line in the page's language, else English.
func appLabel(a plugin, lang string) string {
	if s := a.display[lang]; s != "" {
		return s
	}
	return displayName(a.name)
}

// needsNewerInstaller: the app needs code this installer does not have.
func (a plugin) needsNewerInstaller() bool { return a.needs != "" && newerVersion(a.needs, installerVersion) }

// requiredAppFiles is every file an install of a reads from the app files.
func requiredAppFiles(a plugin) []string {
	var files []string
	for _, f := range append([]string{a.name + ".manifest", a.name + ".xml", a.name + "_ALL_Images.zip",
		a.name + "_ALL_Texts.zip", "lib" + a.name + ".so", a.worker}, a.extras...) {
		files = append(files, "payload/"+a.name+"/"+f)
	}
	switch a.name {
	case "MStrobe":
		for _, car := range mstrobeCars[1:] {
			for _, f := range []string{"MStrobe_ALL_Images.zip", "MStrobe_screen.pak", "MApps_MStrobe_screen.pak"} {
				files = append(files, mstrobeCarsDir+"/"+car+"/"+f)
			}
		}
	case "MHDLive":
		files = append(files, mhdliveV2Dir+"/MHDLive.xml", mhdliveV2Dir+"/MHDLive_screen.pak")
	}
	return files
}

var (
	appNamePattern = regexp.MustCompile(`^[A-Za-z][A-Za-z0-9]{1,31}$`)
	appSlotPattern = regexp.MustCompile(`^[0-9]{1,5}$`)
	appFilePattern = regexp.MustCompile(`^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$`)
)

// checkAppList keeps the pack's entries that are safe and complete: a plain name, a digits-only slot no other
// app uses, plain file names (no folders), an English line, a valid "needs", and every file in the pack (files).
// The pack is signed, but a bad entry is still dropped, never installed; the rest of the list is used.
func checkAppList(entries []appEntry, files map[string]string) []plugin {
	var list []plugin
	names, slots := map[string]bool{}, map[string]bool{}
	for _, e := range entries {
		if reason := badAppEntry(e, files, names, slots); reason != "" {
			fmt.Fprintf(os.Stderr, "app list: %q left out: %s\n", e.Name, reason)
			continue
		}
		names[e.Name], slots[e.Slot] = true, true
		list = append(list, e.plugin())
	}
	return list
}

func badAppEntry(e appEntry, files map[string]string, names, slots map[string]bool) string {
	switch {
	case !appNamePattern.MatchString(e.Name):
		return "bad name"
	case names[e.Name]:
		return "listed twice"
	case !appSlotPattern.MatchString(e.Slot):
		return "bad slot"
	case slots[e.Slot]:
		return "slot already used"
	case strings.TrimSpace(e.Display["en"]) == "":
		return "no English line"
	case e.Needs != "" && !packVersionName.MatchString(e.Needs):
		return "bad needs"
	}
	for _, f := range append(append([]string{e.Worker}, e.Extras...), e.Settings...) {
		if !appFilePattern.MatchString(f) || strings.Contains(f, "..") {
			return "bad file name " + f
		}
	}
	for _, f := range requiredAppFiles(e.plugin()) {
		if _, ok := files[f]; !ok {
			return "missing " + f
		}
	}
	return ""
}
