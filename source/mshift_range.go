package main

import (
	"bytes"
	"fmt"
	"io/fs"
)

// MShift's rev range (owner 2026-12-22: "people have different RPM ranges"): the top of the rev dial the installer
// offers, with the first of its 16 shift points (100 RPM apart). 8000 is MShift as built; the others swap in the
// pictures drawn for that range (a pictures-only pack beside the look, as look_pictures.go's patches; without M the
// look's -noM folder adds what differs there), the shift-point list of the settings page, and MShift-rev-range, the
// file the app reads its range from (native/src/shift_range.h). The same table: native/tools/make_mshift_art.py RANGES.
var mshiftRevRanges = []int{5000, 6000, 7000, 8000}

func mshiftFirstShiftPoint(top int) int {
	return map[int]int{5000: 3000, 6000: 4000, 7000: 5000, 8000: 5500}[top]
}

func thousands(n int) string { return fmt.Sprintf("%d,%03d", n/1000, n%1000) }

// mshiftRangeFiles changes MShift's files (and M Apps' MShift part) for the chosen rev range; top 0 or 8000 and other
// apps are left as they are. It runs after the look's files are in place, so the pack it swaps in is that look's.
// With a language the range's pictures get that language's words ("SHIFT AT 3,000"...) first, as the 8,000 pack got them.
func mshiftRangeFiles(app, look string, noM bool, top int, files map[string][]byte, lang appLanguage) error {
	pack := map[string]string{"MShift": "MShift_screen.pak", "MApps": "MApps_MShift_screen.pak"}[app]
	if pack == "" || top == 0 || top == 8000 {
		return nil
	}
	first := mshiftFirstShiftPoint(top)
	if first == 0 {
		return fmt.Errorf("unknown MShift rev range: %d (this installer has %v)", top, mshiftRevRanges)
	}
	ranged := fmt.Sprintf("%s_%d.pak", pack[:len(pack)-len(".pak")], top)
	dir := looksDir + app + "/Current"
	if customLook(look) { // MShift's look, or M Apps in a look (native/tools/make_mapps_looks.py)
		dir = looksDir + app + "/" + look
	}
	from := dir + "/" + ranged
	data := files[pack]
	for _, path := range []string{from, dir + "-noM/" + ranged} {
		part, err := fs.ReadFile(bundled, path)
		if path != from && (!noM || err != nil) {
			break // without M: that look's -noM folder adds what differs there, when it has the range
		}
		if err == nil {
			if part, err = langPart(lang, path, lang.pictures[path], part, langPictures); err != nil {
				return langMismatch(app, pack, lang, err)
			}
			data, err = swapPictures(data, part)
		}
		if err != nil {
			return because("badinstaller", fmt.Errorf("MShift's 0-%s RPM dial is missing from this installer or damaged (%s: %w); download the installer again", thousands(top), path, err))
		}
	}
	page := files[app+".xml"]
	for i := 0; i < 16; i++ { // upwards: a new number is always below the one it replaces, so none is changed twice
		was := []byte(`text="` + thousands(5500+100*i) + ` RPM"`)
		if bytes.Count(page, was) != 1 {
			return because("badinstaller", fmt.Errorf("%s: the shift point %s RPM is not on its settings page in this installer; download the installer again", app, thousands(5500+100*i)))
		}
		page = bytes.Replace(page, was, []byte(`text="`+thousands(first+100*i)+` RPM"`), 1)
	}
	files[pack], files[app+".xml"] = data, page
	files["MShift-rev-range"] = []byte(fmt.Sprintf("%d\n", top))
	return nil
}
