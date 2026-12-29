package main

import (
	"testing"
	"time"

	"golang.org/x/crypto/ssh"
)

// A 10 MB screen pack (MTools) cut off at the flat 8 s budget on a slower link (report 2026-12-11, NBTevo_N180321):
// big uploads and read-backs get time in proportion to their size.
func TestCommandTimeoutGrowsWithData(t *testing.T) {
	if got := commandTimeout(0, 512); got != 8*time.Second {
		t.Fatalf("short command: %v, want 8s", got)
	}
	tenMB := 10 * 1024 * 1024
	for _, c := range []struct{ input, limit int }{{tenMB, 512}, {0, tenMB + 1}} {
		if got := commandTimeout(c.input, c.limit); got < 80*time.Second {
			t.Fatalf("10 MB (input %d, limit %d): %v, want at least 80s", c.input, c.limit, got)
		}
	}
}

// A phone's link at about 60 KB/s ran out of the 15 s allowed for reading a 1 MB screen pack back, twice, and the
// install stopped as "lost" although the link was up (diagnostics 2026-12-25, Android, NBTevo_Y22292I: 851968 and
// 950272 of 1035768 bytes read). A link half as fast as that one must still fit.
func TestCommandTimeoutFitsASlowPhoneLink(t *testing.T) {
	const pack, bytesPerSecond = 1035768, 30000
	need := time.Duration(pack/bytesPerSecond+1) * time.Second
	if got := commandTimeout(0, pack); got < need {
		t.Fatalf("1 MB read-back: %v, want at least %v (30 KB/s)", got, need)
	}
}

// The same report: the car was still sending when the time ran out, and the page said the cable came loose. A time
// limit reached while data was arriving is a slow link; one with no answer at all stays what it was.
func TestTimeLimitWithDataArrivingIsASlowLinkNotALostCar(t *testing.T) {
	gone := &ssh.ExitMissingError{}
	if code, _ := problemOf(because("", timeLimitError(gone, true, 851968), "app", "MCodes")); code != "slowlink" {
		t.Fatalf("time limit with 851968 bytes read: %q, want slowlink", code)
	}
	if code, _ := problemOf(because("", timeLimitError(gone, true, 0), "app", "MCodes")); code != "lost" {
		t.Fatalf("time limit with nothing read: %q, want lost", code)
	}
	if code, _ := problemOf(timeLimitError(gone, false, 851968)); code != "dropped" {
		t.Fatalf("no time limit: %q, want dropped", code)
	}
	if !connectionLost(timeLimitError(gone, true, 851968)) {
		t.Fatal("a slow link still counts as a broken step for recovery")
	}
}
