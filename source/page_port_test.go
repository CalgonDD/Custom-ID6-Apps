package main

import (
	"testing"
	"time"
)

// Launcher audit 2026-12-22: the page's address changed at every start, so everything the page remembers itself
// (looks, M branding, MStrobe car, MShift rev range) was forgotten. Same address each start; a second copy still opens.
func TestPageAddressIsTheSameEveryStart(t *testing.T) {
	first, err := listenPage()
	if err != nil {
		t.Fatal(err)
	}
	if got := first.Addr().String(); got != pageAddress {
		t.Fatalf("page at %s, want %s", got, pageAddress)
	}
	second, err := listenPage() // the first is still open
	if err != nil {
		t.Fatal("a second installer could not open its page:", err)
	}
	second.Close()
	first.Close()
	again, err := listenPage()
	if err != nil || again.Addr().String() != pageAddress {
		t.Fatal("the next start got another address", err)
	}
	again.Close()
}

// Final review 2026-12-24: the installer an update starts opens while the old one still holds the address.
func TestAnUpdatedInstallerWaitsForTheOldOnesAddress(t *testing.T) {
	old, err := listenPage()
	if err != nil {
		t.Fatal(err)
	}
	t.Setenv(updatedEnv, "1")
	time.AfterFunc(500*time.Millisecond, func() { old.Close() })
	l, err := listenPage()
	if err != nil || l.Addr().String() != pageAddress {
		t.Fatal("the updated installer got another address and forgot what the page remembers", err)
	}
	l.Close()
}
