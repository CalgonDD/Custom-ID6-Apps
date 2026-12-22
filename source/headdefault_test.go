package main

import (
	"strings"
	"testing"
)

// #50: with nothing remembered, the head-unit box starts with the main processor's address.
func TestHeadUnitAddressStartsFilledIn(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	t.Setenv("HOME", t.TempDir())
	data, err := (&app{}).bootstrap()
	if err != nil {
		t.Fatal(err)
	}
	if data.Head != "169.254.199.119" {
		t.Fatalf("Head = %q, want 169.254.199.119", data.Head)
	}
	// Owner 2026-12-20: the Bavarian app's temporary root password works for most people, so it starts filled in.
	if data.Password != "ts&SK412" {
		t.Fatalf("Password = %q, want the Bavarian default", data.Password)
	}
}

// Each app says which looks it has; the page shows a look picker for apps with two or more (owner 2026-12-20).
func TestAppsCarryTheirLooks(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	t.Setenv("HOME", t.TempDir())
	data, err := (&app{}).bootstrap()
	if err != nil {
		t.Fatal(err)
	}
	for _, info := range data.Apps {
		if info.Name == "MHDLive" && strings.Join(info.Looks, " ") != "Classic V2" {
			t.Fatalf("MHDLive looks = %v", info.Looks)
		}
		if info.Name == "MCodes" && len(info.Looks) != 0 {
			t.Fatalf("MCodes has no looks yet: %v", info.Looks)
		}
	}
}

