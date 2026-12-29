package main

// App themes (2026-12-27): with the page's switch on, every look
// of each app an install puts on the car is also stored on the car's hard disk, and the Tools app switches an app to
// one of them (native/mtools/src/look_tool.c, whose header describes the layout written here):
//
//	/mnt/data/ID6Looks/index.txt                the apps with stored looks
//	/mnt/data/ID6Looks/<App>/index.txt          what they were built for, the looks in the picker's order, each file's hash
//	/mnt/data/ID6Looks/<App>/<Look>/<file>      the file exactly as an install of that look puts it in the app's folder
//	<root>/MTools-look/<App>.look               the look the install just put on the car
//
// Each look is built by appFiles, the function the install itself sends from, so language, M branding, screen size,
// MStrobe's car and MShift's rev range are in. The hard disk is written as the iDrive themes are (themes.go): uploaded
// to /mnt/share, put in place by short scripts that make the drive writable only while they run. An app's index is
// written last, so a send that was cut off leaves nothing the car accepts; then the car's own program checks every
// stored file (--verify), so nothing is read back over the link.

import (
	"bytes"
	"errors"
	"fmt"
	"io/fs"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"time"
)

const (
	looksStore   = hddMount + "/ID6Looks"
	looksStaging = "/mnt/share/ID6Looks-staging"
	looksOps     = root + "/AppInstaller-looks" // the file helper while looks are put in place; removed afterwards
	lookTool     = root + "/Plugins/MTools/mtools-look-qnx"
	lookNotes    = root + "/MTools-look"
	lookSpareMB  = 20
)

// lookChoices are an install's choices that are part of every stored look, and each app's look just installed.
type lookChoices struct {
	screen panel
	car    string
	looks  map[string]string
	noM    bool
	revTop int
	lang   appLanguage
}

var lookID = regexp.MustCompile(`^[A-Za-z0-9_][A-Za-z0-9_-]{0,31}$`) // what the car's program takes as a look's name

// storesLooks: the app has looks the car can switch between. Not MHDLive: its V2 is another page, not only pictures.
func storesLooks(app string) bool { return app != "MHDLive" && len(appLooks(app)) > 1 }

// lookFile: a file that differs between an app's looks, the only kind the car's program replaces.
func lookFile(app, name string) bool {
	return strings.HasPrefix(name, app+"_") && (strings.HasSuffix(name, "_screen.pak") || name == app+"_ALL_Images.zip")
}

// lookShown is a look's name as the installer's picker shows it; the first is the app as built.
func lookShown(look string) string {
	if look == "Current" {
		return "Standard"
	}
	return strings.ReplaceAll(look, "_", " ")
}

// lookStoreBytes is how much an app's stored looks take, without building them: each look's files where an install
// reads them from. Composed files (a look's patch, a language's pictures) can differ a little from this.
func lookStoreBytes(app plugin, noM bool) (size int64) {
	if !storesLooks(app.name) {
		return 0
	}
	files, _ := fs.ReadDir(bundled, "payload/"+app.name)
	for _, look := range appLooks(app.name) {
		for _, file := range files {
			if lookFile(app.name, file.Name()) {
				if info, err := fs.Stat(bundled, payloadPath(app.name, file.Name(), look, noM)); err == nil {
					size += info.Size()
				}
			}
		}
	}
	return size
}

// looksScript is hddScript for the looks' folder ($dir) and file helper ($ops).
func looksScript(body string) string {
	return "dir=" + looksStore + "\nops=" + looksOps + "/" + fileOpsName + "\nstage=" + looksStaging + "\n" + body
}

// topIndexScript writes the list of apps that have an index, in the app list's order, last of all.
func topIndexScript() string {
	var names []string
	for _, app := range apps {
		names = append(names, app.name)
	}
	return `if test -d "$dir"; then
    rm -f "$dir/index.txt" "$dir/index.txt.new"
    { echo "ID6LOOKS 1"; for a in ` + strings.Join(names, " ") + `; do if test -f "$dir/$a/index.txt"; then echo "app $a"; fi; done; } > "$dir/index.txt.new" || fail "Could not write the list of app themes to the car's hard disk."
    "$ops" move "$dir/index.txt.new" "$dir/index.txt" || fail "Could not put the list of app themes in place on the car's hard disk."
fi
`
}

func clearLooksStaging(r remoteRunner) {
	_, _ = r.run("for d in "+looksStaging+" "+looksOps+"; do if test -e $d; then rm -r $d; fi; done", nil, 512)
}

// storeAppLooks runs after an install of selected has been published and checked (displaced: the apps it moved
// aside). keep, the page's switch: every look of each selected app that has looks is stored and its marker written;
// stored is the apps whose looks the car's program then accepted. Without keep those apps' stored looks, made for the
// files just replaced, are removed; displaced apps' always. progress gets the bytes sent so far and the total.
func storeAppLooks(r remoteRunner, selected []plugin, displaced []string, c lookChoices, keep bool, progress func(done, total int64)) (stored []string, note string, err error) {
	var build []plugin
	var gone []string // their stored looks and notes go first, whatever follows
	for _, app := range selected {
		if storesLooks(app.name) {
			gone = append(gone, app.name)
			if keep {
				build = append(build, app)
			}
		}
	}
	for _, name := range displaced {
		if appNamePattern.MatchString(name) && !slices.Contains(gone, name) {
			gone = append(gone, name)
		}
	}
	if len(gone) == 0 {
		return nil, "", nil
	}
	// One command: what the car has, and the notes of these apps forgotten (on the app flash; never through a link).
	out, err := runMutation(r, "/bin/sh -s", []byte(`test -d `+hddMount+` && echo hdd
test -x `+lookTool+` && echo tool
if test -d `+lookNotes+` && test ! -L `+lookNotes+`; then for a in `+strings.Join(gone, " ")+`; do rm -f `+lookNotes+`/$a.look `+lookNotes+`/$a.pending; done; fi
if test -d `+looksStore+`; then for a in `+strings.Join(gone, " ")+`; do if test -d `+looksStore+`/$a; then echo have; fi; done; fi
true
`), 2048)
	if err != nil {
		return nil, "", err
	}
	words := strings.Fields(string(out))
	hdd, tool, have := slices.Contains(words, "hdd"), slices.Contains(words, "tool"), slices.Contains(words, "have")
	var total int64
	for _, app := range build {
		total += lookStoreBytes(app, c.noM)
	}
	if len(build) != 0 { // refused before anything is touched
		switch free, size := spaceOf(r, hddSpaceScript); {
		case !hdd:
			err = because("themenohdd", errors.New("the car's hard disk ("+hddMount+") is not there, so there is nowhere to keep the app themes"))
		case !tool:
			err = because("themenotools", errors.New("Tools is not on the car; install Tools too, it is the app that switches themes"))
		case size > 0 && free < total>>20+lookSpareMB:
			err = because("themenoroom", fmt.Errorf("not enough free space on the car's hard disk for the app themes: %d MB free, %d MB needed",
				free, total>>20+lookSpareMB), "free", strconv.FormatInt(free, 10), "need", strconv.FormatInt(total>>20+lookSpareMB, 10))
		}
		if err != nil {
			build = nil
		}
	}
	if !have && len(build) == 0 {
		return nil, "", err
	}
	clearLooksStaging(r) // a leftover from a run that was cut off
	defer clearLooksStaging(r)
	if _, e := r.run("mkdir "+looksStaging+" && mkdir "+looksOps, nil, 512); e != nil {
		return nil, "", fmt.Errorf("could not make room for the upload on the car: %w", e)
	}
	if e := stageFileOps(r, looksOps); e != nil {
		return nil, "", e
	}
	hddRun := func(body string) error {
		n, e := runHdd(r, looksScript(body))
		if n != "" {
			note = n
		}
		return e
	}
	// The old ones go first: from here to its new index an app has no stored looks at all, never stale ones.
	if e := hddRun(`if test -d "$dir"; then
    for a in ` + strings.Join(gone, " ") + `; do rm -rf "$dir/$a" || fail "Could not remove the old app themes from the car's hard disk."; done
fi
` + topIndexScript()); e != nil {
		return nil, note, fmt.Errorf("the old app themes were not removed from the car's hard disk: %w", e)
	}
	if len(build) == 0 {
		return nil, note, err
	}
	var done int64
	var sentApps []string
	for _, app := range build {
		if err = sendAppLooks(r, app, c, hddRun, func(n int) {
			if done += int64(n); progress != nil {
				progress(min(done, total), total)
			}
		}); err != nil {
			_ = hddRun(`rm -rf "$dir/` + app.name + `"` + "\n" + topIndexScript())
			return nil, note, because("", err, "app", displayName(app.name))
		}
		sentApps = append(sentApps, app.name)
	}
	if err = hddRun(topIndexScript()); err != nil {
		return nil, note, fmt.Errorf("the list of app themes was not written to the car's hard disk: %w", err)
	}
	// The car's own program reads every stored file and checks it against its index: 1 s per MB, as a slow disk and
	// iDrive goes first (the program lowers its own priority).
	check, err := runDeadlineOf(r, `LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "`+lookTool+`" --verify`, 64*1024,
		60*time.Second+time.Duration(total>>20)*time.Second)
	if err != nil {
		var bad []string
		for _, line := range strings.Split(string(check), "\n") {
			if name, _, _ := strings.Cut(strings.TrimPrefix(line, "bad "), "/"); strings.HasPrefix(line, "bad ") && appNamePattern.MatchString(name) && !slices.Contains(bad, name) {
				bad = append(bad, name)
			}
		}
		if len(bad) == 0 { // the check itself did not run or finish: nothing it has not checked is kept
			for _, app := range build {
				bad = append(bad, app.name)
			}
		}
		_ = hddRun(`for a in ` + strings.Join(bad, " ") + `; do rm -rf "$dir/$a"; done` + "\n" + topIndexScript())
		return slices.DeleteFunc(sentApps, func(name string) bool { return slices.Contains(bad, name) }), note, because("themecopybad", fmt.Errorf("the app themes of %s did not arrive whole on the car's hard disk (%w); they "+
			"were removed again", strings.Join(displayNames(bad), ", "), err))
	}
	// The markers: the look the install just put on the car is the one in use.
	var marks strings.Builder
	marks.WriteString("test ! -L " + lookNotes + " || exit 1\ntest -d " + lookNotes + " || mkdir " + lookNotes + " || exit 1\n")
	stored = sentApps
	for _, name := range stored {
		look := c.looks[name]
		if look == "" {
			look = "Current"
		}
		fmt.Fprintf(&marks, "rm -f %[1]s/%[2]s.pending\necho %[3]s > %[1]s/%[2]s.look || exit 1\n", lookNotes, name, look)
	}
	if _, err = runMutation(r, "/bin/sh -s", []byte(marks.String()), 512); err != nil {
		return stored, note, fmt.Errorf("the app themes are on the car, but which one is in use could not be noted: %w", err)
	}
	return stored, note, nil
}

// runDeadlineOf is r's runDeadline (the real car); a runner without one uses runLonger.
func runDeadlineOf(r remoteRunner, command string, limit int, timeout time.Duration) ([]byte, error) {
	if long, ok := r.(interface {
		runDeadline(string, []byte, int, time.Duration) ([]byte, error)
	}); ok {
		return long.runDeadline(command, nil, limit, timeout)
	}
	return runLonger(r, command, nil, limit)
}

// sendAppLooks builds each look of one app, uploads its look files, puts them in place and writes the app's index last.
func sendAppLooks(r remoteRunner, app plugin, c lookChoices, hddRun func(string) error, sent func(int)) error {
	var index bytes.Buffer
	var fixed map[string][]byte // the first look's other files: every look must have the same
	var first []string
	for _, look := range appLooks(app.name) {
		if !lookID.MatchString(look) {
			return because("badinstaller", fmt.Errorf("%s: the look %q has a name the car cannot take", app.name, look))
		}
		files, err := appFiles(app, "", c.screen, c.car, look, c.noM, c.revTop, c.lang)
		if err != nil {
			return err
		}
		var names []string
		for name, data := range files {
			switch {
			case lookFile(app.name, name):
				names = append(names, name)
			case name == "gateway-ip.txt":
			case fixed != nil && !bytes.Equal(fixed[name], data):
				// one program and page for every look is what lets the car switch: never store a look that needs its own
				return because("badinstaller", fmt.Errorf("%s: the look %s changes %s, so the car cannot switch to it", app.name, look, name))
			}
		}
		slices.Sort(names)
		if fixed == nil {
			fixed, first = files, names
			fmt.Fprintf(&index, "ID6LOOK 1\napp %s\n", app.name)
			for _, name := range []string{"lib" + app.name + ".so", app.name + ".xml", app.name + "_ALL_Texts.zip"} {
				fmt.Fprintf(&index, "need %s %s\n", digest(files[name]), name)
			}
		}
		if len(names) == 0 || !slices.Equal(names, first) {
			return because("badinstaller", fmt.Errorf("%s: the look %s has other files (%v) than the standard look (%v)", app.name, look, names, first))
		}
		fmt.Fprintf(&index, "look %s %s\n", look, lookShown(look))
		body := "d=\"$dir/" + app.name + "/" + look + "\"\ntest -d \"$dir\" || mkdir \"$dir\" || fail \"Could not create $dir on the car's hard disk.\"\n" +
			"test -d \"$dir/" + app.name + "\" || mkdir \"$dir/" + app.name + "\" || fail \"Could not create the app's folder on the car's hard disk.\"\n" +
			"rm -rf \"$d\"\nmkdir \"$d\" || fail \"Could not create $d.\"\n"
		for _, name := range names {
			data := files[name]
			fmt.Fprintf(&index, "file %s %d %s\n", digest(data), len(data), name)
			staged := looksStaging + "/" + name
			if _, err := r.run("rm -f "+staged, nil, 512); err != nil {
				return err
			}
			for at := 0; at < len(data); at += themeChunk {
				end := min(at+themeChunk, len(data))
				if _, err := r.run("umask 022; cat >> "+staged, data[at:end], 512); err != nil {
					return fmt.Errorf("the upload of %s (%s) to the car stopped after %d of %d KB: %w", name, lookShown(look), at>>10, len(data)>>10, err)
				}
				sent(end - at)
			}
			body += "cat \"$stage/" + name + "\" > \"$d/" + name + "\" || fail \"Could not copy " + name + " to the car's hard disk.\"\nrm -f \"$stage/" + name + "\"\n"
		}
		if err := hddRun(body); err != nil {
			return fmt.Errorf("the %s look was not put on the car's hard disk: %w", lookShown(look), err)
		}
	}
	staged := looksStaging + "/index.txt"
	if _, err := r.run("umask 022; cat > "+staged, index.Bytes(), 512); err != nil {
		return fmt.Errorf("the upload of the list of looks stopped: %w", err)
	}
	i := `"$dir/` + app.name + `/index.txt`
	if err := hddRun(`cat "$stage/index.txt" > ` + i + `.new" || fail "Could not copy the list of looks to the car's hard disk."
rm -f "$stage/index.txt"
"$ops" move ` + i + `.new" ` + i + `" || fail "Could not put the list of looks in place on the car's hard disk."
`); err != nil {
		return fmt.Errorf("the list of looks was not put on the car's hard disk: %w", err)
	}
	return nil
}

// linkSpeed is how fast this connection sends to the car, in KB/s: 256 KB to nowhere, less the time a command with
// nothing to send takes. 0: not known (no connection, or too quick to tell).
func linkSpeed(in vehicleInput) int64 {
	target, _, ok := connectToCar(in)
	if !ok {
		return 0
	}
	defer target.client.Close()
	return linkSpeedOf(target)
}

func linkSpeedOf(r remoteRunner) int64 {
	speed := measureSpeed(r, 256<<10)
	if speed > 1<<10 { // over 1 MB/s: 256 KB are gone too soon to time
		speed = measureSpeed(r, 4<<20)
	}
	return speed
}

func measureSpeed(r remoteRunner, size int) int64 {
	started := time.Now()
	if _, err := r.run("cat > /dev/null", nil, 64); err != nil {
		return 0
	}
	idle := time.Since(started)
	started = time.Now()
	if _, err := r.run("cat > /dev/null", bytes.Repeat([]byte{0x5a, 0xc3, 0x17, 0x88}, size/4), 64); err != nil {
		return 0
	}
	took := max(time.Since(started)-idle, time.Millisecond)
	return int64(float64(size>>10) / took.Seconds())
}
