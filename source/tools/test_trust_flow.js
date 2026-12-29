// Execute the real action registry and event handler with a small DOM/IPC stub.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");
const nodes = new Map();
const calls = [];
const node = id => {
  if (!nodes.has(id)) nodes.set(id, { value: "", checked: false, hidden: false, classList: { toggle() {} }, querySelectorAll() { return []; } });
  return nodes.get(id);
};
const window = {
  goDoAction: async (...args) => { calls.push(args); return ""; },
  goPullDiagnostics: async (...args) => { calls.push(["diagnostics", ...args]); return ""; },
};
const ctx = vm.createContext({ window, document: { addEventListener() {}, body: { classList: { toggle() {} } }, getElementById: node, querySelectorAll: () => [], querySelector: () => null }, console, navigator: { language: "en" } });
const source = fs.readFileSync(path.join(__dirname, "../web/app.js"), "utf8").replace(/boot\(\);\s*$/, "");
vm.runInContext(source, ctx);
const told = [];
ctx.told = told;
vm.runInContext(`
  setBusy = () => {};
  setStatus = () => {};
  t = key => key;
  tell = (key, how) => told.push([key, how]);
  afterActionReal = afterAction;
  applyInspection = afterAction = () => {};
  buildInput = () => { throw new Error('Trusting the car must not rebuild the current form'); };
  wireCoreActions(); wireUninstallAndBackups(); wireDiagnostics(); wireRestart();
`, ctx);
// A car's key is trusted by itself (2026-12-21), and the action goes on with exactly what was asked.
const kinds = ["inspect", "install", "recover", "uninstall", "uninstallselected", "deletebackups", "restartidrive", "diagnostics"];
for (const kind of kinds) {
  vm.runInContext(`
    state.fingerprint = '';
    state.pendingAction = {
      kind: ${JSON.stringify(kind)},
      input: { Head: '169.254.1.2', Apps: ['MCodes'], UninstallApps: ['MShift'], Fingerprint: '' },
      label: 'MShift', sections: { mcodes: true }, crashDump: true, libraries: false
    };
    window.__ipcEvent(${JSON.stringify(kind)}, { Fingerprint: 'SHA256:confirmed', Result: 'Verify', Error: 'Verify' });
  `, ctx);
  const [action, input, sections, dump, libraries] = calls.at(-1);
  assert.equal(action, kind);
  assert.equal(input.Fingerprint, "SHA256:confirmed");
  assert.equal(input.Head, "169.254.1.2");
  assert.deepEqual(Array.from(input.UninstallApps), ["MShift"]);
  if (kind === "diagnostics") {
    assert.equal(sections.mcodes, true);
    assert.equal(dump, true);
    assert.equal(libraries, false);
  }
}
assert.equal(calls.length, kinds.length);
assert.equal(told.length, 0);
// Another key later in the session is another device: it stops and says so, and is not trusted.
vm.runInContext("window.__ipcEvent('install', { Problem: 'keychanged', Result: 'The SSH key changed.' })", ctx);
assert.equal(calls.length, kinds.length);
assert.equal(told.at(-1)[0], "p_keychanged");
assert.equal(vm.runInContext("state.fingerprint", ctx), "SHA256:confirmed");
// A result without a problem is a success; one the page doesn't know shows the installer's own words.
vm.runInContext("window.__ipcEvent('deletebackups', { Result: 'Deleted 2 backup folder(s)' })", ctx);
assert.equal(told.at(-1)[0], "backupsGone");
vm.runInContext("window.__ipcEvent('install', { Problem: 'brandnew', Result: 'raw words' })", ctx);
assert.equal(told.at(-1)[0], "p_unknown");
assert.equal(told.at(-1)[1].raw, "raw words");
console.log("The car's key is trusted by itself, for all eight actions, and a changed key stops.");

// Every reason the installer can give has its texts, in every language, and every blank in them gets filled.
{
  const PROBLEMS = vm.runInContext("PROBLEMS", ctx);
  const go = fs.readdirSync(path.join(__dirname, "..")).filter((f) => f.endsWith(".go") && !f.endsWith("_test.go"))
    .map((f) => fs.readFileSync(path.join(__dirname, "..", f), "utf8")).join("\n");
  const sent = new Set(["unknown", "noapps", "carbusy", "badaddress", "badscreen"]);   // the page's own
  for (const m of go.matchAll(/(?:because\(|whenLost\(|\bcode = |\bcode, details = |Problem: +|\.Problem = |\.Problem, \w+\.Vars = )"([a-z]+)"/g)) sent.add(m[1]);
  for (const m of go.matchAll(/return "([a-z]+)", (?:nil|details)\r?\n/g)) sent.add(m[1]);
  sent.delete("damaged");   // a download reason (appsErr_), not a problem box
  const themeReasons = [...sent].filter((c) => c.startsWith("theme"));   // shown in the iDrive themes box (<code>Text), not a problem box
  for (const c of themeReasons) sent.delete(c);
  assert.deepEqual([...sent].sort(), Object.keys(PROBLEMS).sort());
  const blanks = { version: 1, screen: 1, need: 1, free: 1, app: 1, other: 1, count: 1, reason: 1, raw: 1, language: 1 };
  const dir = path.join(__dirname, "../web/i18n");
  const english = JSON.parse(fs.readFileSync(path.join(dir, "en.json"), "utf8"));
  const placeholders = (s) => (s.match(/\{\w+\}/g) || []).sort().join();
  for (const file of fs.readdirSync(dir)) {
    const text = JSON.parse(fs.readFileSync(path.join(dir, file), "utf8"));
    assert.deepEqual(Object.keys(text).sort(), Object.keys(english).sort(), file);
    for (const k in english) {
      assert.ok(text[k].trim(), file + " " + k);
      assert.equal(placeholders(text[k]), placeholders(english[k]), file + " " + k);
    }
  }
  assert.ok(themeReasons.length >= 8);
  for (const c of themeReasons) assert.ok(english[c + "Text"], c + "Text");
  for (const [code, p] of Object.entries(PROBLEMS)) {
    const keys = ["", "_why", ...(p.car ? ["_car"] : []), ...Array.from({ length: p.tips }, (_, i) => "_" + (i + 1))].map((k) => "p_" + code + k);
    for (const k of keys) assert.ok(english[k], k);
    const all = Object.keys(english).filter((k) => new RegExp("^p_" + code + "(_|$)").test(k) && !k.endsWith("Phone"));
    assert.deepEqual(all.sort(), keys.sort(), code);
    for (const k of keys) for (const m of english[k].matchAll(/\{(\w+)\}/g)) assert.ok(blanks[m[1]], k + " " + m[1]);
  }
  for (const m of go.matchAll(/^\t+return "(signature|damaged|newerinstaller|nofit|off|limit|github|diskfull|cantsave|timeout|cutoff|offline)"/gm)) assert.ok(english["appsErr_" + m[1]], m[1]);
  console.log(Object.keys(PROBLEMS).length + " reasons, each with its texts in every language.");
}

// 2026-12-21: the M branding switch lines up the apps on the car for an update, or they would keep the old
// pictures; switched back, only the ticks it made itself go.
{
  const boxes = {};
  for (const p of ["install", "uninstall"]) for (const n of ["MBoost", "MTemps", "MCodes", "MHDLive", "Airplay", "MShift"])
    boxes[p + n] = { checked: false, disabled: false, dataset: { app: n } };
  ctx.boxes = boxes;
  vm.runInContext(`
    box = (prefix, name) => boxes[prefix + name];
    onInstallTick = renderRows = updateButtonStates = () => {};
    state.onCar = ["MBoost", "MTemps", "MCodes", "MHDLive", "Airplay"];
    boxes.installMTemps.checked = true;     // the user's own tick
    boxes.uninstallMCodes.checked = true;   // being removed
    updateForBranding();
  `, ctx);
  const ticked = (p) => Object.keys(boxes).filter((k) => k.startsWith(p) && boxes[k].checked).join();
  assert.equal(ticked("install"), "installMBoost,installMTemps");
  assert.equal(ticked("uninstall"), "uninstallMCodes");
  vm.runInContext("updateForBranding()", ctx);
  assert.equal(ticked("install"), "installMTemps");
  vm.runInContext("updateForBranding()", ctx);
  assert.equal(ticked("install"), "installMBoost,installMTemps");
}

// Removals ticked with an install are the page's to start after it: remembered outside the page while that runs, so a
// page made anew meanwhile can say they were not done (test_android_shim.js). Try again after a failed removal runs the
// same apps again (the Done page has cleared the ticks by then) and ends on the Done page.
{
  const store = {};
  let lines = 0;
  ctx.localStorage = { getItem: (k) => store[k] ?? null, setItem: (k, v) => (store[k] = v), removeItem: (k) => delete store[k] };
  ctx.document.createElement = () => ({ querySelector: () => ({}), append() {} });
  node("done-list").appendChild = () => lines++;
  const step = () => vm.runInContext("state.step", ctx);
  const event = (kind, result) => { ctx.result = result; vm.runInContext("window.__ipcEvent('" + kind + "', result)", ctx); };
  ctx.ticks = { install: ["MBoost"], uninstall: ["MCodes"] };
  vm.runInContext(`
    checkedAppsReal = checkedApps; buildInputReal = buildInput;
    checkedApps = (prefix) => ticks[prefix];
    buildInput = () => ({ Head: '169.254.1.2', Apps: checkedApps('install'), UninstallApps: checkedApps('uninstall'), Fingerprint: state.fingerprint });
    afterAction = afterActionReal;
    state.onCar = ['MCodes'];
    startChanges();
  `, ctx);
  node("modal-confirm").onclick();   // "Remove Codes?": yes
  assert.deepEqual([calls.at(-1)[0], store.flowRemoves], ["install", '["MCodes"]']);
  event("install", { OfferRestart: true });
  assert.deepEqual([calls.at(-1)[0], store.flowRemoves], ["uninstallselected", '["MCodes"]']);
  event("uninstallselected", { Problem: "removelost", Result: "cut off" });
  assert.deepEqual([told.at(-1)[0], step(), lines, store.flowRemoves], ["p_removelost", 4, 1, undefined]);
  ctx.ticks = { install: [], uninstall: [] };
  let before = calls.length;
  vm.runInContext("tryAgain()", ctx);
  assert.equal(calls.length, before + 1);
  assert.deepEqual([calls.at(-1)[0], Array.from(calls.at(-1)[1].UninstallApps)], ["uninstallselected", ["MCodes"]]);
  event("uninstallselected", { OfferRestart: true });
  assert.deepEqual([step(), lines, vm.runInContext("state.onCar.join()", ctx)], [4, 3, "MBoost"]);
  // Removals alone: a failure goes back to the apps with the ticks kept; Try again ends on the Done page too.
  ctx.ticks = { install: [], uninstall: ["MBoost"] };
  vm.runInContext("startChanges()", ctx);
  node("modal-confirm").onclick();
  event("uninstallselected", { Problem: "removelost", Result: "cut off" });
  assert.equal(step(), 2);
  before = calls.length;
  vm.runInContext("tryAgain()", ctx);
  assert.equal(calls.length, before + 1);
  event("uninstallselected", { OfferRestart: true });
  assert.deepEqual([step(), lines, vm.runInContext("state.onCar.join()", ctx)], [4, 4, ""]);
  vm.runInContext("checkedApps = checkedAppsReal; buildInput = buildInputReal; afterAction = () => {};", ctx);
  console.log("Removals are remembered while their install runs, and Try again ends on the Done page.");
}

// #50: the head unit address shows at start with nothing remembered; a remembered one wins.
vm.runInContext("wireMenus = wireSteps = wireRestart = renderAppLanguage = applyTheme = updateButtonStates = () => {}; applyLanguage = async () => {};", ctx);
window.goCheckApps = () => {};
(async () => {
  for (const [saved, head] of [[{ Head: "169.254.199.119" }, "169.254.199.119"],
    [{ Remembered: true, Head: "169.254.5.6" }, "169.254.5.6"]]) {
    node("field-head").value = "";
    window.goBootstrap = async () => saved;
    await vm.runInContext("boot()", ctx);
    assert.equal(node("field-head").value, head);
    assert.equal(node("main").inert, true);   // not agreed yet: nothing behind the box can be reached, by Tab either
  }
  ctx.document.body.classList.remove = () => {};
  await node("action-risk-agree").onclick();
  assert.equal(node("main").inert, false);
  console.log("The head unit address is filled in at start.");

  // Issue 66: the filled-in address goes when the car is on a Wi-Fi adapter's own range, and is back on the cable.
  for (const [gateway, found, before, after] of [["192.168.16.100", "", "169.254.199.119", ""],
    ["192.168.16.100", "192.168.16.101", "169.254.199.119", "192.168.16.101"],
    ["192.168.16.100", "", "192.168.16.101", "192.168.16.101"],
    ["169.254.78.76", "", "192.168.16.101", "169.254.199.119"],
    ["169.254.78.76", "", "169.254.5.6", "169.254.5.6"],
    ["169.254.78.76", "", "", ""]]) {
    node("field-head").value = before;
    window.item = { Gateway: gateway, Head: found, Local: "x" };
    vm.runInContext("resetConnectionState = () => {}; ACTIONS.inspect = tellProblem = () => {}; state.detected = [window.item]; pickCar(0)", ctx);
    assert.equal(node("field-head").value, after, gateway + " " + before);
  }

  // Find car goes straight on to checking the car, or says which step failed.
  const says = [];
  ctx.says = says;
  vm.runInContext("ACTIONS.inspect = () => says.push('checks'); tellProblem = (code) => says.push(code); tell = (key) => says.push(key);", ctx);
  for (const [item, typed, want] of [
    [{ Gateway: "169.254.78.76", Head: "", Local: "169.254.1.2", NoSSH: true }, "169.254.199.119", "locked"],
    [{ Gateway: "", Head: "", Local: "169.254.1.2", NoSSH: true }, "169.254.199.119", "locked"],
    [{ Gateway: "169.254.78.76", Head: "", Local: "169.254.1.2", NoSSH: true }, "169.254.5.6", "checks"],
    [{ Gateway: "169.254.78.76", Head: "169.254.199.119", Local: "169.254.1.2", NoSSH: false }, "", "checks"]]) {
    node("field-head").value = typed;
    window.item = item;
    vm.runInContext("state.detected = [window.item]; pickCar(0)", ctx);
    assert.equal(says.at(-1), want);
    if (typed) assert.equal(node("field-head").value, typed);
  }
  for (const [error, want] of [["statusNoLink", "nolink"], ["statusNoGateway", "noreply"]]) {
    window.found = { Error: error };
    vm.runInContext("onFindCarResult(window.found)", ctx);
    assert.equal(says.at(-1), want);
  }

  // Another car action is still running (err_car_busy): the page stays locked until that one ends. Any other
  // refusal unlocks it.
  const busy = [];
  ctx.busy = busy;
  vm.runInContext("setBusy = (on) => busy.push(on); showAppsBar = tickDue = () => {}; buildInput = () => ({});", ctx);
  for (const [code, want] of [["err_car_busy", [true]], ["err_no_apps", [true, false]]]) {
    window.goDoAction = window.goPullDiagnostics = window.goUseAppVersion = async () => code;
    for (const start of ["pickAppLanguage('de')", "updateLauncher()", "useAppVersion('v1')", "runAction('inspect', '', {})", "ACTIONS.diagnostics()"]) {
      busy.length = 0;
      node("tell-go").disabled = true;   // as every button is while busy
      vm.runInContext(start, ctx);
      await new Promise((done) => setTimeout(done));
      assert.deepEqual(busy, want, start + " " + code);
      if (start.startsWith("runAction") && code === "err_car_busy") assert.equal(node("tell-go").disabled, false);   // its box can be closed
    }
  }
  console.log("A busy car keeps the page locked.");
})().catch((e) => { console.error(e); process.exit(1); });
