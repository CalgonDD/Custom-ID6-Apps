package main

import "testing"

// Launcher audit 2026-12-22: "Clean up and install" (and Install) with nothing ticked reached selectedApps
// with an empty list, which means "every app". Nothing ticked must start nothing.
func TestInstallWithNothingTickedStartsNothing(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())
	for _, action := range []string{"install", "recover"} {
		a := &app{w: newQueueHost()}
		code, err := a.doAction(action, actionInput{Head: "169.254.1.1"})
		if err != nil || code != "err_no_apps_chosen" {
			t.Fatalf("%s with nothing ticked: code %q, err %v", action, code, err)
		}
	}
}
