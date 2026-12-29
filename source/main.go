//go:build windows

package main

import (
	"embed"
	"encoding/json"
	"fmt"
	"io/fs"
	"net"
	"net/http"
	neturl "net/url"
	"os"
	"os/exec"
	"strings"
	"syscall"
	"time"

	webview2 "github.com/jchv/go-webview2"
	"golang.org/x/sys/windows"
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
// pageAddress is the same at every start: what the page remembers itself (looks, M branding, MStrobe car, MShift
// rev range) is kept per address. Taken already (a second installer open): any free port, which remembers nothing.
const pageAddress = "127.0.0.1:47126"

func listenPage() (net.Listener, error) {
	until := time.Now()
	if os.Getenv(updatedEnv) != "" { // the old installer closes 3 s after it started this one (selfupdate.go)
		until = until.Add(10 * time.Second)
	}
	for {
		l, err := net.Listen("tcp", pageAddress)
		if err == nil {
			return l, nil
		}
		if !time.Now().Before(until) {
			break
		}
		time.Sleep(100 * time.Millisecond)
	}
	return net.Listen("tcp", "127.0.0.1:0")
}

// pageHandler serves the page. A look picture the installer does not have comes from the app files in use
// (payload/look-previews, put there by tools/packkey): newer apps bring looks an older installer has no picture of.
func pageHandler(page fs.FS) http.Handler {
	files := http.FileServer(http.FS(page))
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if name, ok := strings.CutPrefix(r.URL.Path, "/looks/"); ok && !strings.Contains(name, "/") {
			if _, err := fs.Stat(page, "looks/"+name); err != nil {
				if data, err := fs.ReadFile(bundled, "payload/look-previews/"+name); err == nil {
					w.Header().Set("Content-Type", "image/jpeg")
					w.Write(data)
					return
				}
			}
		}
		files.ServeHTTP(w, r)
	})
}

func startAssetServer() (string, error) {
	sub, err := fs.Sub(webAssets, "web")
	if err != nil {
		return "", err
	}
	listener, err := listenPage()
	if err != nil {
		return "", err
	}
	go http.Serve(listener, pageHandler(sub))
	return "http://" + listener.Addr().String(), nil
}

func windowTitle() string {
	if buildLabel == "" {
		return "ID6 App Installer - by CalgonDD / gyat_m240"
	}
	return "ID6 App Installer - by CalgonDD / gyat_m240 - " + buildLabel
}

// openWindow returns the text key of what went wrong, or "". The library gives nil without WebView2, and crashes when
// WebView2 refuses the window (a leftover WebView2 process of an installer that was force-closed).
func openWindow() (w webview2.WebView, problem string) {
	defer func() {
		if r := recover(); r != nil {
			fmt.Fprintln(os.Stderr, "could not open the window:", r)
			w, problem = nil, "windowFailedWhy"
		}
	}()
	w = webview2.NewWithOptions(webview2.WebViewOptions{
		AutoFocus: true,
		WindowOptions: webview2.WindowOptions{
			Title:  windowTitle(),
			Width:  1360,
			Height: 860,
			Center: true,
		},
	})
	if w == nil {
		return nil, "windowFailedWebView"
	}
	return w, ""
}

// windowProblem gives the title and text for a message box, in the installer's language (else Windows', else
// English): there is no page to show it on.
func windowProblem(key string) (title, text string) {
	saved, _ := loadSavedConnection()
	langs := []string{saved.Language}
	system, _ := windows.GetUserPreferredUILanguages(windows.MUI_LANGUAGE_NAME)
	for _, l := range system {
		short, _, _ := strings.Cut(l, "-")
		langs = append(langs, short, short+"-Hans") // zh-CN: zh-Hans
		if short == "nb" || short == "nn" {
			langs = append(langs, "no") // Windows names the two kinds of Norwegian
		}
	}
	var texts map[string]string
	for _, l := range append(langs, "en") {
		if data, err := webAssets.ReadFile("web/i18n/" + l + ".json"); err == nil {
			json.Unmarshal(data, &texts)
			break
		}
	}
	return texts["windowFailed"], strings.ReplaceAll(texts[key], "{link}", "https://go.microsoft.com/fwlink/p/?LinkId=2124703")
}

func main() {
	url, err := startAssetServer()
	if err != nil {
		fmt.Fprintln(os.Stderr, "could not start the UI asset server:", err)
		os.Exit(1)
	}

	w, problem := openWindow()
	if problem != "" {
		title, text := windowProblem(problem)
		t, _ := windows.UTF16PtrFromString(text)
		c, _ := windows.UTF16PtrFromString(title)
		windows.MessageBox(0, t, c, windows.MB_ICONERROR|windows.MB_SETFOREGROUND)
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
	selfUpdates, quitLauncher = true, w.Terminate
	if exe, err := launcherExe(); err == nil {
		go cleanLauncherLeftovers(exe)
	}
	home := desktopDir
	desktopDir = func() (string, error) {
		if dir, err := windows.KnownFolderPath(windows.FOLDERID_Desktop, 0); err == nil {
			return dir, nil
		}
		return home()
	}
	for name, f := range bindings(a) {
		if err := w.Bind(name, f); err != nil {
			fmt.Fprintln(os.Stderr, "bind", name, err)
		}
	}

	if err := w.Bind("openLink", openOutside); err != nil {
		fmt.Fprintln(os.Stderr, "bind openLink", err)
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

func (webviewHost) carState(bool) {}

// showFile opens the folder with the file selected. Explorer wants its own quoting, so the command line is set whole.
func (webviewHost) showFile(path string) {
	c := exec.Command("explorer.exe")
	c.SysProcAttr = &syscall.SysProcAttr{CmdLine: `explorer.exe /select,"` + path + `"`}
	_ = c.Start()
}

// outsideLink: one of the page's own links to the outside (the repo and its guides, Instagram, Support me, the SSH
// unlock site). Nothing else is handed to Windows to open.
func outsideLink(link string) bool {
	u, err := neturl.Parse(link)
	if err != nil || u.Scheme != "https" || u.User != nil {
		return false
	}
	switch u.Host {
	case "github.com", "www.instagram.com", "tr.ee", "ssh.bavarian-aa.uk":
		return true
	}
	return false
}

// openOutside opens such a link in the PC's own browser: the window has no handler for new windows, so a link with
// target="_blank" opened a bare second installer window (emulator 2026-12-23).
func openOutside(link string) {
	if outsideLink(link) {
		_ = exec.Command("rundll32.exe", "url.dll,FileProtocolHandler", link).Start()
	}
}
