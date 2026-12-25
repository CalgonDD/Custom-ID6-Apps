// ID6 App Installer - front end. Talks to the Go side only through the
// goXxx() functions main.go binds (each returns a Promise) and the single
// window.__ipcEvent(kind, payload) callback Go pushes results through.
// All UI state (busy, detected cars, accepted fingerprint, pending trust
// action) lives here - the Go side is stateless per call.

const LANGUAGES = [
  { code: "en", name: "English" },
  { code: "cs", name: "Čeština" },
  { code: "da", name: "Dansk" },
  { code: "de", name: "Deutsch" },
  { code: "et", name: "Eesti" },
  { code: "es", name: "Español" },
  { code: "fr", name: "Français" },
  { code: "hr", name: "Hrvatski" },
  { code: "it", name: "Italiano" },
  { code: "lv", name: "Latviešu" },
  { code: "lt", name: "Lietuvių" },
  { code: "hu", name: "Magyar" },
  { code: "nl", name: "Nederlands" },
  { code: "no", name: "Norsk" },
  { code: "pl", name: "Polski" },
  { code: "pt", name: "Português" },
  { code: "ro", name: "Română" },
  { code: "sk", name: "Slovenčina" },
  { code: "sl", name: "Slovenščina" },
  { code: "sr", name: "Srpski" },
  { code: "fi", name: "Suomi" },
  { code: "sv", name: "Svenska" },
  { code: "tr", name: "Türkçe" },
  { code: "el", name: "Ελληνικά" },
  { code: "bg", name: "Български" },
  { code: "ru", name: "Русский" },
  { code: "uk", name: "Українська" },
  { code: "zh-Hans", name: "简体中文" },
  { code: "ja", name: "日本語" },
];

// err_car_busy: another car action or download is still running, and its end unlocks the page; this refusal must not.
const stillBusy = (code) => code === "err_car_busy";
// Error/result codes the Go side returns directly (not through an SSH
// round-trip), so they can be localized exactly instead of as raw English.
const ERROR_CODES = {
  err_no_apps: "errNoApps",
  err_no_apps_chosen: "errNoAppsChosen",
  err_need_ips: "errNeedIps",
  err_need_custom_size: "errNeedCustomSize",
  err_need_diag_choice: "errNeedDiagChoice",
  err_car_busy: "errCarBusy",
  err_bad_language: "errBadLanguage",
  err_bad_version: "errBadVersion",
};

const state = {
  theme: "dark",
  lang: "en",
  strings: {},
  fallbackStrings: {},
  busy: false,
  detected: [],
  fingerprint: "",          // the fingerprint this session has accepted
  pendingAction: null,      // Saved action kind, input and choices, retried after Trust
  ready: false,             // Check compatibility/Install succeeded, nothing changed since
};

const el = (id) => document.getElementById(id);
const GUIDE_URL = "https://github.com/CalgonDD/Custom-ID6-Apps/blob/main/docs/";

// ---------------- i18n ----------------

// Our apps' names without the M (install.go mBrandedName). A function, so t() can use it from the first line on.
function plainName(text) {
  return String(text).replace(/\bM ?(Boost|Shift|Temps|Launch|Strobe|Codes|Service|Tools|Hybrid|Apps)\b|\bM(Drive|xDrive|DPF|Tyres)\b/g, "$1$2");
}
function t(key, vars) {
  // The Android app (it has ID6Native) has its own wording where the usual one speaks of a PC.
  if (window.ID6Native && (key + "Phone") in state.fallbackStrings) key += "Phone";
  let s = state.strings[key];
  if (s === undefined) s = state.fallbackStrings[key];
  if (s === undefined) return key;
  if (vars) for (const k in vars) s = s.replace("{" + k + "}", () => vars[k]);   // a function: "$&" in a value stays as it is
  return plainName(s);   // every text the installer shows: the wording files and what Go sends still say MBoost
}

async function loadLanguage(code) {
  const resp = await fetch("i18n/" + code + ".json");
  if (!resp.ok) throw new Error("missing language file " + code);
  return resp.json();
}

// The system's language ("cs-CZ", "nb-NO", "zh-CN") as one of LANGUAGES, else English. Traditional Chinese is not
// offered Simplified.
function systemLanguage(code) {
  const [short, ...rest] = (code || "").split("-");
  const own = { nb: "no", nn: "no", zh: rest.some((r) => /^(Hant|TW|HK|MO)$/i.test(r)) ? "en" : "zh-Hans" }[short] || short;
  return LANGUAGES.some((l) => l.code === own) ? own : "en";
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
  applyTheme(state.theme);
  setCarConnected(state.car || null);
  renderAppLists();
  renderDiagSections();
  updateButtonStates();   // the line beside Install is built from the language too
}

// Outside links open in the PC's own browser (main.go openOutside); without this the window opened them itself.
document.addEventListener("click", (e) => {
  const a = e.target.closest && e.target.closest('a[target="_blank"]');
  if (a && window.openLink && /^https:/.test(a.href)) {
    e.preventDefault();
    window.openLink(a.href);
  }
});

function renderLanguageMenu() {
  const list = el("language-list");
  el("language-name").textContent = LANGUAGES.find((l) => l.code === state.lang).name;
  el("language-code").textContent = state.lang.slice(0, 2).toUpperCase();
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
  el("theme-name").textContent = t(state.theme === "dark" ? "themeLight" : "themeDark");   // what a press gives
  el("action-theme").title = el("theme-name").textContent;
}

// ---------------- menu bar ----------------

function closeMenus() {
  document.querySelectorAll(".menu.open").forEach((m) => m.classList.remove("open"));
}

function wireMenus() {
  for (const menu of [el("menu-language")]) {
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
  el("action-theme").onclick = () => {
    applyTheme(state.theme === "dark" ? "light" : "dark");
    window.goSetTheme(state.theme);
  };
  el("action-apps-close").onclick = () => {
    el("apps-bar").hidden = true;
    // Not now for the installer: the apps check that came with it is shown instead.
    const apps = state.launcher && state.appsAfterLauncher;
    state.launcher = null;
    if (apps) onAppsCheck(apps);
  };
  el("action-launcher-update").onclick = updateLauncher;
  el("action-apps-check").onclick = () => { closeMenus(); state.launcher = null; window.goCheckApps(true); };
  el("action-apps-download").onclick = () => useAppVersion(state.askedApps ?? state.latestApps);
  el("action-apps-choose").onclick = () => { closeMenus(); window.goAppVersions(); };
  el("action-apps-use").onclick = () => useAppVersion(el("apps-version-list").value);
}

// ---------------- app downloads (newer app files from the latest GitHub release) ----------------

function showAppsBar(text, mode, aboutLanguage = false) {
  state.langBar = aboutLanguage;   // a language line goes away when the apps go back to English
  el("apps-bar-text").textContent = text;
  el("action-apps-download").hidden = mode !== "download";
  el("action-launcher-update").hidden = mode !== "launcher";
  el("action-apps-choose").hidden = mode !== "current";
  el("apps-version-list").hidden = el("action-apps-use").hidden = mode !== "choose";
  el("apps-bar").hidden = false;
}

// A newer installer (Windows; the installer updates itself, selfupdate.go) is offered before newer apps.
function onLauncherCheck(l) {
  state.launcher = l;
  showAppsBar(t("launcherAvailable", { latest: l.Latest, size: l.SizeMB, using: l.Using }), "launcher");
}

function updateLauncher() {
  setBusy(true);
  showAppsBar(t("launcherDownloading", { pct: 0 }), "");
  window.goDoAction("launcherupdate", {}).then((code) => {
    if (code) onLauncherDone({ Busy: t(ERROR_CODES[code] || code), Still: stillBusy(code) });
  });
}

// Only a failure gets here to be read: after a good update the new installer is open and this one closes.
function onLauncherDone(r) {
  if (!r.Busy && !r.Error) return;
  if (!r.Still) setBusy(false);
  const reason = r.Busy || t(("launcherErr_" + r.Error) in state.fallbackStrings ? "launcherErr_" + r.Error : "appsErr_" + r.Error);
  showAppsBar(t("launcherFailed", { reason }), "launcher");
}

function onAppsCheck(s) {
  if (state.launcher) { state.appsAfterLauncher = s; return; }
  const bar = el("apps-bar");
  state.latestApps = s.Latest;
  state.askedApps = undefined;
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
  // the quiet check on start says nothing unless there is something to get; a phone with no apps stored says why now,
  // not only at Install (at the car there may be no internet)
  if (!s.Manual && !(window.ID6Native && !s.Using)) return;
  // In the bar: the status line is hidden on Choose apps.
  if (s.State === "current") showAppsBar(t("appsCurrent", { version: s.Using }), "current");
  else if (s.State === "off") showAppsBar(t("appsOff"), "");
  else showAppsBar(t("appsCheckFailed", { reason: t("appsErr_" + s.Error) }), "current");
}

// "Choose app version": every release with app files plus the apps built into this installer; picking an
// older one is how users go back when a new version doesn't work for them.
function onAppsVersions(r) {
  state.builtInApps = r.BuiltIn;
  if (!r.Allowed) { showAppsBar(t("appsOff"), ""); return; }
  if (r.Error) { showAppsBar(t("appsCheckFailed", { reason: t("appsErr_" + r.Error) }), "current"); return; }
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
  state.askedApps = version;
  if (version !== state.builtInApps) showAppsBar(t("appsDownloading", { pct: 0 }), "");
  window.goUseAppVersion(version).then((code) => {
    if (code) {
      if (!stillBusy(code)) setBusy(false);
      showAppsBar(t(ERROR_CODES[code] || code), "download");
    }
  });
}

function onAppsDone(r) {
  setBusy(false);
  if (r.Error) {
    showAppsBar(t("appsFailed", { reason: t("appsErr_" + r.Error) }), "download");
    return;
  }
  showAppsBar(t("appsDone", { version: r.Version }), "");
  const language = el("field-app-language").value;
  if (language !== "en") pickAppLanguage(language);   // the download made for these app files, while there is internet
  // Another version can have other apps: show its list at once.
  window.goBootstrap().then((data) => {
    appList = data.Apps || [];
    renderAppLists();
    updateButtonStates();
  });
}

// ---------------- the apps' language (one download per language; English is built in) ----------------

const langName = (code) => (LANGUAGES.find((l) => l.code === code) || { name: code }).name;
// Why a language could not be had: its own words where a language needs them, else the app download's.
function langReason(code, language) {
  return t(("langErr_" + code) in state.fallbackStrings ? "langErr_" + code : "appsErr_" + code, { language });
}

function renderAppLanguage() {
  const list = el("field-app-language");
  list.replaceChildren(...LANGUAGES.map((l) => new Option(l.name, l.code)));
  list.value = state.appLang || state.lang;
}

// Never picked: the apps get the installer's own language, so fetch it now, while there is internet (at the car
// there often is none, and the install then stops for the missing language).
function fetchDefaultAppLanguage() {
  if (!state.appLang && state.lang !== "en" && !document.body.classList.contains("unagreed")) pickAppLanguage(state.lang);
}

function pickAppLanguage(code) {
  state.appLang = code;
  tickDue();
  setBusy(true);
  if (code !== "en") showAppsBar(t("langDownloading", { language: langName(code), pct: 0 }), "", true);
  else if (state.langBar) el("apps-bar").hidden = true;
  window.goDoAction("applanguage", { AppLanguage: code }).then((err) => {
    if (err) {
      if (!stillBusy(err)) setBusy(false);
      showAppsBar(t(ERROR_CODES[err] || err), "");
    }
  });
}

function onLangDone(r) {
  setBusy(false);
  const language = langName(r.Language);
  if (r.Error) showAppsBar(t("langFailed", { language, reason: langReason(r.Error, language) }), "", true);
  if (r.Error === "nolangfile") {   // no download for this language yet: English, so an install is never blocked by it
    state.appLang = el("field-app-language").value = "en";
    window.goDoAction("applanguage", { AppLanguage: "en" });
  } else if (!r.Error && r.Language !== "en") showAppsBar(t("langReady", { language }), "", true);
}

// What's new: the release text as GitHub shows it (bold, bullets, links), built as elements so nothing in it can run.
function newsWords(to, words) {
  words.split(/(\*\*[^*]+\*\*|\[[^\]]+\]\(https:[^)\s]+\)|https:\/\/[^\s)]+)/).forEach((part) => {
    const link = /^\[([^\]]+)\]\((https:[^)\s]+)\)$/.exec(part) || /^()(https:\/\/\S+)$/.exec(part);
    const node = link ? document.createElement("a") : /^\*\*.+\*\*$/.test(part) ? document.createElement("strong") : null;
    if (link) { node.href = link[2]; node.target = "_blank"; node.rel = "noopener"; node.textContent = link[1] || link[2]; }
    else if (node) node.textContent = part.slice(2, -2);
    to.append(node || part);
  });
}
function showNews(text) {
  const box = el("news-text");
  let list = null;
  if (!text || typeof text !== "string") return;
  box.textContent = "";
  text.replace(/\r/g, "").split("\n").forEach((line) => {
    const item = /^(\s*)[-*] (.*)$/.exec(line), head = /^(?:#+ (.*)|\*\*([^*]+)\*\*)$/.exec(line.trim());
    if (!line.trim()) { list = null; return; }
    if (item) {
      if (!list) { list = document.createElement("ul"); box.append(list); }
      const li = document.createElement("li");
      if (item[1]) li.className = "sub";
      newsWords(li, item[2]);
      list.append(li);
      return;
    }
    list = null;
    const block = document.createElement(head ? "h3" : "p");
    if (head) block.textContent = head[1] || head[2]; else newsWords(block, line.trim());
    box.append(block);
  });
  el("news-box").hidden = false;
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
// MShift's rev range (owner 2026-12-22; mshift_range.go mshiftRevRanges): the top of its rev dial. 8000 is MShift as
// built and the default. Shown while MShift or M Apps is ticked; the last choice is remembered.
const MSHIFT_REV_TOPS = [5000, 6000, 7000, 8000], MSHIFT_REV_KEY = "mshiftRevTop";
// An app's looks (bootstrap appInfo.Looks, first is the default; MHDLive: install.go mhdliveLooks). The picker shows
// for an app with two or more; the last choice is remembered (MHDLive keeps its old key).
const lookKey = (name) => (name === "MHDLive" ? "mhdliveLook" : "look:" + name);
function appLooks(name) {
  return appList.find((a) => a.Name === name)?.Looks || [];
}
const lookName = (look) => look.replace(/_/g, " ");   // "Easy_Read" is a folder
function chosenLook(name) {
  const looks = appLooks(name), same = sameLook();
  // One look for all apps is what it says: also for an app with no look of its own saved (new in this installer).
  if (same && sameLookApps().some((a) => a.Name === name)) return same;
  let look = "";
  try { look = localStorage.getItem(lookKey(name)) || ""; } catch (e) { look = ""; }
  return looks.includes(look) ? look : looks[0] || "";
}
function setLook(name, look) {
  try { localStorage.setItem(lookKey(name), look); } catch (e) { /* not remembered */ }
}

// One look for all apps (owner 2026-12-21: "easy to spot and dummy proof"): the looks every app with looks has.
// MHDLive's are its own ("Classic" there is the app as built), so it is never touched.
const SAME_LOOK_KEY = "sameLook";
const sameLookApps = () => appList.filter((a) => a.Name !== "MHDLive" && !a.Needs && (a.Looks || []).length > 1);
function sameLooks() {
  const [first, ...rest] = sameLookApps();
  return first ? first.Looks.filter((l) => rest.every((a) => a.Looks.includes(l))) : [];
}
function sameLook() {
  let look = "";
  try { look = localStorage.getItem(SAME_LOOK_KEY) || ""; } catch (e) { look = ""; }
  return sameLooks().includes(look) ? look : "";
}
function setSameLook(look) {
  try {
    if (look) localStorage.setItem(SAME_LOOK_KEY, look);
    else { localStorage.removeItem(SAME_LOOK_KEY); localStorage.removeItem("sameLookOnCar"); }
  } catch (e) { /* not remembered */ }
}
// The same look reaches the apps already on the car only when they are installed again (owner 2026-12-23: "just
// reinstall ... that way it will work every time"). sameLookDue: those apps, whenever the car's apps become known,
// until one install has put the look on all of them (sameLookInstalled remembers which look that was).
const SAME_LOOK_DONE_KEY = "sameLookOnCar";
function sameLookDue(onCar) {
  const same = sameLook();
  let done = "";
  try { done = localStorage.getItem(SAME_LOOK_DONE_KEY) || ""; } catch (e) { done = ""; }
  if (!same || done === same) return [];
  const apps = sameLookApps().map((a) => a.Name);
  return (onCar || []).filter((n) => apps.includes(n));
}
// Done too: an app removed in the same run, and what an M Apps swap replaced (M Apps <-> its five apps).
// swapTicked: the user ticked the other side of an M Apps swap (ticking one side clears the other), so this app
// is not ticked for the look over it.
function swapTicked(name) {
  return (name === "MApps" ? MAPPS_MEMBERS : MAPPS_MEMBERS.includes(name) ? ["MApps"] : []).some((o) => box("install", o)?.checked);
}
function sameLookInstalled(adds, removes, onCar) {
  const swapped = adds.includes("MApps") ? MAPPS_MEMBERS : adds.some((n) => MAPPS_MEMBERS.includes(n)) ? ["MApps"] : [];
  const done = adds.concat(removes, swapped);
  if (!sameLook() || !sameLookDue(onCar).every((n) => done.includes(n))) return;
  try { localStorage.setItem(SAME_LOOK_DONE_KEY, sameLook()); } catch (e) { /* asked again next time */ }
}

// All apps on the car share one language file, so another language suits an app only once it is installed again.
function languageDue() {
  return state.carLanguage && state.carLanguage !== el("field-app-language").value ? state.onCar || [] : [];
}
// Not over a removal the user ticked, nor over an M Apps swap they chose.
function tickDue() {
  new Set([...sameLookDue(state.onCar), ...languageDue()]).forEach((n) => {
    if (!box("uninstall", n)?.checked && !swapTicked(n)) choose(n, "install", true);
  });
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
      label.querySelector("span").textContent = plainName(app.Display);
      // An app from a newer release that needs code this installer lacks (applist.go "needs"): shown, not tickable.
      if (prefix === "install" && app.Needs) {
        const box = label.querySelector("input");
        box.checked = false;
        box.disabled = true;
        label.classList.add("needs-newer");
        label.querySelector("span").textContent = plainName(app.Display) + " - " + t("appsNeedsNewerApp");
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
  renderMShiftRevs();
  setupBm3Names();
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

// renderMShiftRevs (re)builds the rev-range list, keeping the choice (or the remembered one on first render).
function renderMShiftRevs() {
  const select = el("field-mshift-rev");
  let chosen = Number(select.value);
  if (!chosen) {
    try { chosen = Number(localStorage.getItem(MSHIFT_REV_KEY)); } catch (e) { chosen = 0; }
  }
  select.innerHTML = "";
  for (const top of MSHIFT_REV_TOPS) {
    const option = document.createElement("option");
    option.value = top;
    option.textContent = `0–${top.toLocaleString("en-US")} RPM` + (top === 8000 ? ` - ${t("mstrobeCarDefault")}` : top === 5000 ? ` - ${t("mshiftRevDiesel")}` : "");
    select.appendChild(option);
  }
  select.value = MSHIFT_REV_TOPS.includes(chosen) ? chosen : 8000;
  select.onchange = () => {
    try { localStorage.setItem(MSHIFT_REV_KEY, select.value); } catch (e) { /* not remembered */ }
  };
}

// BM3's map buttons under the owner's own names (owner 2026-12-23; install.go bm3MapNamesFile): four boxes, shown and
// sent while BM3 is being installed, remembered. Only what the car's screen letters have: space to ~, 10 at most.
const BM3_NAMES_KEY = "bm3MapNames";
const bm3NameFields = () => [...document.querySelectorAll(".bm3-name")];
const bm3NameClean = (text) => String(text || "").replace(/[^ -~]/g, "").slice(0, 10);
const bm3Names = () => bm3NameFields().map((f) => f.value.trim());
const bm3NamesWanted = () => checkedApps("install").includes("BM3");
function setupBm3Names() {
  let saved = [];
  try { saved = JSON.parse(localStorage.getItem(BM3_NAMES_KEY)) || []; } catch (e) { saved = []; }
  bm3NameFields().forEach((field, i) => {
    field.value = bm3NameClean(saved[i]);
    field.oninput = () => {
      if (field.value !== bm3NameClean(field.value)) field.value = bm3NameClean(field.value);
      try { localStorage.setItem(BM3_NAMES_KEY, JSON.stringify(bm3Names())); } catch (e) { /* not remembered */ }
    };
  });
}

// The rev range is only sent (and shown) when MShift or M Apps is being installed.
function mshiftRevWanted() {
  const ticked = checkedApps("install");
  return ticked.includes("MShift") || ticked.includes("MApps");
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
// The M branding switch (owner 2026-12-20): off installs every app without the M logo. On the car the names
// follow the switch (MBoost, or Boost when it is off: install.go noMBrandingXML). The installer's own pages always
// show the plain names, whatever the switch says (owner 2026-12-24).
const M_BRANDING_KEY = "mBranding";
function mBranding() {
  try { return localStorage.getItem(M_BRANDING_KEY) === "on"; } catch (e) { return false; }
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
  el("card-status").classList.toggle("empty", !text);
  if (!el("diag-sheet").hidden) {   // the box covers the status line, so it says it too
    el("diag-status").textContent = text;
    el("diag-status").hidden = false;
  }
}

function setBusy(busy) {
  state.busy = busy;
  el("spinner").hidden = !busy;
  document.body.classList.toggle("busy", busy);
  updateButtonStates();
}

function updateButtonStates() {
  const busy = state.busy;
  el("panel-mstrobe-car").hidden = !mstrobeCarWanted();
  el("panel-mshift-rev").hidden = !mshiftRevWanted();
  el("panel-bm3-names").hidden = !bm3NamesWanted();
  el("panel-tune").hidden = !tuneWanted();
  document.querySelectorAll(".btn").forEach((b) => (b.disabled = busy));
  const adding = checkedApps("install").length, removing = checkedApps("uninstall").length;
  el("apps-summary").textContent = (adding + removing ? t("appsSummary", { add: adding, remove: removing }) : t("pickFirst")) +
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
    MShiftRevTop: mshiftRevWanted() ? Number(el("field-mshift-rev").value) : 0,
    BM3MapNames: bm3NamesWanted() ? bm3Names() : [],
    MHDLiveLook: mhdliveLookWanted() ? chosenLook("MHDLive") : "",
    Looks: Object.fromEntries(checkedApps("install").filter((n) => n !== "MHDLive" && appLooks(n).length > 1)
      .map((n) => [n, chosenLook(n)])),
    NoMBranding: !mBranding(),
    AppLanguage: el("field-app-language").value,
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
  state.pendingAction = null;
  state.ready = false;
  el("panel-recover").hidden = true;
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
    setStatus("");
    tellProblem({ statusNoLink: "nolink", statusNoGateway: "noreply" }[result.Error], {}, t(result.Error)); // the system's own words come through as they are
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
    setStatus("");
    tell("manyCars", { go: "", choices: state.detected.map((item, i) => [
      t("carNumber", { n: i + 1 }) + "  ·  " + (item.Name || item.Gateway || item.Head), () => { select.selectedIndex = i; pickCar(i); }]) });
  } else {
    setStatus("");
    tellProblem("noreply", {}, t("statusNoGateway"));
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
  setStatus("");
  if (item.NoSSH && ["", "169.254.199.119", item.Head].includes(el("field-head").value.trim())) tellProblem("locked", {}, t("statusFoundNoSSH"));
  else if (el("field-head").value.trim()) ACTIONS.inspect();   // found: goes on by itself (owner 2026-12-21)
  else tellProblem("locked", {}, t("statusFoundGatewayOnly"));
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
      if (!stillBusy(code)) setBusy(false);
      setStatus("");
      if (state.flow) { state.flow = null; keepRemoves([]); goStep(2); }   // it never started: back to the apps
      if (code === "err_no_apps_chosen") return tell("", { title: t("stepApps"), text: t("errNoAppsChosen") });
      tellProblem({ err_no_apps: "noapps", err_car_busy: "carbusy", err_need_ips: "badaddress", err_need_custom_size: "badscreen" }[code], {}, t(ERROR_CODES[code] || code));
      if (stillBusy(code)) el("tell-go").disabled = false;   // every button is off while busy: this box can still be closed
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
  el("action-inspect").onclick = () => ACTIONS.inspect();
  el("action-install").onclick = beforeChanges;
  el("action-recover").onclick = () => ACTIONS.recover();
}

function onDiagnosticsResult(result) {
  const lines = [];
  if (result.Error) lines.push(result.Error);
  if (result.Text) lines.push(result.Text);
  setStatus(lines.join("\n"));
  if (!result.Error) showDiagSent(true, t("sentWhere", { file: result.File }), result.File);
  else tellProblem(result.Problem, result.Vars, result.Error);
}

// The diagnostics box has two faces: get a report, and (once it is saved) where to send it.
function showDiagSent(sent, file = "", name = "") {
  el("diag-title").textContent = t(sent ? "sentTitle" : "pullDiagnostics");
  el("diag-lead").hidden = el("diag-details").hidden = el("action-diagnostics").hidden = sent;
  el("diag-sent").hidden = el("action-diag-show").hidden = !sent;
  el("diag-file").textContent = file;
  // Send Mail (owner 2026-12-22): the mail app opens addressed and filled in; a mail link cannot attach a file, so the
  // file is shown in its folder too. Phone: Share report already attaches it.
  el("action-diag-mail").hidden = !sent || !!window.ID6Native;
  el("action-diag-mail").href = "mailto:" + el("diag-email").textContent + "?subject=" + encodeURIComponent("ID6 diagnostics") +
    "&body=" + encodeURIComponent(t("mailBody", { file: name }));
  el("action-copy-email").textContent = t("copyAddress");
  if (sent) el("diag-status").hidden = true;
}

async function copyEmail() {
  const mail = el("diag-email");
  try { await navigator.clipboard.writeText(mail.textContent); } catch (err) { // no clipboard access: the old way, with the address selected
    getSelection().selectAllChildren(mail);
    if (!document.execCommand("copy")) return;
  }
  el("action-copy-email").textContent = t("copied");
}

function confirmModal(titleKey, bodyKey, vars, onConfirm, yes = "modalConfirm", danger = true) {
  el("modal-confirm").textContent = t(yes);
  el("modal-confirm").className = "btn " + (danger ? "btn-danger" : "btn-primary");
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

// The tool buttons are always in reach, so they explain themselves when no car has answered yet.
function askTool(key, onConfirm, danger) {
  if (!state.fingerprint) return tell("connectFirst", { go: "findCar", ongo: findAgain });
  confirmModal(key + "Title", key + "Body", null, onConfirm, key + "Yes", danger);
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
    state.pendingAction = { kind: "uninstallselected", input, label, flow: { ...state.flow } };   // for Try again
    runAction("uninstallselected", t("statusRemoving", { apps: label }), input);
  };
  ACTIONS.deletebackups = (saved) => {
    const input = resumedInput(saved);
    state.pendingAction = { kind: "deletebackups", input };
    runAction("deletebackups", t("statusDeletingBackups"), input);
  };
  el("action-uninstall-all").onclick = () => {
    askTool("uninstallAll", () => ACTIONS.uninstall(), true);
  };
  el("action-delete-backups").onclick = () => {
    askTool("deleteBackups", () => ACTIONS.deletebackups(), true);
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
  const ask = () => askTool("restart", () => ACTIONS.restartidrive(), false);
  el("action-restart").onclick = ask;
  el("action-restart-now").onclick = ask;
}

function uninstallSelectedNames() {
  return checkedApps("uninstall")
    .map((n) => plainName(appList.find((a) => a.Name === n)?.Display || n))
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
        if (!stillBusy(code)) setBusy(false);
        setStatus(t(ERROR_CODES[code] || code));
      }
    });
  };
  el("action-diagnostics").onclick = () => ACTIONS.diagnostics();
  el("action-copy-email").onclick = copyEmail;
  el("action-diag-show").onclick = () => window.goShowDiagnostics();
  el("action-diag-mail").onclick = () => { window.goShowDiagnostics(); };   // the link itself opens the mail app
}

// First answer from a car: its key is trusted without asking (owner 2026-12-21) and the same action goes on with it.
// If the key changes later in the same session, Go still stops: that is another car, or something in between.
function trustCar(result) {
  const action = state.pendingAction;
  if (!result.Fingerprint || state.fingerprint || !action || !ACTIONS[action.kind]) return false;
  state.fingerprint = result.Fingerprint;
  ACTIONS[action.kind](action);
  return true;
}

// ---------------- plain messages ----------------

// Every problem the installer can report, by the code Go sends (result.Problem, with result.Vars for the blanks).
// Texts: p_<code> (title), _why (the real reason), _1.._n (what to do), _car (what state the car is in).
const PROBLEMS = {
  nolink: {"tips": 3, "car": false, "go": "find", "how": "plug", "diag": false},
  noreply: {"tips": 3, "car": false, "go": "find", "how": "plug", "diag": false},
  locked: {"tips": 4, "car": true, "go": "find", "how": "unlock", "diag": false},
  slow: {"tips": 3, "car": true, "go": "find", "how": "", "diag": true},
  password: {"tips": 2, "car": true, "go": "find", "how": "unlock", "diag": true},
  keychanged: {"tips": 2, "car": true, "go": "", "how": "", "diag": false},
  wrongpart: {"tips": 2, "car": true, "go": "find", "how": "unlock", "diag": true},
  noversion: {"tips": 2, "car": true, "go": "find", "how": "", "diag": true},
  unsupported: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  untested: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  otherfiles: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  notidrive: {"tips": 2, "car": true, "go": "find", "how": "", "diag": true},
  readfail: {"tips": 3, "car": true, "go": "find", "how": "", "diag": true},
  screen: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  wrongscreen: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  gateway: {"tips": 2, "car": true, "go": "find", "how": "", "diag": true},
  readonly: {"tips": 3, "car": true, "go": "find", "how": "", "diag": true},
  space: {"tips": 2, "car": true, "go": "backups", "how": "", "diag": true},
  lost: {"tips": 3, "car": true, "go": "again", "how": "", "diag": true},
  copybad: {"tips": 3, "car": true, "go": "again", "how": "", "diag": true},
  switchstop: {"tips": 2, "car": true, "go": "again", "how": "", "diag": true},
  unchecked: {"tips": 1, "car": true, "go": "again", "how": "", "diag": true},
  leftover: {"tips": 2, "car": true, "go": "recover", "how": "", "diag": true},
  leftoverbig: {"tips": 2, "car": true, "go": "remove", "how": "", "diag": true},
  clash: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  damagedapp: {"tips": 2, "car": true, "go": "remove", "how": "", "diag": true},
  badinstaller: {"tips": 2, "car": true, "go": "", "how": "", "diag": false},
  langfail: {"tips": 2, "car": true, "go": "", "how": "", "diag": false},
  langbad: {"tips": 2, "car": true, "go": "", "how": "", "diag": false},
  baddownload: {"tips": 2, "car": true, "go": "updates", "how": "", "diag": false},
  noapps: {"tips": 2, "car": true, "go": "updates", "how": "", "diag": false},
  newerinstaller: {"tips": 2, "car": true, "go": "", "how": "", "diag": false},
  removelost: {"tips": 3, "car": true, "go": "again", "how": "", "diag": true},
  toolsbusy: {"tips": 2, "car": false, "go": "again", "how": "", "diag": false},
  backupsneeded: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  backupsleft: {"tips": 2, "car": true, "go": "", "how": "", "diag": true},
  restartlocked: {"tips": 2, "car": false, "go": "", "how": "", "diag": true},
  restartpicture: {"tips": 2, "car": false, "go": "again", "how": "", "diag": false},
  restartrefused: {"tips": 1, "car": false, "go": "", "how": "", "diag": true},
  diaglost: {"tips": 3, "car": true, "go": "again", "how": "", "diag": false},
  diagsave: {"tips": 3, "car": true, "go": "again", "how": "", "diag": false},
  carbusy: {"tips": 2, "car": false, "go": "", "how": "", "diag": false},
  unknown: {"tips": 3, "car": false, "go": "again", "how": "", "diag": true},
  badaddress: {"tips": 2, "car": true, "go": "find", "how": "", "diag": false},
  badversion: {"tips": 2, "car": true, "go": "find", "how": "", "diag": false},
  wrongversion: {"tips": 2, "car": true, "go": "find", "how": "", "diag": false},
  badscreen: {"tips": 2, "car": true, "go": "", "how": "", "diag": false},
  nopassword: {"tips": 2, "car": true, "go": "", "how": "unlock", "diag": false},
  dropped: {"tips": 3, "car": false, "go": "again", "how": "", "diag": true},
  fullwhile: {"tips": 2, "car": true, "go": "backups", "how": "", "diag": true},
  nobackups: {"tips": 1, "car": true, "go": "", "how": "", "diag": false},
  nothing: {"tips": 1, "car": true, "go": "", "how": "", "diag": false},
  restartother: {"tips": 2, "car": false, "go": "", "how": "", "diag": false},
  restartmissing: {"tips": 1, "car": false, "go": "", "how": "", "diag": false},
};

function tryAgain() {
  const action = state.pendingAction;
  if (!action || action.kind === "inspect") findAgain();
  else if (action.kind === "install" || action.kind === "recover") startChanges();
  else if (action.kind === "diagnostics") { openDiagnostics(); ACTIONS.diagnostics(); }
  else if (action.kind === "uninstallselected") {
    // The same apps again, not the ticks: a failed removal after a good install has cleared them (showDone). With
    // its changes back, it ends on the Done page.
    state.flow = { ...action.flow, removing: true };
    goStep(3);
    ACTIONS.uninstallselected(action);
  }
  else ACTIONS[action.kind]();
}

const PROBLEM_BUTTONS = {
  find: ["tryAgain", () => findAgain()],
  again: ["tryAgain", tryAgain],
  recover: ["cleanInstall", () => startChanges("recover")],
  backups: ["deleteBackups", () => el("action-delete-backups").click()],
  remove: ["uninstallAll", () => el("action-uninstall-all").click()],
  updates: ["appsCheck", () => el("action-apps-check").click()],
};

// A code this page doesn't know still shows the installer's own words as the reason, never a bare "something failed".
function tellProblem(code, vars, raw) {
  if (!PROBLEMS[code]) code = "unknown";
  const p = PROBLEMS[code], v = { raw, ...vars };
  if (v.langerr) v.reason = langReason(v.langerr, v.language);
  const [go, ongo] = PROBLEM_BUTTONS[p.go] || ["okBtn", null];
  el("diag-sheet").hidden = true;
  tell("p_" + code, { raw, go, ongo, how: p.how, diag: p.diag, title: t("p_" + code, v), text: t("p_" + code + "_why", v),
    list: Array.from({ length: p.tips }, (_, i) => t(`p_${code}_${i + 1}`, v)), car: p.car ? t(`p_${code}_car`, v) : "" });
}

// A box that says what happened and what to try. raw: the installer's own words, folded away.
function tell(key, { raw = "", go = "okBtn", ongo = null, how = "", close = "closeBtn", choices = [], diag = false,
  title = t(key + "Title"), text = t(key + "Text"), list = [], car = "" } = {}) {
  el("tell-title").textContent = title;
  el("tell-text").textContent = text;
  el("tell-do").hidden = !list.length;
  el("tell-car").textContent = car && t("tellCar") + " " + car;
  el("tell-tips").replaceChildren(...list.map((tip) => {
    const li = document.createElement("li");
    li.textContent = tip;
    return li;
  }));
  const shut = () => (el("tell-sheet").hidden = true);
  el("tell-choices").replaceChildren(...choices.map(([label, run]) => {
    const b = document.createElement("button");
    b.className = "btn btn-big";
    b.textContent = label;
    b.onclick = () => { shut(); run(); };
    return b;
  }));
  el("tell-more").hidden = !raw;
  el("tell-more").open = false;
  el("tell-raw").textContent = raw;
  el("tell-go").hidden = !go;
  if (go) el("tell-go").textContent = t(go);
  el("tell-go").onclick = () => { shut(); if (ongo) ongo(); };
  el("tell-diag").hidden = !diag;
  el("tell-diag").onclick = () => { shut(); openDiagnostics(); };
  el("tell-how").hidden = !how;
  el("tell-how").onclick = () => { shut(); openHow(how); };
  el("tell-close").hidden = !ongo && !!go;
  el("tell-close").textContent = t(close);
  el("tell-close").onclick = shut;
  el("tell-sheet").hidden = false;
}

function openHow(page) {
  document.querySelectorAll("[data-how-page]").forEach((p) => (p.hidden = p.dataset.howPage !== page));
  el("how-title").textContent = t(page + "Title");
  el("how-next").textContent = t(page === "plug" ? "howNext" : "findCar");
  el("how-next").onclick = () => {
    if (page === "plug") return openHow("unlock");
    el("how-sheet").hidden = true;
    el("action-find").click();
  };
  el("how-sheet").hidden = false;
  document.querySelector(".how-scroll").scrollTop = 0;
}

function pickPlug(kind) {
  document.querySelectorAll("[data-plug]").forEach((p) => (p.hidden = p.dataset.plug !== kind));
  document.querySelectorAll("[data-plug-pick]").forEach((b) => b.setAttribute("aria-pressed", b.dataset.plugPick === kind));
}

const findAgain = () => el("action-find").click();
// Removals ticked together with an install are started by the page after it (afterAction), so a page Android made anew
// meanwhile never does them. Remembered outside the page from the start of those changes to their end, to say so.
const REMOVES_KEY = "flowRemoves";
function keepRemoves(removes) {
  try {
    if (removes.length) localStorage.setItem(REMOVES_KEY, JSON.stringify(removes));
    else localStorage.removeItem(REMOVES_KEY);
  } catch (e) { /* not remembered */ }
}
function keptRemoves() {
  try { return JSON.parse(localStorage.getItem(REMOVES_KEY)) || []; } catch (e) { return []; }
}
// The end of a car action: a plain box where nothing else on the page says it.
function tellResult(kind, result) {
  const raw = [result.Version, result.Display, result.Result].filter(Boolean).join("\n");
  const left = state.pendingAction ? [] : keptRemoves();   // no pendingAction: this page did not start the action
  if (left.length) keepRemoves([]);
  if (result.Problem) {   // Go gives every failure one
    if (state.step === 4 && !state.doneStays) goStep(2);
    state.doneStays = false;
    tellProblem(result.Problem, { raw: result.Result, ...result.Vars }, raw);
  } else if (kind === "restartidrive") {
    if (state.step === 4) el("done-restart").textContent = t("doneRestarting");
    else tell("restarting");
  } else if (kind === "deletebackups" || kind === "uninstall") {
    tell(kind === "uninstall" ? "removedAll" : "backupsGone");
    if (kind === "uninstall") { state.onCar = []; state.newerApps = []; renderAppLists(); }
  } else if ((kind === "install" || kind === "recover") && result.OfferRestart && !state.pendingAction) {
    // A good install this page never started: Android kept its result while the app was swiped away (EventPump).
    if (left.length) tell("done", { title: t("p_removelost"), text: t("removesLeft", { apps: left.map(appDisplay).join(", ") }), list: [t("doneStep1")] });
    else tell("done", { title: t("doneTitle"), text: t("doneStep1") });
  }
}

// ---------------- events pushed from Go ----------------

window.__ipcEvent = function (kind, payload) {
  switch (kind) {
    case "findcar":
      onFindCarResult(payload);
      break;
    case "progress":
      setStatus(payload.Text);
      break;
    case "appscheck":
      onAppsCheck(payload);
      break;
    case "launchercheck":
      onLauncherCheck(payload);
      break;
    case "launcherprogress":
      showAppsBar(payload.Percent < 100 ? t("launcherDownloading", { pct: payload.Percent }) : t("launcherRestarting"), "");
      break;
    case "launcherdone":
      onLauncherDone(payload);
      break;
    case "appsversions":
      onAppsVersions(payload);
      break;
    case "appsprogress":
      showAppsBar(t("appsDownloading", { pct: payload.Percent }), "");
      break;
    case "appsdone":
      onAppsDone(payload);
      break;
    case "langprogress":
      showAppsBar(t("langDownloading", { language: langName(payload.Language), pct: payload.Percent }), "", true);
      break;
    case "langdone":
      onLangDone(payload);
      break;
    case "diagnostics":
      setBusy(false);
      if (trustCar(payload)) break;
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
      if (trustCar(payload)) break;
      applyInspection(payload);
      afterAction(kind, payload);
      tellResult(kind, payload);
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
  // Free space where the apps go (install.go carSpace); hidden when the car didn't say.
  const total = result && result.TotalMB, free = result && result.FreeMB;
  el("car-space-label").hidden = el("car-space-row").hidden = !total;
  if (total) {
    const size = (mb) => (mb >= 1024 ? (mb / 1024).toFixed(1) + " GB" : mb + " MB");
    el("car-space-fill").style.width = Math.round(100 * (total - free) / total) + "%";
    el("car-space-fill").classList.toggle("low", free < 200);
    el("car-space").textContent = t("carSpaceOf", { free: size(free), total: size(total) });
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

// Update all (issue 105): ticks every app on the car, pressed again unticks them. Not over a removal the user ticked,
// nor over an M Apps swap they chose.
function updatable() {
  return (state.onCar || []).filter((n) => box("install", n) && !box("install", n).disabled &&
    !box("uninstall", n)?.checked && !swapTicked(n));
}
function updateAll() {
  const apps = updatable(), all = apps.every((n) => box("install", n).checked);
  apps.forEach((n) => choose(n, "install", !all));
}

// One drawing per app (24 x 24 lines); an app without one shows its letters.
const APP_ICONS = {"MBoost": ["#5b8cff", "<path d=\"M4 17a8.500 8.500 0 1 1 16 0M12 15l4-5\"/><circle cx=\"12\" cy=\"15\" r=\"1.500\"/>"], "MShift": ["#e5584f", "<circle cx=\"6\" cy=\"5\" r=\"1.700\"/><circle cx=\"12\" cy=\"5\" r=\"1.700\"/><circle cx=\"18\" cy=\"5\" r=\"1.700\"/><path d=\"M6 6.700v10.600M12 6.700v10.600M18 6.700V12H6\"/><circle cx=\"6\" cy=\"19\" r=\"1.700\"/><circle cx=\"12\" cy=\"19\" r=\"1.700\"/>"], "MTemps": ["#f0883e", "<path d=\"M9 13.500V5a3 3 0 0 1 6 0v8.500a5 5 0 1 1-6 0zM12 9v8\"/>"], "MLaunch": ["#f2c94c", "<circle cx=\"12\" cy=\"14\" r=\"7.500\"/><path d=\"M12 14V9.500M9.500 3h5M12 3v3.500M18 7l1.500-1.500\"/>"], "MStrobe": ["#8fd3ff", "<path d=\"M10 6c-5 0-7 3-7 6s2 6 7 6c2-3 2-9 0-12zM15 7l6-1.500M15.500 12H22M15 17l6 1.500\"/>"], "MCodes": ["#f2c94c", "<path d=\"M5 9h3l2-2h6v3h2l1-1.500h2v8h-2L18 15v3h-8l-2-2H5zM2.500 9.500v6M11 4.500h4M13 4.500V7\"/>"], "MService": ["#3caa6e", "<path d=\"M5 5h14v15H5zM5 9.500h14M9 3v4M15 3v4M9 14.500l2.200 2.200L15.500 12.500\"/>"], "MTools": ["#c58bff", "<path d=\"M12 3v18M4.200 7.500l15.600 9M19.800 7.500l-15.600 9M9.500 4.500 12 7l2.500-2.500M9.500 19.500 12 17l2.500 2.500\"/>"], "Airplay": ["#5b8cff", "<path d=\"M7 17H4V5h16v12h-3M12 14.500 17 20.500H7z\"/>"], "SaveDiag": ["#9aa1ae", "<path d=\"M5 4h11l3 3v13H5zM8 4v5h7V4M8 20v-6h8v6\"/>"], "MApps": ["#5b8cff", "<path d=\"M4 4h6.500v6.500H4zM13.500 4H20v6.500h-6.500zM4 13.500h6.500V20H4zM13.500 13.500H20V20h-6.500z\"/>"], "MHDLive": ["#f0883e", "<path d=\"M12 21c-4 0-6.500-2.700-6.500-6 0-4 4-5.500 4-11 3.500 1.500 5 4.500 5 7 1-.5 1.500-1.500 1.500-2.500 1.700 1.700 2.500 4 2.500 6.500 0 3.300-2.500 6-6.500 6z\"/>"], "BM3": ["#ff9a1f", "<path d=\"M5 4v16M12 4v16M19 4v16M3 9h4M10 15h4M17 8h4\"/>"], "MGFlasher": ["#e5584f", "<path d=\"M13 2.500 5 13.500h6l-1 8 8-11h-6z\"/>"], "MHybrid": ["#3caa6e", "<path d=\"M3 7.500h15v9H3zM21 10.500v3M11.500 8.500 8 12.500h5l-3.500 3.500\"/>"], "MDrive": ["#ff8a3d", "<circle cx=\"12\" cy=\"12\" r=\"8\"/><path d=\"M12 4v16M4 12h16\"/><circle cx=\"15\" cy=\"9\" r=\"1.500\"/>"], "MxDrive": ["#4fb3a5", "<path d=\"M7 6h10M7 18h10M12 6v12\"/><rect x=\"3\" y=\"3.500\" width=\"4\" height=\"5\" rx=\"1\"/><rect x=\"17\" y=\"3.500\" width=\"4\" height=\"5\" rx=\"1\"/><rect x=\"3\" y=\"15.500\" width=\"4\" height=\"5\" rx=\"1\"/><rect x=\"17\" y=\"15.500\" width=\"4\" height=\"5\" rx=\"1\"/>"], "MTyres": ["#46c86e", "<circle cx=\"12\" cy=\"12\" r=\"8.500\"/><circle cx=\"12\" cy=\"12\" r=\"3.500\"/><path d=\"M12 3.500v5M12 15.500v5M3.500 12h5M15.500 12h5\"/>"], "MDPF": ["#9aa3ad", "<rect x=\"5\" y=\"7\" width=\"14\" height=\"10\" rx=\"2\"/><path d=\"M2 12h3M19 12h3M9 7v10M12 7v10M15 7v10\"/>"]};
// Apps that only work with a certain tune or car: a group of their own.
const SOME_CARS = ["MHDLive", "BM3", "MGFlasher", "MHybrid"];
const TEST_APPS = ["MxDrive", "MDPF", "MTyres"];   // owner 2026-12-24: not full releases, never tried on a car they are made for
const iconText = (name) => (name.length > 2 && name[0] === "M" ? name.slice(1, 3) : name.slice(0, 2));

function rowButton(label, on, onclick) {
  const b = document.createElement("button");
  b.className = "btn" + (on ? " on" : "");
  b.textContent = t(label);
  b.onclick = onclick;
  return b;
}

function renderRows() {
  const onCarRows = el("oncar-rows"), addRows = el("add-rows"), someRows = el("some-rows");
  if (!onCarRows) return;
  const toggle = el("m-branding");
  toggle.checked = mBranding();
  el("m-branding-state").textContent = t(toggle.checked ? "switchOn" : "switchOff");
  const same = sameLook();
  el("same-look").hidden = sameLooks().length < 2;
  el("same-look").classList.toggle("on", !!same);
  el("same-look-sub").textContent = same ? t("sameLookOn", { look: lookName(same) }) : t("sameLookSub");
  el("same-look-btn").textContent = t(same ? "sameLookChange" : "sameLookBtn");
  el("same-look-btn").onclick = openSameLook;
  onCarRows.innerHTML = addRows.innerHTML = someRows.innerHTML = "";
  const onCar = state.onCar || [];
  for (const app of appList) {
    const here = onCar.includes(app.Name);
    const adding = !!box("install", app.Name)?.checked, removing = !!box("uninstall", app.Name)?.checked;
    const looks = app.Looks || [];
    const row = document.createElement("div");
    row.className = "app-row" + (adding || removing ? " chosen" : "") + (app.Needs ? " disabled" : "");
    row.innerHTML = '<div class="app-icon"></div><div class="app-text"><div class="app-name"></div><div class="app-sub"></div></div>';
    const icon = APP_ICONS[app.Name];
    if (icon) row.querySelector(".app-icon").innerHTML = `<svg viewBox="0 0 24 24" aria-hidden="true" style="stroke:${icon[0]}">${icon[1]}</svg>`;
    else row.querySelector(".app-icon").textContent = iconText(app.Name);
    row.querySelector(".app-name").textContent = appDisplay(app.Name);
    const sub = row.querySelector(".app-sub");
    row.title = appDisplay(app.Name);
    row.querySelector(".app-name").textContent = shortName(app.Name);
    if (TEST_APPS.includes(app.Name)) {
      const tag = document.createElement("span");
      tag.className = "app-test";
      tag.textContent = t("testVersion");
      row.querySelector(".app-name").append(" ", tag);
      row.title += " - " + t("testVersion");
    }
    if (app.Needs) sub.textContent = t("appsNeedsNewerApp");
    else if (adding && looks.length > 1) {
      sub.textContent = t("lookLabel", { look: lookName(chosenLook(app.Name)) }) + "  ›";
      sub.classList.add("accent", "link");
      sub.onclick = () => openLookSheet(app.Name);
    } else if (adding || removing) {
      sub.textContent = t(removing ? "willRemove" : here ? "willUpdate" : "willInstall");
      sub.classList.add("accent");
    } else if (SOME_CARS.includes(app.Name)) {
      sub.textContent = t("only_" + app.Name);
      sub.classList.add("only");
    } else sub.textContent = appShort(app.Name);
    if (!app.Needs && narrow()) {
      row.classList.add("tap");
      row.onclick = () => {
        if (adding || removing) return choose(app.Name, adding ? "install" : "uninstall", false);
        if (here) return openCarAppSheet(app.Name);
        addApp(app.Name);
      };
    } else if (!app.Needs) {
      if (here) {
        row.appendChild(rowButton("updateBtn", adding, () => {
          adding ? choose(app.Name, "install", false) : addApp(app.Name);
        }));
        row.appendChild(rowButton("removeBtn", removing, () => choose(app.Name, "uninstall", !removing)));
      } else {
        row.appendChild(rowButton(adding ? "addedBtn" : "addBtn", adding, () => {
          adding ? choose(app.Name, "install", false) : addApp(app.Name);
        }));
      }
    }
    const list = here ? onCarRows : SOME_CARS.includes(app.Name) ? someRows : addRows;
    list.appendChild(row);
  }
  // Apps on the car from a newer app list than the one in use have no row here: name them.
  const newer = state.newerApps || [];
  el("newer-apps").hidden = newer.length === 0;
  el("newer-apps").textContent = newer.length ? t("newerApps", { apps: newer.join(", ") }) : "";
  el("oncar-title").hidden = onCarRows.children.length === 0 && newer.length === 0;
  const canUpdate = updatable();
  el("update-all").hidden = canUpdate.length < 2;
  el("update-all").textContent = t("updateAllBtn");
  el("update-all").classList.toggle("on", canUpdate.every((n) => box("install", n).checked));
  el("update-all").onclick = updateAll;
  el("add-title").hidden = addRows.children.length === 0;
  el("some-title").hidden = someRows.children.length === 0;
}

// Add or update an app: it asks for the look first, unless one look was picked for all apps. An update always asks:
// it is how a look is changed (owner 2026-12-21).
function addApp(name) {
  const picked = sameLook() && sameLookApps().some((a) => a.Name === name) && !(state.onCar || []).includes(name);
  if (appLooks(name).length > 1 && !picked) return openLookSheet(name);
  choose(name, "install", true);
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
  update.onclick = () => { close(); addApp(name); };
  remove.onclick = () => { close(); choose(name, "uninstall", true); };
  cancel.onclick = close;
  back.onclick = (e) => { if (e.target === back) close(); };
  document.body.appendChild(back);
}

function lookCards(name, current, onpick, looks = appLooks(name)) {
  const cards = document.createElement("div");
  cards.className = "look-cards";
  looks.forEach((look, i) => {
    const card = document.createElement("button");
    card.className = "look-card" + (look === current ? " on" : "");
    card.innerHTML = `<div class="look-preview v${i % 2}"><i></i><i></i><i></i></div><span></span>`;
    const pic = new Image();
    pic.className = "look-pic";
    pic.alt = "";
    pic.onload = () => card.querySelector(".look-preview").replaceWith(pic);
    const plain = `looks/${name}-${look}.jpg`;   // MHDLive has no M, so only this one
    // No picture at all: app files newer than this installer bring looks it has no previews for (v2.1.0 with the
    // v2.1.1 apps showed 24 empty cards). Say why, once, under the cards.
    const none = () => {
      const host = card.parentNode;
      if (!host || host.querySelector(".look-nopic")) return;
      const note = document.createElement("p");
      note.className = "hint look-nopic";
      note.textContent = t("lookNoPreview");
      host.appendChild(note);
    };
    const first = mBranding() ? plain : plain.replace(".jpg", "-noM.jpg");
    pic.onerror = first === plain ? none : () => { pic.onerror = none; pic.src = plain; };
    pic.src = first;
    card.querySelector("span").textContent = lookName(look);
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
    el("look-sheet-ok").textContent = t((state.onCar || []).includes(name) ? "lookUpdateWith" : "lookAddWith", { look: lookName(picked) });
  };
  draw();
  el("look-sheet-hint").textContent = t("lookChangeLater");
  el("look-sheet").hidden = false;
  el("look-sheet-ok").onclick = () => {
    el("look-sheet").hidden = true;
    setLook(name, picked);
    if (sameLookApps().some((a) => a.Name === name) && picked !== sameLook()) setSameLook("");
    if (!box("install", name)?.checked) choose(name, "install", true);
    else renderRows();
  };
  el("look-sheet").onclick = (e) => { if (e.target === el("look-sheet")) el("look-sheet").hidden = true; };
}

// One look for all apps, in the same box. Apps on the car only change when installed again, so they are ticked.
function openSameLook() {
  const apps = sameLookApps().map((a) => a.Name), others = appList.filter((a) => !apps.includes(a.Name)).map((a) => shortName(a.Name));
  const updates = (state.onCar || []).filter((n) => apps.includes(n) && !box("uninstall", n)?.checked && !swapTicked(n));
  let picked = sameLook() || sameLooks()[0];
  const draw = () => {
    const pictures = apps.includes("MLaunch") ? "MLaunch" : apps[0];
    el("look-sheet-cards").replaceChildren(...lookCards(pictures, picked, (look) => { picked = look; draw(); }, sameLooks()).children);
    el("look-sheet-ok").textContent = t("sameLookUse", { look: lookName(picked) });
  };
  draw();
  el("look-sheet-title").textContent = t("sameLookTitle");
  el("look-sheet-hint").textContent = [updates.length && t("sameLookCar"), others.length && t("sameLookKeep", { apps: others.join(", ") })].filter(Boolean).join(" ");
  el("look-sheet").hidden = false;
  el("look-sheet-ok").onclick = () => {
    el("look-sheet").hidden = true;
    apps.forEach((n) => setLook(n, picked));
    setSameLook(picked);
    updates.forEach((n) => choose(n, "install", true));
    renderRows();
  };
  el("look-sheet").onclick = (e) => { if (e.target === el("look-sheet")) el("look-sheet").hidden = true; };
}

// Next on Choose apps: the questions some apps need (MStrobe's car picture, the tune warning) in a box first.
function beforeChanges() {
  const tune = tuneWanted(), confirm = el("field-tune-confirm");
  const panels = [el("panel-mstrobe-car"), el("panel-mshift-rev"), el("panel-bm3-names"), el("panel-tune")].filter((p) => !p.hidden);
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
function startChanges(how) {
  const adds = checkedApps("install"), removes = checkedApps("uninstall");
  if (how === "recover" && adds.length === 0) return ACTIONS.recover();   // the installer answers: tick an app first
  if (adds.length + removes.length === 0) return;
  const go = () => {
    state.flow = { adds, removes, removing: adds.length === 0, onCar: state.onCar || [] };
    keepRemoves(adds.length ? removes : []);
    goStep(3);
    if (adds.length) ACTIONS[how === "recover" ? "recover" : "install"]();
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
  if (kind === "recover") kind = "install";
  if (kind === "inspect" && result.Ready) {
    state.onCar = Array.isArray(result.Installed) ? result.Installed : null;
    state.newerApps = Array.isArray(result.NewerApps) ? result.NewerApps : [];
    state.carLanguage = result.CarLanguage || "";
    setCarConnected(result);
    renderAppLists();
    tickDue();
    goStep(2);
    return;
  }
  const flow = state.flow;
  if (!flow || (kind !== "install" && kind !== "uninstallselected")) return;
  if (!result.OfferRestart && kind === "uninstallselected" && flow.adds.length) {
    // The removal after a good install. The install still counts: the Done page says what is on the car now.
    // "Nothing to remove" means the install itself moved those apps aside (M Apps and its five): no fault at all.
    if (result.Problem === "nothing") result.Problem = "";
    else { flow.removes = []; state.doneStays = true; }   // the reason for the removal is in the box
    showDone(flow);
    el("action-restart-now").hidden = false;
    return;
  }
  if (!result.OfferRestart) {
    state.flow = null;
    keepRemoves([]);
    goStep(2); // the reason is in the box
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
  keepRemoves([]);
  brandingTicks = [];
  if (flow.adds.length) state.carLanguage = el("field-app-language").value;
  if (state.onCar) sameLookInstalled(flow.adds, flow.removes, flow.onCar);   // car's apps unknown: nothing proven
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
    line(name, t(flow.onCar.includes(name) ? "doneUpdated" : "doneAdded") + (looks.length > 1 ? " · " + t("lookLabel", { look: lookName(chosenLook(name)) }) : ""));
  }
  for (const name of flow.removes) line(name, t("doneRemoved"));
  el("done-mtools").hidden = !flow.adds.includes("MTools");
  document.querySelectorAll("#install-apps input, #uninstall-apps input").forEach((b) => (b.checked = false));
  el("done-restart").textContent = t("doneStep1");
  goStep(4);
}

function openDiagnostics() {
  showDiagSent(false);
  el("diag-status").hidden = true;
  el("diag-sheet").hidden = false;
}

function wireSteps() {
  el("action-back").onclick = () => goStep(1);
  el("field-app-language").onchange = (e) => pickAppLanguage(e.target.value);
  el("m-branding").onchange = (e) => {
    try { localStorage.setItem(M_BRANDING_KEY, e.target.checked ? "on" : "off"); } catch (err) { /* not remembered */ }
    updateForBranding();
    renderRows();
    updateButtonStates();
  };
  document.querySelectorAll("[data-plug-pick]").forEach((b) => (b.onclick = () => pickPlug(b.dataset.plugPick)));
  pickPlug("cable");
  document.querySelectorAll("[data-how]").forEach((b) => (b.onclick = () => openHow(b.dataset.how)));
  el("how-close").onclick = () => (el("how-sheet").hidden = true);
  document.body.classList.toggle("phone", !!window.ID6Native);
  el("action-more").onclick = () => ACTIONS.inspect(); // a fresh check refreshes "On your car"
  el("action-open-diag").onclick = openDiagnostics;
  el("action-done-diag").onclick = openDiagnostics;
  el("action-diag-close").onclick = () => (el("diag-sheet").hidden = true);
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
  // Use at your own risk: nothing else can be pressed until agreed; not agreeing closes the installer.
  document.body.classList.toggle("unagreed", !data.Agreed);
  el("risk-box").hidden = !!data.Agreed;
  el("main").inert = !data.Agreed;   // the box only covers the page: without this, Tab still reaches what is behind it
  el("action-risk-agree").onclick = () => window.goDoAction("agree", {}).then(() => {
    el("risk-box").hidden = true;
    el("main").inert = false;
    document.body.classList.remove("unagreed");
    fetchDefaultAppLanguage();
    window.goDoAction("releasenotes", {}).then(showNews, () => {});   // once per version: the box before it is too
  });
  el("action-news-close").onclick = () => { el("news-box").hidden = true; };
  el("action-risk-disagree").onclick = () => window.goDoAction("disagree", {});
  appList = data.Apps || [];
  diagSectionList = data.DiagSections || [];
  await applyLanguage(data.Language || systemLanguage(navigator.language));
  applyTheme(data.Theme);
  state.appLang = data.AppLanguage || "";   // never picked: the installer's own language
  renderAppLanguage();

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
    setStatus("");
  } else {
    setStatus("");
  }
  updateButtonStates();
  window.goCheckApps(false);
  fetchDefaultAppLanguage();
}

boot();
