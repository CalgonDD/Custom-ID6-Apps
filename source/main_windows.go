//go:build windows

package main

import (
	"fmt"
	"os"

	webview2 "github.com/jchv/go-webview2"
)

func main() {
	url, err := startAssetServer()
	if err != nil {
		fmt.Fprintln(os.Stderr, "could not start the UI asset server:", err)
		os.Exit(1)
	}

	w := webview2.NewWithOptions(webview2.WebViewOptions{
		AutoFocus: true,
		WindowOptions: webview2.WindowOptions{
			Title: windowTitle(), Width: 1360, Height: 860, Center: true,
		},
	})
	if w == nil {
		fmt.Fprintln(os.Stderr, "could not create the application window - is the WebView2 runtime installed?")
		os.Exit(1)
	}
	defer w.Destroy()
	w.SetSize(480, 600, webview2.HintMin)

	a := &app{w: w}
	bind := func(name string, f interface{}) {
		if err := w.Bind(name, f); err != nil {
			fmt.Fprintln(os.Stderr, "bind", name, err)
		}
	}
	bind("goBootstrap", a.bootstrap)
	bind("goSetTheme", a.setTheme)
	bind("goSetLanguage", a.setLanguage)
	bind("goClearRemembered", a.clearRemembered)
	bind("goFindCar", a.findCar)
	bind("goConnect", a.connect)
	bind("goDoAction", a.doAction)
	bind("goPullDiagnostics", a.pullDiagnostics)
	bind("goQuit", a.quit)

	w.Navigate(url + "/index.html")
	w.Run()
}
