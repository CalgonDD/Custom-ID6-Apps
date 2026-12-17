package main

import (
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
	old := themeFiles
	defer func() { themeFiles = old }()
	themeFiles = append(themeFiles[:0:0], old...)
	for i, f := range themeFiles {
		themeFiles[i].known = []string{digest([]byte(themeCarFiles()[f.path]))}
	}
	if files, missing, supported := fetchThemeFiles(&themeCar{files: themeCarFiles()}); !supported || files != nil || missing != nil {
		t.Fatalf("supported %v, %d files, missing %v", supported, len(files), missing)
	}
}

// The checksums that decide it are the theme tool's own.
func TestThemeFilesKnowWhatTheThemeToolKnows(t *testing.T) {
	src, err := os.ReadFile("native/mtools/src/theme_tool.c")
	if err != nil {
		t.Fatal(err)
	}
	sums := regexp.MustCompile(`"([0-9a-f]{64})"`).FindAllStringSubmatch(string(src), -1)
	known := append(append([]string{}, themeFiles[0].known...), themeFiles[1].known...)
	if len(sums) != len(known) {
		t.Fatalf("the theme tool knows %d files, the installer %d", len(sums), len(known))
	}
	for _, s := range sums {
		if !strings.Contains(strings.Join(known, " "), s[1]) {
			t.Errorf("the installer does not know %s", s[1])
		}
	}
}

func TestDiagnosticsPullSavesTheThemeFiles(t *testing.T) {
	home := t.TempDir()
	t.Setenv("USERPROFILE", home)
	t.Setenv("HOME", home)
	t.Setenv("AppData", t.TempDir())
	summary, _, err := gatherDiagnostics(&themeCar{files: themeCarFiles()}, diagChoice{sections: map[string]bool{"system": true}}, func(string) {})
	if err != nil {
		t.Fatal(err)
	}
	saved, _ := filepath.Glob(filepath.Join(home, "Desktop", "*", "theme", "*"))
	if len(saved) != 5 || !strings.Contains(summary, "M theme") {
		t.Fatalf("saved %v\n%s", saved, summary)
	}
}
