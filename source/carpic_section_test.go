package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Issue 29: a pull must show what MTools' picture tool decides from: the model, iDrive's car picture list entries
// (file and car codes only) and whether each picture file is there, plus MTools' own backups.
func TestCarPictureSectionShowsWhatMToolsDecidesFrom(t *testing.T) {
	sh, err := exec.LookPath("sh")
	if err != nil {
		t.Skip("no sh")
	}
	var section diagSection
	for _, s := range diagSections {
		if s.key == "carpic" {
			section = s
		}
	}
	if section.key == "" {
		t.Fatal("no carpic section in Pull diagnostics")
	}
	sys, varOpt := t.TempDir(), t.TempDir()
	write := func(path, text string) {
		t.Helper()
		if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	const hero = "Domains/Main/Heroes/hero_myvehicle_"
	bundle := func(dir, png, flags string) string {
		return "resourcebundle {\n  contextresource {\n    file: \"bmw/id6l/assetDB/" + hero + dir + "/widget.pbw\"\n" +
			"    gid {\n      id: \"START_MAIN_PADS_MYV_SIMPLEBC_GRAPHIC\"\n    }\n  }\n" +
			"  resources {\n    file: \"bmw/id6l/assetDB/" + hero + dir + "/" + png + "\"\n  }\n" + flags + "}\n"
	}
	list := "resourcebundle {\n  contextresource {\n    file: \"common/x/widget.pbw\"\n  }\n" +
		"  resources {\n    file: \"common/x/hero_meinfahrzeug_f6.png\"\n  }\n  variantFlag {\n    value: 1347\n  }\n}\n" +
		bundle("F30", "id6hero_f30.png", "  variantFlag {\n    operation: TEVariantFlagOperation_Or\n    operand1 {\n      value: 1360\n    }\n    operand2 {\n      value: 1377\n    }\n  }\n") +
		bundle("G30", "id6_main_g30_hero.png", "  orNotVariantFlag {\n    value: 1360\n  }\n")
	ro := filepath.Join(sys, "opt/hmi/ID5/data/ro")
	write(filepath.Join(ro, "bmw/id6l/assetDB/resources.ptr"), list)
	write(filepath.Join(ro, "bmw/id6l/assetDB", hero+"F30/id6hero_f30.png"), "png")
	write(filepath.Join(varOpt, "conn/carplay/carplay.ini"), "[x]\nModel=F80\n")
	write(filepath.Join(varOpt, "hmi/data/ID5/MTools-picture/factory_bmw_F80.png"), "png")

	script := strings.ReplaceAll(strings.ReplaceAll(section.script, "/fs/sda0", testShellPath(sys)), "/var/opt", testShellPath(varOpt))
	out, err := exec.Command(sh, "-c", script).CombinedOutput()
	if err != nil {
		t.Fatalf("section failed: %v\n%s", err, out)
	}
	text := string(out)
	for _, want := range []string{"Model=F80", hero + "F30/id6hero_f30.png", "value: 1377", "orNotVariantFlag",
		"present: bmw/id6l/assetDB/" + hero + "F30/id6hero_f30.png", "missing: bmw/id6l/assetDB/" + hero + "G30/id6_main_g30_hero.png",
		"factory_bmw_F80.png"} {
		if !strings.Contains(text, want) {
			t.Errorf("section output lacks %q:\n%s", want, text)
		}
	}
	if strings.Contains(text, "hero_meinfahrzeug_f6") || strings.Contains(text, "value: 1347") {
		t.Errorf("section copies picture list entries that aren't car pictures:\n%s", text)
	}
}
