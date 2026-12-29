//go:build darwin

package main

import (
	"crypto/rand"
	"crypto/subtle"
	"embed"
	"encoding/json"
	"fmt"
	"io/fs"
	"net"
	"net/http"
	"os"
	"os/exec"
	"strings"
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
	apiKeyBytes := make([]byte, 32)
	if _, err := rand.Read(apiKeyBytes); err != nil {
		fmt.Fprintln(os.Stderr, "could not create installer API key:", err)
		os.Exit(1)
	}
	apiKey := fmt.Sprintf("%x", apiKeyBytes)

	mux := http.NewServeMux()
	fileServer := http.FileServer(http.FS(sub))
	mux.Handle("/", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/" && r.URL.Path != "/index.html" {
			fileServer.ServeHTTP(w, r)
			return
		}
		index, err := fs.ReadFile(sub, "index.html")
		if err != nil {
			http.Error(w, "missing installer page", http.StatusInternalServerError)
			return
	}
		page := strings.ReplaceAll(string(index), "__ID6_API_KEY__", apiKey)
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		w.Header().Set("Cache-Control", "no-store")
		_, _ = w.Write([]byte(page))
	}))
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
		value, err := a.doAction("connect", input)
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
	origin := "http://" + listener.Addr().String()
	authorized := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Host != listener.Addr().String() {
			http.Error(w, "invalid installer host", http.StatusForbidden)
			return
		}
		if originHeader := r.Header.Get("Origin"); originHeader != "" && originHeader != origin {
			http.Error(w, "invalid installer origin", http.StatusForbidden)
			return
		}
		if strings.HasPrefix(r.URL.Path, "/api/") {
			if fetchSite := r.Header.Get("Sec-Fetch-Site"); fetchSite != "" && fetchSite != "same-origin" {
				http.Error(w, "invalid installer site", http.StatusForbidden)
				return
			}
			got := r.Header.Get("X-ID6-Key")
			if len(got) != len(apiKey) ||
				subtle.ConstantTimeCompare([]byte(got), []byte(apiKey)) != 1 {
				http.Error(w, "invalid installer API key", http.StatusForbidden)
				return
			}
		}
		mux.ServeHTTP(w, r)
	})
	_ = exec.Command("open", finalURL).Start()
	fmt.Println("ID6 App Installer is running at", finalURL)
	_ = http.Serve(listener, authorized)
}

func errString(err error) string {
	if err == nil {
		return ""
	}
	return err.Error()
}
