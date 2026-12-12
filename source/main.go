package main

import (
	"embed"
	"io/fs"
	"net"
	"net/http"
)

//go:embed web
var webAssets embed.FS

// buildLabel marks a special build in the window title (set at link time by
// tools/build_mshift_test_installers.py, e.g. "MShift TEST mode1"); empty for the normal installer.
var buildLabel = ""

// The page is served from a real loopback HTTP server, not SetHtml/a data
// URI: WebView2 treats SetHtml content as the opaque "about:blank" origin,
// which blocks the per-origin storage i18n/theme prefs would otherwise sit
// in, and a data URI has the same problem plus a practical size limit. A
// plain http.Handler over embed.FS needs neither; the listener is loopback
// and closes with the process, so nothing else on the PC can reach it.
func startAssetServer() (string, error) {
	sub, err := fs.Sub(webAssets, "web")
	if err != nil {
		return "", err
	}
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return "", err
	}
	go http.Serve(listener, http.FileServer(http.FS(sub)))
	return "http://" + listener.Addr().String(), nil
}

func windowTitle() string {
	if buildLabel == "" {
		return "ID6 App Installer"
	}
	return "ID6 App Installer - " + buildLabel
}
