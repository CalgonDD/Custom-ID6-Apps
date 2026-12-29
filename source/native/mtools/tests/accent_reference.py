"""Compare src/accent_core.h with the emulator reference tool (make_accent_all.py) for many colours.

usage: python -I accent_reference.py TEST_EXE FACTORY_DIR MAKE_ACCENT_ALL_DIR WORK_DIR
Scenes and arrows use the reference tool's own do_scene / do_png / outline_plan (imported). Its do_shader needs the USSE
disassembler (not on this PC), so the shader expectation is its do_shader rules applied at the known
instruction offsets (the same offsets its disassembly found; the C code reproduced the reference #0066FF shaders byte
for byte). Every file must match exactly (PNGs: same pixels).
"""
import colorsys
import os
import random
import struct
import subprocess
import sys

exe, fac, gdir, work = sys.argv[1:5]
sys.path.insert(0, gdir)
import make_accent_all as G  # noqa: E402
from PIL import Image  # noqa: E402

SHADERS = {"cursor_Cursor_shaders__mat_frame.vert.shd": ([0x1ec, 0x1fc, 0x224], [0x1f4, 0x204, 0x22c], [0x37a, 0x38a, 0x39a, 0x3aa]),
           "cursor_Cursor_shaders__mat_frame4.vert.shd": ([0x204, 0x214, 0x25c], [0x20c, 0x21c, 0x264], [0x3bc, 0x3cc, 0x3dc, 0x3ec])}


def shader_expected(src, plan, rg, bb, floats):
    free, val, other, blue, _, _ = plan
    a = open(src, "rb").read()
    b = bytearray(a)
    const = lambda x: 5 if x >= 0.5 else 4
    for off in rg:
        lo, hi = struct.unpack_from("<II", b, off)
        sel = [(G.gsw(lo, hi) >> (3 * i)) & 7 for i in range(4)]
        reg = sel[1]
        if free == "G":
            sel[0], sel[1] = const(other), reg
        else:
            sel[0], sel[1] = reg, const(other)
        struct.pack_into("<II", b, off, *G.ssw(lo, hi, sum(s << (3 * i) for i, s in enumerate(sel))))
    for off in bb:
        lo, hi = struct.unpack_from("<II", b, off)
        sel = [(G.gsw(lo, hi) >> (3 * i)) & 7 for i in range(4)]
        sel[0] = const(blue)
        struct.pack_into("<II", b, off, *G.ssw(lo, hi, sum(s << (3 * i) for i, s in enumerate(sel))))
    for o in floats:
        f = struct.unpack_from(">f", a, o)[0]
        struct.pack_into(">f", b, o, min(1.0, val * f / 0.29))
    return bytes(b)


colours = ["FF0000", "FF2000", "FFBF00", "FFD700", "FFFF00", "80FF00", "00C000", "00C878", "00B4B4", "00FFFF", "0099FF",
           "0066FF", "0040FF", "4000FF", "8000FF", "A000FF", "FF00FF", "FF80FF", "FF3070", "FFFFFF", "C0C8D0", "E0F0FF",
           "000000", "FF5500", "808080"]
for hue in range(36):                      # the Custom page: 36 hues x 5 steps from white to full colour
    for sat in (0.2, 0.4, 0.6, 0.8, 1.0):
        r, g, b = colorsys.hsv_to_rgb(hue / 36, sat, 1.0)
        colours.append("%02X%02X%02X" % tuple(int(round(x * 255)) for x in (r, g, b)))
rnd = random.Random(20261207)
colours += ["%06X" % rnd.randrange(0x1000000) for _ in range(40)]

os.makedirs(work, exist_ok=True)
bad = 0
for hexc in colours:
    out = os.path.join(work, hexc)
    os.makedirs(out, exist_ok=True)
    subprocess.run([exe, fac, "--make", out, hexc], check=True, capture_output=True)
    t = tuple(int(hexc[i:i + 2], 16) / 255 for i in (0, 2, 4))
    tgt = colorsys.rgb_to_hsv(*t)
    plan = G.outline_plan(t)
    for s in G.SCENES:
        flat = s.replace("/", "_") + "__scene.pbx"
        ref = os.path.join(work, "ref_" + flat)
        G.do_scene(os.path.join(fac, flat), ref, tgt)
        if open(ref, "rb").read() != open(os.path.join(out, flat), "rb").read():
            bad += 1
            print("DIFF", hexc, flat)
    for flat, (rg, bb, fl) in SHADERS.items():
        if shader_expected(os.path.join(fac, flat), plan, rg, bb, fl) != open(os.path.join(out, flat), "rb").read():
            bad += 1
            print("DIFF", hexc, flat)
    for p in G.ARROWS:
        flat = "controller_arrow_bitmaps__" + p
        ref = os.path.join(work, "ref_" + flat)
        G.do_png(os.path.join(fac, flat), ref, tgt)
        a = Image.open(ref).convert("RGBA").tobytes()
        b = Image.open(os.path.join(out, flat)).convert("RGBA").tobytes()
        if a != b:
            bad += 1
            print("DIFF", hexc, flat)
print("%d colours x 14 files compared with test G's rules: %d differences" % (len(colours), bad))
sys.exit(1 if bad else 0)
