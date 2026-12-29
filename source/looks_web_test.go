package main

import (
	"os"
	"os/exec"
	"strings"
	"testing"
)

// "One look for all apps" on the page (web/app.js): the look it shows is the look every such app is installed with,
// also an app that had no look of its own saved when it was picked (an app new in this installer). Report 2026-12-22:
// "selecting the same theme for all ... doesn't apply the entire theme on all of them".
func TestSameLookCoversEveryApp(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	text := strings.ReplaceAll(string(page), "\r\n", "\n")
	from, to := strings.Index(text, "const lookKey ="), strings.Index(text, "// renderAppLists (re)builds")
	if from < 0 || to < from {
		t.Fatal("the look functions moved in web/app.js")
	}
	script := `
const store = {};
const localStorage = { getItem: (k) => (k in store ? store[k] : null), setItem: (k, v) => { store[k] = v; }, removeItem: (k) => { delete store[k]; } };
const L = ["Current", "Track", "Neon"];
const MAPPS_MEMBERS = ["MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"], ONE_TUNE_APPS = ["MHDLive", "BM3", "MGFlasher"];
const ticks = {}, box = (prefix, name) => (ticks[prefix + ":" + name] ? { checked: true } : null);
let appList = [{ Name: "MBoost", Looks: [...L, "Clean"] }, { Name: "MCodes", Looks: L }, { Name: "MHDLive", Looks: ["Classic", "V2"] }, { Name: "BM3", Looks: [] }];
` + text[from:to] + `
const state = { onCar: null, carLanguage: "" }, field = { value: "de" }, el = () => field;
const fail = (m) => { console.log("FAIL " + m); process.exitCode = 1; };
// one language file for all apps on the car: another language needs every one of them installed again
if (languageDue().length) fail("due before the car is known");
state.onCar = ["MBoost", "BM3"]; state.carLanguage = "en";
if (languageDue().join() !== "MBoost,BM3") fail("another language: " + languageDue());
field.value = "en"; if (languageDue().length) fail("the car has this language already");
state.carLanguage = "fr"; if (languageDue().join() !== "MBoost,BM3") fail("back to English: " + languageDue());
state.carLanguage = ""; if (languageDue().length) fail("due with the car's language not known");
// picked for all, as openSameLook does
sameLookApps().forEach((a) => setLook(a.Name, "Track")); setSameLook("Track");
// a newer installer brings an app that has no look saved
appList.push({ Name: "MDrive", Looks: L });
if (sameLook() !== "Track") fail("same look forgotten: " + sameLook());
if (chosenLook("MDrive") !== "Track") fail("new app MDrive gets " + chosenLook("MDrive"));
if (chosenLook("MBoost") !== "Track") fail("MBoost gets " + chosenLook("MBoost"));
if (chosenLook("MHDLive") !== "Classic") fail("MHDLive was touched: " + chosenLook("MHDLive"));
// one app changed on its own: the same look is off, and each app keeps what it had
setLook("MCodes", "Neon"); setSameLook("");
if (chosenLook("MCodes") !== "Neon" || chosenLook("MBoost") !== "Track" || chosenLook("MDrive") !== "Current") fail("own looks wrong");
// The apps already on the car get the same look only by being installed again (2026-12-23): they are due,
// whenever the car's apps become known, until one install has put the look on all of them.
const due = (onCar) => sameLookDue(onCar).join(",");
if (due(["MBoost", "MHDLive"]) !== "") fail("due without a same look: " + due(["MBoost", "MHDLive"]));
setSameLook("Track");
if (due(["MBoost", "MHDLive", "BM3", "MCodes"]) !== "MBoost,MCodes") fail("due: " + due(["MBoost", "MHDLive", "BM3", "MCodes"]));
sameLookInstalled(["MBoost"], [], ["MBoost", "MCodes"]);   // MCodes was left out: still due
if (due(["MBoost", "MCodes"]) !== "MBoost,MCodes") fail("done too early");
sameLookInstalled(["MBoost", "MCodes", "MDrive"], [], ["MBoost", "MCodes"]);
if (due(["MBoost", "MCodes"]) !== "") fail("due after it was installed: " + due(["MBoost", "MCodes"]));
setSameLook("Neon");   // another look: due again
if (due(["MBoost", "MCodes"]) !== "MBoost,MCodes") fail("a new same look is not due");
// an M Apps swap the user ticked is not undone by ticking the other side for the look
ticks["install:MApps"] = true;
if (!swapTicked("MBoost") || swapTicked("MApps") || swapTicked("MCodes")) fail("swap to M Apps not seen");
delete ticks["install:MApps"]; ticks["install:MLaunch"] = true;
if (!swapTicked("MApps") || swapTicked("MBoost")) fail("swap to one of the five not seen");
delete ticks["install:MLaunch"];
// an app that was removed in the same run no longer needs the look
sameLookInstalled(["MBoost"], ["MCodes"], ["MBoost", "MCodes"]);
if (due(["MBoost"]) !== "") fail("due although the other app was removed");
// switched off and on again: the car may have changed in between, so due again
setSameLook(""); setSameLook("Neon");
if (due(["MBoost"]) !== "MBoost") fail("not due after the same look was off");
// M Apps replaces its five apps (and the other way round): what it replaced counts as done
appList.push({ Name: "MApps", Looks: L });
sameLookInstalled(["MApps"], [], ["MBoost", "MShift"]);
if (due(["MApps"]) !== "") fail("due after M Apps replaced the five");
setSameLook("Track");
sameLookInstalled(["MBoost"], [], ["MApps"]);
if (due(["MBoost"]) !== "") fail("due after an app replaced M Apps");
`
	out, err := exec.Command(node, "-e", script).CombinedOutput()
	if err != nil || strings.Contains(string(out), "FAIL") {
		t.Fatalf("%v\n%s", err, out)
	}
}

// Update all (issue 105): every app on the car, also those without a look; not over a removal or an M Apps swap.
func TestUpdateAllTicksEveryAppOnTheCar(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	text := strings.ReplaceAll(string(page), "\r\n", "\n")
	from := strings.Index(text, "function updatable(")
	if from < 0 {
		t.Fatal("Update all is not in web/app.js")
	}
	to := from + strings.Index(text[from:], "// One drawing per app")
	script := `
const boxes = {}, state = { onCar: null };
for (const n of ["MApps", "MCodes", "MHDLive", "MTools", "MDrive", "New"]) for (const p of ["install", "uninstall"]) boxes[p + n] = { checked: false };
boxes.installNew.disabled = true;
const box = (p, n) => boxes[p + n], swapTicked = (n) => n === "Swapped";
const choose = (n, p, on) => { if (!box(p, n).disabled) box(p, n).checked = on; };
const ticked = () => Object.keys(boxes).filter((k) => boxes[k].checked).join(",");
` + text[from:to] + `
const is = (want, what) => { if (ticked() !== want) { console.log("FAIL " + what + ": " + ticked()); process.exitCode = 1; } };
updateAll(); is("", "nothing on the car");
state.onCar = ["MApps", "MCodes", "MHDLive", "MTools", "New", "Swapped"];
updateAll(); is("installMApps,installMCodes,installMHDLive,installMTools", "all");
updateAll(); is("", "pressed again");
boxes.uninstallMCodes.checked = true; boxes.installMTools.checked = true;
updateAll(); is("installMApps,uninstallMCodes,installMHDLive,installMTools", "a removal stays");
`
	out, err := exec.Command(node, "-e", script).CombinedOutput()
	if err != nil || strings.Contains(string(out), "FAIL") {
		t.Fatalf("%v\n%s", err, out)
	}
}

// The iDrive themes sheet (themes.go): a row per theme with Remove for the ones on the car, Add for the ones this
// iDrive version can get (off while Tools or the hard disk is missing), and the reason said in the sheet.
func TestThemesSheetShowsWhatCanBeDone(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	text := strings.ReplaceAll(string(page), "\r\n", "\n")
	from, to := strings.Index(text, "// ---------------- iDrive themes"), strings.Index(text, "// ---------------- boot")
	draw := strings.Index(text, "function drawSpace(")
	if from < 0 || to < from || draw < 0 {
		t.Fatal("the themes sheet is not in web/app.js")
	}
	script := `
const mk = () => ({ kids: [], style: {}, classList: { toggle() {} }, append(...k) { this.kids.push(...k); }, replaceChildren(...k) { this.kids = k; } });
const els = {}, el = (id) => els[id] || (els[id] = mk()), document = { createElement: mk };
const state = { busy: false, fingerprint: "x", car: null, fallbackStrings: { themenoroomText: "", themeinuseText: "" } };
const t = (k, v) => k + (v && v.reason ? ":" + v.reason : ""), ERROR_CODES = {}, told = [];
const tellProblem = (code) => told.push(code), setCarConnected = () => {}, setBusy = () => {}, updateButtonStates = () => {};
const themeNeeds = () => ({ tools: true, hdd: true });
` + text[draw:draw+strings.Index(text[draw:], "\n}\n")+3] + text[from:to] + `
const rows = () => el("theme-rows").kids.map((r) => { const b = r.kids[2]; return r.kids[1].kids[1].textContent + "/" + (b && b.onclick ? b.textContent + (b.disabled ? "-off" : "") : ""); }).join(" ");
const is = (got, want, what) => { if (got !== want) { console.log("FAIL " + what + ": " + got); process.exitCode = 1; } };
const car = { HDD: true, Tools: true, OnCar: ["vice", "tokyo"], InUse: "vice", Sizes: { vice: 66, stripe: 67 }, HddFreeMB: 90000, HddTotalMB: 100000 };
onThemes("themes", car);
is(rows(), "themeInUse/removeBtn themeSize/addBtn themeNone/ themeOnCar/removeBtn themeNone/", "rows");
is(el("themes-status").textContent, "", "nothing to say");
is(el("themes-space").hidden, false, "hard disk bar");
onThemes("themes", { ...car, Tools: false });
is(rows().split(" ")[1], "themeSize/addBtn-off", "Add is off without Tools");
is(el("themes-status").textContent, "themesNeedTools", "the reason without Tools");
onThemes("themes", { ...car, Sizes: null, ListError: "notforversion", HddTotalMB: 0 });
is(el("themes-status").textContent, "themesNotForVersion", "no themes for this version");
is(el("themes-space").hidden, true, "unknown space is hidden");
is(rows().split(" ")[1], "themeNone/", "this version has no themes");
onThemes("themes", { ...car, Sizes: null, ListError: "nointernet" });
is(rows().split(" ")[1], "/", "a list that could not be checked says nothing about the version");
onThemes("themeremove", { ...car, Theme: "vice", Problem: "themeinuse", Note: "still writable" });
is(el("themes-status").textContent, "themeinuseText\nthemeNote", "a refusal and the drive note");
onThemes("themeadd", { ...car, Theme: "stripe", OnCar: ["vice", "tokyo", "stripe"] });
is(el("themes-status").textContent, "themeAdded", "added");
onThemeProgress({ Theme: "stripe", Stage: "copy", Percent: 50, MB: 64 });
is(el("theme-rows").kids[1].kids[2].value, 50, "progress");
onThemes("themes", { Problem: "noreply" });
is(told.join(), "noreply", "a lost connection uses the usual box");
`
	out, err := exec.Command(node, "-e", script).CombinedOutput()
	if err != nil || strings.Contains(string(out), "FAIL") {
		t.Fatalf("%v\n%s", err, out)
	}
}

// iDrive themes on the Apps page (2026-12-29): an install left them out unless the user also found the sheet under
// Tools, and Tools on the car then said "not on this car". Ticked here, they go on after the apps.
func TestIDriveThemesAreInstalledWithTheApps(t *testing.T) {
	page, err := os.ReadFile("web/index.html")
	if err != nil {
		t.Fatal(err)
	}
	for _, id := range []string{`id="theme-pick"`, `id="theme-pick-sub"`, `id="theme-chips"`, `id="done-idrive-themes"`} {
		if !strings.Contains(string(page), id) {
			t.Errorf("index.html has no %s", id)
		}
	}
	runNode(t, `
const mk = () => ({ kids: [], style: {}, hidden: false, textContent: "", classList: { on: new Set(), toggle(c, v) { v ? this.on.add(c) : this.on.delete(c); } },
  append(...k) { this.kids.push(...k); }, appendChild(k) { this.kids.push(k); }, replaceChildren(...k) { this.kids = k; } });
const els = {}, el = (id) => els[id] || (els[id] = mk()), document = { createElement: mk, querySelectorAll: () => [] };
const strings = { themefailText: "", themecopybadText: "" };
const state = { busy: false, fingerprint: "x", car: null, onCar: [], fallbackStrings: strings, step: 2 };
const t = (k, v) => k + (v && v.version ? ":" + v.version : v && v.size ? ":" + v.size : ""), ERROR_CODES = { err_car_busy: "errCarBusy" };
let ticked = [], removing = [], calls = [], told = [], swapQ = null, code = "", status = "";
const checkedApps = (p) => (p === "install" ? ticked : removing), box = (p, n) => ({ checked: (p === "install" ? ticked : removing).includes(n) });
const tellProblem = (c) => told.push(c), setCarConnected = (c) => { state.car = c; }, setBusy = (b) => { state.busy = b; }, setStatus = (s) => { status = s; };
const buildInput = () => ({}), goStep = (n) => { state.step = n; }, keepRemoves = () => {}, swapQuestion = () => swapQ, updateButtonStates = () => {}, renderRows = () => {};
const confirmModal = (a, b, c, go) => go(), uninstallSelectedNames = () => "", MAPPS_MEMBERS = [], appDisplay = (n) => n, appLooks = () => [], sameLookInstalled = () => {};
const askLinkSpeed = () => {}, renderAppLists = () => {}, tickDue = () => {}, appThemesOn = () => false, installingTime = () => "", mBranding = () => false, appThemesLine = () => "";
let brandingTicks = [];
const window = { goDoAction: (kind, input) => { calls.push(kind + (input && input.IDriveTheme ? ":" + input.IDriveTheme : "")); return Promise.resolve(code); } };
const ACTIONS = { install: () => calls.push("install"), uninstallselected: () => calls.push("uninstallselected"), recover: () => calls.push("recover") };
const drawSpace = () => {};
`+pageSlices(t, "// What both kinds of themes need", "// How fast this connection sends")+pageSlices(t, "function tryAgain()", "const PROBLEM_BUTTONS")+pageSlices(t, "function startChanges(", "function openDiagnostics()")+pageSlices(t, "// ---------------- iDrive themes", "// ---------------- boot")+`
const eq = (got, want, what) => { got = JSON.stringify(got); want = JSON.stringify(want); if (got !== want) console.log("FAIL " + what + ": " + got + " want " + want); };
const chips = () => el("theme-chips").kids.map((c) => (c.kids[0].checked ? "x" : "-") + (c.kids[0].disabled ? "off" : "")).join(" ");
const done = () => el("done-list").kids.map((l) => l.kids.map((k) => k.textContent).join("=")).join(" ");
const allDone = () => !el("step-done").classList.on.has("not-all");   // the green tick and "All done"
const tick = (n, on) => { const c = el("theme-chips").kids[THEMES.findIndex((x) => x[0] === n)].kids[0]; c.checked = on; c.onchange(); };
const answer = (r) => { setBusy(false); onThemes("themeadd", r); };   // as the event does
const good = { OfferRestart: true, Installed: ["MBoost", "MTools"] };

// what can be ticked
state.onCar = ["MTools"];
state.car = { Version: "NBTevo_V20153I", TotalMB: 9, HddTotalMB: 9, ThemesMade: true, ThemesOnCar: ["tokyo"] };
renderThemePick(); eq(chips(), "- - - xoff -", "Tokyo is on the car already"); eq(el("theme-pick-sub").textContent, "themesLead", "what they are");
tick("vice", true); tick("christmas", true); eq(themesToAdd(), ["vice", "christmas"], "ticked"); eq(el("theme-pick-sub").textContent, "themeSize:128", "size");
state.onCar = []; renderThemePick(); eq(chips(), "-off -off -off xoff -off", "no Tools"); eq(el("theme-pick-sub").textContent, "themesNeedTools", "why"); eq(themesToAdd(), [], "nothing goes without Tools");
ticked = ["MTools"]; renderThemePick(); eq(themesToAdd(), ["vice", "christmas"], "Tools ticked too: the ticks are still there");
state.car.HddTotalMB = 0; renderThemePick(); eq(el("theme-pick-sub").textContent, "themesNoHdd", "no hard disk"); state.car.HddTotalMB = 9;
state.car.ThemesMade = false; renderThemePick(); eq(el("theme-pick-sub").textContent, "themesNotForVersion:NBTevo_V20153I", "another iDrive version"); eq(themesToAdd(), [], "never sent there");
state.car.ThemesMade = true; renderThemePick();

// apps, then removals, then each theme, then Done
ticked = ["MBoost", "MTools"]; removing = ["MShift"];
startChanges(); eq(calls, ["install"], "the apps first");
afterAction("install", good); eq(calls, ["install", "uninstallselected"], "then the removal");
afterAction("uninstallselected", { OfferRestart: true }); eq(calls.slice(2), ["themeadd:vice"], "then the first theme"); eq(state.step, 3, "still installing");
onThemeProgress({ Theme: "vice", Stage: "copy", Percent: 50, MB: 64 }); eq(status, "Vice: themeCopying", "it says what it is doing");
answer({ Theme: "vice", HDD: true, HddFreeMB: 8, HddTotalMB: 9, OnCar: ["vice", "tokyo"] }); eq(calls.slice(3), ["themeadd:christmas"], "one at a time");
answer({ Theme: "christmas", HDD: true, HddFreeMB: 8, HddTotalMB: 9, OnCar: ["vice", "tokyo"], Problem: "themecopybad" });
eq(state.step, 4, "Done"); eq(done(), "MBoost=doneAdded MTools=doneAdded MShift=doneRemoved Vice=themeOnCar Christmas=themecopybadText", "one line each, a failure with its reason");
eq(allDone(), false, "Christmas is missing: not all done"); eq(el("done-list").kids.map((l) => l.kids[1].className || "").join(), ",,,,warn", "the failed line stands out");
eq(el("done-idrive-themes").hidden, false, "where to choose them"); eq(state.flow, null, "over"); eq(state.busy, false, "free again");
eq(themesToAdd(), ["christmas"], "the one that failed stays ticked"); eq(state.car.ThemesOnCar, ["vice", "tokyo"], "the car's themes are kept up to date");

// the connection drops: the box says why, no more are tried, and the apps still count as installed
el("done-list").kids = []; calls = []; ticked = ["MTools"]; removing = []; tick("stripe", true);
startChanges(); afterAction("install", good); answer({ Theme: "stripe", Problem: "noreply" });
eq(calls, ["install", "themeadd:stripe"], "no second try on a lost car"); eq(told, ["noreply"], "the usual box"); eq(state.step, 4, "the apps are installed");
eq(done(), "MTools=doneUpdated Stripe=p_noreply Christmas=p_noreply", "both named"); eq(el("done-idrive-themes").hidden, true, "none was added");
ticked = []; calls = []; tryAgain(); eq(calls, ["themeadd:stripe"], "Try again sends the themes that are still ticked"); answer({ Theme: "stripe", Problem: "noreply" });

// a failed install adds none
calls = []; ticked = ["MTools"]; startChanges(); afterAction("install", { OfferRestart: false }); eq(calls, ["install"], "nothing after a failed install"); eq(state.step, 2, "back to the apps");

// themes alone: no app is touched and no restart is asked for
calls = []; ticked = []; tick("christmas", false); startChanges(); eq(calls, ["themeadd:stripe"], "only the theme");
answer({ Theme: "stripe", HDD: true, HddFreeMB: 8, HddTotalMB: 9, OnCar: ["vice", "tokyo", "stripe"] }); eq(state.step, 4, "Done"); eq(el("step-done").classList.on.has("themes-only"), true, "no restart steps"); eq(allDone(), true, "all done");
renderThemePick(); eq(chips(), "xoff xoff - xoff -", "what is on the car is ticked and fixed");

// Tools removed: its themes go with it
ticked = []; removing = ["MTools"]; calls = []; tick("greenhell", true); startChanges(); eq(calls, ["uninstallselected"], "no theme without Tools");
afterAction("uninstallselected", { OfferRestart: true }); eq(state.car.ThemesOnCar, [], "gone with Tools");

// nothing chosen; and an installer that is still busy says so instead of hanging
removing = []; state.onCar = ["MTools"]; tick("greenhell", false); calls = []; startChanges(); eq(calls, [], "nothing to do");
code = "err_car_busy"; tick("greenhell", true); el("done-list").kids = []; startChanges();
setTimeout(() => { eq(state.step, 4, "not stuck"); eq(done(), "Green Hell=themefailText", "with the reason"); }, 0);
`)
}
