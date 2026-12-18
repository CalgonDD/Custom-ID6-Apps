// The Windows installer gives the page its window.goX functions (WebView2 Bind). This recreates them on Android:
// each call goes to the Go installer through the ID6Native object and comes back as a Promise.
(function () {
  ["goBootstrap", "goSetTheme", "goSetLanguage", "goClearRemembered", "goFindCar",
   "goConnect", "goDoAction", "goPullDiagnostics", "goQuit",
   "goCheckApps", "goAppVersions", "goUseAppVersion"].forEach(function (name) {
    window[name] = function () {
      var args = Array.prototype.slice.call(arguments);
      return new Promise(function (resolve, reject) {
        // Plain ASCII only: the JNI side reads Java's modified UTF-8, which would garble é or emoji in a password.
        var json = JSON.stringify(args).replace(/[\u0080-\uffff]/g, function (c) {
          return "\\u" + ("000" + c.charCodeAt(0).toString(16)).slice(-4);
        });
        var answer = JSON.parse(ID6Native.call(name, json));
        if ("error" in answer) reject(answer.error); else resolve(answer.result);
      });
    };
  });
})();
