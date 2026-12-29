package main

import (
	"os"
	"os/exec"
	"strings"
	"testing"
)

// pageSlices cuts web/app.js between marker pairs, for node.
func pageSlices(t *testing.T, marks ...string) string {
	t.Helper()
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	text, out := strings.ReplaceAll(string(page), "\r\n", "\n"), ""
	for i := 0; i < len(marks); i += 2 {
		from := strings.Index(text, marks[i])
		if from < 0 || strings.Index(text[from:], marks[i+1]) < 0 {
			t.Fatalf("web/app.js: %q ... %q moved", marks[i], marks[i+1])
		}
		out += text[from:from+strings.Index(text[from:], marks[i+1])] + "\n"
	}
	return out
}

func runNode(t *testing.T, script string) {
	t.Helper()
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	out, err := exec.Command(node, "-e", script).CombinedOutput()
	if err != nil || strings.Contains(string(out), "FAIL") {
		t.Fatalf("%v\n%s", err, out)
	}
}

// The map names cards on the page (web/app.js MAP_NAMES): one per tune app, built by one piece of script. BM3 as it
// was, MHD only while its look is V2, MG Flasher with the number of buttons shown.
func TestMapNamesPanels(t *testing.T) {
	// the page's t() fills in a {name} once: a text that says it twice would show the second as it is
	en, err := os.ReadFile("web/i18n/en.json")
	if err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"mapNamesTitle", "mapNamesHint", "mapButtonsShown"} {
		at := strings.Index(string(en), `"`+key+`": "`)
		if at < 0 {
			t.Fatalf("en.json has no %s", key)
		}
		line := string(en)[at : at+strings.Index(string(en)[at:], "\n")]
		if strings.Count(line, "{app}") > 1 || strings.Count(line, "{max}") > 1 {
			t.Fatalf("%s names a value twice: %s", key, line)
		}
	}
	runNode(t, `
const store = { bm3MapNames: JSON.stringify(["Street", "", "Race"]) };
const localStorage = { getItem: (k) => (k in store ? store[k] : null), setItem: (k, v) => { store[k] = String(v); } };
const node = (tag) => ({ tag, children: [], hidden: false, value: "", appendChild(c) { this.children.push(c); return c; }, append(...c) { this.children.push(...c); } });
const holder = node("div"), document = { createElement: node };
const el = (id) => { if (id !== "map-names-panels") throw new Error("el " + id); return holder; };
const t = (key, vars) => key + (vars ? ":" + vars.app + ":" + vars.max : "");
let ticked = [], look = "Classic";
const checkedApps = () => ticked, chosenLook = (name) => (name === "MHDLive" ? look : "");
`+pageSlices(t, "const MAP_NAMES =", "// The rev range is only sent")+`
const fail = (m) => { console.log("FAIL " + m); process.exitCode = 1; };
const same = (got, want, what) => { if (JSON.stringify(got) !== JSON.stringify(want)) fail(what + ": " + JSON.stringify(got)); };
const ui = (app) => mapNamesUI[app], type = (field, text) => { field.value = text; field.oninput(); };
const hidden = () => MAP_NAMES.map((m) => ui(m.app).panel.hidden).join();
if (mapNameClean("Straße long name", 8) !== "Strae lo") fail("clean: " + mapNameClean("Straße long name", 8));
setupMapNames(); setupMapNames();   // again on a language switch: the same cards, relabelled
same(holder.children.length, 3, "cards");
same(MAP_NAMES.map((m) => [m.app, m.slots, m.max, ui(m.app).fields.length, ui(m.app).fields[0].maxLength, ui(m.app).fields[0].placeholder]),
  [["BM3", 4, 10, 4, 10, "Map 1"], ["MHDLive", 4, 10, 4, 10, "Map 1"], ["MGFlasher", 5, 8, 5, 8, "Slot 0"]], "the three apps");
same([ui("BM3").title.textContent, ui("BM3").hint.textContent], ["bm3NamesTitle", "bm3NamesHint"], "BM3 keeps its translated texts");
same([ui("MHDLive").title.textContent, ui("MGFlasher").hint.textContent], ["mapNamesTitle:MHD:10", "mapNamesHint:MG Flasher:8"], "texts");
if (ui("BM3").shown || ui("MHDLive").shown || !ui("MGFlasher").shown) fail("only MG Flasher has the count");
showMapNames();
same(hidden(), "true,true,true", "nothing ticked"); same(mapNamesInput(), {}, "nothing ticked");
// BM3: as before, the names saved by the last installer are there
ticked = ["BM3"]; showMapNames();
same(hidden(), "false,true,true", "BM3 ticked");
same(mapNamesInput(), { BM3: { Names: ["Street", "", "Race", ""], Shown: 0 } }, "BM3");
type(ui("BM3").fields[3], " Kill ");
same(store.bm3MapNames, JSON.stringify(["Street", "", "Race", "Kill"]), "BM3 saved under its old key");
// MHD: only in the V2 look
ticked = ["MHDLive"]; showMapNames();
same(hidden(), "true,true,true", "MHD Classic"); same(mapNamesInput(), {}, "MHD Classic");
look = "V2"; showMapNames();
same(hidden(), "true,false,true", "MHD V2");
type(ui("MHDLive").fields[0], "Straße!");
same(ui("MHDLive").fields[0].value, "Strae!", "cleaned while typing");
same(mapNamesInput(), { MHDLive: { Names: ["Strae!", "", "", ""], Shown: 0 } }, "MHD V2");
same(store["mapNames:MHDLive"], JSON.stringify(["Strae!", "", "", ""]), "MHD saved");
// MG Flasher: the count; boxes past it are off and not sent
ticked = ["MGFlasher"]; showMapNames();
same(hidden(), "true,true,false", "MG Flasher ticked");
same(ui("MGFlasher").shown.value, "5", "five shown to start with");
[0, 2, 4].forEach((i) => type(ui("MGFlasher").fields[i], "n" + i));
same(mapNamesInput(), { MGFlasher: { Names: ["n0", "", "n2", "", "n4"], Shown: 0 } }, "all five");
ui("MGFlasher").shown.value = "3"; ui("MGFlasher").shown.onchange();
same(mapNamesInput(), { MGFlasher: { Names: ["n0", "", "n2"], Shown: 3 } }, "three shown");
same(ui("MGFlasher").fields.map((f) => !!f.disabled), [false, false, false, true, true], "boxes off");
same([store.mgfMapShown, store.mgfMapNames], ["3", JSON.stringify(["n0", "", "n2", "", "n4"])], "MG Flasher saved");
type(ui("MGFlasher").fields[0], "123456789");
same(ui("MGFlasher").fields[0].value, "12345678", "eight at most");
`)
}

// One tune app only on the page (2026-12-27): ticking MHDLive, BM3 or MG Flasher clears the other two; the
// warning tick stays BM3's and MG Flasher's.
func TestOneTuneAppOnThePage(t *testing.T) {
	runNode(t, `
const boxes = ["MHDLive", "BM3", "MGFlasher", "MCodes", "MApps", "MBoost"].map((app) => ({ dataset: { app }, checked: false }));
const confirm = { checked: false };
const document = { querySelectorAll: () => boxes }, el = () => confirm, updateButtonStates = () => {};
const checkedApps = () => boxes.filter((b) => b.checked).map((b) => b.dataset.app);
const box = (prefix, name) => boxes.find((b) => b.dataset.app === name);
`+pageSlices(t, "const MAPPS_MEMBERS =", "let installedSwapApps", "function swapTicked(", "function sameLookInstalled(",
		"function onInstallTick(", "// Compact tiles")+`
const fail = (m) => { console.log("FAIL " + m); process.exitCode = 1; };
const tick = (name) => { box("", name).checked = true; onInstallTick({ target: box("", name) }); };
const is = (want, what) => { if (checkedApps().join() !== want) fail(what + ": " + checkedApps().join()); };
tick("MCodes"); tick("BM3"); is("BM3,MCodes", "BM3");
if (!tuneWanted()) fail("BM3 needs the warning");
confirm.checked = true;
tick("MHDLive"); is("MHDLive,MCodes", "MHDLive clears BM3");
if (tuneWanted()) fail("MHDLive alone asks for the bootmod3 / MG Flasher warning");
if (!swapTicked("BM3") || !swapTicked("MGFlasher") || swapTicked("MHDLive") || swapTicked("MCodes")) fail("the tune swap is not seen");
tick("MGFlasher"); is("MGFlasher,MCodes", "MG Flasher clears MHDLive");
if (confirm.checked || !tuneWanted()) fail("the warning is ticked again for each tune app");
tick("BM3"); is("BM3,MCodes", "BM3 clears MG Flasher");
tick("MHDLive"); tick("MBoost"); is("MHDLive,MCodes,MBoost", "other apps are left alone");
`)
}

// Installing one tune app removes another one that is on the car (install.go oneTuneApps): the page asks first, as it
// does for M Apps (2026-12-27).
func TestTuneAppReplacingAnotherAsksFirst(t *testing.T) {
	runNode(t, `
const appDisplay = (n) => n;
let installedSwapApps = null;
`+pageSlices(t, "const MAPPS_MEMBERS =", "let installedSwapApps", "function swapQuestion(", "// renderDiagSections")+`
const fail = (m) => { console.log("FAIL " + m); process.exitCode = 1; };
if (swapQuestion(["MHDLive"])) fail("asked with the car's apps unknown");
installedSwapApps = ["BM3", "MCodes"];
let q = swapQuestion(["MHDLive", "MCodes"]);
if (!q || q.title !== "tuneSwapTitle" || q.body !== "tuneSwapBody" || q.vars.app !== "MHDLive" || q.vars.apps !== "BM3") fail("MHDLive over BM3: " + JSON.stringify(q));
if (swapQuestion(["BM3"])) fail("asked when the same tune app is updated");
if (swapQuestion(["MCodes"])) fail("asked when no tune app is installed");
installedSwapApps = ["MHDLive", "MGFlasher"];
q = swapQuestion(["BM3"]);
if (!q || q.vars.apps !== "MHDLive, MGFlasher") fail("BM3 over two: " + JSON.stringify(q));
installedSwapApps = ["MCodes"];
if (swapQuestion(["MGFlasher"])) fail("asked with no other tune app on the car");
`)
	en, err := os.ReadFile("web/i18n/en.json")
	if err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{`"tuneSwapTitle": "`, `"tuneSwapBody": "`} {
		if !strings.Contains(string(en), key) {
			t.Fatalf("en.json has no %s", key)
		}
	}
}
