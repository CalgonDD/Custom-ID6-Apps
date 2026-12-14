package main

import (
	"testing"
	"time"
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
