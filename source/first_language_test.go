package main

import (
	"os"
	"os/exec"
	"strings"
	"testing"
)

// First start: the page opens in the computer's or phone's own language ("cs-CZ" is Czech), English when it has none.
func TestTheFirstStartUsesTheSystemLanguage(t *testing.T) {
	node, err := exec.LookPath("node")
	if err != nil {
		t.Skip("node is not installed")
	}
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	text := strings.ReplaceAll(string(page), "\r\n", "\n")
	list, listEnd := strings.Index(text, "const LANGUAGES ="), strings.Index(text, "// Error/result codes the Go side")
	from, to := strings.Index(text, "function systemLanguage("), strings.Index(text, "async function applyLanguage(")
	if list < 0 || listEnd < list || from < 0 || to < from {
		t.Fatal("the language list or systemLanguage is not where it was in web/app.js")
	}
	script := text[list:listEnd] + text[from:to] + `
for (const [system, want] of Object.entries({
  "cs-CZ": "cs", "de-AT": "de", "de": "de", "en-GB": "en", "pt-BR": "pt", "sr-Latn-RS": "sr", "nb-NO": "no", "nn-NO": "no", "no": "no",
  "zh-CN": "zh-Hans", "zh-Hans-CN": "zh-Hans", "zh-SG": "zh-Hans", "zh": "zh-Hans", "zh-TW": "en", "zh-Hant-HK": "en",
  "is-IS": "en", "fil-PH": "en", "": "en" }))
  if (systemLanguage(system) !== want) console.log("FAIL " + system + " gives " + systemLanguage(system) + ", not " + want);
if (systemLanguage(undefined) !== "en") console.log("FAIL no system language");
`
	out, err := exec.Command(node, "-e", script).CombinedOutput()
	if err != nil || strings.Contains(string(out), "FAIL") {
		t.Fatalf("%v\n%s", err, out)
	}
}
