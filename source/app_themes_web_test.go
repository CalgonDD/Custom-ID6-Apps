package main

import (
	"encoding/json"
	"os"
	"strings"
	"testing"
)

// The page's "App themes" switch (web/app.js, 2026-12-27): one choice, off unless the user turned it on, sent
// with an install as StoreLooks; beside it the size for the ticked apps and an honest time for this connection, or
// "use a cable" when the speed is not known; and plainly that it needs Tools or a hard disk when there is none.
func TestAppThemesSwitchOnThePage(t *testing.T) {
	page, err := os.ReadFile("web/index.html")
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(page), `<input type="checkbox" id="app-themes" class="switch">`) {
		t.Fatal("index.html: the App themes switch is missing or not plainly off")
	}
	script, _ := os.ReadFile("web/app.js")
	if !strings.Contains(string(script), "StoreLooks: appThemesOn(),") {
		t.Fatal("app.js: an install does not send the switch")
	}
	en, _ := os.ReadFile("web/i18n/en.json")
	var texts map[string]string
	if err := json.Unmarshal(en, &texts); err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"appThemesTitle", "appThemesSub", "appThemesSize", "appThemesTime", "appThemesCable", "appThemesCopying",
		"appThemesStored", "appThemesFailed", "themesNeedTools", "themesNoHdd"} {
		if texts[key] == "" {
			t.Errorf("en.json has no %s", key)
		}
	}
	for key, text := range texts { // the installer always shows plain names
		if strings.HasPrefix(key, "appThemes") && mBrandedName.MatchString(text) {
			t.Errorf("%s names an app with its M: %s", key, text)
		}
	}
	runNode(t, `
const store = {};
const localStorage = { getItem: (k) => (k in store ? store[k] : null), setItem: (k, v) => { store[k] = String(v); } };
const appList = [{ Name: "MBoost", ThemesKB: [30000, 31000] }, { Name: "MDrive", ThemesKB: [110000, 2048] }, { Name: "BM3" }];
const t = (key, vars) => key + (vars ? JSON.stringify(vars) : "");
const state = {}, THEME_MB = 64, mBranding = () => true;
`+pageSlices(t, "const APP_THEMES_KEY", "// end of app themes")+`
const eq = (got, want, what) => { if (JSON.stringify(got) !== JSON.stringify(want)) { console.log("FAIL " + what + ": " + JSON.stringify(got)); } };
eq(appThemesOn(), false, "off until turned on");
store[APP_THEMES_KEY] = "on"; eq(appThemesOn(), true, "remembered");
store[APP_THEMES_KEY] = "off"; eq(appThemesOn(), false, "remembered off");
eq(appThemesMB([], false), 0, "nothing ticked");
eq(appThemesMB(["MBoost", "MDrive", "BM3"], false), 137, "size with M, rounded up, an app without themes counts nothing");
eq(appThemesMB(["MBoost", "MDrive"], true), 33, "size without M");
eq(appThemesMinutes(137, 0), 0, "speed not known: no time");
eq(appThemesMinutes(137, 60), 41, "60 KB/s");
eq(appThemesMinutes(511, 13000), 5, "a cable: 4 min 43 s on a real car (2026-12-29)");
eq(appThemesMinutes(1, 2000), 1, "never 0 minutes when known");
const car = { tools: true, hdd: true };
eq(appThemesLine(["MBoost", "MDrive"], false, 2000, car), 'appThemesSize{"size":137} appThemesTime{"min":3}', "fast: size and time");
eq(appThemesLine(["MBoost", "MDrive"], false, 60, car), 'appThemesSize{"size":137} appThemesTime{"min":41} appThemesCable', "slow: time and the cable");
eq(appThemesLine(["MBoost", "MDrive"], false, 0, car), 'appThemesSize{"size":137} appThemesCable', "not measured: size and the cable");
eq(appThemesLine(["BM3"], false, 2000, car), "appThemesSub", "nothing to store: what the switch is");
eq(appThemesLine(["MBoost"], false, 2000, { tools: false, hdd: true }), "themesNeedTools", "no Tools");
eq(appThemesLine(["MBoost"], false, 2000, { tools: true, hdd: false }), "themesNoHdd", "no hard disk");
eq(installingTime(["MBoost"], 0), "installingMinute", "apps only: about a minute");
eq(installingTime(["MBoost"], 5), "", "themes, speed not known: no time rather than a wrong one");
state.linkKbps = 13000; store[APP_THEMES_KEY] = "on";
eq(installingTime(["MBoost", "MDrive"], 5), 'appThemesTime{"min":5}', "both kinds of themes");
`)
}

// What the page needs from Go: each app's size with and without the M, and the choice into the install.
func TestAppThemesChoiceReachesTheInstall(t *testing.T) {
	lookPayload(t)
	in, code := buildVehicleInput(actionInput{Head: "169.254.199.119", StoreLooks: true})
	if code != "" || !in.StoreLooks {
		t.Fatal(code, in.StoreLooks)
	}
	if in, _ := buildVehicleInput(actionInput{Head: "169.254.199.119"}); in.StoreLooks {
		t.Fatal("on without being asked")
	}
	data, err := (&app{}).bootstrap()
	if err != nil {
		t.Fatal(err)
	}
	for _, info := range data.Apps {
		p := pluginsNamed(t, info.Name)[0]
		want := [2]int64{(lookStoreBytes(p, false) + 1023) / 1024, (lookStoreBytes(p, true) + 1023) / 1024}
		if info.ThemesKB != want || (want[0] > 0) != storesLooks(info.Name) {
			t.Errorf("%s: %v, want %v", info.Name, info.ThemesKB, want)
		}
	}
}
