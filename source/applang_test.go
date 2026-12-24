package main

import (
	"encoding/binary"
	"maps"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// App languages (2026-12-21): the car's language file (native/src/lang.h) read back, and the apps' menus translated
// from it at install time.
func TestLangTableReadsTheCarFile(t *testing.T) {
	good := []byte("ID6LANG1 de\nOil temp\x00\xc3\x96ltemp.\x00Speed\x00Tempo\x00")
	code, table, err := langTable(good)
	if err != nil || code != "de" || table["Oil temp"] != "Öltemp." || table["Speed"] != "Tempo" || len(table) != 2 {
		t.Fatalf("got %q %v %v", code, table, err)
	}
	for name, bad := range map[string]string{
		"unsorted":   "ID6LANG1 de\nSpeed\x00Tempo\x00Oil temp\x00x\x00",
		"doubled":    "ID6LANG1 de\nSpeed\x00a\x00Speed\x00b\x00",
		"cut":        "ID6LANG1 de\nSpeed\x00Tem",
		"odd":        "ID6LANG1 de\nSpeed\x00",
		"bad header": "ID6LANG2 de\nSpeed\x00Tempo\x00",
		"bad code":   "ID6LANG1 ../x\nSpeed\x00Tempo\x00",
	} {
		if _, _, err := langTable([]byte(bad)); err == nil {
			t.Errorf("%s: accepted", name)
		}
	}
}

func TestTranslateXMLOnlyChangesTexts(t *testing.T) {
	xml := "<a text=\"Gauge style\" id=\"Gauge style\"/>\r\n<b text=\"MBoost\"/><c text=\"Tom &amp; Jerry\"/><d text=\"Unknown\"/>"
	out := string(translateXML([]byte(xml), map[string]string{"Gauge style": "Anzeige \"Stil\" <1>", "Tom & Jerry": "T & J"}))
	want := "<a text=\"Anzeige &quot;Stil&quot; &lt;1&gt;\" id=\"Gauge style\"/>\r\n<b text=\"MBoost\"/><c text=\"T &amp; J\"/><d text=\"Unknown\"/>"
	if out != want {
		t.Fatalf("got\n%s\nwant\n%s", out, want)
	}
	if strings.Contains(string(translateXML([]byte(xml), nil)), "Anzeige") {
		t.Fatal("English changed")
	}
}

// tinyPack is an indexed version-2 screen file with no pictures and one font (id 7) holding 'A'.
func tinyPack() []byte {
	w := []uint32{packMagic, 2, 0xFF000000, 0, 0, 0, // header, no components/models/pictures
		0, 0, 1, 7, 1, 'A', 5, 0, 0, 1, 1, 1, 0, 1, 0xFF000000} // no map, no texts, font 7: 'A'
	return binary.LittleEndian.AppendUint32(binary.LittleEndian.AppendUint32(binary.LittleEndian.AppendUint32(
		binary.LittleEndian.AppendUint32(u32bytes(w), 6), uint32(len(w))), 0), packIndexMagic)
}

func u32bytes(w []uint32) []byte {
	out, _ := binary.Append(nil, binary.LittleEndian, w)
	return out
}

func fontCodes(t *testing.T, pack []byte) map[uint32][]uint32 {
	words, tail, end, _, err := packPictures(pack)
	if err != nil {
		t.Fatal(err)
	}
	fonts, _, _, err := packFonts(words[tail:end])
	if err != nil {
		t.Fatal(err)
	}
	out := map[uint32][]uint32{}
	for _, f := range fonts {
		for _, g := range f.glyphs {
			out[f.id] = append(out[f.id], g[0])
		}
	}
	return out
}

func TestAddLettersPutsTheLanguagesLettersInItsFonts(t *testing.T) {
	letters := u32bytes([]uint32{lettersMagic, 1, 1, 7, 1, 0xC4, 6, 0, 0, 1, 1, 1, 0, 1, 0xFF000000}) // font 7 gets Ä
	out, err := addLetters(tinyPack(), letters)
	if err != nil {
		t.Fatal(err)
	}
	if got := fontCodes(t, out); len(got[7]) != 2 || got[7][0] != 'A' || got[7][1] != 0xC4 {
		t.Fatalf("font 7 has %v", got[7])
	}
	for name, bad := range map[string][]uint32{
		"unknown font": {lettersMagic, 1, 1, 9, 1, 0xC4, 6, 0, 0, 1, 1, 1, 0, 1, 0xFF000000},
		"cut picture":  {lettersMagic, 1, 1, 7, 1, 0xC4, 6, 0, 0, 1, 1, 1, 0, 5},
		"not letters":  {packMagic, 1, 0},
		"too many":     {lettersMagic, 1, 1, 7, 1024},
	} {
		if _, err := addLetters(tinyPack(), u32bytes(bad)); err == nil {
			t.Errorf("%s: accepted", name)
		}
	}
}

// MHDLive's screen files have no fonts (its letters are pictures of its own, native/src/mhd_view.h): the letters
// become their font 1, and a version-1 file becomes version 2 to carry them.
func TestAddLettersGivesMHDLiveItsFirstFont(t *testing.T) {
	for _, version := range []uint32{1, 2} {
		w := []uint32{packMagic, version, 0xFF000000, 0, 0, 0}
		pack := binary.LittleEndian.AppendUint32(binary.LittleEndian.AppendUint32(binary.LittleEndian.AppendUint32(
			binary.LittleEndian.AppendUint32(u32bytes(w), 6), 6), 0), packIndexMagic)
		out, err := addLetters(pack, u32bytes([]uint32{lettersMagic, 1, 1, 1, 1, 0xC4, 6, 0, 0, 1, 1, 1, 0, 1, 0xFF000000}))
		if err != nil {
			t.Fatal(version, err)
		}
		if got := fontCodes(t, out); len(got[1]) != 1 || got[1][0] != 0xC4 || binary.LittleEndian.Uint32(out[4:]) != 2 {
			t.Fatalf("version %d: fonts %v", version, got)
		}
	}
}

// 2026-12-22: the looks' "last 8 seconds" graphs follow the fonts (native/src/dash_view.h); the letters go into the
// fonts and the graphs stay after them, as they were.
func TestLettersKeepTheLooksGraphs(t *testing.T) {
	graph := []uint32{1, 3, 0, 55000, 10, 25, 100, 200, 300, 80, 0xFFFFFFFF, 0x40FFFFFF} // one graph: count, then 11 words
	w := []uint32{packMagic, 2, 0xFF000000, 0, 0, 1, 100, 0, 0, 0, 0}
	tail := len(w)
	w = append(w, 0, 0, 1, 7, 1, 'A', 5, 0, 0, 1, 1, 1, 0, 1, 0xFF000000)
	w = append(w, graph...)
	end := len(w)
	w = append(w, 1, 0, 0, 1, 1, 6, 5, uint32(tail), uint32(end), 1, packIndexMagic)
	out, err := addLetters(u32bytes(w), testLetters)
	if err != nil {
		t.Fatal(err)
	}
	if got := fontCodes(t, out); len(got[7]) != 2 || got[7][1] != 0xC4 {
		t.Fatalf("letters: %v", got)
	}
	words, tail2, end2, _, err := packPictures(out)
	if err != nil || !slices.Equal(words[end2-len(graph):end2], graph) {
		t.Fatalf("graphs lost: %v %v", words[tail2:end2], err)
	}
}

// The page's language list, the names used in messages and the page's text files are the same languages.
func TestTheLanguageListsMatch(t *testing.T) {
	page, err := os.ReadFile("web/app.js")
	if err != nil {
		t.Fatal(err)
	}
	listed := map[string]string{}
	for _, m := range regexp.MustCompile(`\{ code: "([\w-]+)", name: "([^"]+)" \}`).FindAllSubmatch(page, -1) {
		listed[string(m[1])] = string(m[2])
	}
	if !maps.Equal(listed, appLanguageNames) {
		t.Errorf("web/app.js lists %v, appLanguageNames %v", listed, appLanguageNames)
	}
	files, _ := filepath.Glob("web/i18n/*.json")
	if len(files) != len(listed) {
		t.Errorf("%d text files for %d languages", len(files), len(listed))
	}
	for code := range listed {
		if _, err := os.Stat("web/i18n/" + code + ".json"); err != nil {
			t.Error(err)
		}
	}
}
