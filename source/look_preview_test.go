package main

import (
	"io"
	"net/http"
	"net/http/httptest"
	"testing"
	"testing/fstest"
)

// Two testers, 24 Dec: the v2.1.0 installer with the v2.1.1 apps showed 24 looks as grey cards, because the look
// list comes from the app files but the pictures were only inside the installer. The app files now carry the
// pictures (payload/look-previews, tools/packkey), and the page gets from there what the installer does not have.
func TestALookPictureTheInstallerLacksComesFromTheAppFiles(t *testing.T) {
	old := bundled
	t.Cleanup(func() { bundled = old })
	bundled = fstest.MapFS{
		"payload/look-previews/MBoost-Newer.jpg":   {Data: []byte("from the apps")},
		"payload/look-previews/MBoost-Current.jpg": {Data: []byte("from the apps")},
		"payload/MBoost/MBoost.xml":                {Data: []byte("not a picture")},
	}
	page := fstest.MapFS{"looks/MBoost-Current.jpg": {Data: []byte("built in")}, "index.html": {Data: []byte("page")}}
	srv := httptest.NewServer(pageHandler(page))
	defer srv.Close()
	for path, want := range map[string]string{
		"/looks/MBoost-Newer.jpg": "from the apps", "/looks/MBoost-Current.jpg": "built in", "/index.html": "page",
		"/looks/MBoost-None.jpg": "", "/looks/../MBoost/MBoost.xml": "", "/looks/%2e%2e/MBoost/MBoost.xml": "",
		"/MBoost-Newer.jpg": "",
	} {
		resp, err := http.Get(srv.URL + path)
		if err != nil {
			t.Fatal(err)
		}
		body, _ := io.ReadAll(resp.Body)
		resp.Body.Close()
		if want == "" && resp.StatusCode == http.StatusOK {
			t.Errorf("%s was served: %q", path, body)
		}
		if want != "" && (resp.StatusCode != http.StatusOK || string(body) != want) {
			t.Errorf("%s = %d %q, want %q", path, resp.StatusCode, body, want)
		}
	}
}
