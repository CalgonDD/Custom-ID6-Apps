"""web/looks/<App>-<Look>[-noM].jpg: the installer's picker pictures (480x180), drawn from the look's own screen files.

  python tools/look_cards.py <Look> [<Look> ...] [--new-apps]    run from native/, after every pack of the look is built
The four gauge apps and M Apps come filled from the host screen programs (tools/design/render_look.py: needs
build/dash-screen, build/mshift-screen and build/show_<App>.bin); the menu apps are their pack's first page with the
values the app shows there (FILLED: the page makers' EXAMPLE texts), drawn by the same screen program.
--new-apps: only MDrive, MxDrive, MDPF and MTyres (the looks that were built before those apps had pictures).
--menu-apps: only the FILLED apps.
Run one at a time: the screen programs use fixed ports."""
import sys
import tempfile
from pathlib import Path

from PIL import Image

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
sys.path.insert(0, str(NATIVE / "tools" / "design"))
import make_mapps_looks  # noqa: E402
import page_stills  # noqa: E402
import render_look  # noqa: E402
import render_pack  # noqa: E402

LOOKS, WEB = NATIVE / "plugin" / "looks", NATIVE.parent / "web" / "looks"
GAUGES = ("MShift", "MBoost", "MTemps", "MLaunch")
# Menu apps drawn with example values: the page maker whose EXAMPLE holds the first page's texts, then extra
# ({model: picture}, {model: text}) for what EXAMPLE lacks (numbers: src/dash_models_<App>.h).
FILLED = {"MDrive": "make_mdrive", "MxDrive": "make_mxdrive", "MDPF": "make_mdpf", "MTyres": "make_mtyres", "MHybrid": "make_mhybrid",
          "SaveDiag": "make_savediag", "MCodes": None, "MService": None, "MTools": None}
ROW = ("14.06.2026", "Engine oil, Microfilter, Spark plugs", "128,400 km")   # a history row's three texts
EXTRA = {"MTools": ({650: 55960, 660: 55940, 661: 55941, 663: 55946, 664: 55947, 670: 55934, 680: 63000, 682: 64000, 683: 64300,
                     822: 63022}, {878: "Snow - Medium", 771: "Factory colour", 830: "BMW M"}),
         "MService": ({}, {60: "6 entries in iDrive's service history, in iDrive's order", **{62 + i: ROW[i % 3] for i in range(18)}})}


def filled(app, pak):
    """The pack's first page as the screen program draws it with the app's example values."""
    pages = page_stills.APPS[app]() if app in page_stills.APPS else {100: {}}
    first = min(pages)
    models, texts = dict(pages[first]), {}
    if FILLED[app]:
        m = __import__(FILLED[app])
        texts = {model: t for (p, model), t in m.EXAMPLE.items() if p == (104 if app == "MTyres" else first)}   # MTyres: MDrive's Tyres view
        if app == "MTyres":
            models[m.m.M_TUNIT], texts[m.m.T_STATUS] = m.m.I_UNIT_BAR, ""   # "bar" beside the tyres; no "Waiting for the car"
        if app == "MDrive":
            models[m.M_DOT] = m.I_DOT0 + 8 * m.G_STEPS + 18   # the G-force dot, off centre
    more = EXTRA.get(app, ({}, {}))
    models.update(more[0])
    texts.update(more[1])
    with tempfile.TemporaryDirectory() as d:
        out = Path(d) / "page.png"
        render_pack.render(pak, app, out, models, texts)
        with Image.open(out) as im:
            return im.convert("RGB")


def page(app, look, nom):
    """The app's main page in the look as a picture, or None when the look has no pack for it."""
    if app == "MApps":
        pak = LOOKS / app / (look + nom) / "MApps_MShift_screen.pak"
        return render_look.frame("MShift", pak) if pak.is_file() else None
    pak, patch = LOOKS / app / (look + nom) / f"{app}_screen.pak", LOOKS / app / (look + nom) / f"{app}_patch.pak"
    if app in GAUGES:
        return render_look.frame(app, pak) if pak.is_file() else None
    if look == "Current" and not nom:   # the standard look is the app's own screen file, not a looks folder
        pak = NATIVE / "plugin" / f"{app}_screen.pak"
    if pak.is_file():
        return filled(app, pak) if app in FILLED else page_stills.render(pak, {}).convert("RGB")
    whole = LOOKS / app / look / f"{app}_screen.pak"
    if not (patch.is_file() and whole.is_file()):
        return None
    with tempfile.TemporaryDirectory() as d:   # without M: the pack with its patch's pictures, as the installer makes it
        work = Path(d) / pak.name
        work.write_bytes(make_mapps_looks.swapped(whole.read_bytes(), patch.read_bytes()))
        return filled(app, work) if app in FILLED else page_stills.render(work, {}).convert("RGB")


if __name__ == "__main__":
    new_only, menu_only = "--new-apps" in sys.argv, "--menu-apps" in sys.argv
    made = 0
    for look in [a for a in sys.argv[1:] if not a.startswith("--")]:
        for home in sorted(LOOKS.iterdir()):
            app = home.name
            if not home.is_dir() or (new_only and app not in ("MDrive", "MxDrive", "MDPF", "MTyres")) or app == "mstrobe-cars" \
                    or (menu_only and app not in FILLED):
                continue
            for nom in ("", "-noM"):
                im = page(app, look, nom)
                if im is not None:
                    im.resize((480, 180), Image.LANCZOS).save(WEB / f"{app}-{look}{nom}.jpg", quality=85)
                    made += 1
    print(made, "picker pictures")
