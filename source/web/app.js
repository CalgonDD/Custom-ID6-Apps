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
const GUIDE_URL = "https://github.com/CalgonDD/Custom-ID6-Apps/blob/main/docs/";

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
  document.querySelectorAll("[data-i18n-placeholder]").forEach((node) => {
    node.placeholder = t(node.getAttribute("data-i18n-placeholder"));
  });
  // Each installer links its own guide (owner 2026-12-20).
  el("guide-link").href = GUIDE_URL + (window.ID6Native ? "PHONE_GUIDE.md" : "WINDOWS_GUIDE.md");
  el("check-remember").title = t("rememberTooltip");
  renderLanguageMenu();
  setCarConnected(state.car || null);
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
// An app's looks (bootstrap appInfo.Looks, first is the default; MHDLive: install.go mhdliveLooks). The picker shows
// for an app with two or more; the last choice is remembered (MHDLive keeps its old key).
const lookKey = (name) => (name === "MHDLive" ? "mhdliveLook" : "look:" + name);
function appLooks(name) {
  return appList.find((a) => a.Name === name)?.Looks || [];
}
function chosenLook(name) {
  const looks = appLooks(name);
  let look = "";
  try { look = localStorage.getItem(lookKey(name)) || ""; } catch (e) { look = ""; }
  return looks.includes(look) ? look : looks[0] || "";
}
function setLook(name, look) {
  try { localStorage.setItem(lookKey(name), look); } catch (e) { /* not remembered */ }
}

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
  renderRows();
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
// Compact tiles (owner 2026-12-20: "I dont like any scroll"): the name without its bracketed description, and one
// short line from the language file (appShort_<App>); the full description is the tile's tooltip.
function shortName(name) {
  return appDisplay(name).replace(/\s*[(:].*$/, "");
}
function appShort(name) {
  const key = "appShort_" + name, text = t(key);
  return text === key ? "" : text;
}
function appDisplay(name) {
  return plainName(appList.find((a) => a.Name === name)?.Display || name);
}
// The M branding switch (owner 2026-12-20): off installs every app without the M logo and with plain names
// (MBoost -> Boost, as install.go noMBrandingXML renames them in iDrive); the installer shows the same names.
const M_BRANDING_KEY = "mBranding";
function mBranding() {
  try { return localStorage.getItem(M_BRANDING_KEY) !== "off"; } catch (e) { return true; }
}
const M_NAMES = /\bM ?(Boost|Shift|Temps|Launch|Strobe|Codes|Service|Tools|Hybrid|Apps)\b/g;
const plainName = (text) => (mBranding() ? text : text.replace(M_NAMES, "$1"));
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
  el("panel-tune").hidden = !tuneWanted();
  document.querySelectorAll(".btn").forEach((b) => (b.disabled = busy));
  const adding = checkedApps("install").length, removing = checkedApps("uninstall").length;
  el("apps-summary").textContent = (adding + removing ? t("appsSummary", { add: adding, remove: removing }) : "") +
    (adding && !mBranding() ? " · " + t("mBrandingOffShort") : "");
  if (!busy) {
    el("action-install").disabled = adding + removing === 0;   // the tune box asks before going on (beforeChanges)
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
    MHDLiveLook: mhdliveLookWanted() ? chosenLook("MHDLive") : "",
    Looks: Object.fromEntries(checkedApps("install").filter((n) => n !== "MHDLive" && appLooks(n).length > 1)
      .map((n) => [n, chosenLook(n)])),
    NoMBranding: !mBranding(),
    TuneConfirmed: tuneWanted() && el("field-tune-confirm").checked,
    Display: resolution ? resolution.value : "",
    Width: parseInt(el("field-width").value, 10) || 0,
    Height: parseInt(el("field-height").value, 10) || 0,
    Remember: el("field-remember").checked,
  };
}

function resetConnectionState() {
  setCarConnected(null);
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
  showDetected(result);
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

// What the car reported fills the boxes, so nobody has to type the version or pick the screen size.
function showDetected(result) {
  if (result.Version) el("field-version").value = result.Version;
  if (!result.Resolution) return;
  const radio = document.querySelector(`input[name="res"][value="${result.Resolution}"]`) ||
    document.querySelector('input[name="res"][value="custom"]');
  radio.checked = true;
  el("custom-size").hidden = radio.value !== "custom";
  if (radio.value === "custom") {
    const [w, h] = result.Resolution.split("x");
    el("field-width").value = w;
    el("field-height").value = h;
  }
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
    setStatus(t(result.Error)); // a text's key; the system's own words come through as they are
    return;
  }
  state.detected = result.Items || [];
  const select = el("field-detected");
  select.innerHTML = "";
  state.detected.forEach((item, i) => {
    const opt = document.createElement("option");
    opt.value = i;
    opt.textContent = [item.Gateway || item.Head, item.Local].filter(Boolean).join(" via ");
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
  else if (head && onCable(head) !== onCable(item.Gateway || item.Local)) el("field-head").value = onCable(item.Gateway || item.Local) ? "169.254.199.119" : "";
  resetConnectionState();
  // Another address typed in by hand is not where Find car looked for SSH, so it says nothing about that one.
  if (item.NoSSH && ["", "169.254.199.119", item.Head].includes(el("field-head").value.trim())) setStatus(t("statusFoundNoSSH"));
  else if (item.Head) setStatus(t(item.Gateway ? "statusFoundBoth" : "statusFoundHeadOnly"));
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
  el("action-install").onclick = beforeChanges;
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
      afterAction(kind, payload);
      break;
    default:
      break;
  }
};

// ---------------- new look: steps, car panel, app rows, looks (owner 2026-12-20) ----------------

state.onCar = null;  // apps on the car, from the last check (result.Installed); null = not checked
state.flow = null;   // the changes being made: { adds, removes, removing }

const narrow = () => !!window.matchMedia && window.matchMedia("(max-width: 760px)").matches;

function goStep(n) {
  document.querySelectorAll("[data-pane]").forEach((p) => (p.hidden = Number(p.dataset.pane) !== n));
  document.querySelectorAll("#stepper li").forEach((li) => {
    const s = Number(li.dataset.step);
    li.classList.toggle("done", s < n);
    li.classList.toggle("current", s === n);
  });
  state.step = n;
}

// The car panel: what the last good check found, or "Not connected".
function setCarConnected(result) {
  state.car = result;
  const pill = el("car-state");
  pill.textContent = t(result ? "carConnected" : "carNotConnected");
  pill.classList.toggle("ok", !!result);
  el("car-empty").hidden = !!result;
  el("car-facts").hidden = !result;
  if (result) {
    el("car-version").textContent = result.Version || "";
    el("car-screen").textContent = result.Display || "";
  }
}

function box(prefix, name) {
  return document.querySelector(`#${prefix}-apps input[data-app="${name}"]`);
}

// Add/Update ticks the install box (with M Apps and tune rules), Remove the uninstall box; never both.
function choose(name, prefix, on) {
  const b = box(prefix, name);
  if (!b || b.disabled) return;
  b.checked = on;
  const other = box(prefix === "install" ? "uninstall" : "install", name);
  if (on && other) other.checked = false;
  if (prefix === "install") onInstallTick({ target: b });
  renderRows();
  updateButtonStates();
}

// The M branding switch changes apps on the car only when they are installed again, so switching it lines up an update
// of each one (owner 2026-12-21: "all the M comes back"); switched back, only the ticks made here go. Airplay and
// MHDLive have no M to change.
let brandingTicks = [];
function updateForBranding() {
  const undo = brandingTicks;
  brandingTicks = undo.length ? [] : (state.onCar || []).filter((n) => !["Airplay", "MHDLive"].includes(n) &&
    !box("install", n)?.checked && !box("uninstall", n)?.checked);
  if (undo.length) undo.forEach((n) => choose(n, "install", false));
  else brandingTicks.forEach((n) => choose(n, "install", true));
}

const iconText = (name) => (name.length > 2 && name[0] === "M" ? name.slice(1, 3) : name.slice(0, 2));

function rowButton(label, on, onclick) {
  const b = document.createElement("button");
  b.className = "btn" + (on ? " on" : "");
  b.textContent = t(label);
  b.onclick = onclick;
  return b;
}

function renderRows() {
  const onCarRows = el("oncar-rows"), addRows = el("add-rows");
  if (!onCarRows) return;
  const toggle = el("m-branding");
  toggle.checked = mBranding();
  el("m-branding-state").textContent = t(toggle.checked ? "switchOn" : "switchOff");
  onCarRows.innerHTML = addRows.innerHTML = "";
  const onCar = state.onCar || [];
  for (const app of appList) {
    const here = onCar.includes(app.Name);
    const adding = !!box("install", app.Name)?.checked, removing = !!box("uninstall", app.Name)?.checked;
    const looks = app.Looks || [];
    const row = document.createElement("div");
    row.className = "app-row" + (adding || removing ? " chosen" : "") + (app.Needs ? " disabled" : "");
    row.innerHTML = '<div class="app-icon"></div><div class="app-text"><div class="app-name"></div><div class="app-sub"></div></div>';
    row.querySelector(".app-icon").textContent = iconText(app.Name);
    row.querySelector(".app-name").textContent = appDisplay(app.Name);
    const sub = row.querySelector(".app-sub");
    row.title = appDisplay(app.Name);
    row.querySelector(".app-name").textContent = shortName(app.Name);
    if (app.Needs) sub.textContent = t("appsNeedsNewerApp");
    else if (adding && looks.length > 1) {
      sub.textContent = t("lookLabel", { look: chosenLook(app.Name) }) + "  ›";
      sub.classList.add("accent", "link");
      sub.onclick = () => openLookSheet(app.Name);
    } else if (adding || removing) {
      sub.textContent = t(removing ? "willRemove" : here ? "willUpdate" : "willInstall");
      sub.classList.add("accent");
    } else sub.textContent = appShort(app.Name);
    if (!app.Needs && narrow()) {
      row.classList.add("tap");
      row.onclick = () => {
        if (adding || removing) return choose(app.Name, adding ? "install" : "uninstall", false);
        if (here) return openCarAppSheet(app.Name);
        if (looks.length > 1) return openLookSheet(app.Name);
        choose(app.Name, "install", true);
      };
    } else if (!app.Needs) {
      if (here) {
        row.appendChild(rowButton("updateBtn", adding, () => {
          if (!adding && looks.length > 1) return openLookSheet(app.Name);
          choose(app.Name, "install", !adding);
        }));
        row.appendChild(rowButton("removeBtn", removing, () => choose(app.Name, "uninstall", !removing)));
      } else {
        row.appendChild(rowButton(adding ? "addedBtn" : "addBtn", adding, () => {
          if (!adding && looks.length > 1) return openLookSheet(app.Name);
          choose(app.Name, "install", !adding);
        }));
      }
    }
    const list = here ? onCarRows : addRows;
    list.appendChild(row);
  }
  el("oncar-title").hidden = onCarRows.children.length === 0;
  el("add-title").hidden = addRows.children.length === 0;
}

// Phone: an app already on the car, tapped: Update (picking a look first when it has several) or Remove.
function openCarAppSheet(name) {
  const back = document.createElement("div");
  back.className = "sheet-backdrop";
  back.innerHTML = '<div class="sheet"><div class="sheet-grip"></div><h3></h3><button class="btn btn-big btn-primary"></button><button class="btn btn-big"></button><button class="btn btn-big btn-quiet"></button></div>';
  back.querySelector("h3").textContent = shortName(name);
  const [update, remove, cancel] = back.querySelectorAll("button");
  update.textContent = t("updateBtn");
  remove.textContent = t("removeBtn");
  cancel.textContent = t("modalCancel");
  const close = () => back.remove();
  update.onclick = () => { close(); appLooks(name).length > 1 ? openLookSheet(name) : choose(name, "install", true); };
  remove.onclick = () => { close(); choose(name, "uninstall", true); };
  cancel.onclick = close;
  back.onclick = (e) => { if (e.target === back) close(); };
  document.body.appendChild(back);
}

function lookCards(name, current, onpick) {
  const cards = document.createElement("div");
  cards.className = "look-cards";
  appLooks(name).forEach((look, i) => {
    const card = document.createElement("button");
    card.className = "look-card" + (look === current ? " on" : "");
    card.innerHTML = `<div class="look-preview v${i % 2}"><i></i><i></i><i></i></div><span></span>`;
    const pic = new Image();
    pic.className = "look-pic";
    pic.alt = "";
    pic.onload = () => card.querySelector(".look-preview").replaceWith(pic);
    pic.src = `looks/${name}-${look}${mBranding() ? "" : "-noM"}.jpg`;
    card.querySelector("span").textContent = look;
    card.onclick = () => onpick(look);
    cards.appendChild(card);
  });
  return cards;
}

function lookInline(name) {
  const wrap = document.createElement("div");
  wrap.className = "look-inline";
  wrap.appendChild(lookCards(name, chosenLook(name), (look) => { setLook(name, look); renderRows(); }));
  const note = document.createElement("p");
  note.className = "hint";
  note.textContent = t("lookChangeLater");
  wrap.appendChild(note);
  return wrap;
}

// Phone: the looks slide up from the bottom; the button adds the app with the picked look.
function openLookSheet(name) {
  let picked = chosenLook(name);
  const draw = () => {
    el("look-sheet-title").textContent = shortName(name);
    const cards = el("look-sheet-cards");
    cards.replaceChildren(...lookCards(name, picked, (look) => { picked = look; draw(); }).children);
    el("look-sheet-ok").textContent = t((state.onCar || []).includes(name) ? "lookUpdateWith" : "lookAddWith", { look: picked });
  };
  draw();
  el("look-sheet").hidden = false;
  el("look-sheet-ok").onclick = () => {
    el("look-sheet").hidden = true;
    setLook(name, picked);
    if (!box("install", name)?.checked) choose(name, "install", true);
    else renderRows();
  };
  el("look-sheet").onclick = (e) => { if (e.target === el("look-sheet")) el("look-sheet").hidden = true; };
}

// Next on Choose apps: the questions some apps need (MStrobe's car picture, the tune warning) in a box first.
function beforeChanges() {
  const tune = tuneWanted(), confirm = el("field-tune-confirm");
  const panels = [el("panel-mstrobe-car"), el("panel-tune")].filter((p) => !p.hidden);
  if (!panels.length) return startChanges();
  const back = document.createElement("div");
  back.className = "sheet-backdrop";
  back.innerHTML = '<div class="sheet before-sheet"><div class="sheet-grip"></div><h3></h3><div class="slot"></div><button class="btn btn-big btn-primary"></button><button class="btn btn-big btn-quiet"></button></div>';
  back.querySelector("h3").textContent = t("beforeInstallTitle");
  const places = panels.map((p) => [p, p.nextSibling]);
  panels.forEach((p) => back.querySelector(".slot").appendChild(p));
  const [go, cancel] = back.querySelectorAll("button");
  go.textContent = t("nextInstall");
  cancel.textContent = t("modalCancel");
  const sync = () => { go.disabled = tune && !confirm.checked; };
  confirm.addEventListener("change", sync);
  sync();
  const close = () => {
    places.reverse().forEach(([p, next]) => next.parentNode.insertBefore(p, next));
    confirm.removeEventListener("change", sync);
    back.remove();
  };
  go.onclick = () => { close(); startChanges(); };
  cancel.onclick = close;
  back.onclick = (e) => { if (e.target === back) close(); };
  document.body.appendChild(back);
}

// Next: install — installs first, then removals, asking before anything on the car is replaced or removed.
function startChanges() {
  const adds = checkedApps("install"), removes = checkedApps("uninstall");
  if (adds.length + removes.length === 0) return;
  const go = () => {
    state.flow = { adds, removes, removing: adds.length === 0, onCar: state.onCar || [] };
    goStep(3);
    if (adds.length) ACTIONS.install();
    else ACTIONS.uninstallselected();
  };
  const askRemove = () => removes.length
    ? confirmModal("uninstallSelectedTitle", "uninstallSelectedBody", { apps: uninstallSelectedNames() }, go)
    : go();
  const question = swapQuestion(adds);
  if (question) confirmModal(question.title, question.body, question.vars, askRemove);
  else askRemove();
}

function afterAction(kind, result) {
  if (kind === "inspect" && result.Ready) {
    state.onCar = Array.isArray(result.Installed) ? result.Installed : null;
    setCarConnected(result);
    renderAppLists();
    goStep(2);
    return;
  }
  const flow = state.flow;
  if (!flow || (kind !== "install" && kind !== "uninstallselected")) return;
  if (!result.OfferRestart) {
    if (!state.pendingFingerprint) { state.flow = null; goStep(2); } // the reason is in the status box
    return;
  }
  if (kind === "install" && flow.removes.length && !flow.removing) {
    flow.removing = true;
    ACTIONS.uninstallselected();
    return;
  }
  showDone(flow);
}

function showDone(flow) {
  state.flow = null;
  brandingTicks = [];
  if (state.onCar) state.onCar = [...new Set(state.onCar.concat(flow.adds))].filter((n) => !flow.removes.includes(n));
  const list = el("done-list");
  list.innerHTML = "";
  const line = (name, what) => {
    const li = document.createElement("li");
    li.innerHTML = "<b></b><span></span>";
    li.querySelector("b").textContent = appDisplay(name);
    li.querySelector("span").textContent = what;
    list.appendChild(li);
  };
  for (const name of flow.adds) {
    const looks = appLooks(name);
    line(name, t(flow.onCar.includes(name) ? "doneUpdated" : "doneAdded") + (looks.length > 1 ? " · " + t("lookLabel", { look: chosenLook(name) }) : ""));
  }
  for (const name of flow.removes) line(name, t("doneRemoved"));
  el("done-mtools").hidden = !flow.adds.includes("MTools");
  document.querySelectorAll("#install-apps input, #uninstall-apps input").forEach((b) => (b.checked = false));
  goStep(4);
}

function openDiagnostics() {
  el("car-panel").classList.add("show-tools");
  el("diag-details").open = true;
  el("diag-details").scrollIntoView({ behavior: "smooth", block: "start" });
}

function wireSteps() {
  el("action-back").onclick = () => goStep(1);
  el("m-branding").onchange = (e) => {
    try { localStorage.setItem(M_BRANDING_KEY, e.target.checked ? "on" : "off"); } catch (err) { /* not remembered */ }
    updateForBranding();
    renderRows();
    updateButtonStates();
  };
  el("car-tools-toggle").onclick = () => el("car-panel").classList.toggle("show-tools");
  el("action-more").onclick = () => ACTIONS.inspect(); // a fresh check refreshes "On your car"
  el("action-open-diag").onclick = openDiagnostics;
  el("action-done-diag").onclick = openDiagnostics;
  if (window.matchMedia) window.matchMedia("(max-width: 760px)").addEventListener("change", renderRows);
  goStep(1);
  setCarConnected(null);
}

// ---------------- boot ----------------

async function boot() {
  wireMenus();
  wireFindCar();
  wireConnectionFields();
  wireCoreActions();
  wireUninstallAndBackups();
  wireRestart();
  wireDiagnostics();
  wireSteps();

  const data = await window.goBootstrap();
  appList = data.Apps || [];
  diagSectionList = data.DiagSections || [];
  await applyLanguage(data.Language || navigator.language || "en");
  applyTheme(data.Theme);

  el("field-head").value = data.Head || ""; // the usual address when nothing is remembered (#50)
  el("field-password").value = data.Password || ""; // the Bavarian default when nothing is remembered
  if (data.Remembered) {
    el("field-gateway").value = data.Gateway || "";
    el("field-version").value = data.Version || "";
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
