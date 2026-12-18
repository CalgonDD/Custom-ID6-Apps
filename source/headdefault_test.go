package main

import "testing"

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
}
