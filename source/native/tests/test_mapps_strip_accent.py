"""M Apps' strip and the MTools accent (issue 60, owner 2026-12-18: the lit strip button follows the accent too).
The accent's ring rule recolours every bluish pixel of a listed picture, so the lit button turns to the accent while
the unlit buttons, the divider and the background (neutral greys) stay exactly as drawn."""
import colorsys
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import make_accent_maps as acc  # noqa: E402
import make_mapps as mapps  # noqa: E402

fails = 0


def check(cond, what):
    global fails
    if not cond:
        fails += 1
        print("FAIL:", what)


t = acc.target("FF0000")
for member in mapps.APPS:
    check((("MApps", member, mapps.STRIP_IMAGE, "r", None)) in acc.PICS, "strip picture listed for " + member)
im = mapps.strip_picture(1)
lit_box, unlit_box = mapps.strip_box(1), mapps.strip_box(0)
lit = im.getpixel(((lit_box[0] + lit_box[2]) // 2 + 30, (lit_box[1] + lit_box[3]) // 2 - mapps.BAND - 12))
unlit = im.getpixel(((unlit_box[0] + unlit_box[2]) // 2 + 30, (unlit_box[1] + unlit_box[3]) // 2 - mapps.BAND - 12))
h = colorsys.rgb_to_hsv(*(c / 255 for c in acc.rule(lit, "r", t)[:3]))[0]
check(h < 0.02 or h > 0.98, "lit button turns red: %s -> %s" % (lit, acc.rule(lit, "r", t)))
changed = [c for _, c in im.getcolors(1 << 24) if acc.rule(c, "r", t) != c]
check(all(c != unlit for c in changed) and unlit not in changed, "unlit button unchanged: %s" % (unlit,))
check(acc.rule(im.getpixel((2, 2)), "r", t) == im.getpixel((2, 2)), "background unchanged: %s" % (im.getpixel((2, 2)),))
check(acc.rule(im.getpixel((mapps.RAIL_W, 200)), "r", t) == im.getpixel((mapps.RAIL_W, 200)), "divider unchanged")
print("M Apps strip accent:", "FAILED" if fails else "passed")
sys.exit(1 if fails else 0)
