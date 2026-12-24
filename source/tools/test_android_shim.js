// The Android page bridge (android/app/src/main/assets/shim.js) with a fake ID6Native: what reaches Go must be
// plain ASCII JSON (the JNI side reads Java's modified UTF-8, which garbles é, emoji...), and decode back exactly.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");
const sent = [];
const window = {};
const ID6Native = { call(name, argsJson) { sent.push(argsJson); return JSON.stringify({ result: "" }); } };
vm.runInNewContext(fs.readFileSync(path.join(__dirname, "../../android/app/src/main/assets/shim.js"), "utf8"),
  { window, ID6Native, JSON, Promise, Array });
const password = "pässwörd-é-€-😀\"\\";
window.goDoAction({ Password: password });
assert.equal(sent.length, 1);
assert.match(sent[0], /^[\x20-\x7e]*$/, "non-ASCII reached the JNI call: " + sent[0]);
assert.deepEqual(JSON.parse(sent[0]), [{ Password: password }]);
// On the phone (ID6Native is there) the page must not talk about a PC, in any language; on Windows nothing changes.
const web = path.join(__dirname, "../web");
const tSource = fs.readFileSync(path.join(web, "app.js"), "utf8").match(/function t\(key, vars\) \{[\s\S]*?\r?\n\}/)[0];
const strings = (lang) => JSON.parse(fs.readFileSync(path.join(web, "i18n", lang + ".json"), "utf8"));
for (const file of fs.readdirSync(path.join(web, "i18n"))) {
  const state = { strings: strings(file.replace(".json", "")), fallbackStrings: strings("en") };
  const on = (win) => vm.runInNewContext(tSource + ";t", { state, window: win });
  for (const key of ["rememberLabel", "rememberTooltip", "diagnosticsHint"]) {
    assert.equal(on({})(key), state.strings[key], file + " " + key);
    const phone = on({ ID6Native })(key);
    assert.ok(phone && phone === state.strings[key + "Phone"] && phone !== state.strings[key], file + " " + key + ": " + phone);
    assert.doesNotMatch(phone, /Windows|\bPC\b|\bpc\b|Desktop|ПК/, file + " " + key);
  }
  assert.equal(on({ ID6Native })("findCar"), state.strings.findCar, file); // no phone text: the usual one
}
// A good install whose result Android kept while the app was swiped away reaches a fresh page (no pendingAction):
// it gets a box. An install this page started keeps its Done page, and a failure its problem box.
{
  const source = fs.readFileSync(path.join(web, "app.js"), "utf8").match(/function tellResult\(kind, result\) \{[\s\S]*?\r?\n\}/)[0];
  const told = [];
  const state = { step: 1, pendingAction: null };
  const tellResult = vm.runInNewContext(source + ";tellResult", {
    state, t: (k) => k, tell: (key, o) => told.push(o.title), tellProblem: (code) => told.push(code), goStep() {},
  });
  tellResult("install", { OfferRestart: true });
  assert.deepEqual(told, ["doneTitle"]);
  state.pendingAction = { kind: "install" };
  tellResult("install", { OfferRestart: true });
  assert.deepEqual(told, ["doneTitle"]);
  state.pendingAction = null;
  tellResult("install", { Problem: "slow" });
  assert.deepEqual(told, ["doneTitle", "slow"]);
}
// A language with no download yet (this release ships 10): the apps go to English instead of blocking the install.
{
  const source = fs.readFileSync(path.join(web, "app.js"), "utf8").match(/function onLangDone\(r\) \{[\s\S]*?\r?\n\}/)[0];
  const state = { appLang: "nl" }, field = { value: "nl" }, sent = [], shown = [];
  const onLangDone = vm.runInNewContext(source + ";onLangDone", {
    state, setBusy() {}, langName: (c) => c, langReason: (c) => c, t: (k) => k, el: () => field,
    showAppsBar: (text) => shown.push(text), window: { goDoAction: (a, p) => (sent.push([a, p.AppLanguage]), Promise.resolve("")) },
  });
  onLangDone({ Language: "nl", Error: "nolangfile" });
  assert.deepEqual([state.appLang, field.value, sent, shown], ["en", "en", [["applanguage", "en"]], ["langFailed"]]);
  onLangDone({ Language: "nl", Error: "network" });   // any other failure keeps the pick, to retry
  assert.deepEqual([sent.length, shown], [1, ["langFailed", "langFailed"]]);
}

// The phone's first app download is also when a language can first be fetched: at the car there is often no internet.
for (const [picked, want] of [["de", ["de"]], ["en", []]]) {
  const source = fs.readFileSync(path.join(web, "app.js"), "utf8").match(/function onAppsDone\(r\) \{[\s\S]*?\r?\n\}/)[0];
  const fetched = [];
  const onAppsDone = vm.runInNewContext(source + ";onAppsDone", {
    setBusy() {}, t: (k) => k, el: () => ({ value: picked }), showAppsBar() {}, pickAppLanguage: (c) => fetched.push(c),
    window: { goBootstrap: () => new Promise(() => {}) },
  });
  onAppsDone({ Error: "network" });
  assert.deepEqual(fetched, []);
  onAppsDone({ Version: "v2.1.1" });
  assert.deepEqual(fetched, want);
}

console.log("android shim ok");
