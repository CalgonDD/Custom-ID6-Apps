package main

// The app list (apps.json, docs/superpowers/specs/2026-12-14-app-list-in-download-design.md): the built-in list
// gives today's apps, and a downloaded pack's list can add apps, checked entry by entry.

import (
	"slices"
	"strings"
	"testing"
)

func TestTheAppListFileGivesTodaysApps(t *testing.T) {
	var names []string
	for _, a := range builtInApps {
		names = append(names, a.name)
	}
	want := []string{"MBoost", "MShift", "MHDLive", "MCodes", "MStrobe", "MTemps", "MLaunch", "MTools", "MService",
		"Airplay", "BM3", "MGFlasher", "MHybrid", "SaveDiag", "MDrive", "MxDrive", "MDPF", "MTyres", "MApps"}
	if !slices.Equal(names, want) {
		t.Fatalf("apps = %v", names)
	}
	if accent := slices.Sorted(slices.Values(accentApps)); !slices.Equal(accent, []string{"BM3", "MApps", "MCodes", "MDPF", "MDrive", "MGFlasher", "MHDLive", "MHybrid", "MLaunch", "MService", "MStrobe", "MTools", "MTyres", "MxDrive", "SaveDiag"}) {
		t.Fatalf("accent apps = %v", accentApps)
	}
	if displayName("MTemps") != "MTemps (oil, coolant, gearbox warm-up)" || displayName("Nope") != "Nope" {
		t.Fatalf("display = %q", displayName("MTemps"))
	}
	mtools := appNamed(t, "MTools")
	if mtools.worker != "mtools-snow-qnx" || mtools.connector != "204" || !slices.Equal(mtools.extras,
		[]string{"mtools-picture-qnx", "dash-screen-qnx", "MTools_screen.pak", "mtools-accent-qnx", "accent-apps.map", "mtools-theme-qnx"}) {
		t.Fatalf("MTools = %+v", mtools)
	}
	if !slices.Equal(appExtraFiles["MShift"], []string{"MShift-shift-light", "MShift-shift-rpm", "MShift-speed-unit", "MShift-speed-source"}) {
		t.Fatalf("MShift settings = %v", appExtraFiles["MShift"])
	}
	for _, m := range mAppsMembers {
		for _, f := range appExtraFiles[m] {
			if !slices.Contains(appExtraFiles["MApps"], f) {
				t.Fatalf("M Apps settings miss %s", f)
			}
		}
	}
}

// packFilesFor lists every file the entries need, as a pack's file list does.
func packFilesFor(entries []appEntry) map[string]string {
	files := map[string]string{"payload/tools/" + fileOpsName: "x"}
	for _, e := range entries {
		for _, f := range requiredAppFiles(e.plugin()) {
			files[f] = "x"
		}
	}
	return files
}

func TestAPackListCanAddAnApp(t *testing.T) {
	newApp := appEntry{Name: "MNew", Worker: "mnew-qnx", Slot: "230", Extras: []string{"dash-screen-qnx", "MNew_screen.pak"},
		Display: map[string]string{"en": "MNew (something new)", "de": "MNew (etwas Neues)"}, Settings: []string{"MNew-units"}}
	later := newApp
	later.Name, later.Slot, later.Needs = "MLater", "245", "v99.0.0"
	entries := append(append([]appEntry{}, builtInEntries...), newApp, later)
	list := checkAppList(entries, packFilesFor(entries))
	got := map[string]plugin{}
	for _, p := range list {
		got[p.name] = p
	}
	if len(list) != len(builtInEntries)+2 {
		t.Fatalf("list has %d apps", len(list))
	}
	if p := got["MNew"]; p.worker != "mnew-qnx" || p.display["de"] != "MNew (etwas Neues)" || p.needs != "" {
		t.Fatalf("MNew = %+v", p)
	}
	if got["MLater"].needs != "v99.0.0" {
		t.Fatalf("MLater = %+v", got["MLater"])
	}
	_, settings, _ := appListParts(list)
	if got["MApps"].connector != "206" || !slices.Contains(settings["MApps"], "MShift-shift-rpm") {
		t.Fatalf("M Apps keeps its rule: %+v", settings["MApps"])
	}
}

func TestBadAppListEntriesAreDropped(t *testing.T) {
	good := appEntry{Name: "MNew", Worker: "mnew-qnx", Slot: "230", Display: map[string]string{"en": "MNew"}}
	bad := map[string]func(e *appEntry){
		"path in name":     func(e *appEntry) { e.Name = "../MNew" },
		"short name":       func(e *appEntry) { e.Name = "M" },
		"slash in worker":  func(e *appEntry) { e.Worker = "bin/mnew-qnx" },
		"dots in extras":   func(e *appEntry) { e.Extras = []string{".."} },
		"slash in setting": func(e *appEntry) { e.Settings = []string{"../../etc/passwd"} },
		"letters in slot":  func(e *appEntry) { e.Slot = "23a" },
		"slot taken":       func(e *appEntry) { e.Slot = "224" }, // MBoost's
		"no english name":  func(e *appEntry) { e.Display = map[string]string{"de": "MNew"} },
		"bad needs":        func(e *appEntry) { e.Needs = "soon" },
	}
	for name, spoil := range bad {
		e := good
		spoil(&e)
		entries := append(append([]appEntry{}, builtInEntries...), e)
		list := checkAppList(entries, packFilesFor(append(append([]appEntry{}, builtInEntries...), good)))
		if len(list) != len(builtInEntries) {
			t.Errorf("%s: kept (%d apps)", name, len(list))
		}
	}
	// Its files missing from the pack.
	entries := append(append([]appEntry{}, builtInEntries...), good)
	if list := checkAppList(entries, packFilesFor(builtInEntries)); len(list) != len(builtInEntries) {
		t.Errorf("missing files: kept (%d apps)", len(list))
	}
	// The same name twice: only the first is kept.
	twice := append(append([]appEntry{}, builtInEntries...), builtInEntries[0])
	if list := checkAppList(twice, packFilesFor(builtInEntries)); len(list) != len(builtInEntries) {
		t.Errorf("duplicate name: %d apps", len(list))
	}
}

func TestAnAppNeedingANewerInstallerCannotBeInstalled(t *testing.T) {
	later := appEntry{Name: "MLater", Worker: "mlater-qnx", Slot: "245", Display: map[string]string{"en": "MLater"}, Needs: "v99.0.0"}
	entries := append(append([]appEntry{}, builtInEntries...), later)
	old := apps
	t.Cleanup(func() { setAppList(old) })
	setAppList(checkAppList(entries, packFilesFor(entries)))
	if _, err := selectedApps([]string{"MLater"}); err == nil || !strings.Contains(err.Error(), "newer installer") {
		t.Fatalf("MLater ticked: %v", err)
	}
	if _, err := selectedApps([]string{"MBoost"}); err != nil {
		t.Fatal(err)
	}
}
