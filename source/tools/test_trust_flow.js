// Execute the real action registry and Trust handler with a small DOM/IPC stub.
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
  goConnect: async (...args) => { calls.push(["connect", ...args]); return ""; },
  goPullDiagnostics: async (...args) => { calls.push(["diagnostics", ...args]); return ""; },
};
const ctx = vm.createContext({ window, document: { getElementById: node, querySelectorAll: () => [], querySelector: () => null }, console, navigator: { language: "en" } });
const source = fs.readFileSync(path.join(__dirname, "../web/app.js"), "utf8").replace(/boot\(\);\s*$/, "");
vm.runInContext(source, ctx);
vm.runInContext(`
  setBusy = () => {};
  setStatus = () => {};
  t = key => key;
  buildInput = () => { throw new Error('Trust must not rebuild the current form'); };
  wireCoreActions(); wireUninstallAndBackups(); wireDiagnostics();
`, ctx);
for (const kind of ["connect", "inspect", "install", "recover", "uninstall", "uninstallselected", "deletebackups", "diagnostics"]) {
  vm.runInContext(`
    state.pendingFingerprint = 'SHA256:confirmed';
    state.pendingAction = {
      kind: ${JSON.stringify(kind)},
      input: { Head: '169.254.1.2', Apps: ['MCodes'], UninstallApps: ['MShift'], Fingerprint: '' },
      label: 'MShift', sections: { mcodes: true }, crashDump: true, libraries: false
    };
  `, ctx);
  node("action-trust").onclick();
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
assert.equal(calls.length, 8);
console.log("Trust resumes all eight actions with the saved input and diagnostics selection.");

// Owner 2026-12-21: the M branding switch lines up the apps on the car for an update, or they would keep the old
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
    boxes.installMTemps.checked = true;     // the owner's own tick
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

// #50: the head unit address shows at start with nothing remembered; a remembered one wins.
vm.runInContext("wireMenus = wireRestart = applyTheme = updateButtonStates = () => {}; applyLanguage = async () => {};", ctx);
window.goCheckApps = () => {};
(async () => {
  for (const [saved, head] of [[{ Head: "169.254.199.119" }, "169.254.199.119"],
    [{ Remembered: true, Head: "169.254.5.6" }, "169.254.5.6"]]) {
    node("field-head").value = "";
    window.goBootstrap = async () => saved;
    await vm.runInContext("boot()", ctx);
    assert.equal(node("field-head").value, head);
  }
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
    vm.runInContext("resetConnectionState = () => {}; state.detected = [window.item]; pickCar(0)", ctx);
    assert.equal(node("field-head").value, after, gateway + " " + before);
  }

  // Find car says which step failed, in the page's language.
  const says = [];
  ctx.says = says;
  vm.runInContext("setStatus = (text) => says.push(text)", ctx);
  for (const [item, typed, want] of [
    [{ Gateway: "169.254.78.76", Head: "", Local: "169.254.1.2", NoSSH: true }, "169.254.199.119", "statusFoundNoSSH"],
    [{ Gateway: "", Head: "", Local: "169.254.1.2", NoSSH: true }, "169.254.199.119", "statusFoundNoSSH"],
    [{ Gateway: "169.254.78.76", Head: "", Local: "169.254.1.2", NoSSH: true }, "169.254.5.6", "statusFoundGatewayHaveHead"],
    [{ Gateway: "169.254.78.76", Head: "169.254.199.119", Local: "169.254.1.2", NoSSH: false }, "", "statusFoundBoth"]]) {
    node("field-head").value = typed;
    window.item = item;
    vm.runInContext("state.detected = [window.item]; pickCar(0)", ctx);
    assert.equal(says.at(-1), want);
    if (typed) assert.equal(node("field-head").value, typed);
  }
  for (const code of ["statusNoLink", "statusNoGateway"]) {
    window.found = { Error: code };
    vm.runInContext("onFindCarResult(window.found)", ctx);
    assert.equal(says.at(-1), code);
  }
})().catch((e) => { console.error(e); process.exit(1); });
