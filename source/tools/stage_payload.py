#!/usr/bin/env python3
"""Validate locally built QNX artifacts and stage them for the desktop installer."""

import argparse
import sys
from pathlib import Path
from shutil import copyfile
import struct
import subprocess
from xml.etree import ElementTree
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
APPS = (
    ("MBoost", "mboost-collector-qnx", "224"),
    ("MShift", "mshift-qnx", "226"),
    ("MHDLive", "mhdlive-qnx", "225"),
    ("MCodes", "mcodes-qnx", "200"),
    ("MService", "mservice-qnx", "250"),   # 2026-12-08 (approved design v2)
    ("MStrobe", "mstrobe-qnx", "201"),
    ("MTemps", "mtemp-qnx", "227"),
    ("MLaunch", "mlaunch-qnx", "228"),
    # Our MTools (2026-11-27), built by native/mtools/build_mtools.sh; the snow program is its worker.
    ("MTools", "mtools-snow-qnx", "204"),
    # Airplay: its worker is the AirPlay receiver (GPL-3, a separate program: third-party/AirPlay-receiver-source.zip).
    ("Airplay", "airplay-receiver-qnx", "205"),
    # M Apps (2026-12-07): MShift, MBoost, MTemps, MLaunch and MStrobe in one (native/tools/make_mapps.py); MShift's
    # worker is its worker, the other four workers and the full-screen window program are extras.
    ("MApps", "mshift-qnx", "206"),
    # BM3 and MGFlasher (2026-12-09): full-screen only.
    ("BM3", "bm3-qnx", "251"),
    ("MGFlasher", "mgflasher-qnx", "252"),
    ("MHybrid", "mhybrid-qnx", "202"),   # 2026-12-10
    ("SaveDiag", "savediag-snapshot.sh", "203"),   # 2026-12-12
    # 2026-12-21: the new apps, on connector IDs clear of iDriveDeck's and our own (coexist_test.go).
    ("MDrive", "mboost-collector-qnx", "207"),   # its own copy of MBoost's collector
    ("MxDrive", "mxdrive-qnx", "208"),
    ("MDPF", "mdpf-qnx", "209"),
    ("MTyres", "mboost-collector-qnx", "211"),   # 2026-12-25: MDrive's Tyres view as an app of its own; its own copy of the collector (210 is Android Auto's)
)

# Include image IDs selected at runtime, not only the XML's initial values.
RUNTIME_IMAGES = {
    # MBoost (Option A art, 2026-11-23, native/tools/make_mboost_art.py; Range colours and bars only since the colour
    # and style options went, so only palettes 0/1/3/7 (+ 8 for the tall tile) exist): 16-segment bars 55000-55256 (16 palettes),
    # the tall tile's arc 55300-55444 and unit pictures 55450-55462, the normal strip 55500, vertical bars 56100-56244 (9 palettes), the background 56300, and alert strip /
    # transparent / dials 58399-58608 (16 palettes x 13).
    "MBoost": {55000, 55300, 56100, 55500, 56300, 58399, 58400} | set(range(55450, 55463)) |
              {55000 + p * 16 + s for p in (0, 1, 3, 7) for s in range(1, 17)} |
              {56100 + p * 16 + s for p in (0, 1, 3, 7, 8) for s in range(1, 17)} |
              {55300 + p * 16 + s for p in (0, 1, 3, 7, 8) for s in range(1, 17)},
    # MShift M-View (2026-11-23, native/tools/make_mshift_art.py): the live speed scale 55951-55996 (model 58);
    # 2026-11-26 settings: 16 shift-light targets 5,500-7,000 (labels 55701+, markers 55721+, status numbers 55741+),
    # the status line's fixed part 55760 / NO DATA 55930, the MPH / KM/H legends 55761 / 55762 and nothing 55763.
    "MShift": set(range(55800, 55817)) | set(range(55833, 55850)) | set(range(55866, 55880)) |
              set(range(55890, 55916)) | set(range(55701, 55717)) | set(range(55721, 55737)) |
              set(range(55741, 55757)) | set(range(55760, 55764)) | {55930} | set(range(55951, 55997)),
    "MHDLive": set(range(56000, 56016)),
    "MCodes": {57002, 57010, 57011, 57012, 55998},
    "MService": set(),   # everything else is in MService_screen.pak
    "BM3": set(),        # everything is in BM3_screen.pak (tools/tune_app.py)
    "MGFlasher": set(),  # everything is in MGFlasher_screen.pak
    "MHybrid": set(),    # everything is in MHybrid_screen.pak
    "SaveDiag": set(),   # everything is in SaveDiag_screen.pak
    "MDrive": set(),     # everything is in MDrive_screen.pak
    "MxDrive": set(),    # everything is in MxDrive_screen.pak
    "MDPF": set(),       # everything is in MDPF_screen.pak
    "MTyres": set(),     # everything is in MTyres_screen.pak
    # src/mstrobe.cpp: base car 57600 + lamp layers 57601-57616, buttons, blank / hint.
    "MStrobe": set(range(57600, 57617)) | set(range(57620, 57627)) | {55998, 59000},
    "MTools": {57750, 55998, 59000},
    "Airplay": {55998, 59000},   # the page picture and the hover preview (native/tools/make_airplay_app.py)
    # src/mtemps.cpp, Option C (native/tools/make_mtemps_art.py, 2026-11-23): 21 dial-arc steps, the page,
    # the rev guide (blank / 2500 / 3500) and the big digit glyphs 0-9, '-', blank (shared by the three readings).
    # 2026-11-26 temperature units: the Fahrenheit page 58151 and the smaller Fahrenheit digits 58720-58731.
    "MTemps": set(range(58100, 58121)) | {58150, 58151, 58152, 58160, 58161, 58162} | set(range(58700, 58712)) |
              set(range(58720, 58732)),
    # Split Stealth (2026-11-30): everything is in MLaunch_screen.pak; the iDrive page only uses the pictures its
    # XML names (the plain picture, the buttons' blank 58261, the hover preview).
    "MLaunch": set(),
    # M Apps' iDrive page is each app's plain picture with the strip (make_mapps.py keeps only what it names);
    # everything else is drawn full-screen from the five MApps_*_screen.pak.
    "MApps": set(),
}


# Extra files an app installs next to its usual seven (install.go plugin.extras): MShift's full-screen program
# (native/src/mshift_screen.c) and its picture pack (native/tools/make_screen_pack.py), 2026-11-26.
EXTRAS = {"MShift": (("out", "mshift-screen-qnx"), ("plugin", "MShift_screen.pak")),
          "MHDLive": (("out", "mhdlive-screen-qnx"), ("plugin", "MHDLive_screen.pak")),   # 2026-11-27 full-screen
          # 2026-11-27: MTemps, MBoost and MLaunch full-screen (native/src/dash_screen.c, tools/make_dash_pack.py)
          "MTemps": (("out", "dash-screen-qnx"), ("plugin", "MTemps_screen.pak")),
          "MBoost": (("out", "dash-screen-qnx"), ("plugin", "MBoost_screen.pak")),
          "MLaunch": (("out", "dash-screen-qnx"), ("plugin", "MLaunch_screen.pak")),
          # 2026-11-27: MStrobe full-screen
          "MCodes": (("out", "dash-screen-qnx"), ("plugin", "MCodes_screen.pak")),
          "MService": (("out", "dash-screen-qnx"), ("plugin", "MService_screen.pak")),   # 2026-12-08
          "BM3": (("out", "dash-screen-qnx"), ("plugin", "BM3_screen.pak")),               # 2026-12-09
          "MGFlasher": (("out", "dash-screen-qnx"), ("plugin", "MGFlasher_screen.pak")),   # 2026-12-09
          "MHybrid": (("out", "dash-screen-qnx"), ("plugin", "MHybrid_screen.pak")),       # 2026-12-10
          "SaveDiag": (("out", "dash-screen-qnx"), ("plugin", "SaveDiag_screen.pak")),     # 2026-12-12
          "MDrive": (("out", "dash-screen-qnx"), ("plugin", "MDrive_screen.pak"), ("out", "mdrive-health-qnx"), ("out", "mtyres-qnx")),   # 2026-12-15
          "MxDrive": (("out", "dash-screen-qnx"), ("plugin", "MxDrive_screen.pak")),   # 2026-12-15
          "MDPF": (("out", "dash-screen-qnx"), ("plugin", "MDPF_screen.pak")),         # 2026-12-16
          "MTyres": (("out", "dash-screen-qnx"), ("plugin", "MTyres_screen.pak"), ("out", "mtyres-qnx")),   # 2026-12-25
          "MStrobe": (("out", "dash-screen-qnx"), ("plugin", "MStrobe_screen.pak")),
          # the car-picture tool (our app); full-screen too (2026-11-27)
          # the accent colour tool and its list of our apps' button pictures (tools/make_accent_maps.py)
          "MTools": (("out", "mtools-picture-qnx"), ("out", "dash-screen-qnx"), ("plugin", "MTools_screen.pak"),
                     ("out", "mtools-accent-qnx"), ("plugin", "accent-apps.map"),
                     ("out", "mtools-theme-qnx"),    # the iDrive theme (2026-12-16)
                     ("out", "mtools-look-qnx")),    # app themes from the hard disk (2026-12-27)
          # the full-screen waiting page the receiver shows while no iPhone mirrors
          "Airplay": (("plugin", "Airplay_screen.pak"),),
          # 2026-12-07 M Apps: the five apps' own workers, v2's one full-screen window program, one pack per app.
          # Never the separate apps' programs (dash-screen-qnx, mshift-screen-qnx): see stale_files().
          "MApps": (("out", "mapps-screen-qnx"), ("out", "mboost-collector-qnx"), ("out", "mtemp-qnx"),
                    ("out", "mlaunch-qnx"), ("out", "mstrobe-qnx"),
                    ("plugin", "MApps_MShift_screen.pak"), ("plugin", "MApps_MBoost_screen.pak"),
                    ("plugin", "MApps_MTemps_screen.pak"), ("plugin", "MApps_MLaunch_screen.pak"),
                    ("plugin", "MApps_MStrobe_screen.pak"))}
PACK_MAGIC = b"MSP1"
# MStrobe car pictures (2026-12-09; native/tools/make_mstrobe_cars.py): payload/mstrobe-cars/<car>/ holds the
# three files the installer swaps in when another car than the default M240i is chosen (install.go mstrobeCarFiles).
CARS_DIR = "mstrobe-cars"
CAR_FILES = ("MStrobe_ALL_Images.zip", "MStrobe_screen.pak", "MApps_MStrobe_screen.pak")
CARS = ("M140i", "M2_Competition", "M3_Competition", "M4_Competition", "M5_Competition", "M6_Competition", "7_Series_750i")
# MHDLive's V2 look (2026-12-11; native/tools/make_mhd_v2.py): payload/mhdlive-v2/ holds the page and pack the
# installer swaps in when "V2" is chosen (install.go payloadPath). The pack is private first (MHD Tuning's logo).
V2_DIR = "mhdlive-v2"
V2_FILES = ("MHDLive.xml", "MHDLive_screen.pak")
# Looks (2026-12-20; native/tools/make_design_pack.py, make_nom_current.py): plugin/looks/<App>/<Look>/<file> are
# the files the installer swaps in for the look and the M branding chosen (install.go payloadPath).
LOOKS_DIR = "looks"


def source_of(native, folder, name):
    """The folder a built file comes from: native/private/<folder> when a private build has it there
    (MHDLive's pack with MHD Tuning's logo, 2026-11-30: not published), else native/<folder>."""
    private = native / "private" / folder
    return private if (private / name).is_file() else native / folder


def check_accent_map(path, native, payload=None):
    """The accent map lists our apps' files by sha256: they must be the files this payload installs (the staged ones,
    or with payload=None the ones staging would copy, private first)."""
    import hashlib
    lines = path.read_text().splitlines()
    if not lines or lines[0] != "MTOOLS-ACCENT-APPS 1" or lines[-1] != "end":
        raise ValueError(f"{path}: not an accent map")
    listed = {}
    for line in lines:
        if line.startswith("file "):
            _, app, name, sha = line.split()
            listed.setdefault((app, name), set()).add(sha)
    for (app, name), shas in listed.items():
        target = payload / app / name if payload else source_of(native, "plugin", name) / name
        # MStrobe's packs per car picture, the separate app and in M Apps: every car's version must be listed, and nothing else
        cars = payload / CARS_DIR if payload else native / "plugin" / "mstrobe_cars"
        versions = [target] + sorted(cars.glob(f"*/{name}"))
        # and the app without M branding (make_accent_maps.variants: not M Apps)
        nom = (payload / LOOKS_DIR if payload else native / "plugin" / LOOKS_DIR) / app / "Current-noM" / name
        versions += [nom] if app != "MApps" and nom.is_file() else []
        if {hashlib.sha256(v.read_bytes()).hexdigest() for v in versions} != shas:
            raise ValueError(f"{path}: {app}/{name} is not the file the map was made from "
                             "(run native/tools/make_accent_maps.py after the packs)")


def stale_files(payload, copies):
    """Files in an app's payload folder that this staging does not write (left from an earlier layout, e.g. M Apps v1's
    dash-screen-qnx / mshift-screen-qnx). The installer embeds the whole payload folder, so they would ship."""
    wanted = {destination for _, destination in copies}
    stale = []
    for app, _, _ in APPS:
        folder = payload / app
        if folder.is_dir():
            stale += [path for path in sorted(folder.iterdir()) if path.is_file() and path not in wanted]
    looks = payload / LOOKS_DIR
    stale += [path for path in sorted(looks.rglob("*")) if path.is_file() and path not in wanted] if looks.is_dir() else []
    return stale


def require_arm(path, elf_type):
    with path.open("rb") as binary:
        head = binary.read(20)
    if head[:6] != b"\x7fELF\x01\x01" or len(head) != 20:
        raise ValueError(f"{path}: expected a little-endian ELF32 file")
    if struct.unpack_from("<HH", head, 16) != (elf_type, 40):
        raise ValueError(f"{path}: unexpected ARM ELF type")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify the staged payload")
    args = parser.parse_args()
    # Rule (2026-11-27): the apps in alphabetical order in the iDrive list (native/tools/set_list_order.py).
    order = subprocess.run([sys.executable, "-B", str(ROOT / "native" / "tools" / "set_list_order.py"), "--check"],
                           capture_output=True, text=True)
    if order.returncode != 0:
        raise SystemExit("apps not in alphabetical order; run native/tools/set_list_order.py\n" + order.stdout)
    native = ROOT / "native"
    payload = ROOT / "payload"
    copies = []
    for app, worker, connector in APPS:
        destination = payload / app
        plugin = destination if args.check else native / "plugin"
        binary = destination if args.check else native / "out"
        manifest = plugin / f"{app}.manifest"
        description = plugin / f"{app}.xml"
        # The list pictures, private first like the extras (2026-12-09): MGFlasher's release zip carries a private
        # copy of the MG Flasher logo (native/private/plugin), the public source a text-only one.
        images = (plugin if args.check else source_of(native, "plugin", f"{app}_ALL_Images.zip")) / f"{app}_ALL_Images.zip"
        texts = plugin / f"{app}_ALL_Texts.zip"
        library = binary / f"lib{app}.so"
        # Save Diagnostics' worker is a shell script (savediag.go writes native/plugin/savediag-snapshot.sh).
        executable = (destination if args.check else native / "plugin") / worker if worker.endswith(".sh") else binary / worker
        config = ElementTree.parse(manifest)
        if config.findtext("name") != app or config.findtext("config/dependencies/pluginAppConnector/id") != connector:
            raise ValueError(f"{manifest}: app name or connector mismatch")
        if config.findtext("config/parameters/TextDBFile") != "{pluginDir}/" + texts.name:
            raise ValueError(f"{manifest}: missing or mismatched TextDBFile parameter")
        ids = {f'{node.attrib["imageId"]}.png' for node in ElementTree.parse(description).iter("imageIdModel")}
        ids |= {f"{identifier}.png" for identifier in RUNTIME_IMAGES[app]}
        with ZipFile(images) as archive:
            if archive.testzip() is not None or not ids <= set(archive.namelist()):
                raise ValueError(f"{images}: invalid archive or missing initial/runtime image")
        with ZipFile(texts) as archive:
            if archive.testzip() is not None or not archive.namelist():
                raise ValueError(f"{texts}: invalid or empty archive")
        require_arm(library, 3)
        if worker.endswith(".sh"):
            script = executable.read_bytes()
            if not script.startswith(b"#!/bin/sh\n") or b"\r" in script:
                raise ValueError(f"{executable}: not an LF shell script")
        else:
            require_arm(executable, 2)
        copies.extend((path, destination / path.name) for path in (manifest, description, images, texts, library, executable))
        for folder, name in EXTRAS.get(app, ()):
            extra = (destination if args.check else source_of(native, folder, name)) / name
            if name.endswith("-qnx"):
                require_arm(extra, 2)
            elif name == "accent-apps.map":
                check_accent_map(extra, native, payload if args.check else None)
            elif extra.read_bytes()[:4] != PACK_MAGIC:
                raise ValueError(f"{extra}: not a full-screen picture pack")
            copies.append((extra, destination / name))
    for car in CARS:
        for name in CAR_FILES:
            built = (payload / CARS_DIR if args.check else native / "plugin" / "mstrobe_cars") / car / name
            if name.endswith(".pak") and built.read_bytes()[:4] != PACK_MAGIC:
                raise ValueError(f"{built}: not a full-screen picture pack")
            if name.endswith(".zip"):
                default = source_of(native, "plugin", name) / name
                with ZipFile(built) as archive, ZipFile(default) as defaults:
                    if archive.testzip() is not None or sorted(archive.namelist()) != sorted(defaults.namelist()):
                        raise ValueError(f"{built}: invalid archive or not the default's pictures")
            copies.append((built, payload / CARS_DIR / car / name))
    for name in V2_FILES:
        built = payload / V2_DIR / name if args.check else source_of(native, "plugin/" + V2_DIR, name) / name
        if name.endswith(".pak") and built.read_bytes()[:8] != PACK_MAGIC + struct.pack("<I", 2):
            raise ValueError(f"{built}: not a version 2 picture pack (the plugin tells V2 by it)")
        if name.endswith(".xml"):
            ElementTree.parse(built)
        copies.append((built, payload / V2_DIR / name))
    looks = payload / LOOKS_DIR if args.check else native / "plugin" / LOOKS_DIR
    for app, screen in (("MShift", "MShift_screen.pak"), ("MApps", "MApps_MShift_screen.pak")):
        folder = looks / app
        generated = [folder / "Current", *(p.parent for p in folder.glob("*/" + screen))]
        for look in sorted(set(generated)):
            if not (look / "MShift_extended.pak").is_file():
                raise ValueError(f"{look}: run native/tools/mshift_theme_patches.py after building the looks")
    for built in sorted(looks.glob("*/*/*")) if looks.is_dir() else []:
        if built.suffix == ".pak" and built.read_bytes()[:4] != PACK_MAGIC:
            raise ValueError(f"{built}: not a full-screen picture pack")
        if built.suffix == ".zip":
            with ZipFile(built) as archive:
                if archive.testzip() is not None:
                    raise ValueError(f"{built}: damaged archive")
        copies.append((built, payload / LOOKS_DIR / built.parent.parent.name / built.parent.name / built.name))
    # A look is whole or not there: every look of an app holds the same files. The installer takes a file a look lacks
    # from the standard app without a word (install.go payloadPath), which would leave that app half in the look.
    whole = {}
    for built in looks.glob("*/*/*") if looks.is_dir() else []:
        look = built.parent.name
        if look not in ("Current", "Current-noM"):
            whole.setdefault((built.parent.parent.name, look.endswith("-noM")), {}).setdefault(look, set()).add(built.name)
    for (app, _), by_look in sorted(whole.items()):
        full = set().union(*by_look.values())
        for look, names in sorted(by_look.items()):
            if names != full:
                raise ValueError(f"{app}: the look {look} lacks {', '.join(sorted(full - names))}; build that look again")
    # appinstaller-fileops: the install helper.
    for name in ("appinstaller-fileops",):
        helper = payload / "tools" / name
        executable = helper if args.check else native / "out" / helper.name
        require_arm(executable, 2)
        copies.append((executable, helper))
    stale = stale_files(payload, copies)
    if args.check and stale:
        raise ValueError("not part of the payload (stage again): " + ", ".join(str(p) for p in stale))
    if args.check:
        for staged, _ in copies:
            kind = "plugin" if staged.suffix in (".xml", ".manifest", ".zip", ".pak", ".map", ".sh") else "out"
            current = source_of(native, kind, staged.name) / staged.name
            if staged.parent.parent.name == CARS_DIR:
                current = native / "plugin" / "mstrobe_cars" / staged.parent.name / staged.name
            if staged.parent.name == V2_DIR:
                current = source_of(native, "plugin/" + V2_DIR, staged.name) / staged.name
            if len(staged.parts) > 3 and staged.parts[-4] == LOOKS_DIR:
                current = native / "plugin" / LOOKS_DIR / staged.parent.parent.name / staged.parent.name / staged.name
            if not current.is_file() or current.read_bytes() != staged.read_bytes():
                raise ValueError(f"{staged}: differs from the current native build; stage again")
    if not args.check:
        for path in stale:
            path.unlink()
            print(f"removed {path.relative_to(ROOT)}: not part of the payload")
        for source, destination in copies:
            destination.parent.mkdir(parents=True, exist_ok=True)
            copyfile(source, destination)
    packed = payload_zip(payload, args.check)
    print(f"Verified all {len(APPS)} app payloads and the ARM helper ({packed >> 20} MB compressed).")


def payload_zip(payload, check):
    """payload.zip beside the payload folder: what the installer carries (source/payload_embed.go), every staged file
    compressed. Staging writes it; --check wants it to hold exactly the staged files. Returns its size."""
    import zlib
    from zipfile import ZIP_DEFLATED, ZipInfo
    target = payload.parent / "payload.zip"
    files = sorted(f for f in payload.rglob("*") if f.is_file())
    names = [f.relative_to(payload.parent).as_posix() for f in files]
    if check:
        if not target.is_file():
            raise ValueError(f"{target} is missing; stage again")
        with ZipFile(target) as archive:
            have = {i.filename: i.CRC for i in archive.infolist()}
        want = {n: zlib.crc32(f.read_bytes()) for n, f in zip(names, files)}
        if have != want:
            raise ValueError(f"{target} does not hold the staged payload; stage again")
    else:
        with ZipFile(target, "w", ZIP_DEFLATED, compresslevel=6) as archive:
            for name, f in zip(names, files):   # a fixed date: the same payload gives the same file
                archive.writestr(ZipInfo(name, (2026, 1, 1, 0, 0, 0)), f.read_bytes(), ZIP_DEFLATED, 6)
    return target.stat().st_size


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, ElementTree.ParseError) as error:
        raise SystemExit(f"{error}\nSee docs/BUILD.md for the required build inputs.") from None
