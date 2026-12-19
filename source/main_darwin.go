//go:build darwin

package main

import (
	"embed"
	"encoding/json"
	"fmt"
	"io/fs"
	"net"
	"net/http"
	"os"
	"os/exec"
)

//go:embed web
var webAssets embed.FS

func writeJSON(w http.ResponseWriter, value interface{}) {
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(value)
}

func readJSON(r *http.Request, dst interface{}) error {
	return json.NewDecoder(r.Body).Decode(dst)
}

func main() {
	q := newQueueHost()
	a := &app{w: q}

	sub, err := fs.Sub(webAssets, "web")
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	mux := http.NewServeMux()
	mux.Handle("/", http.FileServer(http.FS(sub)))
	mux.HandleFunc("/api/bootstrap", func(w http.ResponseWriter, r *http.Request) {
		value, err := a.bootstrap()
		if err != nil {
			writeJSON(w, map[string]interface{}{"error": err.Error()})
			return
		}
		writeJSON(w, value)
	})
	mux.HandleFunc("/api/set-theme", func(w http.ResponseWriter, r *http.Request) {
		var input struct {
			Theme string `json:"theme"`
		}
		if readJSON(r, &input) != nil {
			writeJSON(w, false)
			return
		}
		value, err := a.setTheme(input.Theme)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/set-language", func(w http.ResponseWriter, r *http.Request) {
		var input struct {
			Language string `json:"language"`
		}
		if readJSON(r, &input) != nil {
			writeJSON(w, false)
			return
		}
		value, err := a.setLanguage(input.Language)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/clear-remembered", func(w http.ResponseWriter, r *http.Request) {
		value, err := a.clearRemembered()
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/find-car", func(w http.ResponseWriter, r *http.Request) {
		_, err := a.findCar()
		writeJSON(w, map[string]interface{}{"started": err == nil})
	})
	mux.HandleFunc("/api/connect", func(w http.ResponseWriter, r *http.Request) {
		var input actionInput
		if readJSON(r, &input) != nil {
			writeJSON(w, "")
			return
		}
		value, err := a.connect(input)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/action", func(w http.ResponseWriter, r *http.Request) {
		var input struct {
			Action string      `json:"action"`
			Input  actionInput `json:"input"`
		}
		if readJSON(r, &input) != nil {
			writeJSON(w, "")
			return
		}
		value, err := a.doAction(input.Action, input.Input)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/pull-diagnostics", func(w http.ResponseWriter, r *http.Request) {
		var input struct {
			Input     actionInput     `json:"input"`
			Sections  map[string]bool `json:"sections"`
			CrashDump bool            `json:"crashDump"`
			Libraries bool            `json:"libraries"`
		}
		if readJSON(r, &input) != nil {
			writeJSON(w, "")
			return
		}
		value, err := a.pullDiagnostics(input.Input, input.Sections, input.CrashDump, input.Libraries)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/check-apps", func(w http.ResponseWriter, r *http.Request) {
		var input struct {
			Manual bool `json:"manual"`
		}
		if readJSON(r, &input) != nil {
			writeJSON(w, "")
			return
		}
		value, err := a.checkApps(input.Manual)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/app-versions", func(w http.ResponseWriter, r *http.Request) {
		value, err := a.appVersions()
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/use-app-version", func(w http.ResponseWriter, r *http.Request) {
		var input struct {
			Version string `json:"version"`
		}
		if readJSON(r, &input) != nil {
			writeJSON(w, "")
			return
		}
		value, err := a.useAppVersion(input.Version)
		writeJSON(w, map[string]interface{}{"value": value, "error": errString(err)})
	})
	mux.HandleFunc("/api/events", func(w http.ResponseWriter, r *http.Request) {
		events := []hostEvent{}
		for {
			select {
			case event := <-q.events:
				events = append(events, event)
			default:
				writeJSON(w, events)
				return
			}
		}
	})
	mux.HandleFunc("/api/quit", func(w http.ResponseWriter, r *http.Request) {
		writeJSON(w, true)
		go func() { os.Exit(0) }()
	})

	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		fmt.Fprintln(os.Stderr, "could not start the macOS installer:", err)
		os.Exit(1)
	}
	finalURL := "http://" + listener.Addr().String() + "/index.html"
	_ = exec.Command("open", finalURL).Start()
	fmt.Println("ID6 App Installer is running at", finalURL)
	_ = http.Serve(listener, mux)
}

func errString(err error) string {
	if err == nil {
		return ""
	}
	return err.Error()
}
