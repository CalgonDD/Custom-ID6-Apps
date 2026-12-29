package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"testing"
)

// Every app's own XML: its preview card is 379x334 on every screen, and its other pages still scale.
func TestEveryAppFitsItsPreviewCard(t *testing.T) {
	files, _ := filepath.Glob(filepath.Join("native", "plugin", "*.xml"))
	if len(files) < 13 {
		t.Fatalf("only %d app XML files", len(files))
	}
	for _, file := range files {
		name := strings.TrimSuffix(filepath.Base(file), ".xml")
		xml, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		m := previewState.FindSubmatch(xml)
		if m == nil {
			t.Errorf("%s: no preview card", name)
			continue
		}
		card := regexp.MustCompile(`(?s)<hmiState id="` + string(m[1]) + `"[^>]*>.*?</hmiState>`)
		for _, p := range []panel{{1440, 540}, {1920, 720}, {800, 480}, {1280, 480}} {
			got := scaleLayout(xml, name, p)
			want := strings.ReplaceAll(strings.ReplaceAll(string(card.Find(xml)), `id="9" value="549"`, `id="9" value="379"`),
				`id="10" value="484"`, `id="10" value="334"`)
			if string(card.Find(got)) != want {
				t.Errorf("%s on %v: preview card is\n%s\nwant\n%s", name, p, card.Find(got), want)
			}
			if p == (panel{1280, 480}) {
				if string(card.ReplaceAll(got, nil)) != string(card.ReplaceAll(xml, nil)) {
					t.Errorf("%s on 1280x480: something besides the preview card changed", name)
				}
			} else if string(got) == string(xml) {
				t.Errorf("%s on %v: nothing else was scaled", name, p)
			}
		}
	}
}

// GitHub issue 6 (2026-12-10, 2019 750Li, 1440x540): the iDrive list's hover preview card ran off the screen.
// Scaled up (v1.7.0) "M CODES" was cut; kept at 549x484 (v1.7.1) "SERVICE" still lost its last letter. In a
// photo of it the card starts about 1076 px across and iDrive draws it at about 0.83, so about 364 px are left. On wider
// screens the card was 0.76 of its size (417x368). GitHub issue 19 (2026-12-11, 440i NBTevo_Y, 1280x480): the list's
// preview area there is only about 390 px wide, so "STROBE" was cut. Now the card is 0.69 (379x334) on every screen.
func TestScaleLayoutFitsThePreviewCard(t *testing.T) {
	xml := `<models>
      <raPreviewModel id="120" modelType="StatePreview" previewState="106" />
    </models>
    <hmiStates>
      <hmiState id="100" text="MCodes">
        <components>
          <image id="299" model="126">
            <properties>
              <property id="20" value="0" />
              <property id="21" value="0" />
              <property id="9" value="1280" />
              <property id="10" value="480" />
            </properties>
          </image>
        </components>
      </hmiState>
      <hmiState id="106" text="MCodes">
        <components>
          <image id="260" model="121">
            <properties>
              <property id="3" value="true" />
              <property id="9" value="549" />
              <property id="10" value="484" />
              <property id="20" value="0" />
              <property id="21" value="0" />
            </properties>
          </image>
        </components>
      </hmiState>
    </hmiStates>`
	for _, name := range []string{"MCodes", "MTemps"} {
		for _, p := range []panel{{1440, 540}, {1920, 720}, {800, 480}} {
			got := string(scaleLayout([]byte(xml), name, p))
			preview := got[strings.Index(got, `<hmiState id="106"`):]
			page := got[strings.Index(got, `<hmiState id="100"`):strings.Index(got, `<hmiState id="106"`)]
			width, height := "379", "334"
			for _, want := range []string{`<property id="9" value="` + width + `"`, `<property id="10" value="` + height + `"`,
				`<property id="20" value="0"`, `<property id="21" value="0"`} {
				if !strings.Contains(preview, want) {
					t.Errorf("%s on %v: preview card changed, want %s in\n%s", name, p, want, preview)
				}
			}
			if strings.Contains(page, `<property id="9" value="1280"`) && p.width != 1280 {
				t.Errorf("%s on %v: the page itself was not scaled:\n%s", name, p, page)
			}
		}
	}
}

// Touch pressed the wrong button while the knob was right (MTools' effects list): every app's screen program puts its
// 1280x480 picture as large as fits, never stretched, centred (native/src/screen_layer.h sl_fit_region), but only four
// apps' pages were fitted that way; the rest were stretched, so on a screen that is not 8:3 their touch areas were
// not on the drawn buttons. Every page with a picture must sit on the picture, on every screen.
func TestEveryAppsTouchAreasSitOnItsPicture(t *testing.T) {
	files, _ := filepath.Glob(filepath.Join("native", "plugin", "*.xml"))
	for _, file := range files {
		name := strings.TrimSuffix(filepath.Base(file), ".xml")
		if name == "Airplay" { // no screen_layer picture and no touch areas
			continue
		}
		xml, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		card := regexp.MustCompile(`(?s)<hmiState id="` + string(previewState.FindSubmatch(xml)[1]) + `"[^>]*>.*?</hmiState>`)
		for _, p := range []panel{{1440, 540}, {1920, 720}, {800, 480}, {1024, 480}, {1280, 480}} {
			// sl_fit_region's arithmetic
			fw, fh := min(p.width, p.height*1280/480), min(p.height, p.width*480/1280)
			fx, fy := (p.width-fw)/2, (p.height-fh)/2
			want := position.ReplaceAllStringFunc(string(card.ReplaceAll(xml, nil)), func(s string) string {
				m := position.FindStringSubmatch(s)
				v, _ := strconv.Atoi(m[2])
				switch m[1] {
				case "9":
					v = (v*fw + 640) / 1280
				case "20":
					v = (v*fw+640)/1280 + fx
				case "10":
					v = (v*fh + 240) / 480
				case "21":
					v = (v*fh+240)/480 + fy
				}
				return `<property id="` + m[1] + `" value="` + strconv.Itoa(v) + `"`
			})
			if got := string(card.ReplaceAll(scaleLayout(xml, name, p), nil)); got != want {
				t.Errorf("%s on %v: its touch areas are not where its picture is drawn (%d,%d %dx%d)", name, p, fx, fy, fw, fh)
			}
		}
	}
}
