package main

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io/fs"
	"path"
)

const shiftRedlineModel = 77
const shiftRedlineBase = 56030

// Both installation and the on-disk theme catalogue use appFiles.
func mshiftExtendedFiles(app, asset string, top int, files map[string][]byte, lang appLanguage) error {
	if (app != "MShift" && app != "MApps") || (top != 0 && top != 8000) {
		return nil
	}
	const extra = "MShift_extended.pak"
	base := looksDir + app + "/"
	if _, err := fs.Stat(bundled, base+"Current/"+extra); errors.Is(err, fs.ErrNotExist) {
		return nil // an older signed payload
	} else if err != nil {
		return err
	}
	look := "Current"
	if path.Dir(asset) != "payload/"+app {
		look = path.Base(path.Dir(asset))
	}
	patch, err := fs.ReadFile(bundled, base+look+"/"+extra)
	if err != nil {
		return err
	}
	pack := path.Base(asset)
	screen, err := addShiftPictures(files[pack], patch)
	if err != nil {
		return fmt.Errorf("%s %s extended dial: %w", app, look, err)
	}
	page, err := extendShiftXML(files[app+".xml"], app, lang.table)
	if err != nil {
		return err
	}
	files[pack], files[app+".xml"] = screen, page
	files["MShift-extended"] = []byte("1\n")
	return nil
}

// Match the action and component IDs, which are stable even when the labels have been translated.
func extendShiftXML(page []byte, app string, language map[string]string) ([]byte, error) {
	offset := 0
	if app == "MApps" {
		offset = 6000
	}
	action := []byte(fmt.Sprintf("<raAction id=\"%d\" />", offset+95))
	last := []byte(fmt.Sprintf("<button id=\"%d\" action=\"%d\" text=\"", offset+316, offset+95))
	first := []byte(fmt.Sprintf("<button id=\"%d\" action=\"%d\" text=\"", offset+301, offset+80))
	after := []byte(fmt.Sprintf("<hmiState id=\"%d\" ", offset+102))
	if bytes.Count(page, action) != 1 || bytes.Count(page, last) != 1 || bytes.Count(page, first) != 1 || bytes.Count(page, after) != 1 {
		return nil, fmt.Errorf("%s has an unexpected shift-point menu", app)
	}
	translate := func(label string) string {
		if text := language[label]; text != "" {
			return xmlEscaper.Replace(text)
		}
		return label
	}
	// Use the existing translated 7,000 RPM label as the pattern when it contains Western digits.
	// New language packs can translate the new strings individually.
	tail := bytes.Index(page, last) + len(last)
	end := bytes.Index(page[tail:], []byte("\" />"))
	if end < 0 {
		return nil, fmt.Errorf("%s has a malformed shift-point label", app)
	}
	label := string(page[tail : tail+end])
	rpmText := func(rpm int) string {
		english := thousands(rpm) + " RPM"
		if text := language[english]; text != "" {
			return xmlEscaper.Replace(text)
		}
		for _, pattern := range []string{"7,000", "7.000", "7 000", "7\u00a0000", "7\u202f000", "7000"} {
			if pos := bytes.Index([]byte(label), []byte(pattern)); pos >= 0 {
				number := fmt.Sprint(rpm)
				sep := pattern[1 : len(pattern)-3]
				return label[:pos] + number[:1] + sep + number[1:] + label[pos+len(pattern):]
			}
		}
		return english
	}
	actions := append([]byte(nil), action...)
	actions = fmt.Appendf(actions, "\n      <hmiAction id=\"%d\" target=\"%d\" />", offset+47, offset+103)
	var buttons []byte
	for i := range 10 {
		actions = fmt.Appendf(actions, "\n      <raAction id=\"%d\" />", offset+120+i)
		buttons = fmt.Appendf(buttons, "\n          <button id=\"%d\" action=\"%d\" text=\"%s\" />", offset+330+i, offset+120+i, rpmText(7100+100*i))
	}
	title := translate("Display redline")
	submenu := fmt.Appendf(nil, "<hmiState id=\"%d\" parentId=\"%d\" text=\"%s\">\n        <components>\n", offset+103, offset+101, title)
	for i := range 11 {
		actions = fmt.Appendf(actions, "\n      <raAction id=\"%d\" />", offset+130+i)
		submenu = fmt.Appendf(submenu, "          <button id=\"%d\" action=\"%d\" text=\"%s\" />\n", offset+351+i, offset+130+i, rpmText(7000+100*i))
	}
	submenu = append(submenu, "        </components>\n      </hmiState>\n      "...)
	page = append(append(append([]byte(nil), page[:tail+end+4]...), buttons...), page[tail+end+4:]...)
	page = bytes.Replace(page, action, actions, 1)
	link := fmt.Appendf(nil, "<button id=\"%d\" action=\"%d\" text=\"%s\" />\n          ", offset+350, offset+47, title)
	page = bytes.Replace(page, first, append(link, first...), 1)
	return bytes.Replace(page, after, append(submenu, after...), 1), nil
}

// Add the theme's extra records to an already composed pack without decoding or replacing stock pictures.
func addShiftPictures(pack, patch []byte) ([]byte, error) {
	words, tail, footer, index, err := packPictures(pack)
	if err != nil {
		return nil, err
	}
	extra, _, _, extraIndex, err := packPictures(patch)
	if err != nil {
		return nil, err
	}
	oldComps, newComps := 6+5*int(words[3]), 6+5*int(extra[3])
	oldFirst, newFirst := oldComps+2*int(words[4]), newComps+2*int(extra[4])
	if oldFirst > tail || newFirst > len(extra) || extra[4] != 1 || extra[newComps] != shiftRedlineModel {
		return nil, fmt.Errorf("unexpected MShift pack layout")
	}
	seen := map[uint32]bool{}
	for _, e := range index {
		seen[e[0]] = true
	}
	for _, e := range extraIndex {
		if seen[e[0]] {
			return nil, fmt.Errorf("picture %d is already allocated", e[0])
		}
		seen[e[0]] = true
	}
	for i := oldComps; i < oldFirst; i += 2 {
		if words[i] == shiftRedlineModel {
			return nil, fmt.Errorf("redline model is already allocated")
		}
	}
	out := append([]uint32(nil), words[:6]...)
	out[3] += extra[3]
	out[4]++
	out[5] += extra[5]
	out = append(out, words[6:oldComps]...)
	out = append(out, extra[6:newComps]...)
	out = append(out, words[oldComps:oldFirst]...)
	out = append(out, shiftRedlineModel, shiftRedlineBase+10)
	entries := make([]uint32, 0, 7*(len(index)+len(extraIndex)))
	add := func(src []uint32, e []uint32) {
		entries = append(entries, e[:5]...)
		entries = append(entries, uint32(len(out)), e[6])
		out = append(out, src[e[5]:e[5]+e[6]]...)
	}
	for _, e := range index {
		add(words, e)
	}
	for _, e := range extraIndex {
		add(extra, e)
	}
	newTail := uint32(len(out))
	out = append(out, words[tail:footer]...)
	newFooter := uint32(len(out))
	out = append(out, entries...)
	out = append(out, newTail, newFooter, uint32(len(index)+len(extraIndex)), packIndexMagic)
	return binary.Append(nil, binary.LittleEndian, out)
}
