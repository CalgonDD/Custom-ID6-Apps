#!/usr/bin/env python3
"""Build one separate Windows installer per MShift freeze test build.

Each installer is the normal installer with only libMShift.so swapped for a test variant (built with the
switches in native/build.sh, see Diagnostics/MShift_test_builds_2026-11-18/README.md). It gets its own
.exe name and a window title naming the variant, so it can never be mistaken for the normal installer.

Output: dist/MShift-test-installers/<variant>/ID6 App Installer - MShift TEST <variant>.exe (+ .zip, sums).
Afterwards the normal build is put back in native/out and payload/ and checked, so the normal installer
(dist/ID6 App Installer.exe) keeps building from the default MShift.
"""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
VARIANTS_DIR = ROOT.parents[2] / "Diagnostics" / "MShift_test_builds_2026-11-18"
VARIANTS = {
    "old": "old first draw (baseline)",
    "mode1": "no screen writes",
    "mode2": "slow writes",
    "rescue": "lean draw + priority rescue",
}
OUT = ROOT / "native" / "out" / "libMShift.so"
STAGED = ROOT / "payload" / "MShift" / "libMShift.so"
DEST = ROOT / "dist" / "MShift-test-installers"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    default = VARIANTS_DIR / "libMShift_default.so"
    if sha(OUT) != sha(default) or sha(STAGED) != sha(default):
        raise SystemExit("native/out and payload/ must hold the default MShift build before starting")
    saved = OUT.read_bytes()
    try:
        for variant, what in VARIANTS.items():
            library = VARIANTS_DIR / f"libMShift_{variant}.so"
            shutil.copyfile(library, OUT)
            shutil.copyfile(library, STAGED)
            name = f"ID6 App Installer - MShift TEST {variant}"
            env = dict(os.environ, ID6_INSTALLER_NAME=name, ID6_BUILD_LABEL=f"MShift TEST {variant} ({what})")
            dest = DEST / variant
            if dest.exists():
                shutil.rmtree(dest)
            subprocess.run([sys.executable, "tools/build_release.py", str(dest)], cwd=ROOT, env=env, check=True)
            (dest / "WHAT-THIS-IS.txt").write_text(
                f"MShift TEST build: {variant} - {what}.\n"
                f"Only libMShift.so differs from the normal installer (sha256 {sha(library)}).\n"
                "See Diagnostics/MShift_test_builds_2026-11-18/README.md. Reinstall with the normal\n"
                "'ID6 App Installer.exe' to go back.\n")
    finally:
        OUT.write_bytes(saved)
        shutil.copyfile(OUT, STAGED)
    subprocess.run([sys.executable, "tools/stage_payload.py", "--check"], cwd=ROOT, check=True)
    print("Normal MShift build restored in native/out and payload/.")


if __name__ == "__main__":
    main()
