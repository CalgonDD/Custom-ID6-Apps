"""M Apps in the other looks (issue 99: "M Apps not Neon"): plugin/looks/MApps/<Look>[-noM]/MApps_<App>_screen.pak,
each made from that app's own pack in the same look exactly as make_mapps.py makes M Apps' packs from the apps'
standard ones, so one look is chosen for the whole of M Apps. Only looks that all five apps have are made.

Run from native/ after the apps' looks (make_design_pack.py).  Usage: python tools/make_mapps_looks.py [Look ...]"""
import struct
import sys
import zipfile
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
import make_mapps  # noqa: E402
import make_nom_current  # noqa: E402
import menu_look  # noqa: E402
import page_stills  # noqa: E402
import pack_index  # noqa: E402

LOOKS = NATIVE / "plugin" / "looks"
# A look fills the whole page under the title band, so all of it is fitted beside the strip.
PAGE = (0, make_mapps.BAND, make_mapps.W, make_mapps.H)


def title_file(app, look):
    """The app's pack in this look without the M: a whole pack, or (MStrobe) one that only holds the title."""
    d = LOOKS / app / (look + "-noM")
    return next((f for f in (d / f"{app}_screen.pak", d / f"{app}_patch.pak") if f.is_file()), None)


def common_looks():
    def have(app):
        return {d.name for d in (LOOKS / app).iterdir() if (d / f"{app}_screen.pak").is_file() and title_file(app, d.name)}
    return sorted(set.intersection(*(have(a) for a in make_mapps.APPS)) - {"Current"})


def swapped(data, patch):
    """The pack with the patch pack's pictures in place of its own (source/look_pictures.go swapPictures)."""
    w, p = pack_index.plain(data), pack_index.plain(patch)
    first, records, end = pack_index._records(w)
    fresh = {p[a]: p[a:b] for a, b in pack_index._records(p)[1]}
    assert set(fresh) <= {w[a] for a, _ in records}, "the patch has pictures the pack does not"
    out = w[:first]
    for a, b in records:
        out += fresh.get(w[a], w[a:b])
    out += w[end:]
    return pack_index.with_index(struct.pack(f"<{len(out)}I", *out))


def strip_style(look):
    """The strip in the look's own colours and letters (tools/menu_look.py LOOKS: its page, button and lit button)."""
    spec = menu_look.LOOKS[look]

    def rgb(h):
        return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))
    c, off, on = spec["c"], spec["btn"], spec["on"]
    letters = menu_look.font_file(*spec["fonts"][1])
    return dict(bg=rgb(c["bg"]), line=rgb(c["line"]), off=rgb(off[2][0]), on=rgb(on[2][0]), bar=rgb(c["ring"]),
                ring=rgb(c["ring"]), text_on=rgb(on[4]), text_off=rgb(off[5]), font=letters if Path(letters).is_file() else None)


def build(look):
    total, style, work = 0, strip_style(look), NATIVE / "build" / "mapps_look_work.pak"
    for nom in ("", "-noM"):
        out = LOOKS / "MApps" / (look + nom)
        out.mkdir(parents=True, exist_ok=True)
        names = [make_nom_current.NAMES[a] for a in make_mapps.APPS] if nom else make_mapps.APPS
        for app in make_mapps.APPS:
            target = out / f"MApps_{app}_screen.pak"
            source = LOOKS / app / (look + nom) / f"{app}_screen.pak"   # most looks draw the title in the page itself
            if not source.is_file():   # MStrobe without M: its pack with the title of its patch
                work.write_bytes(swapped((LOOKS / app / look / f"{app}_screen.pak").read_bytes(),
                                         title_file(app, look).read_bytes()))
                source = work
            make_mapps.mapps_pack(app, source, target, PAGE, style, names)
            total += target.stat().st_size
    work.unlink(missing_ok=True)
    return total


def range_patch(base, patches, box, target, work, style=None, names=make_mapps.APPS):
    """M Apps' MShift pictures for another rev range (source/mshift_range.go swaps them in): MShift's pack `base`
    with its own range patches applied, made into M Apps' pack, then only the pictures the last patch changes."""
    data = base.read_bytes()
    for p in patches:
        data = swapped(data, p.read_bytes())
    work.write_bytes(data)
    make_mapps.mapps_pack("MShift", work, target, box, style, names)
    ids = {w[a] for w in [pack_index.plain(patches[-1].read_bytes())] for a, _ in pack_index._records(w)[1]}
    target.write_bytes(pack_index.patch(target.read_bytes(), ids))
    work.unlink()


def ranges(look):
    made = 0
    for top in (5000, 6000, 7000):
        name, work = f"MShift_screen_{top}.pak", NATIVE / "build" / "mapps_range_work.pak"
        with_m = LOOKS / "MShift" / look / name
        if with_m.is_file():
            range_patch(LOOKS / "MShift" / look / "MShift_screen.pak", [with_m], PAGE,
                        LOOKS / "MApps" / look / f"MApps_{name}", work, strip_style(look))
            made += 1
        without = LOOKS / "MShift" / (look + "-noM") / name
        if without.is_file():
            range_patch(LOOKS / "MShift" / (look + "-noM") / "MShift_screen.pak", [with_m, without], PAGE,
                        LOOKS / "MApps" / (look + "-noM") / f"MApps_{name}", work, strip_style(look),
                        [make_nom_current.NAMES[a] for a in make_mapps.APPS])
            made += 1
    return made


def stills(look):
    """MApps_stills.zip in the look's two folders: what iDrive's own page shows while the screen comes up (as the
    other apps' looks, tools/menu_look.py stills) - each of the five pages as its pack draws it, strip included.
    source/look_pictures.go puts them into M Apps' images zip, which must stay under its size limit."""
    plains = make_nom_current.mapps_plain_pages()
    with zipfile.ZipFile(NATIVE / "plugin" / "MApps_ALL_Images.zip") as z:
        kept = sum(i.compress_size + 150 for i in z.infolist() if i.filename not in plains)
    for nom in ("", "-noM"):
        out = LOOKS / "MApps" / (look + nom)
        pictures = {name: page_stills.still_png(out / f"MApps_{make_mapps.APPS[k]}_screen.pak", {}, "MShift")   # 16 colours
                    for name, k in plains.items()}
        with zipfile.ZipFile(out / "MApps_stills.zip", "w", zipfile.ZIP_DEFLATED) as z:
            for name, data in sorted(pictures.items()):
                z.writestr(zipfile.ZipInfo(name, (2026, 12, 22, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)
        size = kept + sum(len(d) + 150 for d in pictures.values())
        assert size < page_stills.ZIP_MAX - 50_000, f"{look}{nom}: M Apps' images zip would be {size} bytes"
    return size


if __name__ == "__main__":
    for name in [a for a in sys.argv[1:] if not a.startswith('--')] or common_looks():
        assert name in common_looks(), f"{name}: not a look of all five apps ({common_looks()})"
        if "--ranges-only" not in sys.argv and "--stills-only" not in sys.argv:
            print(f"{name}: {build(name) / 1048576:.1f} MB", flush=True)
        if "--stills-only" not in sys.argv:
            print(f"{name}: {ranges(name)} rev-range picture packs", flush=True)
        print(f"{name}: page stills, images zip {stills(name) // 1024} KB", flush=True)
