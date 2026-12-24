package main

import "testing"

// The use-at-your-own-risk box (owner 2026-12-22): shown until agreed, again for every new installer version;
// not agreeing closes the installer.
func TestDisclaimerIsAgreedOncePerVersion(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())
	oldVersion, oldQuit := installerVersion, quitLauncher
	t.Cleanup(func() { installerVersion, quitLauncher = oldVersion, oldQuit })
	installerVersion = "v2.2.0"
	q := newQueueHost()
	a := &app{w: q}
	if d, _ := a.bootstrap(); d.Agreed {
		t.Fatal("agreed before anyone was asked")
	}
	if code, err := a.doAction("agree", actionInput{}); code != "" || err != nil {
		t.Fatal(code, err)
	}
	if d, _ := a.bootstrap(); !d.Agreed {
		t.Fatal("the agreement was not remembered")
	}
	if _, err := a.setTheme("light"); err != nil { // another setting saved must not forget it
		t.Fatal(err)
	}
	if d, _ := a.bootstrap(); !d.Agreed {
		t.Fatal("saving the theme forgot the agreement")
	}
	a.clearRemembered() // nor unticking "remember"
	if d, _ := a.bootstrap(); !d.Agreed {
		t.Fatal("clearing the saved connection forgot the agreement")
	}
	installerVersion = "v2.3.0"
	if d, _ := a.bootstrap(); d.Agreed {
		t.Fatal("a new installer version must ask again")
	}
}

func TestNotAgreeingClosesTheInstaller(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())
	oldQuit := quitLauncher
	t.Cleanup(func() { quitLauncher = oldQuit })
	closed := 0
	quitLauncher = func() { closed++ }
	q := newQueueHost()
	a := &app{w: q}
	if code, err := a.doAction("disagree", actionInput{}); code != "" || err != nil {
		t.Fatal(code, err)
	}
	if closed != 1 || q.next().Kind != "quit" { // Windows closes the window; the phone app gets "quit"
		t.Fatal("the installer stayed open")
	}
	if d, _ := a.bootstrap(); d.Agreed {
		t.Fatal("not agreeing was remembered as agreeing")
	}
}
