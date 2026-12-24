package main

import (
	"bytes"
	"compress/zlib"
	"encoding/binary"
	"errors"
	"hash/crc32"
	"io"
)

// A language's word pictures (native/tools/make_lang_patches.py small()): only what the words change, the rest is
// taken from the English picture in the screen file they go into. After the magic a zlib stream of 32-bit words, for
// each picture: number, x, y, width, height, checksum of the English picture's rows, word count of the steps, and the
// steps: move (signed, from the end of the last copy), words to copy from the English rows, new words, those words.
const langPicturesMagic = "ID6P"

const pictureDeflated = 0x80000000 // in a picture's height: its rows are a zlib stream (native/src/screen_pack.h)

func toWords(data []byte) ([]uint32, error) {
	words := make([]uint32, len(data)/4)
	if len(data)%4 != 0 {
		return nil, errors.New("not whole words")
	}
	_, err := binary.Decode(data, binary.LittleEndian, words)
	return words, err
}

func toBytes(words []uint32) []byte {
	data, _ := binary.Append(nil, binary.LittleEndian, words)
	return data
}

func inflate(data []byte) ([]uint32, error) {
	r, err := zlib.NewReader(bytes.NewReader(data))
	if err != nil {
		return nil, err
	}
	raw, err := io.ReadAll(r)
	if err != nil {
		return nil, err
	}
	return toWords(raw)
}

func deflate(data []byte) []byte {
	var out bytes.Buffer
	w := zlib.NewWriter(&out)
	_, _ = w.Write(data)
	_ = w.Close()
	return out.Bytes()
}

// pictureRows is a picture record's rows, uncompressed.
func pictureRows(record []uint32) ([]uint32, error) {
	if record[4]&pictureDeflated == 0 {
		return record[5:], nil
	}
	if len(record) < 7 || uint64(record[6]) > 4*uint64(len(record)-7) {
		return nil, errors.New("a damaged picture")
	}
	return inflate(toBytes(record[7:])[:record[6]])
}

// langPictures puts a language's word pictures into the screen pack they were made for.
func langPictures(pack, part []byte) ([]byte, error) {
	if !bytes.HasPrefix(part, []byte(langPicturesMagic)) {
		return swapPictures(pack, part)
	}
	words, _, _, index, err := packPictures(pack)
	if err != nil {
		return nil, err
	}
	english := map[uint32][]uint32{}
	for _, e := range index {
		english[e[0]] = words[e[5] : e[5]+e[6]]
	}
	todo, err := inflate(part[len(langPicturesMagic):])
	if err != nil {
		return nil, err
	}
	bad := errors.New("a damaged word picture")
	out, entries := []uint32{packMagic, words[1], words[2], 0, 0, 0}, []uint32(nil)
	for len(todo) > 0 {
		if len(todo) < 7 || uint64(todo[6]) > uint64(len(todo)-7) {
			return nil, bad
		}
		head, steps := todo[:5], todo[7:7+todo[6]]
		record := english[head[0]]
		if record == nil {
			return nil, errors.New("a word picture has no place in the screen file")
		}
		from, err := pictureRows(record)
		if err != nil {
			return nil, err
		}
		if crc32.ChecksumIEEE(toBytes(from)) != todo[5] {
			return nil, errors.New("a word picture made from another English picture")
		}
		rows, at := []uint32(nil), int64(0)
		for len(steps) > 0 {
			if len(steps) < 3 || uint64(steps[2]) > uint64(len(steps)-3) {
				return nil, bad
			}
			at += int64(int32(steps[0]))
			end := at + int64(steps[1])
			if at < 0 || end > int64(len(from)) {
				return nil, bad
			}
			rows = append(append(rows, from[at:end]...), steps[3:3+steps[2]]...)
			at, steps = end, steps[3+steps[2]:]
		}
		start, height := uint32(len(out)), head[4]
		if record[4]&pictureDeflated != 0 && len(rows) > 0 { // packed as the English one is: MTools recolours the plain ones in place
			height |= pictureDeflated
			z := deflate(toBytes(rows))
			packed, _ := toWords(append(z, make([]byte, -len(z)&3)...))
			rows = append([]uint32{uint32(len(rows)), uint32(len(z))}, packed...)
		}
		out = append(append(out, head[0], head[1], head[2], head[3], height), rows...)
		entries = append(entries, head[0], head[1], head[2], head[3], head[4], start, uint32(len(out))-start)
		out[5]++
		todo = todo[7+todo[6]:]
	}
	tail := uint32(len(out))
	return swapPictures(pack, toBytes(append(append(out, entries...), tail, tail, out[5], packIndexMagic)))
}
