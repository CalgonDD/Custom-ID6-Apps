//go:build windows

package main

import (
	"embed"
	"encoding/json"
	"fmt"
	"io/fs"
	"net"
	"net/http"
	"os"

	webview2 "github.com/jchv/go-webview2"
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

func main() {
	url, err := startAssetServer()
	if err != nil {
		fmt.Fprintln(os.Stderr, "could not start the UI asset server:", err)
		os.Exit(1)
	}

	w := webview2.NewWithOptions(webview2.WebViewOptions{
		AutoFocus: true,
		WindowOptions: webview2.WindowOptions{
			Title:  windowTitle(),
			Width:  1360,
			Height: 860,
			Center: true,
		},
	})
	if w == nil {
		fmt.Fprintln(os.Stderr, "could not create the application window - is the WebView2 runtime installed?")
		os.Exit(1)
	}
	defer w.Destroy()
	// A *minimum* size, not the fixed size above: shrinking the window below
	// this is still possible and falls back to the page's own responsive
	// layout (single column, internal scrolling) rather than being blocked
	// outright.
	w.SetSize(480, 600, webview2.HintMin)

	a := &app{w: webviewHost{w}}
	a.useStartupApps()
	for name, f := range bindings(a) {
		if err := w.Bind(name, f); err != nil {
			fmt.Fprintln(os.Stderr, "bind", name, err)
		}
	}

	w.Navigate(url + "/index.html")
	w.Run()
}

// webviewHost shows page events in the WebView2 window.
type webviewHost struct{ w webview2.WebView }

func (h webviewHost) send(kind string, payloadJSON []byte) {
	kindJSON, _ := json.Marshal(kind)
	h.w.Dispatch(func() {
		h.w.Eval(fmt.Sprintf("window.__ipcEvent(%s, %s)", string(kindJSON), string(payloadJSON)))
	})
}

// Dispatch: Terminate stops Run()'s loop, but doing it from inside the same synchronous bound call would tear
// down the window before the call's own JSON response could be delivered back to the page.
func (h webviewHost) quit()       { h.w.Dispatch(func() { h.w.Terminate() }) }
func (webviewHost) carState(bool) {}
