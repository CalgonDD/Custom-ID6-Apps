"""Adds the picture index to a full-screen pack (format: src/screen_pack.h, 2026-12-13).

With the index the screen program reads only the pictures it draws first instead of the whole pack (MTools' 10 MB
pack held its full screen back ~0.6 s). The pack itself is unchanged; the index is appended after it, so tools that
walk the pack from the front (make_accent_maps.py, the accent tool) read it as before.

    python tools/pack_index.py plugin/MTools_screen.pak ...   (rewrites each file in place; running it twice is fine)
"""
import struct
import sys
from pathlib import Path

MAGIC, INDEX_MAGIC = 0x3150534D, 0x4950534D


def with_index(data):
    words = list(struct.unpack(f"<{len(data) // 4}I", data))
    assert len(data) % 4 == 0 and words[0] == MAGIC, "not a screen pack"
    if words[-1] == INDEX_MAGIC:   # already indexed: index it again from the pack alone
        words = words[:words[-3]]
    ncomp, nmod, nimg = words[3], words[4], words[5]
    at = 6 + 5 * ncomp + 2 * nmod
    entries = []
    for _ in range(nimg):
        start = at
        iid, ox, oy, cw, ch = words[at:at + 5]
        at += 5
        for _ in range(ch):
            spans = words[at]
            at += 1
            for _ in range(spans):
                at += 2 + words[at + 1]
        entries += [iid, ox, oy, cw, ch, start, at - start]
    assert at <= len(words)
    out = words + entries + [at, len(words), nimg, INDEX_MAGIC]
    return struct.pack(f"<{len(out)}I", *out)


def main(paths):
    for name in paths:
        path = Path(name)
        path.write_bytes(with_index(path.read_bytes()))


if __name__ == "__main__":
    main(sys.argv[1:])
