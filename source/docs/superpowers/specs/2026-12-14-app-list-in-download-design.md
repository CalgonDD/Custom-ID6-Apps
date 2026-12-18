# New apps by download (the app list travels in the signed app files): design

Date: 2026-12-14. Status: owner chose this approach (option 1 of 3); details are my calls, open to the builders.
Builds on `2026-12-14-app-downloads-design.md`.

## Intent

Users download the installer once (Windows exe, Mac installer, Android app) and from then on pick any GitHub
release's apps inside it. So a **new app** in a later release must appear as a tick box and install, with no new
installer. Today the list of apps, their names and their files are compiled into the installer (`var apps`,
`displayName`, `appExtraFiles`, `accentApps` in install.go), so a downloaded pack can only update known apps.

## Goals

- An ordinary new app (one that installs like MHybrid: a plugin folder, a worker, extras, a menu slot) appears and
  installs from a downloaded pack, on every installer that has this change.
- An app that needs brand-new installer rules is shown as "needs a newer installer" with the release link, not
  silently skipped and not half-installed.
- One list in the source, so the installer and the release tool can't disagree.
- Must ship in the **first** release whose installers can download (no released installer downloads yet), so
  every downloading installer understands it.

## Non-goals

- Downloadable install *rules*. The special cases stay in code: MHDLive looks, MStrobe cars, BM3/MGFlasher one
  tune, M Apps replacing its five, SaveDiag's generated script, diagnostics sections. New apps get no diagnostics
  section unless a new installer adds one.
- Translations are optional for new apps (English display line required; other languages if given).

## Anti-goals

- A pack (even a signed one) making the installer write outside the plugin area, or with odd names/paths.
- A new app ticked and then failing half way because the installer lacked something it needed.

## How it works

### One list: `source/apps.json` (embedded)

Replaces the `apps` table, `displayName`, `appExtraFiles` and `accentApps`. One entry per app, in tick-box order:

```json
{"name": "MHybrid", "worker": "mhybrid-qnx", "slot": "244", "extras": ["dash-screen-qnx", "MHybrid_screen.pak"],
 "display": {"en": "MHybrid (plug-in hybrid battery, live)"}, "settings": ["..."], "accent": false,
 "needs": ""}
```

- `slot` is today's connector number. `settings` is today's appExtraFiles entry. `accent` is accentApps.
- `needs`: empty for ordinary apps; otherwise the lowest installer version that has the code this app needs
  (set by hand when an app gets special rules).
- The installer embeds apps.json on every platform (also Android, where it carries no payload). The existing
  per-app rules (tuneApps, mAppsMembers, MHDLive/MStrobe/SaveDiag code) stay as they are, keyed by name.

### In the release (tools/packkey pack)

- `ID6-App-Files.json` gains `"apps": [...]`, copied from that release's apps.json. It is inside the signed JSON,
  so it is covered by the signature like everything else. `format` stays 1 (the field is new; no released
  installer reads packs yet).
- packkey reads `apps.json` (it can't import package main) and refuses to pack if any listed app's files are
  missing from payload/.

### In the installer, when it uses a pack (loadStoredPack / pickApps / after a download)

- **The pack's list is the list.** Using a pack means its apps are exactly the tick boxes: an older pack (going
  back) shows only the apps that release had; a newer one shows new apps.
- For each pack entry:
  - known name: the installer's own rules apply; its compiled entry wins for anything rules depend on.
  - new name, `needs` empty or not newer than this installer: added as an ordinary app from the entry.
  - new name, `needs` newer than this installer: shown greyed out with "Needs a newer installer" and the release
    link; cannot be ticked. The check status also says "newerinstaller" for such a pack.
- Built-in apps (Windows/Mac with no pack in use) use the embedded apps.json, as today.
- **Validation of each entry** (even though signed): name `^[A-Za-z][A-Za-z0-9]{1,31}$`, slot digits only,
  worker/extras/settings plain file names (no `/`, `\`, `..`), every worker/extra present in the pack's file list,
  slot not used by another app in the list. A bad entry is dropped with a log line; the rest of the pack is used.
- `expectedPackFiles` (the "fits this installer" check) stays for the installer's *own* known apps that the pack
  lists; a pack missing an app the installer knows is fine now (older pack), but a known app listed in the pack
  must have all its files.

### Page

- The tick list already comes from bootstrap `Apps` (`{Name, Display}`); it gains `Needs` (greyed when set). The
  display text is the pack's `display[lang]`, else `display.en`, else the name.
- After `appsdone` (a switch of version) the page asks for the app list again (a `goBootstrap` refresh or a new
  small event) so the ticks change at once.
- Uninstall lists, "Install everything" (still never BM3/MGFlasher) and the M Apps rules use the same list.

## Testing (Go, shared)

- apps.json ↔ compiled behaviour: the embedded list gives exactly today's apps, names, slots, files, display
  lines, settings and accent set (a test that pins today's values so the move changes nothing).
- A pack with a new ordinary app: it appears in bootstrap Apps and installs through the normal path (fake runner).
- A pack app with `needs` newer than the installer: listed, greyed, refused if ticked by a forged call.
- Bad entries (path in a name, `..` in extras, duplicate slot, missing file): dropped, rest used.
- Going back to an older pack: a newer app disappears from the ticks.
- packkey: refuses a list whose files are missing; the JSON's apps equal apps.json.

## Who builds what

- **m235i chat (branch app-downloads, worktree wt_appdl):** apps.json and the shared Go core above, packkey,
  page changes, the Windows installer, and the Mac installer.
- **This chat (branch android-installer):** merges that, then the Android part: the Android app has no built-in
  apps, so with no pack it shows "Get the apps first" (unchanged) and with a pack it shows the pack's list; bridge
  and shim gain any new page function; test on the owner's phone.

## As built for Windows and Mac (branch app-downloads), changes from the draft

- **A known app takes its data from the pack too** (worker, extras, slot, settings, display); only the code rules stay
  by name. That way a release can add a file to an existing app without a new installer. An app whose change needs
  new code sets `needs`.
- **The "fits" check** is now: the pack has the file helper and at least one usable app. Any entry whose files are
  missing is dropped like any other bad entry. MStrobe also needs its other cars' pictures and MHDLive its V2 look.
- **The update check is unchanged:** a newer pack is still "available" even if one of its apps needs a newer
  installer. That app shows greyed out after the download, and the other apps still update.
- `needs` is compared with the installer's own version when used. An unstamped (dev) installer treats every
  `needs` as newer.
- M Apps' settings (its five apps' settings) are still added in code (applist.go appListParts), not written in
  apps.json.
- "Uninstall all" and lock recovery use the list in use. After going back, an app that only a newer release had is
  not in "Uninstall all" (it can be removed again after picking that release).
- Code: source/apps.json, applist.go (list, checks, setAppList), appfiles.go (packAppList, pack "apps"),
  webapp_apps.go (list swapped with the files), webapp.go (bootstrap Apps.Needs, label in the saved language),
  web/app.js (greyed tick, list reloaded after a version switch), tools/packkey (copies apps.json, refuses missing files).
- Page function unchanged: the page calls goBootstrap again after "appsdone"; no new function for the Android shim.
