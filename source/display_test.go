package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Every app's own XML: its preview card is the same on every screen size, and its other pages still scale.
func TestEveryAppKeepsItsPreviewCardSize(t *testing.T) {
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
		for _, p := range []panel{{1440, 540}, {1920, 720}, {800, 480}} {
			got := scaleLayout(xml, name, p)
			if string(card.Find(got)) != string(card.Find(xml)) {
				t.Errorf("%s on %v: preview card changed", name, p)
			}
			if string(got) == string(xml) {
				t.Errorf("%s on %v: nothing else was scaled", name, p)
			}
		}
	}
}

// GitHub issue 6 (2026-12-10, 2019 750Li, 1440x540): the iDrive list's hover preview card ran off its box, the
// right of "M CODES" and the bottom cut. iDrive's preview box on that screen is no larger than on 1280x480, so the
// card (the hmiState a StatePreview model names) keeps its 549x484; the app's own pages are still scaled.
func TestScaleLayoutKeepsThePreviewCardSize(t *testing.T) {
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
			for _, want := range []string{`<property id="9" value="549"`, `<property id="10" value="484"`,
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
