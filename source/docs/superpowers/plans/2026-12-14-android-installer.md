# ID6 App Installer for Android Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An Android app that runs the existing ID6 App Installer (same Go core, same page) on a phone connected to
the car by ENET cable and USB Ethernet adapter.

**Architecture:** The Go installer stays in `package main` and is also built for Android as a shared library
(`-buildmode=c-shared`) with a tiny JNI file. The page in `source/web/` runs in an Android WebView; a JavaScript
shim recreates the nine `window.goX` functions and a Kotlin thread delivers Go's events to the page. A foreground
service keeps the process alive while a car action runs.

**Tech Stack:** Go 1.27 (vendored modules), Android NDK (clang for android/arm64), Kotlin, Gradle (Android Gradle
Plugin), AndroidX WebKit (`WebViewAssetLoader`).

**Spec:** `source/docs/superpowers/specs/2026-12-14-android-installer-design.md`

## Global Constraints

- Work only on branch `android-installer` in `Projects/ID6_Apps_GitHub_build/wt_android`. Never push.
- Commits as `git -c user.name=CalgonDD -c user.email=361326359+CalgonDD@users.noreply.github.com commit`, no
  co-author line.
- The Windows exe and the whole Go test suite must stay unchanged in behaviour. After every Go task run, from
  `source/`, with PATH `/c/tools/msys64/usr/bin:/c/tools/msys64/ucrt64/bin:/c/tools/msys64/mingw64/bin` first:
  `GOCACHE=C:/Users/calvi/AppData/Local/go-build LOCALAPPDATA=C:/Users/calvi/AppData/Local go vet ./... && go test ./...`
  (about 8-9 minutes; run it in the background).
- `source/web/app.js`, `index.html`, `app.css` and the i18n files are not changed.
- No code copied from NBTApps (PolyForm Strict) or NBT-AAD (PolyForm Noncommercial).
- Never install on, SSH to or send anything to a car from the build PC. Car checks are done by the owner.
- The release signing key and its passwords never go in git, logs or chat; scripts read them from environment
  variables `ID6_KEYSTORE`, `ID6_KEYSTORE_PASS`, `ID6_KEY_ALIAS`, `ID6_KEY_PASS`.
- Android: package `com.calgondd.id6installer`, app name "ID6 App Installer", minSdk 29 (Android 10), arm64-v8a
  only, targetSdk/compileSdk 35.
- Plain, non-technical wording in anything a user reads.

## Review Focus

1. The phone has Wi-Fi or mobile data as well as the adapter: every car socket must go over the Ethernet network
   (Task 4 binds the process to it; Task 4's car check covers Find car with Wi-Fi on).
2. `net.InterfaceAddrs()` is refused to apps on newer Android: Find car must still list the adapter's 169.254
   address (Task 2 `localAddrs`, Task 4 passes the addresses in).
3. The user leaves the app, locks the screen or takes a call mid-install: the install must finish and the lock be
   released (Task 6).
4. The app is opened again while an install is still running: no second action may start, and the user must see it
   is still working (Task 6).
5. A saved password must not be readable from the app's files without the Keystore key (Task 5 test).

---

### Task 0: Owner gate: Android build tools

Not code. Ask the owner before installing anything on the build PC, listing: Android SDK command-line tools,
platform-tools (adb), build-tools 35, platform `android-35`, NDK r27 (any 27.x), into
`C:/Users/calvi/AppData/Local/Android/Sdk`. Java 21 is already installed (`Eclipse Adoptium jdk-21`). Do not
continue without the owner's yes. Record installed versions in the ledger.

### Task 1: Host interface instead of the WebView2 handle

**Files:**
- Modify: `source/webapp.go` (field `w`, `emit`, `quit`; drop the webview2 import)
- Modify: `source/main.go` (add `//go:build windows`; wrap the WebView2 in `webviewHost`)
- Create: `source/host.go` (interface + `queueHost`)
- Test: `source/host_test.go`

**Interfaces:**
- Produces:
  - `type uiHost interface { send(kind string, payloadJSON []byte); quit(); carState(busy bool) }`
  - `type hostEvent struct { Kind string; Payload json.RawMessage }` (Kind `"quit"` and `"busy"`/`"idle"` are
    reserved for the shell; every other Kind is a page event)
  - `type queueHost struct { events chan hostEvent }`, `func newQueueHost() *queueHost` (buffer 256),
    `func (q *queueHost) next() hostEvent` (blocks)
  - `app.w` becomes `uiHost`. `emit` keeps `logActionEvent` and the JSON marshalling, then calls `a.w.send`.
  - In `main.go`: `type webviewHost struct{ w webview2.WebView }` whose `send` does today's
    `Dispatch` + `Eval("window.__ipcEvent(kind, payload)")` and whose `quit` does today's `Dispatch(Terminate)`, and whose `carState` does nothing. `queueHost.carState` sends
    `hostEvent{Kind: "busy"}` or `{Kind: "idle"}`.

- [ ] **Step 1: Write the failing tests** in `source/host_test.go`:
  - `TestEmitSendsKindAndPayloadToTheHost`: `a := &app{w: newQueueHost()}`; `a.emit("progress", map[string]string{"Text": "hi"})`;
    `ev := a.w.(*queueHost).next()`; want `ev.Kind == "progress"` and `string(ev.Payload) == {"Text":"hi"}`.
  - `TestQuitReachesTheHost`: `a.quit()` returns `(true, nil)`; `next().Kind == "quit"`.
- [ ] **Step 2:** Run `go test -run 'EmitSends|QuitReaches' .` Expected: build failure (no `newQueueHost`).
- [ ] **Step 3:** Implement as in Interfaces. `queueHost.send` must not block the caller forever: if the buffer is
  full, drop the oldest event (keep the newest). Add `//go:build windows` to `main.go`.
- [ ] **Step 4:** Run the two tests: PASS. Run the full Go suite (Global Constraints): `ok`.
- [ ] **Step 5:** `python -B tools/build_release.py <scratch dir>` builds the exe (Windows behaviour unchanged).
  Commit: "Installer: page events go through a small host interface (for the Android app)".

### Task 2: Android-neutral bridge pieces (testable on the PC)

**Files:**
- Create: `source/bridge.go`, `source/bridge_test.go`
- Modify: `source/main.go` (use `bindings(a)` for its nine `bind` calls)
- Modify: `source/enet.go` (`discover` reads addresses through `localAddrs`)
- Modify: `source/persist.go` (call `protectPassword` / `unprotectPassword`)
- Modify: `source/dpapi.go` (add `//go:build windows`; set the two function vars in an `init`)

**Interfaces:**
- Produces:
  - `func bindings(a *app) map[string]interface{}`: exactly the nine names `goBootstrap … goQuit` mapped to today's
    methods.
  - `func callBinding(b map[string]interface{}, name, argsJSON string) string`: decodes the JSON array into the
    method's parameters, calls it, returns JSON `{"result": <value>}` or `{"error": "<text>"}`; unknown name,
    wrong argument count or undecodable arguments give `{"error": ...}`, never a panic.
  - `var localAddrs = net.InterfaceAddrs` in `enet.go`; `discover` uses it.
  - `var protectPassword, unprotectPassword func([]byte) ([]byte, error)`, default returning an error
    ("saving the password is not available") so a platform that sets nothing saves no password.
  - `func sealWithKey(key, plain []byte) ([]byte, error)`, `func openWithKey(key, sealed []byte) ([]byte, error)`:
    AES-256-GCM, random 12-byte nonce prepended.

- [ ] **Step 1: Write the failing tests** in `bridge_test.go`:
  - `TestCallBindingPassesArgumentsAndResult`: a map with `"goAdd": func(a, b int) (int, error)`;
    `callBinding(m, "goAdd", "[2,3]") == {"result":5}`.
  - `TestCallBindingReportsAnError`: a function returning `errors.New("no")` gives `{"error":"no"}`.
  - `TestCallBindingRefusesBadCalls`: unknown name, `"[1]"` for a two-argument function, and `"not json"` each give
    a JSON object with an `"error"` key and no panic.
  - `TestBindingsHasTheNinePageFunctions`: the keys of `bindings(&app{w: newQueueHost()})` equal the nine names
    `window.goX` used in `web/app.js` (read the file and collect `window\.go[A-Za-z]+`).
  - `TestDiscoverUsesLocalAddrs`: set `localAddrs` to return only `192.168.1.5/24`; `discover()` returns the error
    "no 169.254.x.x network adapter found; check the ENET cable"; restore it after.
  - `TestSealWithKeyRoundTripsAndRejectsAWrongKey`: seal then open with the same 32-byte key gives the plain text;
    opening with another key fails; sealing the same text twice gives different bytes.
- [ ] **Step 2:** Run them: build failure.
- [ ] **Step 3:** Implement as in Interfaces (`reflect` for `callBinding`; `crypto/aes` + `cipher.NewGCM`).
- [ ] **Step 4:** Tests PASS; full Go suite `ok`; Windows exe builds and the existing saved-password test still
  passes (the DPAPI path is unchanged).
- [ ] **Step 5:** Commit: "Installer: bridge, address list and password hooks the Android app can set".

### Task 3: The Android library build

**Files:**
- Create: `source/android.go` (`//go:build android`, `package main`, `import "C"`)
- Create: `source/bridge_android.c` (JNI functions; the `_android` suffix keeps it out of other builds)
- Create: `source/tools/build_android_lib.py`

**Interfaces:**
- Consumes: `bindings`, `callBinding`, `newQueueHost`, `localAddrs`, `protectPassword`, `sealWithKey` (Tasks 1-2).
- Produces (Go exports, C strings in and out; the returned string is freed by the JNI side with `ID6Free`):
  - `ID6Init(filesDir *C.char, keyHex *C.char)`: sets `HOME` and `XDG_CONFIG_HOME` to `filesDir` (so settings,
    action log and diagnostics land in the app's own folder), sets the password hooks to `sealWithKey` /
    `openWithKey` with the 32-byte key, creates the one `app` with a `queueHost`.
  - `ID6SetLocalAddrs(csv *C.char)`: comma-separated IPv4 addresses; `localAddrs` then returns those as /16s.
  - `ID6Call(name, argsJSON *C.char) *C.char` → `callBinding`.
  - `ID6NextEvent() *C.char`: blocks; returns the next `hostEvent` as JSON.
  - `ID6Free(p *C.char)`.
  - `func main() {}` (required by c-shared).
  - `withCar` calls `a.w.carState(true)` before the action and `a.w.carState(false)` after it (Task 1's interface).
- JNI (`bridge_android.c`), class `com.calgondd.id6installer.Bridge`: static native `init(String,String)`,
  `setLocalAddrs(String)`, `call(String,String): String`, `nextEvent(): String`, converting with
  `GetStringUTFChars` / `NewStringUTF` and freeing Go strings with `ID6Free`.
- `build_android_lib.py`: runs `go build -mod=vendor -trimpath -buildmode=c-shared -o <out>/libid6installer.so .`
  with `GOOS=android GOARCH=arm64 CGO_ENABLED=1 CC=<NDK>/toolchains/llvm/prebuilt/windows-x86_64/bin/aarch64-linux-android29-clang.cmd`,
  NDK found from `ANDROID_NDK_HOME` or the newest `Sdk/ndk/*`; runs `tools/stage_payload.py --check` first;
  default `<out>` is `android/app/src/main/jniLibs/arm64-v8a`.

- [ ] **Step 1:** Write `TestCarStateIsReportedAroundACarAction` in `host_test.go` (untagged): an `app` with a
  `queueHost` and `withCar(func(){})`; the next two events are `busy` then `idle`. Run: FAIL.
- [ ] **Step 2:** Make `withCar` in `webapp.go` call `a.w.carState(true)` / `a.w.carState(false)` around the
  action. PASS.
- [ ] **Step 3:** Write `android.go`, `bridge_android.c`, `build_android_lib.py`.
- [ ] **Step 4:** Run `python -B tools/build_android_lib.py`. Expected: exit 0 and a `libid6installer.so` over
  150 MB (the payload is inside). Also `GOOS=android GOARCH=arm64 CGO_ENABLED=1 CC=... go vet .` is clean. Full
  Go suite on Windows `ok`.
- [ ] **Step 5:** `android/app/src/main/jniLibs/` goes in `.gitignore` (a build output). Commit: "Installer:
  Android library build".

### Task 4: Android app shell, and the first car check

**Files:**
- Create: `android/` Gradle project at the repository root (`android/settings.gradle.kts`,
  `android/app/build.gradle.kts`, Gradle wrapper, `AndroidManifest.xml`)
- Create: `android/app/src/main/java/com/calgondd/id6installer/{Bridge.kt, MainActivity.kt, EnetNetwork.kt, Events.kt}`
- Create: `android/app/src/main/assets/shim.js`
- Create: `android/app/src/test/java/com/calgondd/id6installer/EventsTest.kt`

**Interfaces:**
- Consumes: the JNI class from Task 3.
- Produces:
  - `object Events { fun pageJs(kind: String, payloadJson: String): String }` →
    `window.__ipcEvent(<kind as JSON string>, <payload>)`.
  - `shim.js`: for each of the nine names, `window[name] = (...args) => new Promise((ok, fail) => { const r =
    JSON.parse(ID6Native.call(name, JSON.stringify(args))); 'error' in r ? fail(r.error) : ok(r.result) })`.
    `ID6Native` is a `@JavascriptInterface` object that calls `Bridge.call`.
  - `EnetNetwork`: finds the connected network with `TRANSPORT_ETHERNET`, `bindProcessToNetwork` to it, and passes
    its IPv4 link addresses to `Bridge.setLocalAddrs`; listens for it to appear and disappear.
  - `MainActivity`: one WebView (`configChanges` covers rotation and screen size), pages from the `web/` folder
    through `WebViewAssetLoader` at `https://appassets.androidplatform.net/web/index.html`, `shim.js` added before
    the page's own script runs (`WebViewCompat.addDocumentStartJavaScript`), a background thread looping
    `Bridge.nextEvent()`: page events → `evaluateJavascript(Events.pageJs(...))`, `quit` → `finish()`.
  - Gradle copies `source/web/` into the APK's `assets/web/` (a copy task, not a second checked-in copy).
  - Manifest permissions: `INTERNET`, `ACCESS_NETWORK_STATE`, `CHANGE_NETWORK_STATE`.
- The Keystore key for `Bridge.init` is a fixed placeholder of 64 zeros in this task only; Task 5 replaces it.

- [ ] **Step 1:** `EventsTest`: `pageJs("progress", "{\"Text\":\"a\\\"b\"}")` equals
  `window.__ipcEvent("progress", {"Text":"a\"b"})`; a kind containing a quote is escaped. Run
  `android/gradlew -p android test`: FAIL.
- [ ] **Step 2:** Implement `Events.kt`. PASS.
- [ ] **Step 3:** Implement the rest. `android/gradlew -p android assembleDebug` builds
  `app-debug.apk` (expected size over 150 MB).
- [ ] **Step 3b:** Instrumented test `BridgeTest` (`android/app/src/androidTest/...`): after `Bridge.init` with a
  temp folder and a test key, `Bridge.call("goBootstrap", "[]")` parses as JSON with a `result` key, and
  `Bridge.call("goNope", "[]")` has an `error` key. Run on the owner's phone with
  `android/gradlew -p android connectedAndroidTest` (skip and say so if no device).
- [ ] **Step 4: Car check (owner):** install the debug APK on the owner's phone (owner's action). In the car, with
  Wi-Fi left on: plug in adapter + ENET, run Bavarian's phone installer to turn on SSH, open our app, **Find car**,
  **Connect**, **Check compatibility**. Expected: the car is found, the fingerprint shows, compatibility passes.
  Record the phone model, Android version, adapter and the 169.254 address shown, and whether every screen fits
  the phone's width without sideways scrolling (the page's narrow layout; fix only in the Android shell, e.g. the
  WebView's text zoom, since the page files are not changed). If Find car finds nothing, stop
  and report to the owner (spec: stop before anything else is built).
- [ ] **Step 5:** Commit (after the owner's result is recorded in the spec's Owner decisions): "Android app shell".

### Task 5: Saved password, diagnostics sharing

**Files:**
- Create: `android/app/src/main/java/com/calgondd/id6installer/DataKey.kt`, `Share.kt`
- Modify: `MainActivity.kt`
- Test: `android/app/src/androidTest/java/com/calgondd/id6installer/DataKeyTest.kt`, `source/bridge_test.go`

**Interfaces:**
- `DataKey.get(context): String` (64 hex chars): a random 32-byte key generated once, stored in the app's
  `SharedPreferences` only in encrypted form (AES-GCM with an Android Keystore key, alias `id6installer-data`),
  decrypted at start and passed to `Bridge.init`.
- `Share.lastDiagnostics(context)`: zips the newest `<filesDir>/Desktop/ID6-App-Installer-diagnostics-*` folder
  into the app's cache and opens Android's Share sheet (via a `FileProvider`, authority
  `com.calgondd.id6installer.files`).
- `MainActivity`: when a `diagnostics` event's payload has an empty `Error`, show a "Share diagnostics" button
  (native snackbar) that calls `Share.lastDiagnostics`.

- [ ] **Step 1:** Go test `TestSavedPasswordIsNotStoredInPlainText` (untagged, sets the hooks to
  `sealWithKey`/`openWithKey` with a test key and `XDG_CONFIG_HOME`/`HOME` to a temp dir): `saveConnection` with
  password `"hunter2-secret"`; the settings file does not contain `hunter2-secret`; `decryptSavedPassword` gives it
  back; with a different key it gives `""`. Run: should PASS already if Task 2 is right; if it fails, fix Task 2's
  wiring first.
- [ ] **Step 2:** `DataKeyTest` (instrumented): two calls return the same 64-hex key; the stored preference value
  is not that key. Runs on the owner's phone with `android/gradlew -p android connectedAndroidTest` (USB debugging
  on; skip and say so if no device).
- [ ] **Step 3:** Implement `DataKey.kt`, `Share.kt`, the snackbar. Build `assembleDebug`.
- [ ] **Step 4:** Commit: "Android: saved password under a Keystore key; share diagnostics".

### Task 6: Car actions keep running in the background

**Files:**
- Create: `android/app/src/main/java/com/calgondd/id6installer/CarActionService.kt`
- Modify: `MainActivity.kt`, `AndroidManifest.xml`

**Interfaces:**
- `CarActionService`: foreground service, type `connectedDevice`
  (`FOREGROUND_SERVICE`, `FOREGROUND_SERVICE_CONNECTED_DEVICE`, `WAKE_LOCK`, `POST_NOTIFICATIONS` permissions),
  started on a `busy` event, holding a partial wake lock, showing the notification "Working on your car - keep the
  cable connected", stopped on `idle`.
- The event thread and the `Bridge` live in the `Application` object (not the Activity), so they outlive the
  Activity. While busy, a re-opened Activity shows a native "Still working on your car…" cover over the WebView,
  removed on `idle`, and then reloads the page.

- [ ] **Step 1: Device check (owner or builder with the phone, no car needed):** add a debug-only build flag that
  makes `Bridge.call("goDoAction", …)` start a fake 60-second action (Go side: an `android`+`debug` tagged
  `withCar(func(){ time.Sleep(60*time.Second) })`). Start it, press Home, lock the screen 30 s, reopen: the
  notification showed, the cover shows until the minute is up, then the page is back. Without the service (comment
  out the start) note whether Android stopped it; record both in the ledger.
- [ ] **Step 2:** Implement the service and the cover.
- [ ] **Step 3:** Repeat Step 1: expected pass. Remove nothing else; the debug flag is absent from release builds.
- [ ] **Step 4:** Commit: "Android: car actions keep running when the app is left".

### Task 7: Release packaging

**Files:**
- Create: `source/tools/build_android_release.py`
- Modify: `source/tools/build_release.py` (optional `--apk PATH`: copies it as `ID6-App-Installer-Android.apk`
  into the dist folder and adds its sha256 to `SHA256SUMS.json`)
- Modify: `source/docs/CONNECT_AND_INSTALL.md` (new section "Using an Android phone": the adapter, Bavarian's phone
  installer at ssh.bavarian-aa.uk, then our app; Android 10 or later)

- [ ] **Step 1:** `build_android_release.py`: runs `build_android_lib.py`, then `gradlew assembleRelease` with the
  signing values from the four environment variables (Global Constraints); refuses to run if any is missing; prints
  the APK path and sha256; checks the APK's signature with `apksigner verify`.
- [ ] **Step 2:** Test for `build_release.py --apk` in the existing tools test style: a fake APK file ends up in the
  dist folder and in `SHA256SUMS.json` with the right hash. FAIL, implement, PASS.
- [ ] **Step 3:** Owner creates the release key (owner's action, never in git); builder runs the release script
  with the owner present. Expected: signed APK, `apksigner verify` OK.
- [ ] **Step 4:** Commit: "Android: signed release build and install guide".

### Task 8: Full car test (owner)

On the owner's phone and car, with the release APK: Find car, Connect, Check compatibility, install one app
(MBoost), check it under My Vehicle after restarting iDrive, uninstall it, Pull diagnostics and share the zip,
leave the app mid-install once (Task 6). Record results in the spec's Owner decisions and in
`D:\BMW APP DEV\ID6Memory.md` and `PROJECT_STATUS.md`. Nothing is published without the owner's yes.
