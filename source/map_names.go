package main

import (
	"errors"
	"fmt"
	"regexp"
	"strings"
)

// Map names (2026-12-23 for BM3, 2026-12-27 for MHD and MG Flasher): the user's own names for a tune app's
// map buttons, typed in the installer and written as <App>-map-names beside the app, which reads it once
// (native/src/map_names.h). Line i names button i, an empty line keeps the usual name. One table for all three.

// mapNames is what the page sends for one app. Shown is how many map buttons the app shows; 0 = all.
type mapNames struct {
	Names []string
	Shown int
}

type mapNamesSpec struct {
	app, label string // label: the app in the installer's messages
	slots, max int    // buttons, and the letters that fit one
	look       string // "" = every look; else only this one gets names
	button0    int    // the page's button id of map 0 when the shown count can be chosen (0 = it can't)
}

var mapNameSpecs = []mapNamesSpec{
	{app: "BM3", label: "BM3", slots: 4, max: 10},
	{app: "MHDLive", label: "MHD", slots: 4, max: 10, look: "V2"}, // Classic's labels are part of other pictures
	{app: "MGFlasher", label: "MG Flasher", slots: 5, max: 8, button0: 500},
}

func mapNamesSpecFor(app string) (mapNamesSpec, bool) {
	for _, s := range mapNameSpecs {
		if s.app == app {
			return s, true
		}
	}
	return mapNamesSpec{}, false
}

// mapNamesFile is <App>-map-names: one line per button, then "shown=N" when fewer buttons are shown; nil when there
// is nothing to say. A name is at most spec.max of the letters the car's screen font has (space to ~).
func mapNamesFile(app string, in mapNames) ([]byte, error) {
	spec, ok := mapNamesSpecFor(app)
	if !ok {
		return nil, errors.New(app + " has no map names")
	}
	if len(in.Names) > spec.slots {
		return nil, fmt.Errorf("%s has %s map buttons", spec.label, map[int]string{4: "four", 5: "five"}[spec.slots])
	}
	shown := spec.slots
	if spec.button0 != 0 && in.Shown != 0 {
		if shown = in.Shown; shown < 1 || shown > spec.slots {
			return nil, fmt.Errorf("%s shows 1 to %d map buttons, not %d", spec.label, spec.slots, shown)
		}
	}
	var out []byte
	named := false
	for i := 0; i < spec.slots; i++ {
		name := ""
		if i < len(in.Names) {
			name = strings.TrimSpace(in.Names[i])
		}
		if len(name) > spec.max || strings.ContainsFunc(name, func(r rune) bool { return r < ' ' || r > '~' }) {
			return nil, fmt.Errorf("%s map name %q: use at most %d English letters, numbers or signs", spec.label, name, spec.max)
		}
		named = named || name != ""
		out = append(out, name+"\n"...)
	}
	if shown < spec.slots {
		return fmt.Appendf(out, "shown=%d\n", shown), nil
	}
	if !named {
		return nil, nil
	}
	return out, nil
}

// dropButtons takes the buttons with ids from..to-1 out of a page, so neither the knob nor touch can reach them.
// Every one must be there: a page that changed under this is an installer fault, not something to guess at.
func dropButtons(xml []byte, from, to int) ([]byte, error) {
	for id := from; id < to; id++ {
		button := regexp.MustCompile(fmt.Sprintf(`(?s)[ \t]*<button id="%d"[ >].*?</button>\r?\n`, id))
		if len(button.FindAll(xml, 2)) != 1 {
			return nil, fmt.Errorf("this installer's page has no button %d to hide; nothing was published. Download the installer again", id)
		}
		xml = button.ReplaceAll(xml, nil)
	}
	return xml, nil
}

// mapNamesFiles puts an app's names file among its files and hides the map buttons that are not shown.
func mapNamesFiles(app, look string, names map[string]mapNames, filesData map[string][]byte) error {
	spec, ok := mapNamesSpecFor(app)
	in, given := names[app]
	if !ok || !given || (spec.look != "" && look != spec.look) {
		return nil
	}
	file, err := mapNamesFile(app, in)
	if err != nil || file == nil {
		return err
	}
	filesData[app+"-map-names"] = file
	if spec.button0 != 0 && in.Shown != 0 && in.Shown < spec.slots {
		filesData[app+".xml"], err = dropButtons(filesData[app+".xml"], spec.button0+in.Shown, spec.button0+spec.slots)
	}
	return err
}
