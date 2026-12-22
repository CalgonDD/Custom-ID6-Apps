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
