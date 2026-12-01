#!/usr/bin/env python3
"""Build the separate MBoost/MShift FAST test installer (owner's request 2026-11-20).

The installer is the normal one with only libMBoost.so and libMShift.so swapped for the FAST_DRAW=1 build
(native/build.sh: 100 ms tick instead of 250 ms, MShift lean ramp 1 s instead of 5 s, rescue on). The
libraries come from Diagnostics/Fast_draw_test_2026-11-20/. It gets its own .exe name and window title,
so it can never be mistaken for the normal installer.

Output: dist/Fast-test-installer/ID6 App Installer - FAST TEST.exe (+ .zip, sums).
Afterwards the normal libraries are put back in native/out and payload/ and checked.
"""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FAST_DIR = ROOT.parents[2] / "Diagnostics" / "Fast_draw_test_2026-11-20"
LIBS = {"libMBoost.so": "MBoost", "libMShift.so": "MShift"}
DEST = ROOT / "dist" / "Fast-test-installer"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    subprocess.run([sys.executable, "tools/stage_payload.py", "--check"], cwd=ROOT, check=True)
    saved = {lib: (ROOT / "native" / "out" / lib).read_bytes() for lib in LIBS}
    for lib in LIBS:
        if sha(FAST_DIR / lib) == hashlib.sha256(saved[lib]).hexdigest():
            raise SystemExit(f"{lib}: the fast build is the same as the normal one")
    try:
        for lib, app in LIBS.items():
            shutil.copyfile(FAST_DIR / lib, ROOT / "native" / "out" / lib)
            shutil.copyfile(FAST_DIR / lib, ROOT / "payload" / app / lib)
        name = "ID6 App Installer - FAST TEST"
        env = dict(os.environ, ID6_INSTALLER_NAME=name,
                   ID6_BUILD_LABEL="FAST TEST (MBoost + MShift 100 ms tick, rescue on)")
        if DEST.exists():
            shutil.rmtree(DEST)
        subprocess.run([sys.executable, "tools/build_release.py", str(DEST)], cwd=ROOT, env=env, check=True)
        (DEST / "WHAT-THIS-IS.txt").write_text(
            "FAST TEST build: MBoost and MShift redraw every 100 ms instead of 250 ms (up to 30 screen\n"
            "updates a second instead of 12); MShift's slow start after opening is 1 s instead of 5 s.\n"
            "Everything else is the normal installer. Only these two files differ:\n"
            + "".join(f"  {lib} sha256 {sha(FAST_DIR / lib)}\n" for lib in LIBS)
            + "Reinstall with the normal 'ID6 App Installer.exe' to go back.\n")
    finally:
        for lib, app in LIBS.items():
            (ROOT / "native" / "out" / lib).write_bytes(saved[lib])
            shutil.copyfile(ROOT / "native" / "out" / lib, ROOT / "payload" / app / lib)
    subprocess.run([sys.executable, "tools/stage_payload.py", "--check"], cwd=ROOT, check=True)
    print("Normal MBoost/MShift restored in native/out and payload/.")


if __name__ == "__main__":
    main()
