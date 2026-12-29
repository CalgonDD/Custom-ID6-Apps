package main

import (
	"bytes"
	"crypto/ed25519"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"slices"
	"strings"
	"testing"
)

// hddCar is a car for the theme tests: the real scripts run in the PC's shell, with the car's three places in a
// temp folder. The hard disk is read-only unless state/rw exists; mount only flips that and is logged.
type hddCar struct {
	t           *testing.T
	dir         string
	freeMB      int64
	failRestore bool // "mount -u -o ro" fails
}

func newHddCar(t *testing.T) hddCar {
	t.Helper()
	if _, err := exec.LookPath("sh"); err != nil {
		t.Skip("no sh on this host")
	}
	car := hddCar{t: t, dir: t.TempDir(), freeMB: 5000}
	for _, d := range []string{"id5/Plugins/MTools", "hdd", "share", "state"} {
		if err := os.MkdirAll(filepath.Join(car.dir, d), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	return car
}

func (c hddCar) path(parts ...string) string {
	return filepath.Join(append([]string{c.dir}, parts...)...)
}

// showing makes the car's theme tool answer code, with its note naming the pack of theme.
func (c hddCar) showing(theme string, code int) {
	c.t.Helper()
	os.MkdirAll(c.path("id5", "MTools-theme"), 0o755)
	tool := fmt.Sprintf("#!/bin/sh\nexit %d\n", code)
	if os.WriteFile(c.path("id5", "Plugins", "MTools", "mtools-theme-qnx"), []byte(tool), 0o755) != nil ||
		os.WriteFile(c.path("id5", "MTools-theme", "chosen-pack"), []byte(themesDir+"/"+theme+".pack\n"), 0o644) != nil {
		c.t.Fatal("could not set up the theme tool")
	}
}

func (c hddCar) log() string {
	b, _ := os.ReadFile(c.path("state", "log"))
	return string(b)
}

func (c hddCar) run(command string, input []byte, _ int) ([]byte, error) {
	sh := testShellPath(c.dir)
	place := strings.NewReplacer(root, sh+"/id5", hddMount, sh+"/hdd", "/mnt/share", sh+"/share")
	cmd, in := place.Replace(command), []byte(place.Replace(string(input)))
	if command == "/bin/sh -s" {
		in = bytes.ReplaceAll(in, []byte(`"$ops"`), []byte(hostFileOps))
	} else {
		in = input // an upload: the bytes as they are
	}
	if strings.HasSuffix(command, "/"+fileOpsName+" check") {
		cmd = hostFileOps + " check"
	}
	if runtime.GOOS == "windows" { // as shellFixture: the PC cannot run the car's ARM helper
		cmd = strings.ReplaceAll(cmd, "test -x ", "test -f ")
		in = bytes.ReplaceAll(in, []byte("test -x "), []byte("test -f "))
	}
	ro := `rm -f "$state/rw"`
	if c.failRestore {
		ro = "return 1"
	}
	fakes := fmt.Sprintf(`state=%s/state
mount() { echo "mount $*" >> "$state/log"; case "$3" in rw) : > "$state/rw";; ro) %s;; esac; }
test() { if [ "$1" = -w ] && [ "$2" = %s/hdd ]; then [ -e "$state/rw" ]; else [ "$@" ]; fi; }
df() { echo "/dev/hd0t177 277192672 96717032 %d 35%% /mnt/data/"; }
`, sh, ro, sh, c.freeMB*2048)
	if command == "/bin/sh -s" {
		in = append([]byte(fakes), in...)
	}
	process := exec.Command("sh", "-c", fakes+cmd)
	process.Stdin = bytes.NewReader(in)
	out, err := process.Output()
	if failure, ok := err.(*exec.ExitError); ok {
		return out, fmt.Errorf("%w: %s", err, bytes.TrimSpace(failure.Stderr))
	}
	return out, err
}

func problemCode(err error) string {
	code, _ := problemOf(err)
	return code
}

var testThemePack = bytes.Repeat([]byte("MTTHEME\x01 pack "), 400000) // 6 MB: more than one upload piece

// A theme goes onto the read-only hard disk and the drive is read-only again afterwards: made writable once, set
// back once, the pack in place whole, and nothing left behind on /mnt/share or beside the apps.
func TestAThemeIsPutOnTheHardDiskAndTheDriveIsReadOnlyAgain(t *testing.T) {
	car := newHddCar(t)
	sent := 0
	note, err := putTheme(car, "vice", testThemePack, func(done int) { sent = done })
	if err != nil || note != "" {
		t.Fatalf("note %q, err %v", note, err)
	}
	if got, _ := os.ReadFile(car.path("hdd", "ID6Themes", "vice.pack")); !bytes.Equal(got, testThemePack) {
		t.Fatalf("the pack on the hard disk has %d of %d bytes", len(got), len(testThemePack))
	}
	hdd := testShellPath(car.dir) + "/hdd"
	if want := "mount -u -o rw " + hdd + "\nmount -u -o ro " + hdd + "\n"; car.log() != want {
		t.Fatalf("mounts:\n%s", car.log())
	}
	for _, left := range []string{car.path("state", "rw"), car.path("share", "ID6Themes-staging"), car.path("id5", "AppInstaller-themes"),
		car.path("hdd", "ID6Themes", "vice.pack.new")} {
		if _, err := os.Stat(left); err == nil {
			t.Fatalf("left behind: %s", left)
		}
	}
	if sent != len(testThemePack) {
		t.Fatalf("progress stopped at %d", sent)
	}
	// a second time replaces the pack; the car's state then lists it
	if _, err := putTheme(car, "vice", testThemePack[:5<<20], nil); err != nil {
		t.Fatal(err)
	}
	if state, err := readThemeState(car); err != nil || !state.hdd || !state.tools || fmt.Sprint(state.onCar) != "[vice]" || state.inUse != "" {
		t.Fatalf("%+v %v", state, err)
	}
}

// The drive is only ever set back by the script that made it writable: one someone left writable is left alone.
func TestAWritableHardDiskIsNotRemounted(t *testing.T) {
	car := newHddCar(t)
	os.WriteFile(car.path("state", "rw"), nil, 0o644)
	if note, err := putTheme(car, "tokyo", testThemePack, nil); err != nil || note != "" || car.log() != "" {
		t.Fatalf("note %q, err %v, mounts %q", note, err, car.log())
	}
}

// Whatever goes wrong while the drive is writable, the exit trap sets it back and the upload is cleared away.
func TestAFailedCopyStillSetsTheDriveBackToReadOnly(t *testing.T) {
	car := newHddCar(t)
	os.WriteFile(car.path("hdd", "ID6Themes"), []byte("not a folder"), 0o644)
	_, err := putTheme(car, "vice", testThemePack, nil)
	if err == nil || !strings.Contains(err.Error(), "Could not create") {
		t.Fatal(err)
	}
	if !strings.HasSuffix(car.log(), "/hdd\nmount -u -o ro "+testShellPath(car.dir)+"/hdd\n") {
		t.Fatalf("mounts:\n%s", car.log())
	}
	if _, err := os.Stat(car.path("share", "ID6Themes-staging")); err == nil {
		t.Fatal("the upload was left on the car")
	}
	script := string(hddScript("true\n"))
	for _, want := range []string{"trap restore 0", "trap 'exit 1' HUP INT TERM", `if test "$made_rw" = 1; then`} {
		if !strings.Contains(script, want) {
			t.Fatalf("the hard disk script lacks %q", want)
		}
	}
	if strings.Index(script, "made_rw=1") < strings.Index(script, `mount -u -o rw "$mnt"`) || strings.Contains(script, "/fs/sda0") {
		t.Fatal("made_rw may only be set after the script's own remount, and the script never touches the flash")
	}
}

// A drive that will not go back to read-only is said so (restarting iDrive sets it back), not hidden.
func TestADriveThatStaysWritableIsReported(t *testing.T) {
	car := newHddCar(t)
	car.failRestore = true
	note, err := putTheme(car, "vice", testThemePack, nil)
	if err != nil || !strings.Contains(note, "still writable") {
		t.Fatalf("note %q, err %v", note, err)
	}
}

func TestAThemeIsRefusedWithTheReason(t *testing.T) {
	t.Run("no room", func(t *testing.T) {
		car := newHddCar(t)
		car.freeMB = 20
		_, err := putTheme(car, "vice", testThemePack, nil)
		if _, vars := problemOf(err); problemCode(err) != "themenoroom" || vars["free"] != "20" || vars["need"] != "25" {
			t.Fatal(err, vars)
		}
		if car.log() != "" {
			t.Fatal("the drive was touched")
		}
	})
	t.Run("no hard disk", func(t *testing.T) {
		car := newHddCar(t)
		os.Remove(car.path("hdd"))
		if _, err := putTheme(car, "vice", testThemePack, nil); problemCode(err) != "themenohdd" {
			t.Fatal(err)
		}
		if note, err := removeTheme(car, "vice"); err != nil || note != "" || car.log() != "" {
			t.Fatal(note, err, car.log())
		}
	})
	t.Run("no Tools", func(t *testing.T) {
		car := newHddCar(t)
		os.RemoveAll(car.path("id5", "Plugins", "MTools"))
		if _, err := putTheme(car, "vice", testThemePack, nil); problemCode(err) != "themenotools" {
			t.Fatal(err)
		}
	})
	t.Run("not a theme", func(t *testing.T) {
		if _, err := putTheme(newHddCar(t), "../x", testThemePack, nil); err == nil {
			t.Fatal("a name outside the list was taken")
		}
	})
}

// The theme iDrive is showing is never removed; the tool's note alone (BMW chosen again since) does not count.
func TestTheThemeInUseIsNotRemoved(t *testing.T) {
	car := newHddCar(t)
	if _, err := putTheme(car, "greenhell", testThemePack[:1<<20], nil); err != nil {
		t.Fatal(err)
	}
	os.Remove(car.path("state", "log"))
	car.showing("greenhell", 44)
	if _, err := removeTheme(car, "greenhell"); problemCode(err) != "themeinuse" || car.log() != "" {
		t.Fatal(err, car.log())
	}
	if _, err := os.Stat(car.path("hdd", "ID6Themes", "greenhell.pack")); err != nil {
		t.Fatal("the pack in use was removed")
	}
	car.showing("greenhell", 4)
	if note, err := removeTheme(car, "greenhell"); err != nil || note != "" {
		t.Fatal(note, err)
	}
	if _, err := os.Stat(car.path("hdd", "ID6Themes", "greenhell.pack")); err == nil || len(strings.Split(car.log(), "\n")) != 3 {
		t.Fatalf("not removed, or the drive was not set back:\n%s", car.log())
	}
}

// The second bar under My car: the hard disk's free and total MB; unknown (0, 0) hides it.
func TestHardDiskSpaceReadsFreeAndTotal(t *testing.T) {
	if !strings.Contains(hddSpaceScript, "df /mnt/data ") {
		t.Fatal(hddSpaceScript)
	}
	free, total := spaceOf(shellFixture{dir: t.TempDir(), df: "/dev/hd0t177 277192672 96717032 180475640 35% /mnt/data/"}, hddSpaceScript)
	if free != 180475640/2/1024 || total != 277192672/2/1024 {
		t.Fatalf("free %d MB of %d MB", free, total)
	}
	if free, total := spaceOf(shellFixture{dir: t.TempDir(), df: "df: cannot stat"}, hddSpaceScript); free != 0 || total != 0 {
		t.Fatalf("an unreadable df gave %d of %d", free, total)
	}
}

// serveThemes publishes one iDrive version's signed list and its packs the way a release does.
func serveThemes(t *testing.T, key ed25519.PrivateKey, idrive string, packs map[string][]byte) (string, map[string][]byte) {
	t.Helper()
	list := themeList{Format: 1, IDrive: idrive, Themes: map[string]themeFile{}}
	served := map[string][]byte{}
	for name, data := range packs {
		list.Themes[name] = themeFile{sum(data), int64(len(data))}
		pack, _, _ := themeAssetNames(idrive, name)
		served[pack] = data
	}
	_, jsName, sigName := themeAssetNames(idrive, "")
	served[jsName], _ = json.Marshal(list)
	served[sigName] = ed25519.Sign(key, served[jsName])
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		data, ok := served[strings.TrimPrefix(r.URL.Path, "/")]
		if !ok {
			http.NotFound(w, r)
			return
		}
		w.Write(data)
	}))
	t.Cleanup(srv.Close)
	return srv.URL + "/", served
}

// Themes are signed downloads like the app files: the list's signature first, then each pack's size and hash.
func TestThemesAreCheckedDownloads(t *testing.T) {
	const idrive = "NBTevo_V20153I"
	key := usePackKey(t)
	pack := []byte("MTTHEME\x01 the vice pack")
	base, served := serveThemes(t, key, idrive, map[string][]byte{"vice": pack})
	store := filepath.Join(t.TempDir(), "v2.2.0")
	os.MkdirAll(filepath.Join(filepath.Dir(store), "v2.1.0", idrive), 0o755) // an older version's themes

	list, err := themesFor(client(), base, store, idrive)
	if err != nil || list.Themes["vice"].Size != int64(len(pack)) {
		t.Fatal(list, err)
	}
	if _, err := os.Stat(filepath.Join(filepath.Dir(store), "v2.1.0")); err == nil {
		t.Fatal("the older version's themes were kept")
	}
	var seen int64
	got, err := themePack(client(), base, store, idrive, "vice", list.Themes["vice"], func(done, _ int64) { seen = done })
	if err != nil || !bytes.Equal(got, pack) || seen != int64(len(pack)) {
		t.Fatal(err, seen)
	}
	// stored: both come back with the release gone
	if _, err := themesFor(client(), "http://127.0.0.1:1/", store, idrive); err != nil {
		t.Fatal(err)
	}
	if got, err := themePack(client(), "http://127.0.0.1:1/", store, idrive, "vice", list.Themes["vice"], nil); err != nil || !bytes.Equal(got, pack) {
		t.Fatal(err)
	}

	// a pack that is not the signed one is refused and not kept
	name, jsName, sigName := themeAssetNames(idrive, "vice")
	if name != "ID6-Theme-vice-NBTevo_V20153I.pack" || jsName != "ID6-Themes-NBTevo_V20153I.json" || sigName != jsName+".sig" {
		t.Fatal(name, jsName, sigName)
	}
	os.Remove(filepath.Join(store, idrive, name))
	served[name] = []byte("MTTHEME\x01 the vice pacK")
	if _, err := themePack(client(), base, store, idrive, "vice", list.Themes["vice"], nil); !errors.Is(err, errPackDamaged) {
		t.Fatal(err)
	}
	if left, _ := os.ReadDir(filepath.Join(store, idrive)); len(left) != 2 {
		t.Fatalf("a refused pack was kept: %v", left)
	}

	// a list signed by someone else, one for another iDrive version, and a version with no themes
	fresh := filepath.Join(t.TempDir(), "v2.2.0")
	served[sigName][0] ^= 1
	if _, err := themesFor(client(), base, fresh, idrive); !errors.Is(err, errPackSignature) {
		t.Fatal(err)
	}
	other, _ := serveThemes(t, key, "NBTevo_Y222921", map[string][]byte{"vice": pack})
	_ = other
	if _, err := verifyThemeList(mustList(t, "NBTevo_Y222921", pack), nil, idrive); !errors.Is(err, errPackSignature) {
		t.Fatal(err)
	}
	wrong := mustList(t, "NBTevo_Y222921", pack)
	if _, err := verifyThemeList(wrong, ed25519.Sign(key, wrong), idrive); !errors.Is(err, errPackDamaged) {
		t.Fatal(err)
	}
	if _, err := themesFor(client(), base, fresh, "NBTevo_N19114A"); themeErrorCode(err, "NBTevo_N19114A") != "notforversion" {
		t.Fatal(err)
	}
	// a version that has themes: the release cannot be read, which says nothing about the car (2026-12-29)
	if _, err := themesFor(client(), base, fresh, "NBTevo_W20204I"); themeErrorCode(err, "NBTevo_W20204I") != "github" {
		t.Fatal(themeErrorCode(err, "NBTevo_W20204I"))
	}
	// and an install says the same, not that this iDrive version has none
	for listError, want := range map[string]string{"github": "themedownload", "offline": "themedownload", "notforversion": "themenotlisted", "": "themenotlisted"} {
		code, vars := problemOf(themeMissing(listError))
		if code != want || (want == "themedownload" && vars["dl"] != listError) {
			t.Fatal(listError, code, vars)
		}
	}
	if _, err := themesFor(client(), base, fresh, ""); !errors.Is(err, errPackOff) {
		t.Fatal(err)
	}
}

func mustList(t *testing.T, idrive string, pack []byte) []byte {
	t.Helper()
	js, err := json.Marshal(themeList{Format: 1, IDrive: idrive, Themes: map[string]themeFile{"vice": {sum(pack), int64(len(pack))}}})
	if err != nil {
		t.Fatal(err)
	}
	return js
}

// Uninstalling Tools: the theme tool clears its unpacked theme too (--purge; an older tool answers 2 and gets the
// plain --off), and the packs on the hard disk go, in a writable window the script closes itself. A car without the
// hard disk or with a drive that will not open never stops the uninstall.
func TestMToolsUninstallClearsTheThemes(t *testing.T) {
	script := string(uninstallScript("/var/opt/hmi/data/ID5/tx", []plugin{mtoolsApp(t)}, true))
	purge := strings.Index(script, `"$theme" --off --purge --brand "${HMI_BRAND:-00}"`)
	fallback := strings.Index(script, "if test $code = 2; then")
	plain := strings.Index(script, `"$theme" --off --brand "${HMI_BRAND:-00}"`)
	packs := strings.Index(script, "if test -d /mnt/data/ID6Themes; then")
	move := strings.Index(script, `"$ops" move "$live" "$tx/removed-$app"`)
	if purge < 0 || !(purge < fallback && fallback < plain && plain < packs && packs < move) {
		t.Fatalf("order: purge %d, fallback %d, plain %d, packs %d, move %d", purge, fallback, plain, packs, move)
	}
	block := script[packs:move]
	block = block[:strings.Index(block, "\n        fi\n")]
	for _, want := range []string{"if ! test -w /mnt/data; then mount -u -o rw /mnt/data", "&& hdd_rw=1", "rm -r /mnt/data/ID6Themes",
		"if test $hdd_rw = 1; then mount -u -o ro /mnt/data"} {
		if !strings.Contains(block, want) {
			t.Fatalf("the theme pack removal lacks %q:\n%s", want, block)
		}
	}
	if strings.Contains(block, "fail ") || strings.Contains(block, "exit") {
		t.Fatalf("the hard disk must never stop the uninstall:\n%s", block)
	}
	guard := strings.LastIndex(script[:packs], `*" MTools "*)`)
	if guard < 0 || strings.Contains(script[guard:packs], "\nesac") {
		t.Fatal("the packs are only removed inside the MTools case")
	}
}

// The Apps page offers the themes on exactly the iDrive versions the release makes them for, and knows which are on the
// car already.
func TestTheAppsPageKnowsWhichCarsGetThemes(t *testing.T) {
	made, err := os.ReadFile("tools/make_theme_lists.py")
	if err != nil {
		t.Fatal(err)
	}
	var want []string
	for _, name := range regexp.MustCompile(`"(NBTevo_[A-Z0-9]+)"`).FindAllStringSubmatch(string(made), -1) {
		want = append(want, name[1])
	}
	slices.Sort(want)
	if len(want) != 13 || !slices.Equal(themeIDrives, want) {
		t.Fatalf("the release makes themes for\n%v\nthe page offers them on\n%v", want, themeIDrives)
	}
	car := newHddCar(t)
	if got := themesOnCar(car); len(got) != 0 {
		t.Fatal(got)
	}
	os.MkdirAll(car.path("hdd", "ID6Themes"), 0o755)
	os.WriteFile(car.path("hdd", "ID6Themes", "tokyo.pack"), []byte("x"), 0o644)
	if got := themesOnCar(car); !slices.Equal(got, []string{"tokyo"}) {
		t.Fatal(got)
	}
}
