package main

// iDrive themes (2026-12-26): the looks the Tools app on the car can switch iDrive to, beside BMW and BMW M. Each is
// one pack file made for one iDrive version, a signed download beside the app files in the same GitHub release
// (ID6-Theme-<name>-<iDrive version>.pack, listed in ID6-Themes-<iDrive version>.json/.json.sig), checked like the app
// files (appfiles.go) and kept in <config>/ID6AppInstaller/themes/<app version>/<iDrive version>/.
//
// On the car the packs live on the hard disk, /mnt/data/ID6Themes/<name>.pack, where Tools looks for them. BMW keeps
// that drive read-only, so a pack is uploaded to /mnt/share (always writable) first; then one short shell makes the
// drive writable only if it was not, puts the pack in place, and its exit trap always sets the drive back. Nothing
// here writes to the system flash (/fs/sda0).

import (
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"time"
)

const (
	hddMount      = "/mnt/data"
	themesDir     = hddMount + "/ID6Themes"
	themesStaging = "/mnt/share/ID6Themes-staging"
	themesOps     = root + "/AppInstaller-themes" // the file helper while a pack is put in place; removed afterwards
	themeTool     = root + "/Plugins/MTools/mtools-theme-qnx"
	themeNote     = root + "/MTools-theme/chosen-pack" // written by the theme tool: the pack in use
	themeSpareMB  = 20
	themeMaxPack  = 200 << 20 // far above a real pack (66 MB)
	themeChunk    = 4 << 20
)

// themeNames are the themes' file names, in the order Tools shows them. The page has their names and colours
// (web/app.js THEMES).
var themeNames = []string{"vice", "stripe", "greenhell", "tokyo", "christmas"}

// themeIDrives are the iDrive versions with themes (tools/make_theme_lists.py VERSIONS makes them); the Apps page offers
// them on these only.
var themeIDrives = []string{"NBTevo_M17345I", "NBTevo_O18184I", "NBTevo_P18362I", "NBTevo_R19144I", "NBTevo_S19221I",
	"NBTevo_S19322I", "NBTevo_U20083I", "NBTevo_V20153I", "NBTevo_W20204I", "NBTevo_X20511I", "NBTevo_Y21432J",
	"NBTevo_Y22292I", "NBTevo_Y23236I"}

var idriveName = regexp.MustCompile(`^NBTevo_[A-Z0-9]{4,16}$`)

func knownTheme(name string) bool {
	for _, n := range themeNames {
		if n == name {
			return true
		}
	}
	return false
}

// ---- the signed list and the download ----

type themeFile struct {
	SHA256 string `json:"sha256"`
	Size   int64  `json:"size"`
}

// themeList is ID6-Themes-<iDrive version>.json: no other signed list has the "idrive" field.
type themeList struct {
	Format int                  `json:"format"`
	IDrive string               `json:"idrive"`
	Themes map[string]themeFile `json:"themes"`
}

func themeAssetNames(idrive, name string) (pack, js, sig string) {
	return "ID6-Theme-" + name + "-" + idrive + ".pack", "ID6-Themes-" + idrive + ".json", "ID6-Themes-" + idrive + ".json.sig"
}

// themeStore is where the themes of one app version are kept: %APPDATA%\ID6AppInstaller\themes\<version>.
func themeStore(version string) string {
	dir, err := os.UserConfigDir()
	if err != nil {
		return ""
	}
	return filepath.Join(dir, "ID6AppInstaller", "themes", version)
}

// verifyThemeList checks the signature first, then that the list is this iDrive version's and names only our themes.
func verifyThemeList(js, sig []byte, idrive string) (themeList, error) {
	if err := checkSignature(js, sig); err != nil {
		return themeList{}, err
	}
	var list themeList
	if err := json.Unmarshal(js, &list); err != nil {
		return themeList{}, errPackDamaged
	}
	if list.Format != 1 {
		return list, errPackNeedsNewerInstaller
	}
	if list.IDrive != idrive || len(list.Themes) == 0 {
		return list, errPackDamaged
	}
	for name, f := range list.Themes {
		if !knownTheme(name) || !sha256Hex.MatchString(f.SHA256) || f.Size <= 0 || f.Size > themeMaxPack {
			return list, errPackDamaged
		}
	}
	return list, nil
}

// themesFor is the checked list of themes made for this iDrive version: the stored one, else the release's (then
// stored). store is themeStore(version); other versions' stores are removed once this one has its list.
func themesFor(c *http.Client, base, store, idrive string) (themeList, error) {
	if !idriveName.MatchString(idrive) || store == "" {
		return themeList{}, errPackOff
	}
	_, jsName, sigName := themeAssetNames(idrive, "")
	dir := filepath.Join(store, idrive)
	js, err1 := os.ReadFile(filepath.Join(dir, jsName))
	sig, err2 := os.ReadFile(filepath.Join(dir, sigName))
	if err1 == nil && err2 == nil {
		if list, err := verifyThemeList(js, sig, idrive); err == nil {
			return list, nil
		}
	}
	js, err := get(c, base+jsName, packMaxJSON)
	if err != nil {
		return themeList{}, err
	}
	if sig, err = get(c, base+sigName, 64); err != nil {
		return themeList{}, err
	}
	list, err := verifyThemeList(js, sig, idrive)
	if err != nil {
		return list, err
	}
	if err = os.MkdirAll(dir, 0o700); err == nil {
		err = os.WriteFile(filepath.Join(dir, jsName), js, 0o600)
	}
	if err == nil {
		err = os.WriteFile(filepath.Join(dir, sigName), sig, 0o600)
	}
	if err != nil {
		return list, err
	}
	entries, _ := os.ReadDir(filepath.Dir(store))
	for _, e := range entries {
		if e.Name() != filepath.Base(store) {
			os.RemoveAll(filepath.Join(filepath.Dir(store), e.Name()))
		}
	}
	return list, nil
}

// themePack is the checked pack of one listed theme: the stored file if it still has the signed hash, else downloaded.
func themePack(c *http.Client, base, store, idrive, name string, want themeFile, progress func(done, total int64)) ([]byte, error) {
	packName, _, _ := themeAssetNames(idrive, name)
	file := filepath.Join(store, idrive, packName)
	if data, err := os.ReadFile(file); err == nil && int64(len(data)) == want.Size && sum256(data) == want.SHA256 {
		return data, nil
	}
	// selfupdate.go's download: to disk, no more than the signed size, checked on disk against the signed hash
	if err := fetchLauncher(c, base+packName, launcherInfo{ExeSize: want.Size, ExeSHA256: want.SHA256}, file+".part", progress); err != nil {
		return nil, err
	}
	os.Remove(file)
	if err := os.Rename(file+".part", file); err != nil {
		os.Remove(file + ".part")
		return nil, err
	}
	return os.ReadFile(file)
}

// themeErrorCode is why a theme could not be had on this iDrive version, as a code the page explains (themeErr_<code>,
// appsErr_<code>).
func themeErrorCode(err error, idrive string) string {
	var status httpStatus
	if errors.As(err, &status) && status == http.StatusNotFound {
		if slices.Contains(themeIDrives, idrive) {
			return "github" // they are made for it: the release itself is missing or not public
		}
		return "notforversion" // the release has no themes for this iDrive version
	}
	return packErrorCode(err)
}

// ---- the car ----

// hddSpaceScript: freeSpaceScript for the car's hard disk.
const hddSpaceScript = `set -- $(df ` + hddMount + spaceScriptTail

// themeState is what the car has: the hard disk, Tools, which packs, and the pack in use.
type themeState struct {
	hdd, tools bool
	onCar      []string
	inUse      string // a theme's name, only while the theme tool says one of ours is showing
}

// themeStateScript: one line per fact. The tool's note names a pack even after BMW was chosen again, so it only
// counts while the tool's own check says one of our themes is showing (44).
func themeStateScript() string {
	return `test -d ` + hddMount + ` && echo hdd
test -d ` + root + `/Plugins/MTools && echo tools
for t in ` + strings.Join(themeNames, " ") + `; do test -f ` + themesDir + `/$t.pack && echo "have $t"; done
tool=` + themeTool + `
if test -x "$tool"; then
    LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "$tool" --status --brand "${HMI_BRAND:-00}" >/dev/null 2>&1
    if test $? = 44; then echo "inuse $(cat ` + themeNote + ` 2>/dev/null)"; fi
fi
true
`
}

// themeMissing is why a theme is not on the list: none is made for this iDrive version, or the list could not be read.
func themeMissing(listError string) error {
	err := fmt.Errorf("this theme cannot be had for this car (%s)", listError)
	if listError == "" || listError == "notforversion" {
		return because("themenotlisted", err)
	}
	return because("themedownload", err, "dl", listError)
}

// themesOnCar lists the themes on the car's hard disk, for the Apps page's ticks.
func themesOnCar(r remoteRunner) []string {
	out, err := r.run("for t in "+strings.Join(themeNames, " ")+"; do test -f "+themesDir+"/$t.pack && echo $t; done; true", nil, 256)
	if err != nil {
		return nil
	}
	return strings.Fields(string(out))
}

func readThemeState(r remoteRunner) (themeState, error) {
	out, err := runMutation(r, "/bin/sh -s", []byte(themeStateScript()), 2048)
	if err != nil {
		return themeState{}, err
	}
	var s themeState
	for _, line := range strings.Split(string(out), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 1 && f[0] == "hdd":
			s.hdd = true
		case len(f) == 1 && f[0] == "tools":
			s.tools = true
		case len(f) == 2 && f[0] == "have" && knownTheme(f[1]):
			s.onCar = append(s.onCar, f[1])
		case len(f) == 2 && f[0] == "inuse":
			if name, ok := strings.CutPrefix(strings.TrimSuffix(f[1], ".pack"), themesDir+"/"); ok && knownTheme(name) {
				s.inUse = name
			}
		}
	}
	return s, nil
}

// hddScript is the one short shell that ever writes to the car's hard disk: it makes the drive writable only if it
// was not, runs body ($dir, $ops and fail are set), and its exit trap always sets the drive back. It prints mode=ro
// when it had to make the drive writable.
func hddScript(body string) []byte {
	return []byte(`mnt=` + hddMount + `
dir=` + themesDir + `
ops=` + themesOps + `/` + fileOpsName + `
made_rw=0
fail() { echo "$1" >&2; exit 1; }
restore() {
    if test "$made_rw" = 1; then
        mount -u -o ro "$mnt" || echo "WARNING: $mnt could not be set back to read-only; restarting iDrive does that." >&2
    fi
}
trap restore 0
trap 'exit 1' HUP INT TERM
test -d "$mnt" || fail "The car's hard disk ($mnt) is not there."
if test -w "$mnt"; then
    echo mode=rw
else
    mount -u -o rw "$mnt" || fail "Could not make the car's hard disk writable."
    made_rw=1
    echo mode=ro
fi
` + body)
}

// runHdd runs an hddScript and afterwards looks whether the drive is read-only again; note says so when it is not.
func runHdd(r remoteRunner, body string) (note string, err error) {
	out, err := runLonger(r, "/bin/sh -s", hddScript(body), 1024)
	if strings.Contains(string(out), "mode=ro") {
		check, cerr := r.run("if test -w "+hddMount+"; then echo rw; else echo ro; fi", nil, 128)
		if cerr != nil || strings.TrimSpace(string(check)) != "ro" {
			note = "The car's hard disk is still writable. Restart iDrive: that sets it back to read-only."
		}
	}
	return note, err
}

func clearThemeStaging(r remoteRunner) {
	_, _ = r.run("for d in "+themesStaging+" "+themesOps+"; do if test -e $d; then rm -r $d; fi; done", nil, 512)
}

// putTheme puts a checked pack on the car's hard disk as <name>.pack. progress gets the bytes uploaded so far.
func putTheme(r remoteRunner, name string, data []byte, progress func(done int)) (note string, err error) {
	if !knownTheme(name) {
		return "", fmt.Errorf("unknown theme %q", name)
	}
	state, err := readThemeState(r)
	if err != nil {
		return "", err
	}
	if !state.hdd {
		return "", because("themenohdd", errors.New("the car's hard disk ("+hddMount+") is not there, so there is nowhere to keep the theme"))
	}
	if !state.tools {
		return "", because("themenotools", errors.New("Tools is not on the car; install Tools first, it is the app that switches themes"))
	}
	need := int64(len(data)>>20) + themeSpareMB
	if free, total := spaceOf(r, hddSpaceScript); total > 0 && free < need {
		return "", because("themenoroom", fmt.Errorf("not enough free space on the car's hard disk: %d MB free, %d MB needed", free, need),
			"free", strconv.FormatInt(free, 10), "need", strconv.FormatInt(need, 10))
	}
	clearThemeStaging(r) // a leftover from a run that was cut off
	defer clearThemeStaging(r)
	if _, err := r.run("mkdir "+themesStaging+" && mkdir "+themesOps, nil, 512); err != nil {
		return "", fmt.Errorf("could not make room for the upload on the car: %w", err)
	}
	if err := stageFileOps(r, themesOps); err != nil {
		return "", err
	}
	staged := themesStaging + "/" + name + ".pack"
	for at := 0; at < len(data); at += themeChunk {
		end := min(at+themeChunk, len(data))
		if _, err := r.run("umask 022; cat >> "+staged, data[at:end], 512); err != nil {
			return "", fmt.Errorf("the upload to the car stopped after %d of %d MB: %w", at>>20, len(data)>>20, err)
		}
		if progress != nil {
			progress(end)
		}
	}
	final := themesDir + "/" + name + ".pack"
	note, err = runHdd(r, `src=`+staged+`
dst=`+final+`
test -d "$dir" || mkdir "$dir" || fail "Could not create $dir on the car's hard disk."
rm -f "$dst.new"
cat "$src" > "$dst.new" || { rm -f "$dst.new"; fail "Could not copy the theme to the car's hard disk."; }
rm -f "$dst"
"$ops" move "$dst.new" "$dst" || { rm -f "$dst.new"; fail "Could not put the theme in place on the car's hard disk."; }
`)
	if err != nil {
		return note, fmt.Errorf("the theme was not put on the car's hard disk: %w", err)
	}
	// read it back from where Tools will read it (reading needs no writable drive)
	back, err := runDownload(r, "cat "+final, len(data)+1)
	if err != nil || sum256(back) != sum256(data) {
		note2, _ := runHdd(r, `rm -f `+final+"\n")
		if note == "" {
			note = note2
		}
		return note, because("themecopybad", fmt.Errorf("the theme read back from the car's hard disk differs from what was sent "+
			"(%d of %d bytes); it was removed again", len(back), len(data)))
	}
	return note, nil
}

// removeTheme takes a pack off the car's hard disk; never the one iDrive is showing.
func removeTheme(r remoteRunner, name string) (note string, err error) {
	if !knownTheme(name) {
		return "", fmt.Errorf("unknown theme %q", name)
	}
	state, err := readThemeState(r)
	if err != nil {
		return "", err
	}
	if state.inUse == name {
		return "", because("themeinuse", errors.New("iDrive is showing this theme now; choose BMW in Tools on the car first, then remove it"))
	}
	if !state.hdd {
		return "", nil // no hard disk: nothing of ours can be on it
	}
	note, err = runHdd(r, `rm -f `+themesDir+`/`+name+`.pack `+themesDir+`/`+name+`.pack.new || fail "Could not remove the theme from the car's hard disk."
`)
	if err != nil {
		return note, fmt.Errorf("the theme was not removed from the car's hard disk: %w", err)
	}
	return note, nil
}

// ---- the page ----

// themesResult answers the page's "themes", "themeadd" and "themeremove" (event of the same name).
type themesResult struct {
	Fingerprint, Problem, Result string // as an inspection's: the connection, or why the action failed
	Vars                         map[string]string
	IDrive                       string
	OnCar                        []string
	InUse                        string
	HDD, Tools                   bool
	HddFreeMB, HddTotalMB        int64
	// Sizes: the themes this iDrive version can get, each pack's MB; nil with ListError (a themeErr_/appsErr_ code).
	Sizes     map[string]int64
	ListError string
	Theme     string // the theme an add or remove was for
	Note      string // the hard disk stayed writable
}

func (a *app) themeAction(action string, in vehicleInput, name string) themesResult {
	result := themesResult{Theme: name}
	target, trust, ok := connectToCar(in)
	if !ok {
		result.Fingerprint, result.Problem, result.Vars, result.Result = trust.Fingerprint, trust.Problem, trust.Vars, trust.Result
		return result
	}
	defer target.client.Close()
	if msg, onJ5 := j5Refusal(target, in.Head); onJ5 {
		result.Problem, result.Result = "wrongpart", msg
		return result
	}
	versionFile, _ := target.run("cat /opt/sys/etc/nbt_version.txt", nil, 1024)
	if result.IDrive = firmwareName(string(versionFile)); result.IDrive == "" {
		result.IDrive = firmwareName(in.Version)
	}
	a.apps.mu.Lock()
	version := a.apps.version
	a.apps.mu.Unlock()
	client := &http.Client{Timeout: 30 * time.Minute} // a pack; the small list gets 15 seconds
	var list themeList
	err := errPackOff
	if packPublicKey != "" && packVersionName.MatchString(version) {
		list, err = themesFor(&http.Client{Timeout: 15 * time.Second}, packBase(version), themeStore(version), result.IDrive)
	}
	if err != nil {
		result.ListError = themeErrorCode(err, result.IDrive)
	} else {
		result.Sizes = map[string]int64{}
		for n, f := range list.Themes {
			result.Sizes[n] = (f.Size + 1<<20 - 1) >> 20
		}
	}
	fail := func(err error) {
		result.Result = err.Error()
		if result.Problem, result.Vars = problemOf(err); result.Problem == "" {
			result.Problem = "themefail"
		}
	}
	switch action {
	case "themeadd":
		want, listed := list.Themes[name]
		if !listed {
			fail(themeMissing(result.ListError))
			break
		}
		last := -1
		emit := func(stage string, done, total int64) {
			if pct := int(done * 100 / total); pct != last && pct <= 100 {
				last = pct
				a.emit("themeprogress", map[string]any{"Theme": name, "Stage": stage, "Percent": pct, "MB": (want.Size + 1<<20 - 1) >> 20})
			}
		}
		data, err := themePack(client, packBase(version), themeStore(version), result.IDrive, name, want,
			func(done, total int64) { emit("download", done, total) })
		if err != nil {
			fail(because("themedownload", err, "dl", themeErrorCode(err, result.IDrive)))
			break
		}
		last = -1
		note, err := putTheme(target, name, data, func(done int) { emit("copy", int64(done), int64(len(data))) })
		if result.Note = note; err != nil {
			fail(err)
		}
	case "themeremove":
		note, err := removeTheme(target, name)
		if result.Note = note; err != nil {
			fail(err)
		}
	}
	if state, err := readThemeState(target); err == nil {
		result.OnCar, result.InUse, result.HDD, result.Tools = state.onCar, state.inUse, state.hdd, state.tools
	}
	result.HddFreeMB, result.HddTotalMB = spaceOf(target, hddSpaceScript)
	return result
}
