package main

import (
	"bytes"
	"strings"
	"testing"
)

// recordingCar answers every command with success and remembers uploads, so cat reads return what was written.
// It only has to get install() through staging: what happens after (publication) is covered by the shell tests.
type recordingCar struct {
	cmds  []string
	files map[string][]byte
}

func (c *recordingCar) run(cmd string, input []byte, _ int) ([]byte, error) {
	c.cmds = append(c.cmds, cmd)
	if i := strings.Index(cmd, "cat > "); i >= 0 {
		c.files[strings.TrimSpace(cmd[i+6:])] = append([]byte(nil), input...)
		return nil, nil
	}
	if strings.HasPrefix(cmd, "cat ") {
		return c.files[strings.TrimSpace(cmd[4:])], nil
	}
	return nil, nil
}

// MShift's full-screen files (2026-11-26) are staged with the app, verified, and only the program made executable.
func TestMShiftExtrasAreStagedAndOnlyTheProgramIsExecutable(t *testing.T) {
	if err := loadTestPayload(); err != nil {
		t.Fatal(err)
	}
	var mshift plugin
	for _, app := range apps {
		if app.name == "MShift" {
			mshift = app
		}
	}
	if len(mshift.extras) != 2 {
		t.Fatalf("MShift extras = %v", mshift.extras)
	}
	car := &recordingCar{files: map[string][]byte{}}
	install(car, "169.254.21.3", panel{1280, 480}, false, []plugin{mshift})
	staged := map[string]bool{}
	for path, data := range car.files {
		for _, name := range mshift.extras {
			if strings.HasSuffix(path, "/new-MShift/"+name) && bytes.Equal(data, []byte(name)) {
				staged[name] = true
			}
		}
	}
	if !staged["mshift-screen-qnx"] || !staged["MShift_screen.pak"] {
		t.Fatalf("extras not staged: %v (commands %q)", staged, car.cmds)
	}
	chmod := strings.Join(car.cmds, "\n")
	if !strings.Contains(chmod, "chmod 755 ") || !strings.Contains(chmod, "/new-MShift/mshift-screen-qnx") ||
		!strings.Contains(chmod, "/new-MShift/mshift-qnx") {
		t.Fatal("the worker and the full-screen program must both be made executable")
	}
	for _, cmd := range car.cmds {
		if strings.HasPrefix(cmd, "chmod") && strings.Contains(cmd, "MShift_screen.pak") {
			t.Fatal("the picture pack must not be made executable")
		}
	}
}

// MHDLive's full-screen files (2026-11-27) ship with it the same way: the program executable, the pack not.
func TestMHDLiveFullScreenExtrasAreStaged(t *testing.T) {
	if err := loadTestPayload(); err != nil {
		t.Fatal(err)
	}
	var mhd plugin
	for _, app := range apps {
		if app.name == "MHDLive" {
			mhd = app
		}
	}
	if len(mhd.extras) != 2 || mhd.extras[0] != "mhdlive-screen-qnx" || mhd.extras[1] != "MHDLive_screen.pak" {
		t.Fatalf("MHDLive extras = %v", mhd.extras)
	}
	car := &recordingCar{files: map[string][]byte{}}
	install(car, "169.254.21.3", panel{1280, 480}, false, []plugin{mhd})
	cmds := strings.Join(car.cmds, "\n")
	if !strings.Contains(cmds, "chmod 755 ") || !strings.Contains(cmds, "/new-MHDLive/mhdlive-screen-qnx") {
		t.Fatalf("the full-screen program must be made executable: %q", car.cmds)
	}
	for _, cmd := range car.cmds {
		if strings.HasPrefix(cmd, "chmod") && strings.Contains(cmd, "MHDLive_screen.pak") {
			t.Fatal("the picture pack must not be made executable")
		}
	}
}
