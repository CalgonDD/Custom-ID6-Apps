package main

// App languages (2026-12-21, docs/superpowers/specs/2026-12-21-app-languages-design.md): the apps' words in the
// language picked in the installer. English is built in; each other language is its own download. Its car file,
// ID6-lang.bin (native/tools/make_lang.py writes it, native/src/lang.h reads it on the car), also translates the
// apps' iDrive menus here at install time, so no translated copy of any menu is shipped.

import (
	"bytes"
	"encoding/binary"
	"errors"
	"html"
	"regexp"
	"slices"
	"strings"
)

var langCode = regexp.MustCompile(`^[a-z]{2}(-[A-Za-z]{2,4})?$`)

// langTable reads a car language file with the same rules as lang.h: a bad file is refused whole.
func langTable(data []byte) (string, map[string]string, error) {
	bad := errors.New("the language file is damaged")
	head, body, ok := bytes.Cut(data, []byte("\n"))
	code, isLang := strings.CutPrefix(string(head), "ID6LANG1 ")
	if !ok || !isLang || !langCode.MatchString(code) || (len(body) > 0 && body[len(body)-1] != 0) {
		return "", nil, bad
	}
	parts := strings.Split(string(body), "\x00")
	parts = parts[:len(parts)-1] // after the last NUL
	if len(parts)%2 != 0 {
		return "", nil, bad
	}
	table := make(map[string]string, len(parts)/2)
	for i := 0; i < len(parts); i += 2 {
		if i > 0 && parts[i-2] >= parts[i] { // Go compares strings by bytes, like strcmp
			return "", nil, bad
		}
		table[parts[i]] = parts[i+1]
	}
	return code, table, nil
}

var xmlEscaper = strings.NewReplacer("&", "&amp;", "<", "&lt;", ">", "&gt;", `"`, "&quot;")

// translateXML translates the text="..." of an app's iDrive page file; everything else stays byte for byte.
func translateXML(data []byte, table map[string]string) []byte {
	return xmlText.ReplaceAllFunc(data, func(attr []byte) []byte {
		if t := table[html.UnescapeString(string(attr[6:len(attr)-1]))]; t != "" {
			return []byte(`text="` + xmlEscaper.Replace(t) + `"`)
		}
		return attr
	})
}

// A language's extra letters for one screen file (native/tools/make_lang_letters.py), all little-endian uint32:
// "ID6L", version 1, font count, then per font: id, glyph count, then per glyph: code point, advance and a picture
// as in the screen file's own fonts (native/src/dash_view.h).
const lettersMagic = 0x4C364449

const maxGlyphs = 1024 // DV_MAX_GLYPHS (native/src/dash_view.h)

type packFont struct {
	id     uint32
	glyphs [][]uint32 // each: code, advance, picture words
}

// glyphEnd is where the glyph starting at w[at] (code, advance, ox, oy, cw, ch, rows) ends, checked like dv_picture.
func glyphEnd(w []uint32, at int) (int, error) {
	bad := errors.New("a letter picture is damaged")
	if at+6 > len(w) || w[at+4] > 4096 || w[at+5] > 4096 {
		return 0, bad
	}
	cw, ch := w[at+4], w[at+5]
	at += 6
	for range ch {
		if at >= len(w) {
			return 0, bad
		}
		spans := w[at]
		at++
		for s := uint32(0); s < spans; s++ {
			if at+2 > len(w) || w[at] > cw || w[at+1] > cw || at+2+int(w[at+1]) > len(w) {
				return 0, bad
			}
			at += 2 + int(w[at+1])
		}
	}
	return at, nil
}

// readFonts reads count fonts from w; rest is what follows them.
func readFonts(w []uint32, count uint32) (fonts []packFont, rest []uint32, err error) {
	at := 0
	for range count {
		if at+2 > len(w) || w[at+1] > maxGlyphs {
			return nil, nil, errors.New("the letters are damaged")
		}
		f := packFont{id: w[at]}
		n := w[at+1]
		at += 2
		for range n {
			end, err := glyphEnd(w, at)
			if err != nil {
				return nil, nil, err
			}
			f.glyphs = append(f.glyphs, w[at:end])
			at = end
		}
		fonts = append(fonts, f)
	}
	return fonts, w[at:], nil
}

// packFonts reads the fonts of a version-2 screen file's tail (map, texts, fonts, graphs; native/src/dash_view.h) and
// returns them with the words before them and the graphs section after them (none, or count and 11 words each).
func packFonts(tail []uint32) ([]packFont, []uint32, []uint32, error) {
	bad := errors.New("not a screen file with letters")
	at := 0
	for _, per := range []int{2, 9} { // map entries, then text entries
		if at >= len(tail) || uint64(at)+1+uint64(per)*uint64(tail[at]) > uint64(len(tail)) {
			return nil, nil, nil, bad
		}
		at += 1 + per*int(tail[at])
	}
	if at >= len(tail) {
		return nil, nil, nil, bad
	}
	fonts, graphs, err := readFonts(tail[at+1:], tail[at])
	if err == nil && len(graphs) != 0 && (graphs[0] > 16 || uint64(len(graphs)) != 1+11*uint64(graphs[0])) { // DV_MAX_GRAPHS
		err = bad
	}
	return fonts, tail[:at], graphs, err
}

// addLetters returns the screen file with the language's letters added to its fonts.
func addLetters(pack, letters []byte) ([]byte, error) {
	words, tail, end, _, err := packPictures(pack)
	if err != nil {
		return nil, err
	}
	fonts, head, graphs, err := packFonts(words[tail:end])
	if tail == end { // MHDLive: no fonts yet (its letters are pictures of its own); the letters become font 1
		fonts, head, graphs, err = nil, []uint32{0, 0}, nil, nil
		words[1] = 2 // a version-1 file now carries the version-2 tail
	}
	if err != nil {
		return nil, err
	}
	l := make([]uint32, len(letters)/4)
	_, _ = binary.Decode(letters, binary.LittleEndian, l)
	if len(letters)%4 != 0 || len(l) < 3 || l[0] != lettersMagic || l[1] != 1 {
		return nil, errors.New("not a letters file")
	}
	extra, rest, err := readFonts(l[3:], l[2])
	if err != nil || len(rest) != 0 {
		return nil, errors.New("the letters are damaged")
	}
	hadFonts := len(fonts) > 0
	for _, e := range extra {
		i := slices.IndexFunc(fonts, func(f packFont) bool { return f.id == e.id })
		if i < 0 && !hadFonts {
			fonts, i = append(fonts, packFont{id: e.id}), len(fonts)
		}
		if i < 0 || len(fonts[i].glyphs)+len(e.glyphs) > maxGlyphs {
			return nil, errors.New("the letters do not fit this screen file")
		}
		fonts[i].glyphs = append(fonts[i].glyphs, e.glyphs...)
	}
	out := append(append([]uint32{}, words[:tail]...), head...)
	out = append(out, uint32(len(fonts)))
	for _, f := range fonts {
		out = append(out, f.id, uint32(len(f.glyphs)))
		for _, g := range f.glyphs {
			out = append(out, g...)
		}
	}
	out = append(out, graphs...)
	newEnd := uint32(len(out))
	out = append(out, words[end:len(words)-4]...)                                // the picture index, unchanged
	out = append(out, uint32(tail), newEnd, words[len(words)-2], packIndexMagic) // pictures are where they were
	return binary.Append(nil, binary.LittleEndian, out)
}
