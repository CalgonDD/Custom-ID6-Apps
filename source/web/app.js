// ID6 App Installer - front end. Talks to the Go side only through the
// goXxx() functions main.go binds (each returns a Promise) and the single
// window.__ipcEvent(kind, payload) callback Go pushes results through.
// All UI state (busy, detected cars, accepted fingerprint, pending trust
// action) lives here - the Go side is stateless per call.

const LANGUAGES = [
  { code: "en", name: "English" },
  { code: "ru", name: "Русский" },
  { code: "es", name: "Español" },
  { code: "fr", name: "Français" },
  { code: "de", name: "Deutsch" },
  { code: "it", name: "Italiano" },
  { code: "pt", name: "Português" },
  { code: "nl", name: "Nederlands" },
  { code: "pl", name: "Polski" },
  { code: "tr", name: "Türkçe" },
  { code: "zh-Hans", name: "简体中文" },
  { code: "ja", name: "日本語" },
];

// Error/result codes the Go side returns directly (not through an SSH
// round-trip), so they can be localized exactly instead of as raw English.
const ERROR_CODES = {
  err_no_apps: "errNoApps",
  err_need_ips: "errNeedIps",
  err_need_custom_size: "errNeedCustomSize",
  err_need_diag_choice: "errNeedDiagChoice",
  err_car_busy: "errCarBusy",
};

const state = {
  theme: "dark",
  lang: "en",
  strings: {},
  fallbackStrings: {},
  busy: false,
  detected: [],
  fingerprint: "",          // the fingerprint this session has accepted
  pendingFingerprint: "",   // shown, not yet accepted
  pendingAction: null,      // Saved action kind, input and choices, retried after Trust
  ready: false,             // Check compatibility/Install succeeded, nothing changed since
};

const el = (id) => document.getElementById(id);

// macOS runs the same installer over a loopback HTTP bridge instead of
// WebView2.  These adapters preserve the existing Go-bound function shape.
if (!window.goBootstrap) {
  const api = async (path, body) => {
    const response = await fetch("/api/" + path, {
      method: "POST",
      headers: {"Content-Type": "application/json"},
      body: body === undefined ? "{}" : JSON.stringify(body),
    });
    return response.json();
  };
  window.goBootstrap = () => api("bootstrap");
  window.goSetTheme = (theme) => api("set-theme", {theme}).then((r) => r.value);
  window.goSetLanguage = (language) => api("set-language", {language}).then((r) => r.value);
  window.goClearRemembered = () => api("clear-remembered").then((r) => r.value);
  window.goFindCar = () => api("find-car");
  window.goConnect = (input) => api("connect", input).then((r) => r.value || r.error || "");
  window.goDoAction = (action, input) => api("action", {action, input}).then((r) => r.value || r.error || "");
  window.goPullDiagnostics = (input, sections, crashDump, libraries) =>
    api("pull-diagnostics", {input, sections, crashDump, libraries}).then((r) => r.value || r.error || "");
  window.goCheckApps = (manual) => api("check-apps", {manual});
  window.goAppVersions = () => api("app-versions");
  window.goUseAppVersion = (version) => api("use-app-version", {version});
  window.goQuit = () => api("quit");
  setInterval(async () => {
    if (typeof window.__ipcEvent !== "function") return;
    const events = await api("events") || [];
    for (const event of events) window.__ipcEvent(event.kind, event.payload);
  }, 100);
}

// ---------------- i18n ----------------

function t(key, vars) {
  // The Android app (it has ID6Native) has its own wording where the usual one speaks of a PC.
  if (window.ID6Native && (key + "Phone") in state.fallbackStrings) key += "Phone";
  let s = state.strings[key];
  if (s === undefined) s = state.fallbackStrings[key];
  if (s === undefined) return key;
  if (vars) for (const k in vars) s = s.replace("{" + k + "}", vars[k]);
  return s;
}

async function loadLanguage(code) {
  const resp = await fetch("i18n/" + code + ".json");
  if (!resp.ok) throw new Error("missing language file " + code);
  return resp.json();
}

async function applyLanguage(code) {
  if (!LANGUAGES.some((l) => l.code === code)) code = "en";
  state.lang = code;
  document.documentElement.lang = code;
  state.fallbackStrings = await loadLanguage("en");
  state.strings = code === "en" ? state.fallbackStrings : await loadLanguage(code).catch(() => ({}));
  document.querySelectorAll("[data-i18n]").forEach((node) => {
    node.textContent = t(node.getAttribute("data-i18n"));
  });
  document.querySelectorAll("[data-i18n-title]").forEach((node) => {
    node.title = t(node.getAttribute("data-i18n-title"));
  });
  el("check-remember").title = t("rememberTooltip");
  renderLanguageMenu();
  renderAppLists();
  renderDiagSections();
}

function renderLanguageMenu() {
  const list = el("language-list");
  list.innerHTML = "";
  for (const lang of LANGUAGES) {
    const btn = document.createElement("button");
    btn.className = "menu-item" + (lang.code === state.lang ? " selected" : "");
    btn.innerHTML = '<span class="dot"></span><span></span>';
    btn.querySelector("span:last-child").textContent = lang.name;
    btn.onclick = () => {
      closeMenus();
      applyLanguage(lang.code);
      window.goSetLanguage(lang.code);
    };
    list.appendChild(btn);
  }
}

// ---------------- theme ----------------

function applyTheme(theme) {
  state.theme = theme === "light" ? "light" : "dark";
  document.body.setAttribute("data-theme", state.theme);
  document.querySelectorAll("#menu-view [data-theme-choice]").forEach((btn) => {
    btn.classList.toggle("selected", btn.getAttribute("data-theme-choice") === state.theme);
  });
}

// ---------------- menu bar ----------------

function closeMenus() {
  document.querySelectorAll(".menu.open").forEach((m) => m.classList.remove("open"));
}

function wireMenus() {
  for (const menu of [el("menu-file"), el("menu-view")]) {
    menu.querySelector(".menu-btn").onclick = (e) => {
      const wasOpen = menu.classList.contains("open");
      closeMenus();
      if (!wasOpen) {
        menu.classList.add("open");
        // On a narrow (phone) screen, slide a menu left so it stays on the screen.
        const drop = menu.querySelector(".menu-drop");
        drop.style.left = "";
        const r = drop.getBoundingClientRect();
        const shift = Math.min(r.right - (document.documentElement.clientWidth - 8), r.left - 8);
        if (shift > 0) drop.style.left = -shift + "px";
      }
      e.stopPropagation();
    };
  }
  document.addEventListener("click", closeMenus);
  document.querySelectorAll("#menu-view [data-theme-choice]").forEach((btn) => {
    btn.onclick = () => {
      closeMenus();
      applyTheme(btn.getAttribute("data-theme-choice"));
      window.goSetTheme(state.theme);
    };
  });
  el("action-quit").onclick = () => window.goQuit();
  el("action-apps-check").onclick = () => { closeMenus(); window.goCheckApps(true); };
  el("action-apps-download").onclick = () => useAppVersion(state.latestApps);
  el("action-apps-choose").onclick = () => { closeMenus(); window.goAppVersions(); };
  el("action-apps-use").onclick = () => useAppVersion(el("apps-version-list").value);
}

// ---------------- app downloads (newer app files from the latest GitHub release) ----------------

function showAppsBar(text, mode) {
  el("apps-bar-text").textContent = text;
  el("action-apps-download").hidden = mode !== "download";
  el("apps-version-list").hidden = el("action-apps-use").hidden = mode !== "choose";
  el("apps-bar").hidden = false;
}

function onAppsCheck(s) {
  const bar = el("apps-bar");
  state.latestApps = s.Latest;
  if (s.State === "available") {
    // The Android app has no apps until the first download.
    showAppsBar(t(s.Using ? "appsAvailable" : "appsNone", { latest: s.Latest, size: s.SizeMB, using: s.Using }), "download");
    return;
  }
  if (s.State === "newerinstaller") {
    showAppsBar(t("appsNewerInstaller"), "");
    return;
  }
  bar.hidden = true;
  if (!s.Manual) return; // the quiet check on start says nothing unless there is something to get
  if (s.State === "current") setStatus(t("appsCurrent", { version: s.Using }));
  else if (s.State === "off") setStatus(t("appsOff"));
  else setStatus(t("appsCheckFailed", { reason: t("appsErr_" + s.Error) }));
}

// "Choose app version": every release with app files plus the apps built into this installer; picking an
// older one is how users go back when a new version doesn't work for them.
function onAppsVersions(r) {
  state.builtInApps = r.BuiltIn;
  if (!r.Allowed) { setStatus(t("appsOff")); return; }
  if (r.Error) { setStatus(t("appsCheckFailed", { reason: t("appsErr_" + r.Error) })); return; }
  const list = el("apps-version-list");
  list.innerHTML = "";
  const versions = (r.Versions || []).slice();
  if (r.BuiltIn && !versions.includes(r.BuiltIn)) versions.push(r.BuiltIn); // none in the Android app
  for (const v of versions) {
    const o = document.createElement("option");
    o.value = v;
    o.textContent = v === r.BuiltIn ? t("appsBuiltIn", { version: v }) : v;
    o.selected = v === r.Using;
    list.appendChild(o);
  }
  showAppsBar(t("appsPickHint", { using: r.Using }), "choose");
}

function useAppVersion(version) {
  setBusy(true);
  if (version !== state.builtInApps) setStatus(t("appsDownloading", { pct: 0 }));
  window.goUseAppVersion(version).then((code) => {
    if (code) {
      setBusy(false);
      setStatus(t(ERROR_CODES[code] || code));
    }
  });
}

function onAppsDone(r) {
  setBusy(false);
  if (r.Error) {
    setStatus(t("appsFailed", { reason: t("appsErr_" + r.Error) }));
    return;
  }
  el("apps-bar").hidden = true;
  setStatus(t("appsDone", { version: r.Version }));
  // Another version can have other apps: show its list at once.
  window.goBootstrap().then((data) => {
    appList = data.Apps || [];
    renderAppLists();
    updateButtonStates();
  });
}

// ---------------- apps / diagnostics lists ----------------

let appList = []; // [{Name, Display}]
let diagSectionList = []; // [{Key, Label}]
// M Apps holds these five; the car has M Apps or any of them, never both (owner, 2026-12-07). install.go enforces it;
// the page unticks the other side and asks first when the other side is on the car (result.Installed).
const MAPPS_MEMBERS = ["MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"];
// BM3 and MGFlasher (install.go tuneApps): a car runs one tune, so ticking one clears the other; either needs the
// warning ticked before Install is allowed (the installer refuses it too).
const TUNE_APPS = ["BM3", "MGFlasher"];
function tuneWanted() {
  return checkedApps("install").some((n) => TUNE_APPS.includes(n));
}
let installedSwapApps = null; // from the last compatibility check; null = unknown
// MStrobe's car picture (owner 2026-12-09; install.go mstrobeCars, native/tools/mstrobe_cars.py CHOICES). The first
// is the default (MStrobe as built). Shown while MStrobe or M Apps is ticked; the last choice is remembered.
const MSTROBE_CARS = [
  ["M240i", "M240i (2 Series)"], ["M140i", "M140i (1 Series)"], ["M2_Competition", "M2 Competition"], ["M3_Competition", "M3 Competition"],
  ["M4_Competition", "M4 Competition"], ["M5_Competition", "M5 Competition"], ["M6_Competition", "M6 Competition"],
  ["7_Series_750i", "7 Series (750i)"],
];
const MSTROBE_CAR_KEY = "mstrobeCar";
// MHDLive's look (owner 2026-12-11; install.go mhdliveLooks): Classic (the default) or V2. Shown while MHDLive is
// ticked; the last choice is remembered.
const MHDLIVE_LOOKS = ["Classic", "V2"];
const MHDLIVE_LOOK_KEY = "mhdliveLook";

// renderAppLists (re)builds the install/uninstall checkbox lists. Called
// again on every language switch (to relabel them), so any boxes already
// present keep whatever the user ticked/unticked rather than resetting to
// the first-render default.
function renderAppLists() {
  for (const [containerId, prefix] of [["install-apps", "install"], ["uninstall-apps", "uninstall"]]) {
    const container = el(containerId);
    const previous = {};
    container.querySelectorAll("input[type=checkbox]").forEach((i) => (previous[i.dataset.app] = i.checked));
    const hasPrevious = Object.keys(previous).length > 0;
    container.innerHTML = "";
    for (const app of appList) {
      const label = document.createElement("label");
      label.className = "check";
      // First render: nothing ticked, install or uninstall (owner 2026-11-26: "make it so not every program is
      // ticked by default"); Install stays disabled until an app is ticked.
      const checked = hasPrevious ? !!previous[app.Name] : false;
      label.innerHTML = `<input type="checkbox" data-app="${app.Name}"${checked ? " checked" : ""}><span></span>`;
      label.querySelector("span").textContent = app.Display;
      // An app from a newer release that needs code this installer lacks (applist.go "needs"): shown, not tickable.
      if (prefix === "install" && app.Needs) {
        const box = label.querySelector("input");
        box.checked = false;
        box.disabled = true;
        label.classList.add("needs-newer");
        label.querySelector("span").textContent = app.Display + " - " + t("appsNeedsNewerApp");
      }
      label.querySelector("input").onchange = prefix === "install" ? onInstallTick : updateButtonStates;
      container.appendChild(label);
      if (prefix === "install" && app.Name === "MApps") {
        const note = document.createElement("p");
        note.className = "hint mapps-note";
        note.textContent = t("mappsNote");
        container.appendChild(note);
      }
    }
  }
  renderMStrobeCars();
  renderMHDLiveLooks();
  el("field-tune-confirm").onchange = updateButtonStates;
}

// renderMStrobeCars (re)builds the car-picture list, keeping the choice (or the remembered one on first render).
function renderMStrobeCars() {
  const select = el("field-mstrobe-car");
  let chosen = select.value;
  if (!chosen) {
    try { chosen = localStorage.getItem(MSTROBE_CAR_KEY) || ""; } catch (e) { chosen = ""; }
  }
  select.innerHTML = "";
  MSTROBE_CARS.forEach(([id, name], i) => {
    const option = document.createElement("option");
    option.value = id;
    option.textContent = i === 0 ? `${name} - ${t("mstrobeCarDefault")}` : name;
    select.appendChild(option);
  });
  select.value = MSTROBE_CARS.some(([id]) => id === chosen) ? chosen : MSTROBE_CARS[0][0];
  select.onchange = () => {
    try { localStorage.setItem(MSTROBE_CAR_KEY, select.value); } catch (e) { /* not remembered */ }
  };
}

function renderMHDLiveLooks() {
  const select = el("field-mhdlive-look");
  let chosen = select.value;
  if (!chosen) {
    try { chosen = localStorage.getItem(MHDLIVE_LOOK_KEY) || ""; } catch (e) { chosen = ""; }
  }
  select.innerHTML = "";
  MHDLIVE_LOOKS.forEach((id, i) => {
    const option = document.createElement("option");
    option.value = id;
    option.textContent = i === 0 ? `${id} - ${t("mstrobeCarDefault")}` : id;
    select.appendChild(option);
  });
  select.value = MHDLIVE_LOOKS.includes(chosen) ? chosen : MHDLIVE_LOOKS[0];
  select.onchange = () => {
    try { localStorage.setItem(MHDLIVE_LOOK_KEY, select.value); } catch (e) { /* not remembered */ }
  };
}

function mhdliveLookWanted() {
  return checkedApps("install").includes("MHDLive");
}

// The car picture is only sent (and shown) when MStrobe or M Apps is being installed.
function mstrobeCarWanted() {
  const ticked = checkedApps("install");
  return ticked.includes("MStrobe") || ticked.includes("MApps");
}

// Ticking M Apps clears its five apps in the install list, and ticking any of them clears M Apps.
function onInstallTick(event) {
  const box = event.target;
  if (box.checked) {
    const clear = box.dataset.app === "MApps" ? MAPPS_MEMBERS : MAPPS_MEMBERS.includes(box.dataset.app) ? ["MApps"]
      : TUNE_APPS.includes(box.dataset.app) ? TUNE_APPS.filter((n) => n !== box.dataset.app) : [];
    if (TUNE_APPS.includes(box.dataset.app)) el("field-tune-confirm").checked = false;   // ticked again for each
    document.querySelectorAll("#install-apps input[type=checkbox]").forEach((i) => {
      if (clear.includes(i.dataset.app)) i.checked = false;
    });
  }
  updateButtonStates();
}
function appDisplay(name) {
  return appList.find((a) => a.Name === name)?.Display || name;
}
// The pop-up before an install that replaces the other side, or null when nothing on the car is replaced.
function swapQuestion(ticked) {
  if (!installedSwapApps) return null;
  if (ticked.includes("MApps")) {
    const going = MAPPS_MEMBERS.filter((n) => installedSwapApps.includes(n));
    if (going.length === 0) return null;
    return { title: "mappsSwapTitle", body: "mappsSwapBody", vars: { apps: going.map(appDisplay).join(", ") } };
  }
  const chosen = MAPPS_MEMBERS.filter((n) => ticked.includes(n));
  if (chosen.length === 0 || !installedSwapApps.includes("MApps")) return null;
  const others = MAPPS_MEMBERS.filter((n) => !chosen.includes(n));
  return {
    title: "mappsSwapBackTitle",
    body: others.length ? "mappsSwapBackBody" : "mappsSwapBackAllBody",
    vars: { apps: chosen.map(appDisplay).join(", "), others: others.map(appDisplay).join(", ") },
  };
}

// renderDiagSections: same re-render-keeps-state rule as renderAppLists.
function renderDiagSections() {
  const container = el("diag-sections");
  const known = {}; // translated label, falling back to the Go-sent label
  for (const s of diagSectionList) known[s.Key] = t("diag_" + s.Key) !== "diag_" + s.Key ? t("diag_" + s.Key) : s.Label;
  const previous = {};
  container.querySelectorAll("input[type=checkbox]").forEach((i) => (previous[i.dataset.diag] = i.checked));
  const hasPrevious = Object.keys(previous).length > 0;
  container.innerHTML = "";
  for (const s of diagSectionList) {
    const label = document.createElement("label");
    label.className = "check";
    const checked = hasPrevious ? !!previous[s.Key] : true; // all start ticked
    label.innerHTML = `<input type="checkbox" data-diag="${s.Key}"${checked ? " checked" : ""}><span></span>`;
    label.querySelector("span").textContent = known[s.Key];
    container.appendChild(label);
  }
}

function checkedApps(prefix) {
  return Array.from(document.querySelectorAll('#' + prefix + '-apps input[type=checkbox]:checked')).map((i) => i.dataset.app);
}

// ---------------- status / busy ----------------

function setStatus(text) {
  el("status-text").textContent = text;
}

function setBusy(busy) {
  state.busy = busy;
  el("spinner").hidden = !busy;
  updateButtonStates();
}

function updateButtonStates() {
  const busy = state.busy;
  el("panel-mstrobe-car").hidden = !mstrobeCarWanted();
  el("panel-mhdlive-look").hidden = !mhdliveLookWanted();
  el("panel-tune").hidden = !tuneWanted();
  document.querySelectorAll(".btn").forEach((b) => (b.disabled = busy));
  if (!busy) {
    el("action-install").disabled = checkedApps("install").length === 0 ||
      (tuneWanted() && !el("field-tune-confirm").checked);
    el("action-uninstall-selected").disabled = checkedApps("uninstall").length === 0;
  }
}

// ---------------- building the action input ----------------

function buildInput() {
  const resolution = document.querySelector('input[name="res"]:checked');
  return {
    Head: el("field-head").value.trim(),
    Gateway: el("field-gateway").value.trim(),
    Local: state.local || "",
    Version: el("field-version").value.trim(),
    Password: el("field-password").value,
    Fingerprint: state.fingerprint,
    Apps: checkedApps("install"),
    UninstallApps: checkedApps("uninstall"),
    MStrobeCar: mstrobeCarWanted() ? el("field-mstrobe-car").value : "",
    MHDLiveLook: mhdliveLookWanted() ? el("field-mhdlive-look").value : "",
    TuneConfirmed: tuneWanted() && el("field-tune-confirm").checked,
    Display: resolution ? resolution.value : "",
    Width: parseInt(el("field-width").value, 10) || 0,
    Height: parseInt(el("field-height").value, 10) || 0,
    Remember: el("field-remember").checked,
  };
}

function resetConnectionState() {
  state.fingerprint = "";
  state.pendingFingerprint = "";
  state.pendingAction = null;
  state.ready = false;
  el("panel-fingerprint").hidden = true;
  el("panel-recover").hidden = true;
  el("field-fingerprint").value = "";
}

// ---------------- result handling (mirrors the old applyResult) ----------------

function applyInspection(result) {
  state.ready = !!result.Ready;
  if (Array.isArray(result.Installed)) installedSwapApps = result.Installed;
  el("panel-recover").hidden = !result.CanRecover;
  el("action-restart-now").hidden = !result.OfferRestart;
  const lines = [];
  if (result.Version) lines.push(result.Version);
  if (result.Display) lines.push(t("statusDisplay", { value: result.Display }));
  if (result.Touch) lines.push(result.Touch);
  if (result.Result) lines.push(result.Result);
  if (result.Fingerprint && !state.fingerprint) {
    state.pendingFingerprint = result.Fingerprint;
    el("field-fingerprint").value = result.Fingerprint;
    el("panel-fingerprint").hidden = false;
    lines.push(t("statusCheckFingerprint"));
  }
  setStatus(lines.join("\n"));
  updateButtonStates();
}

// ---------------- action wiring ----------------

function wireFindCar() {
  el("action-find").onclick = () => {
    setStatus(t("statusFinding"));
    setBusy(true);
    window.goFindCar();
  };
}

function onFindCarResult(result) {
  setBusy(false);
  if (result.Error) {
    setStatus(result.Error);
    return;
  }
  state.detected = result.Items || [];
  const select = el("field-detected");
  select.innerHTML = "";
  state.detected.forEach((item, i) => {
    const opt = document.createElement("option");
    opt.value = i;
    opt.textContent = (item.Gateway || item.Head) + " via " + item.Local;
    select.appendChild(opt);
  });
  if (state.detected.length === 1) {
    select.selectedIndex = 0;
    pickCar(0);
  } else if (state.detected.length > 1) {
    state.local = "";
    el("field-gateway").value = "";
    resetConnectionState();
    select.selectedIndex = -1;
    setStatus(t("statusMultipleGateways"));
  } else {
    setStatus(t("statusNoGateway"));
  }
}

function pickCar(i) {
  const item = state.detected[i];
  if (!item) return;
  state.local = item.Local;
  el("field-gateway").value = item.Gateway;
  const head = el("field-head").value.trim();
  const onCable = (ip) => ip.startsWith("169.254.");
  if (item.Head) el("field-head").value = item.Head;
  // The usual or remembered address is no use when the car is on the other kind of network (a Wi-Fi adapter's own range).
  else if (head && onCable(head) !== onCable(item.Gateway)) el("field-head").value = onCable(item.Gateway) ? "169.254.199.119" : "";
  resetConnectionState();
  if (item.Head) setStatus(t(item.Gateway ? "statusFoundBoth" : "statusFoundHeadOnly"));
  else if (el("field-head").value.trim()) setStatus(t("statusFoundGatewayHaveHead"));
  else setStatus(t("statusFoundGatewayOnly"));
}

function wireConnectionFields() {
  el("field-detected").onchange = (e) => pickCar(parseInt(e.target.value, 10));
  el("field-head").oninput = resetConnectionState;
  el("field-gateway").oninput = resetConnectionState;
  el("field-remember").onchange = () => {
    if (!el("field-remember").checked) window.goClearRemembered();
  };
  document.querySelectorAll('input[name="res"]').forEach((rb) => {
    rb.onchange = () => {
      el("custom-size").hidden = rb.value !== "custom";
      el("panel-recover").hidden = true;
      state.ready = false;
      updateButtonStates();
    };
  });
}

// ACTIONS is the single source of truth for "what does this action kind do
// when (re)started" - every button handler below registers itself here
// instead of being called directly, and action-trust's resume logic looks
// a kind up here too. That used to be a hand-written if/else chain that
// resumed connect/inspect/install/recover but quietly did nothing for
// uninstall/uninstallselected/deletebackups/diagnostics - whatever kind is
// actually pending, this always finds it (or correctly does nothing for an
// unknown one, rather than silently going stale).
const ACTIONS = {};

function runAction(action, label, input) {
  state.ready = false;
  setBusy(true);
  setStatus(label);
  window.goDoAction(action, input).then((code) => {
    if (code) {
      setBusy(false);
      setStatus(t(ERROR_CODES[code] || code));
    }
    // "" means it started; the result arrives via __ipcEvent(action, ...).
  });
}

// Every ACTIONS.* entry takes the `saved` pendingAction it was (re)started
// from: undefined on the original button press, or the exact object Trust
// is resuming. When resuming, it replays saved.input verbatim instead of
// calling buildInput() again - buildInput() reads the form's CURRENT state,
// which may have changed while the fingerprint prompt was up (e.g. the
// uninstall selection), and resuming must act on what was actually
// confirmed, not on whatever happens to be checked now. Fingerprint is the
// one field meant to change between confirm-time and resume-time - that is
// the whole point of the trust flow - so it is refreshed to the now-trusted
// value even on resume, with everything else replayed as-is.
function resumedInput(saved) {
  return saved ? { ...saved.input, Fingerprint: state.fingerprint } : buildInput();
}
function wireCoreActions() {
  ACTIONS.connect = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "connect", input };
    setBusy(true);
    setStatus(t("statusConnecting"));
    window.goConnect(input).then((code) => {
      if (code) {
        setBusy(false);
        setStatus(t(ERROR_CODES[code] || code));
      }
    });
  };
  ACTIONS.inspect = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "inspect", input };
    runAction("inspect", t("statusChecking"), input);
  };
  ACTIONS.install = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "install", input };
    runAction("install", t("statusInstalling"), input);
  };
  ACTIONS.recover = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "recover", input };
    runAction("recover", t("statusInstalling"), input);
  };
  el("action-connect").onclick = () => ACTIONS.connect();
  el("action-inspect").onclick = () => ACTIONS.inspect();
  el("action-install").onclick = () => {
    const question = swapQuestion(checkedApps("install"));
    if (!question) return ACTIONS.install();
    confirmModal(question.title, question.body, question.vars, () => ACTIONS.install());
  };
  el("action-recover").onclick = () => ACTIONS.recover();
  el("action-trust").onclick = () => {
    state.fingerprint = state.pendingFingerprint;
    state.pendingFingerprint = "";
    el("panel-fingerprint").hidden = true;
    const action = state.pendingAction;
    state.pendingAction = null;
    if (action && ACTIONS[action.kind]) ACTIONS[action.kind](action);
  };
}

function onConnectResult(result) {
  setBusy(false);
  if (result.Ok) {
    setStatus(result.Result);
    return;
  }
  const lines = [];
  if (result.Result) lines.push(result.Result);
  if (result.Fingerprint && !state.fingerprint) {
    state.pendingFingerprint = result.Fingerprint;
    el("field-fingerprint").value = result.Fingerprint;
    el("panel-fingerprint").hidden = false;
    lines.push(t("statusCheckFingerprint"));
  }
  setStatus(lines.join("\n"));
}

function onDiagnosticsResult(result) {
  const lines = [];
  if (result.Error) lines.push(result.Error);
  if (result.Text) lines.push(result.Text);
  if (result.Fingerprint && !state.fingerprint) {
    state.pendingFingerprint = result.Fingerprint;
    el("field-fingerprint").value = result.Fingerprint;
    el("panel-fingerprint").hidden = false;
    lines.push(t("statusCheckFingerprint"));
  }
  setStatus(lines.join("\n"));
}

function confirmModal(titleKey, bodyKey, vars, onConfirm) {
  el("modal-title").textContent = t(titleKey);
  el("modal-body").textContent = t(bodyKey, vars);
  el("modal-backdrop").hidden = false;
  const close = () => (el("modal-backdrop").hidden = true);
  el("modal-cancel").onclick = close;
  el("modal-confirm").onclick = () => {
    close();
    onConfirm();
  };
}

function wireUninstallAndBackups() {
  ACTIONS.uninstall = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "uninstall", input };
    runAction("uninstall", t("statusRemovingAll"), input);
  };
  ACTIONS.uninstallselected = (saved) => {
    const input = resumedInput(saved);
    // The selected-apps label is likewise captured once up front, not
    // recomputed from the current checkboxes on resume.
    const label = saved ? saved.label : uninstallSelectedNames();
    if (input.UninstallApps.length === 0) return;
    state.pendingAction = { kind: "uninstallselected", input, label };
    runAction("uninstallselected", t("statusRemoving", { apps: label }), input);
  };
  ACTIONS.deletebackups = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "deletebackups", input };
    runAction("deletebackups", t("statusDeletingBackups"), input);
  };
  el("action-uninstall-all").onclick = () => {
    confirmModal("uninstallAllTitle", "uninstallAllBody", null, () => ACTIONS.uninstall());
  };
  el("action-uninstall-selected").onclick = () => {
    if (checkedApps("uninstall").length === 0) return;
    confirmModal("uninstallSelectedTitle", "uninstallSelectedBody",
      { apps: uninstallSelectedNames() }, () => ACTIONS.uninstallselected());
  };
  el("action-delete-backups").onclick = () => {
    confirmModal("deleteBackupsTitle", "deleteBackupsBody", null, () => ACTIONS.deletebackups());
  };
}

// Restart iDrive (restart_idrive.go): the stock command, after a confirmation. The Status card also offers it
// straight after a successful install or uninstall (result.OfferRestart).
function wireRestart() {
  ACTIONS.restartidrive = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "restartidrive", input };
    el("action-restart-now").hidden = true;
    runAction("restartidrive", t("statusRestarting"), input);
  };
  const ask = () => confirmModal("restartTitle", "restartBody", null, () => ACTIONS.restartidrive());
  el("action-restart").onclick = ask;
  el("action-restart-now").onclick = ask;
}

function uninstallSelectedNames() {
  return checkedApps("uninstall")
    .map((n) => appList.find((a) => a.Name === n)?.Display || n)
    .join(", ");
}

function wireDiagnostics() {
  ACTIONS.diagnostics = (saved) => {
    const input = resumedInput(saved);
    let sections, crashDump, libraries;
    if (saved) {
      ({ sections, crashDump, libraries } = saved);
    } else {
      sections = {};
      document.querySelectorAll("#diag-sections input[type=checkbox]").forEach((cb) => {
        sections[cb.dataset.diag] = cb.checked;
      });
      crashDump = el("field-dump").checked;
      libraries = el("field-libs").checked;
    }
    state.pendingAction = { kind: "diagnostics", input, sections, crashDump, libraries };
    setBusy(true);
    setStatus(t("statusPullingDiagnostics"));
    window.goPullDiagnostics(input, sections, crashDump, libraries).then((code) => {
      if (code) {
        setBusy(false);
        setStatus(t(ERROR_CODES[code] || code));
      }
    });
  };
  el("action-diagnostics").onclick = () => ACTIONS.diagnostics();
}

// ---------------- events pushed from Go ----------------

window.__ipcEvent = function (kind, payload) {
  switch (kind) {
    case "findcar":
      onFindCarResult(payload);
      break;
    case "connect":
      onConnectResult(payload);
      break;
    case "progress":
      setStatus(payload.Text);
      break;
    case "appscheck":
      onAppsCheck(payload);
      break;
    case "appsversions":
      onAppsVersions(payload);
      break;
    case "appsprogress":
      setStatus(t("appsDownloading", { pct: payload.Percent }));
      break;
    case "appsdone":
      onAppsDone(payload);
      break;
    case "diagnostics":
      setBusy(false);
      onDiagnosticsResult(payload);
      break;
    case "inspect":
    case "install":
    case "recover":
    case "uninstall":
    case "uninstallselected":
    case "deletebackups":
    case "restartidrive":
      setBusy(false);
      applyInspection(payload);
      break;
    default:
      break;
  }
};

// ---------------- boot ----------------

async function boot() {
  wireMenus();
  wireFindCar();
  wireConnectionFields();
  wireCoreActions();
  wireUninstallAndBackups();
  wireRestart();
  wireDiagnostics();

  const data = await window.goBootstrap();
  appList = data.Apps || [];
  diagSectionList = data.DiagSections || [];
  await applyLanguage(data.Language || navigator.language || "en");
  applyTheme(data.Theme);

  el("field-head").value = data.Head || ""; // the usual address when nothing is remembered (#50)
  if (data.Remembered) {
    el("field-gateway").value = data.Gateway || "";
    el("field-version").value = data.Version || "";
    el("field-password").value = data.Password || "";
    el("field-remember").checked = true;
    const res = data.Display || "";
    const radio = document.querySelector(`input[name="res"][value="${res}"]`);
    if (radio) radio.checked = true;
    el("custom-size").hidden = res !== "custom";
    if (res === "custom") {
      el("field-width").value = data.Width || "";
      el("field-height").value = data.Height || "";
    }
    setStatus(t("statusLoadedSaved"));
  } else {
    setStatus(t("statusWelcome"));
  }
  updateButtonStates();
  window.goCheckApps(false);
}

boot();
