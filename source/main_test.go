//go:build windows

package main

import (
	"strings"
	"testing"
)

// With no window there is no page, so the message box must have its texts by itself, in the chosen language.
func TestAWindowThatDoesNotOpenIsExplained(t *testing.T) {
	t.Setenv("AppData", t.TempDir())
	for lang, want := range map[string]string{"en": "The installer couldn't open", "de": "Der Installer konnte nicht geöffnet werden", "zh-Hans": "无法打开安装程序"} {
		if err := savePreferences("dark", lang); err != nil {
			t.Fatal(err)
		}
		for _, key := range []string{"windowFailedWhy", "windowFailedWebView"} {
			title, text := windowProblem(key)
			if title != want || text == "" || strings.Contains(text, "{") {
				t.Fatalf("%s %s: %q %q", lang, key, title, text)
			}
		}
	}
	if err := savePreferences("dark", "xx"); err != nil {
		t.Fatal(err)
	}
	if title, text := windowProblem("windowFailedWhy"); title == "" || text == "" {
		t.Fatal("an unknown language gives no text")
	}
}

// Emulator 2026-12-23: GitHub and Support me opened in a bare installer window. The page now hands its outside links
// to Windows' own browser, and only the sites the page itself links to.
func TestOnlyThePagesOwnLinksGoToTheBrowser(t *testing.T) {
	for _, u := range []string{"https://github.com/CalgonDD/Custom-ID6-Apps", "https://github.com/CalgonDD/Custom-ID6-Apps/blob/main/docs/WINDOWS_GUIDE.md",
		"https://www.instagram.com/gyat_m240", "https://tr.ee/0GkPgJ-oIo", "https://ssh.bavarian-aa.uk/"} {
		if !outsideLink(u) {
			t.Errorf("%s is not opened", u)
		}
	}
	for _, u := range []string{"http://github.com/x", "file:///C:/Windows/System32/calc.exe", "https://github.com.evil.example/x",
		"https://evil.example/github.com", "C:\\Windows\\System32\\calc.exe", "https://user@github.com/x", ""} {
		if outsideLink(u) {
			t.Errorf("%s would be opened", u)
		}
	}
}
