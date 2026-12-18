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
window.goConnect({ Password: password });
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
  for (const key of ["connectHint", "rememberLabel", "rememberTooltip", "diagnosticsHint"]) {
    assert.equal(on({})(key), state.strings[key], file + " " + key);
    const phone = on({ ID6Native })(key);
    assert.ok(phone && phone === state.strings[key + "Phone"] && phone !== state.strings[key], file + " " + key + ": " + phone);
    assert.doesNotMatch(phone, /Windows|\bPC\b|\bpc\b|Desktop|ПК/, file + " " + key);
  }
  assert.equal(on({ ID6Native })("findCar"), state.strings.findCar, file); // no phone text: the usual one
}
console.log("android shim ok");
