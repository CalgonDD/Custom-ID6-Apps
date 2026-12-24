"""Adds the picture index to a full-screen pack and compresses its pictures (format: src/screen_pack.h).

Index (2026-12-13): with it the screen program reads only the pictures it draws first instead of the whole pack
(MTools' 10 MB pack held its full screen back ~0.6 s). It is appended after the pack.

Compression (2026-12-19: with every app installed the car had room for one backup only, then "disk full"): each
picture's rows are a zlib stream of their own (ch | DEFLATED, row words, zlib bytes, the stream padded to whole
words), inflated on the car when first drawn. Pictures MTools' accent tool recolours (tools/make_accent_maps.py PICS)
stay plain: the tool changes their words in place and steps over the compressed ones.

    python tools/pack_index.py plugin/MTools_screen.pak ...   (rewrites each file in place; running it twice is fine)
    python tools/pack_index.py --old IN OUT                   (the old format: no index, nothing compressed; tests)
Readers that walk a pack from the front use plain(data) for the old layout.
"""
import struct
import sys
import zlib
from pathlib import Path

MAGIC, INDEX_MAGIC, DEFLATED = 0x3150534D, 0x4950534D, 0x80000000


def _records(words):
    """(start of the pictures, [(start, end) per picture record], end of the pictures) of an unindexed pack."""
    ncomp, nmod, nimg = words[3], words[4], words[5]
    at = first = 6 + 5 * ncomp + 2 * nmod
    out = []
    for _ in range(nimg):
        start = at
        ch = words[at + 4]
        at += 5
        if ch & DEFLATED:
            at += 2 + (words[at + 1] + 3) // 4
        else:
            for _ in range(ch):
                spans = words[at]
                at += 1
                for _ in range(spans):
                    at += 2 + words[at + 1]
        out.append((start, at))
    assert at <= len(words)
    return first, out, at


def plain(data):
    """The pack in the old layout as words: no index, every picture uncompressed (sections after them kept)."""
    words = list(struct.unpack(f"<{len(data) // 4}I", data))
    assert len(data) % 4 == 0 and words[0] == MAGIC, "not a screen pack"
    if words[-1] == INDEX_MAGIC:
        words = words[:words[-3]]
    first, recs, end = _records(words)
    out = words[:first]
    for start, stop in recs:
        head = words[start:start + 5]
        if head[4] & DEFLATED:
            raw, zbytes = words[start + 5], words[start + 6]
            stream = struct.pack(f"<{stop - start - 7}I", *words[start + 7:stop])[:zbytes]
            rows = list(struct.unpack(f"<{raw}I", zlib.decompress(stream)))
            out += head[:4] + [head[4] & ~DEFLATED] + rows
        else:
            out += words[start:stop]
    return out + words[end:]


def patch(data, wanted):
    """The pack with nothing but these pictures (source/look_pictures.go swaps them in)."""
    w = plain(data)
    keep = [w[a:b] for a, b in _records(w)[1] if w[a] in wanted]
    flat = w[:3] + [0, 0, len(keep)] + [v for r in keep for v in r] + [0, 0, 0]   # no places, models, texts or letters
    return with_index(struct.pack(f"<{len(flat)}I", *flat))


def changed(data, base):
    """The pictures of pack `data` that pack `base` does not have the same; everything else must be the same."""
    w, b = plain(data), plain(base)
    (first, recs, end), (bfirst, brecs, bend) = _records(w), _records(b)
    assert w[:first] == b[:bfirst] and w[end:] == b[bend:], "the packs differ in more than their pictures"
    old = {b[s]: b[s:e] for s, e in brecs}
    return {w[s] for s, e in recs if old.get(w[s]) != w[s:e]}


def _keep_plain():
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import make_accent_maps   # noqa: E402  (its PICS list only; importing it reads no files)
    return {pic for _app, kind, pic, *_ in make_accent_maps.PICS if kind != "zip"}


def with_index(data, compress=True):
    words = plain(data)
    keep = _keep_plain() if compress else set()
    first, recs, end = _records(words)
    out = words[:first]
    entries = []
    for start, stop in recs:
        iid, ox, oy, cw, ch = words[start:start + 5]
        at = len(out)
        rows = words[start + 5:stop]
        if compress and iid not in keep and rows:
            stream = zlib.compress(struct.pack(f"<{len(rows)}I", *rows), 9)
            pad = stream + b"\0" * (-len(stream) % 4)
            packed = list(struct.unpack(f"<{len(pad) // 4}I", pad))
            if len(packed) + 2 < len(rows):
                out += [iid, ox, oy, cw, ch | DEFLATED, len(rows), len(stream)] + packed
            else:
                out += words[start:stop]
        else:
            out += words[start:stop]
        entries += [iid, ox, oy, cw, ch, at, len(out) - at]
    tail = len(out)
    out += words[end:]
    out += entries + [tail, len(out), len(recs), INDEX_MAGIC]
    return struct.pack(f"<{len(out)}I", *out)


def main(args):
    if args[:1] == ["--old"]:
        words = plain(Path(args[1]).read_bytes())
        Path(args[2]).write_bytes(struct.pack(f"<{len(words)}I", *words))
        return
    for name in args:
        path = Path(name)
        # AirPlay's receiver (a separate GPL program, third-party/) reads its pack with no inflate
        path.write_bytes(with_index(path.read_bytes(), compress=path.name != "Airplay_screen.pak"))


if __name__ == "__main__":
    main(sys.argv[1:])
