package main

import (
	"net/http"
	"net/http/httptest"
	"testing"
)

// The "What's new" box (owner 2026-12-25): the text of this installer's own release on GitHub, nothing else.
func TestReleaseNotesAreThisVersionsPublishedText(t *testing.T) {
	list := `[{"tag_name":"v2.1.3","draft":true,"body":"not out yet"},
	          {"tag_name":"v2.1.2","body":"**New app**\n\n- Tyres"},
	          {"tag_name":"v2.1.1","body":"older"}]`
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.Write([]byte(list)) }))
	defer srv.Close()
	for tag, want := range map[string]string{"v2.1.2": "**New app**\n\n- Tyres", "v2.1.3": "", "v9.9.9": "", "": ""} {
		if got := releaseNotes(srv.Client(), srv.URL, tag); got != want {
			t.Errorf("%q: got %q, want %q", tag, got, want)
		}
	}
	srv.Close() // no internet: no box, no error
	if got := releaseNotes(&http.Client{}, srv.URL, "v2.1.2"); got != "" {
		t.Errorf("offline: got %q", got)
	}
}
