package main

import (
	"hash/crc32"
	"slices"
	"testing"
)

// smallPicture is one picture of a language download as make_lang_patches.py small() writes it.
func smallPicture(english []uint32, head [5]uint32, steps ...uint32) []byte {
	w := append(slices.Clone(head[:]), crc32.ChecksumIEEE(u32bytes(english)), uint32(len(steps)))
	return append([]byte(langPicturesMagic), deflate(u32bytes(append(w, steps...)))...)
}

func onePicturePack(rows []uint32, small bool) []byte {
	rec := append([]uint32{7, 3, 4, 2, 1}, rows...)
	if small {
		z := deflate(u32bytes(rows))
		n := len(z)
		z = append(z, make([]byte, -n&3)...)
		rec = []uint32{7, 3, 4, 2, 1 | pictureDeflated, uint32(len(rows)), uint32(n)}
		for i := 0; i < len(z); i += 4 {
			rec = append(rec, uint32(z[i])|uint32(z[i+1])<<8|uint32(z[i+2])<<16|uint32(z[i+3])<<24)
		}
	}
	w := append([]uint32{packMagic, 2, 0xFF000000, 0, 0, 1}, rec...)
	tail := uint32(len(w))
	return u32bytes(append(w, 7, 3, 4, 2, rec[4], 6, uint32(len(rec)), tail, tail, 1, packIndexMagic))
}

// A language download holds only what a word changed in a picture; the rest comes from the English picture it is put
// over. The result is packed the way that English picture is (MTools recolours the plain ones in place).
func TestALanguagePictureIsMadeFromTheEnglishOne(t *testing.T) {
	rows := []uint32{1, 0, 2, 0xFF111111, 0xFF222222}
	part := smallPicture(rows, [5]uint32{7, 0xFFFFFFFF, 4, 3, 1}, 0, 2, 2, 3, 0xFFAAAAAA, 1, 2, 0)
	want := []uint32{1, 0, 3, 0xFFAAAAAA, 0xFF111111, 0xFF222222}
	for _, small := range []bool{false, true} {
		got, err := langPictures(onePicturePack(rows, small), part)
		if err != nil {
			t.Fatal(err)
		}
		rec := pictureRecords(t, got)[7]
		if rec[1] != 0xFFFFFFFF || rec[3] != 3 || (rec[4]&pictureDeflated != 0) != small {
			t.Fatalf("small %v: %x", small, rec)
		}
		// the screen program refuses the whole file when the index has the height with the "compressed" flag (sp_load_indexed)
		if _, _, _, index, _ := packPictures(got); !slices.Equal(index[0][:5], []uint32{7, 0xFFFFFFFF, 4, 3, 1}) {
			t.Fatalf("small %v: index %x", small, index[0])
		}
		if raw, err := pictureRows(rec); err != nil || !slices.Equal(raw, want) {
			t.Fatalf("small %v: %x %v, want %x", small, raw, err, want)
		}
	}
	for name, bad := range map[string][]byte{
		"made from another picture": smallPicture(rows[:4], [5]uint32{7, 0, 0, 1, 1}, 0, 1, 0),
		"a picture it has not":      smallPicture(rows, [5]uint32{8, 0, 0, 1, 1}, 0, 1, 0),
		"past the English picture":  smallPicture(rows, [5]uint32{7, 0, 0, 1, 1}, 4, 2, 0),
		"before it":                 smallPicture(rows, [5]uint32{7, 0, 0, 1, 1}, 0xFFFFFFFF, 1, 0),
		"past its own end":          smallPicture(rows, [5]uint32{7, 0, 0, 1, 1}, 0, 1, 5, 1),
		"cut":                       part[:len(part)-6],
	} {
		if _, err := langPictures(onePicturePack(rows, false), bad); err == nil {
			t.Errorf("%s: accepted", name)
		}
	}
}
