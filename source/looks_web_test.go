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
const MAPPS_MEMBERS = ["MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"];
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
// The apps already on the car get the same look only by being installed again (owner 2026-12-23): they are due,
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
