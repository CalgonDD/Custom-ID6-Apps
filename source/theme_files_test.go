package main

import (
	"archive/zip"
	"errors"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// themeCar answers `cat` from files and everything else with a fixed listing.
type themeCar struct {
	files map[string]string
	cmds  []string
}

func (c *themeCar) run(cmd string, in []byte, limit int) ([]byte, error) {
	return c.runLong(cmd, in, limit)
}
func (c *themeCar) runLong(cmd string, _ []byte, _ int) ([]byte, error) {
	c.cmds = append(c.cmds, cmd)
	if p, ok := strings.CutPrefix(cmd, "cat "); ok {
		if text, ok := c.files[p]; ok {
			return []byte(text), nil
		}
		return nil, errors.New("no such file")
	}
	return []byte("listing"), nil
}

func themeCarFiles() map[string]string {
	return map[string]string{
		"/fs/sda0/opt/hmi/ID5/lib/libhmicoding.so":                       "library",
		"/fs/sda0/opt/hmi/ID5/data/ro/bmwm/widget/variantregistry.pbvar": "M list",
		"/fs/sda0/opt/hmi/ID5/data/ro/bmw/widget/variantregistry.pbvar":  "normal list",
		"/opt/sys/etc/nbt_version.txt":                                   "NBTevo_Y22292I",
	}
}

func TestThemeFilesSavedWholeWhenMToolsCannotChangeTheTheme(t *testing.T) {
	car := &themeCar{files: themeCarFiles()}
	files, missing, supported := fetchThemeFiles(car)
	if supported || len(missing) != 0 {
		t.Fatalf("supported %v, missing %v", supported, missing)
	}
	for name, want := range map[string]string{"libhmicoding.so": "library", "bmwm-variantregistry.pbvar": "M list",
		"bmw-variantregistry.pbvar": "normal list", "nbt_version.txt": "NBTevo_Y22292I", "bmwm-folder.txt": "listing"} {
		if string(files[name]) != want {
			t.Errorf("%s = %q, want %q", name, files[name], want)
		}
	}
	for _, c := range car.cmds {
		if !strings.HasPrefix(c, "cat ") && !strings.HasPrefix(c, "ls ") {
			t.Errorf("not read-only: %q", c)
		}
	}
	// One missing file never hides the others.
	delete(car.files, "/fs/sda0/opt/hmi/ID5/data/ro/bmw/widget/variantregistry.pbvar")
	files, missing, supported = fetchThemeFiles(car)
	if supported || len(missing) != 1 || missing[0] != "bmw-variantregistry.pbvar" || files["libhmicoding.so"] == nil {
		t.Fatalf("supported %v, missing %v, files %d", supported, missing, len(files))
	}
}

func TestThemeFilesNotSavedOnASupportedCar(t *testing.T) {
	old := themeVersions
	defer func() { themeVersions = old }()
	sum := func(text string) string { return digest([]byte(text)) }
	themeVersions = []themeVersion{{sum("other library"), sum("other M library"), sum("long list"), sum("other list")},
		{sum("library"), sum("M library"), sum("long list"), sum("normal list")}}
	oldM := themeMList
	defer func() { themeMList = oldM }()
	themeMList = sum("M list")
	car := themeCarFiles()
	if files, missing, supported := fetchThemeFiles(&themeCar{files: car}); !supported || files != nil || missing != nil {
		t.Fatalf("supported %v, %d files, missing %v", supported, len(files), missing)
	}
	// One version's library with another version's list: the theme tool refuses it, so the files are needed.
	car["/fs/sda0/opt/hmi/ID5/data/ro/bmw/widget/variantregistry.pbvar"] = "other list"
	if files, _, supported := fetchThemeFiles(&themeCar{files: car}); supported || len(files) != 5 {
		t.Fatalf("mixed versions: supported %v, %d files", supported, len(files))
	}
}

// The versions are the theme tool's own.
func TestThemeFilesKnowWhatTheThemeToolKnows(t *testing.T) {
	src, err := os.ReadFile("native/mtools/src/theme_tool.c")
	if err != nil {
		t.Fatal(err)
	}
	var want, got []string
	for _, s := range regexp.MustCompile(`"([0-9a-f]{64})"`).FindAllStringSubmatch(string(src), -1) {
		want = append(want, s[1])
	}
	got = append(got, themeMList)
	for _, v := range themeVersions {
		got = append(got, v.library, v.libraryM, v.longList)
		if old := themeOldMLists[v.library]; old != "" {
			got = append(got, old)
		}
	}
	if strings.Join(got, " ") != strings.Join(want, " ") {
		t.Fatalf("the theme tool knows\n%s\nthe installer\n%s", strings.Join(want, "\n"), strings.Join(got, "\n"))
	}
}

func TestDiagnosticsPullSavesTheThemeFiles(t *testing.T) {
	home := t.TempDir()
	t.Setenv("USERPROFILE", home)
	t.Setenv("HOME", home)
	t.Setenv("AppData", t.TempDir())
	file, summary, err := gatherDiagnostics(&themeCar{files: themeCarFiles()}, diagChoice{sections: map[string]bool{"system": true}}, func(string) {})
	if err != nil {
		t.Fatal(err)
	}
	z, err := zip.OpenReader(file)
	if err != nil {
		t.Fatal(err)
	}
	defer z.Close()
	var saved []string
	for _, f := range z.File {
		if strings.HasPrefix(f.Name, "theme/") && !strings.HasSuffix(f.Name, "/") {
			saved = append(saved, f.Name)
		}
	}
	if left, _ := os.ReadDir(filepath.Join(home, "Desktop")); len(left) != 1 {
		t.Fatalf("one file to send, not %v", left)
	}
	if len(saved) != 5 || !strings.Contains(summary, "M theme") {
		t.Fatalf("saved %v\n%s", saved, summary)
	}
}
