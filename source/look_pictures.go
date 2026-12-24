package main

import (
	"archive/zip"
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io/fs"
	"strings"
)

// The menu apps' looks (native/tools/menu_look.py) ship each screen once. What differs without M branding (the title)
// and for another MStrobe car (its car and lamps) is a small patch pack, and iDrive's own pages behind the screen are
// a zip of stills; both go into the look's files while installing.

func customLook(look string) bool { return look != "" && look != "Current" }

// lookPictures puts the look's patch and stills, when it has them, into an app's files.
func lookPictures(app, look string, noM bool, files map[string][]byte) error {
	if !customLook(look) {
		return nil
	}
	dir := looksDir + app + "/" + look
	if noM {
		dir += "-noM"
	}
	for _, part := range []struct {
		from, into string
		put        func(data, part []byte) ([]byte, error)
	}{
		{"_patch.pak", app + "_screen.pak", swapPictures},
		{"_stills.zip", app + "_ALL_Images.zip", swapStills},
	} {
		data, err := fs.ReadFile(bundled, dir+"/"+app+part.from)
		if errors.Is(err, fs.ErrNotExist) {
			continue
		}
		if err == nil {
			files[part.into], err = part.put(files[part.into], data)
		}
		if err != nil {
			return because("badinstaller", fmt.Errorf("%s: the %s look in this installer is damaged (%w); download the installer again", app, look, err))
		}
	}
	return nil
}

const packMagic, packIndexMagic = 0x3150534D, 0x4950534D

// packPictures reads a screen pack's index (native/tools/pack_index.py): where its pictures end, and seven words for
// each picture (number, x, y, width, height, first word, word count).
func packPictures(data []byte) (words []uint32, tail, end int, index [][]uint32, err error) {
	bad := errors.New("not an indexed screen file")
	words = make([]uint32, len(data)/4)
	if len(data)%4 != 0 || len(words) < 10 {
		return nil, 0, 0, nil, bad
	}
	_, _ = binary.Decode(data, binary.LittleEndian, words)
	n := len(words)
	tail, end = int(words[n-4]), int(words[n-3])
	count := int(words[n-2])
	if words[0] != packMagic || words[n-1] != packIndexMagic || count != int(words[5]) || tail > end || end+7*count != n-4 {
		return nil, 0, 0, nil, bad
	}
	for i := range count {
		e := words[end+7*i : end+7*i+7]
		if uint64(e[5])+uint64(e[6]) > uint64(tail) || e[6] < 5 {
			return nil, 0, 0, nil, bad
		}
		index = append(index, e)
	}
	return words, tail, end, index, nil
}

// swapPictures returns the screen pack with every picture of the patch pack in place of its own of that number.
func swapPictures(pack, patch []byte) ([]byte, error) {
	words, tail, end, index, err := packPictures(pack)
	if err != nil {
		return nil, err
	}
	fresh, _, _, freshIndex, err := packPictures(patch)
	if err != nil {
		return nil, err
	}
	type picture struct{ entry, record []uint32 }
	swap := map[uint32]picture{}
	for _, e := range freshIndex {
		swap[e[0]] = picture{e, fresh[e[5] : e[5]+e[6]]}
	}
	first := 6 + 5*int(words[3]) + 2*int(words[4])
	if first > tail {
		return nil, errors.New("not a screen file")
	}
	out := append([]uint32{}, words[:first]...)
	var entries []uint32
	for _, e := range index {
		p, swapped := swap[e[0]]
		if !swapped {
			p = picture{e, words[e[5] : e[5]+e[6]]}
		}
		delete(swap, e[0])
		entries = append(entries, p.entry[0], p.entry[1], p.entry[2], p.entry[3], p.entry[4], uint32(len(out)), uint32(len(p.record)))
		out = append(out, p.record...)
	}
	if len(swap) != 0 {
		return nil, errors.New("a picture has no place in the screen file")
	}
	newTail := uint32(len(out))
	out = append(out, words[tail:end]...)
	at := uint32(len(out))
	out = append(out, entries...)
	out = append(out, newTail, at, uint32(len(index)), packIndexMagic)
	return binary.Append(nil, binary.LittleEndian, out)
}

// swapStills returns the images zip with the stills in place of its pictures of the same names. Entries are copied as
// they are (no recompressing, no data descriptors), so iDrive gets the kind of zip it is known to read.
// picturesFit refuses an app whose composed pictures file iDrive would not show: at 1,000,000 bytes or more the app
// comes up blank.
func picturesFit(app string, files map[string][]byte) error {
	for name, data := range files {
		if strings.HasSuffix(name, "_ALL_Images.zip") && len(data) >= 1_000_000 {
			return fmt.Errorf("%s was not installed: its pictures file (%s) is %d bytes with this look and language, and "+
				"iDrive shows an app blank at 1,000,000 bytes or more. Choose another look for %s", app, name, len(data), app)
		}
	}
	return nil
}

func swapStills(images, stills []byte) ([]byte, error) {
	old, err := zip.NewReader(bytes.NewReader(images), int64(len(images)))
	if err != nil {
		return nil, err
	}
	fresh, err := zip.NewReader(bytes.NewReader(stills), int64(len(stills)))
	if err != nil {
		return nil, err
	}
	swap := map[string]*zip.File{}
	for _, f := range fresh.File {
		swap[f.Name] = f
	}
	var out bytes.Buffer
	w := zip.NewWriter(&out)
	for _, f := range old.File {
		if s, ok := swap[f.Name]; ok {
			delete(swap, f.Name)
			f = s
		}
		if err := w.Copy(f); err != nil {
			return nil, err
		}
	}
	if len(swap) != 0 {
		return nil, errors.New("a page picture has no place in the images file")
	}
	err = w.Close()
	return out.Bytes(), err
}
