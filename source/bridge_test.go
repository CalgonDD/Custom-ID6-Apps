package main

import (
	"bytes"
	"encoding/base64"
	"encoding/json"
	"errors"
	"net"
	"net/netip"
	"os"
	"regexp"
	"sort"
	"strings"
	"testing"
	"time"
)

func decodeCall(t *testing.T, out string) map[string]json.RawMessage {
	t.Helper()
	var m map[string]json.RawMessage
	if err := json.Unmarshal([]byte(out), &m); err != nil {
		t.Fatalf("not a JSON object: %q (%v)", out, err)
	}
	return m
}

func TestCallBindingPassesArgumentsAndResult(t *testing.T) {
	m := map[string]interface{}{"goAdd": func(a, b int) (int, error) { return a + b, nil }}
	if got := callBinding(m, "goAdd", "[2,3]"); got != `{"result":5}` {
		t.Fatalf("got %s", got)
	}
}

func TestCallBindingReportsAnError(t *testing.T) {
	m := map[string]interface{}{"goNo": func() (bool, error) { return false, errors.New("no") }}
	if got := callBinding(m, "goNo", "[]"); got != `{"error":"no"}` {
		t.Fatalf("got %s", got)
	}
}

func TestCallBindingRefusesBadCalls(t *testing.T) {
	m := map[string]interface{}{"goAdd": func(a, b int) (int, error) { return a + b, nil }}
	for _, c := range [][2]string{{"goMissing", "[]"}, {"goAdd", "[1]"}, {"goAdd", "not json"}, {"goAdd", `["x",2]`}} {
		if _, ok := decodeCall(t, callBinding(m, c[0], c[1]))["error"]; !ok {
			t.Fatalf("%s(%s) gave no error", c[0], c[1])
		}
	}
}

// The page's window.goX functions, the bindings, and the Android shim's list are the same names.
func TestBindingsMatchThePageFunctions(t *testing.T) {
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	want := map[string]bool{}
	for _, name := range regexp.MustCompile(`window\.(go[A-Za-z]+)`).FindAllStringSubmatch(string(page), -1) {
		want[name[1]] = true
	}
	var w, got []string
	for k := range want {
		w = append(w, k)
	}
	for k := range bindings(&app{w: newQueueHost()}) {
		got = append(got, k)
	}
	sort.Strings(w)
	sort.Strings(got)
	if len(w) < 12 || strings.Join(w, ",") != strings.Join(got, ",") {
		t.Fatalf("page uses %v, bindings have %v", w, got)
	}
	shim, err := os.ReadFile("../android/app/src/main/assets/shim.js")
	if err != nil {
		t.Fatal(err)
	}
	var s []string
	for _, name := range regexp.MustCompile(`"(go[A-Za-z]+)"`).FindAllStringSubmatch(string(shim), -1) {
		s = append(s, name[1])
	}
	sort.Strings(s)
	if strings.Join(s, ",") != strings.Join(w, ",") {
		t.Fatalf("Android shim has %v, page uses %v", s, w)
	}
}

func TestDiscoverUsesLocalAddrs(t *testing.T) {
	old := localAddrs
	defer func() { localAddrs = old }()
	localAddrs = func() ([]net.Addr, error) {
		_, n, _ := net.ParseCIDR("192.168.1.5/24")
		n.IP = net.ParseIP("192.168.1.5")
		return []net.Addr{n}, nil
	}
	if _, err := discover(); err == nil || err.Error() != "no 169.254.x.x network adapter found, and no car answered on this device's other networks; check the ENET cable or join the Wi-Fi ENET adapter's network" {
		t.Fatalf("got %v", err)
	}
}

func TestSealWithKeyRoundTripsAndRejectsAWrongKey(t *testing.T) {
	key, other := bytes.Repeat([]byte{7}, 32), bytes.Repeat([]byte{8}, 32)
	a, err := sealWithKey(key, []byte("hunter2-secret"))
	if err != nil {
		t.Fatal(err)
	}
	b, _ := sealWithKey(key, []byte("hunter2-secret"))
	if bytes.Equal(a, b) {
		t.Fatal("same text sealed twice gave the same bytes")
	}
	if plain, err := openWithKey(key, a); err != nil || string(plain) != "hunter2-secret" {
		t.Fatalf("open = %q, %v", plain, err)
	}
	if _, err := openWithKey(other, a); err == nil {
		t.Fatal("a wrong key opened it")
	}
}

func TestASCIIJSONEscapesEverythingOutsideASCII(t *testing.T) {
	in := `{"Text":"café 🚗"}`
	out := asciiJSON(in)
	for _, r := range out {
		if r > 0x7f {
			t.Fatalf("non-ASCII left in %q", out)
		}
	}
	var a, b map[string]string
	if json.Unmarshal([]byte(in), &a) != nil || json.Unmarshal([]byte(out), &b) != nil || a["Text"] != b["Text"] {
		t.Fatalf("%q decodes differently from %q", out, in)
	}
}

func TestCarSocketsGoThroughSocketControl(t *testing.T) {
	old := socketControl
	defer func() { socketControl = old }()
	calls := 0
	socketControl = func(uintptr) error { calls++; return errors.New("stop here") }
	if _, err := enetDial("", "169.254.1.1", "22", time.Second); err == nil || !strings.Contains(err.Error(), "stop here") {
		t.Fatalf("enetDial: %v", err)
	}
	if gateways, heads := broadcast(enetLink{netip.MustParseAddr("169.254.1.2"), linkLocalNet}); len(gateways)+len(heads) != 0 {
		t.Fatal("broadcast went ahead")
	}
	if calls != 2 {
		t.Fatalf("socketControl ran %d times, want 2 (dial and broadcast)", calls)
	}
}

// The Android app saves the password sealed with its Keystore-held key: never readable from the file without it.
func TestSavedPasswordIsNotStoredInPlainText(t *testing.T) {
	dir := t.TempDir()
	t.Setenv("XDG_CONFIG_HOME", dir)
	t.Setenv("HOME", dir)
	t.Setenv("APPDATA", dir)
	oldP, oldU := protectPassword, unprotectPassword
	defer func() { protectPassword, unprotectPassword = oldP, oldU }()
	useKey := func(k byte) {
		key := bytes.Repeat([]byte{k}, 32)
		protectPassword = func(p []byte) ([]byte, error) { return sealWithKey(key, p) }
		unprotectPassword = func(p []byte) ([]byte, error) { return openWithKey(key, p) }
	}
	useKey(1)
	if err := saveConnection(savedConnection{}, "hunter2-secret"); err != nil {
		t.Fatal(err)
	}
	path, _ := settingsPath()
	data, _ := os.ReadFile(path)
	encoded := base64.StdEncoding.EncodeToString([]byte("hunter2-secret")) // the file stores the sealed bytes as base64
	if bytes.Contains(data, []byte("hunter2-secret")) || bytes.Contains(data, []byte(encoded)) {
		t.Fatal("password is readable in the settings file")
	}
	saved, _ := loadSavedConnection()
	if got := decryptSavedPassword(saved); got != "hunter2-secret" {
		t.Fatalf("got %q back", got)
	}
	useKey(2)
	if got := decryptSavedPassword(saved); got != "" {
		t.Fatalf("a different key gave %q", got)
	}
}
