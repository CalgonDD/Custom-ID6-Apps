package main

import (
	"errors"
	"strings"
	"testing"
)

type restartCar struct {
	reply string
	err   error
	cmds  []string
}

func (c *restartCar) run(cmd string, _ []byte, _ int) ([]byte, error) {
	c.cmds = append(c.cmds, cmd)
	return []byte(c.reply), c.err
}

// The restart refuses while an install/uninstall holds its lock and while MTools writes the car picture, and
// only then runs the stock command, with the library path MTools' tested start uses.
func TestRestartIDriveScriptChecksBeforeRestarting(t *testing.T) {
	s := restartIDriveScript()
	lock := strings.Index(s, "test -e "+installLock)
	picture := strings.Index(s, "grep -qE 'mtools-picture-qnx")
	command := strings.Index(s, restartIDriveCommand+" appreset")
	if lock < 0 || picture < 0 || command < 0 || !(lock < picture && picture < command) {
		t.Fatalf("checks must come before the restart command: %q", s)
	}
	if !strings.Contains(s, "LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib") {
		t.Fatalf("the restart command must get MTools' library path: %q", s)
	}
}

func TestRestartIDriveReportsEachOutcome(t *testing.T) {
	for _, c := range []struct {
		reply string
		err   error
		want  string
	}{
		{"LOCKED\n", nil, "an install or uninstall is running"},
		{"PICTURE\n", nil, "MTools is writing the car picture"},
		{"MISSING\n", nil, "is not on this head unit"},
		{"EXIT=0\n", nil, "Restart requested"},
		{"EXIT=3\n", nil, "not accepted (code 3)"},
		{"", errors.New("connection lost"), "connection closed straight after"},
	} {
		car := &restartCar{reply: c.reply, err: c.err}
		got := restartIDrive(car).Result
		if !strings.Contains(got, c.want) {
			t.Fatalf("reply %q: got %q, want %q", c.reply, got, c.want)
		}
		if len(car.cmds) != 1 {
			t.Fatalf("one command expected, ran %q", car.cmds)
		}
	}
}

// The restart action never asks for a "restart now" offer itself (only install / uninstall do).
func TestRestartIDriveDoesNotOfferAnotherRestart(t *testing.T) {
	if restartIDrive(&restartCar{reply: "EXIT=0"}).OfferRestart {
		t.Fatal("the restart result must not offer another restart")
	}
}

// Upstream iDriveDeck's installer holds its own lock (GaugeDeck-install-lock) while it installs; a restart then
// could leave its plugins half-written, so the restart refuses on that lock too (2026-12-09).
func TestRestartIDriveWaitsForUpstreamInstall(t *testing.T) {
	s := restartIDriveScript()
	other := strings.Index(s, "test -e "+upstreamInstallLock)
	command := strings.Index(s, restartIDriveCommand+" appreset")
	if other < 0 || other > command {
		t.Fatalf("the upstream lock must be checked before the restart: %q", s)
	}
	car := &restartCar{reply: "OTHER\n"}
	if got := restartIDrive(car).Result; !strings.Contains(got, "another installer") {
		t.Fatalf("got %q", got)
	}
}

// Any of MTools' file-writing tools holds the restart back, not only the car picture's.
func TestRestartWaitsForEveryMToolsTool(t *testing.T) {
	for _, tool := range []string{"mtools-picture-qnx", "mtools-accent-qnx", "mtools-theme-qnx", "mtools-look-qnx"} {
		if !strings.Contains(restartIDriveScript(), tool) {
			t.Fatalf("a restart does not wait for %s", tool)
		}
	}
}
