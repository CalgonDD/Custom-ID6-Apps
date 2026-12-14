package main

import (
	"errors"
	"strings"
	"testing"
)

// Issue 15: nothing answered on port 22 (wrong head-unit IP) was reported as "accepted the connection but answered too slowly".
func TestSSHRetryHintDialTimeoutPointsAtTheAddress(t *testing.T) {
	err := errors.New("could not reach head unit SSH: dial tcp4 169.254.144.200:0->169.254.199.199:22: i/o timeout")
	hint := sshRetryHint(err, "169.254.199.199")
	if strings.Contains(hint, "accepted the connection") || !strings.Contains(hint, "169.254.199.119") ||
		!strings.Contains(hint, "169.254.199.199") {
		t.Fatalf("dial timeout hint: %q", hint)
	}
}

func TestSSHRetryHintHandshakeTimeoutKeepsTheSlowAdvice(t *testing.T) {
	hint := sshRetryHint(errors.New("ssh: handshake failed: read tcp 1.2.3.4:5->6.7.8.9:22: i/o timeout"), "169.254.199.119")
	if !strings.Contains(hint, "answered too slowly") {
		t.Fatalf("handshake hint: %q", hint)
	}
}
