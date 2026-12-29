#!/usr/bin/env python3
"""Build the signed Android app for a release: ID6-App-Installer-Android.apk.

Needs ID6_RELEASE_TAG (the GitHub tag, e.g. v1.9.0), the release signing key in ID6_KEYSTORE, ID6_KEYSTORE_PASS,
ID6_KEY_ALIAS, ID6_KEY_PASS (never in git, never printed), and the app-files public key either in appfiles_key.go
or in ID6_PACK_PUBLIC_KEY: the phone app carries no apps, so without the key it could never get any.
Then: python tools/build_release.py --apk <printed path>.
"""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
ANDROID = ROOT.parent / "android"
SIGNING = ("ID6_KEYSTORE", "ID6_KEYSTORE_PASS", "ID6_KEY_ALIAS", "ID6_KEY_PASS")


def tag_ok(tag):
    """A full release tag only: downloads stay off for beta tags (appfiles.go downloadsAllowed), and the phone app
    carries no apps, so a beta-tagged phone app could never get any."""
    return re.fullmatch(r"v\d+\.\d+\.\d+", tag) is not None


def version_code(tag):
    """The phone's update number, from the tag: v2.1.1 -> 20101. It was the commit count (258 at most), which differs
    per branch (49 on the public one), so a build from another branch could be lower and phones would refuse it."""
    major, minor, patch = (int(n) for n in tag[1:].split("."))
    return major * 10000 + minor * 100 + patch


def main():
    missing = [v for v in ("ID6_RELEASE_TAG",) + SIGNING if not os.environ.get(v)]
    if missing:
        sys.exit("Missing: " + ", ".join(missing))
    if not tag_ok(os.environ["ID6_RELEASE_TAG"]):
        sys.exit("ID6_RELEASE_TAG must be a full release like v1.9.0 (no beta: the phone app could not get apps)")
    for test_only in ("ID6_RELEASES_URL", "ID6_RELEASES_API"):
        if os.environ.get(test_only):
            sys.exit(test_only + " is for test builds only: unset it for a release")
    key_in_source = re.search(r'packPublicKey = "([^"]+)"', (ROOT / "appfiles_key.go").read_text(encoding="utf-8"))
    if not key_in_source and not os.environ.get("ID6_PACK_PUBLIC_KEY"):
        sys.exit("No app-files public key: set packPublicKey in appfiles_key.go (go run ./tools/packkey new KEYFILE)")
    subprocess.run([sys.executable, "-B", "tools/build_android_lib.py"], cwd=ROOT, check=True)
    env = dict(os.environ, ID6_VERSION_CODE=str(version_code(os.environ["ID6_RELEASE_TAG"])))
    gradlew = ANDROID / ("gradlew.bat" if os.name == "nt" else "gradlew")
    subprocess.run([str(gradlew), "clean", "assembleRelease", "--console=plain", "-q"], cwd=ANDROID, env=env,
                   check=True)
    apk = ANDROID / "app/build/outputs/apk/release/app-release.apk"
    if not apk.is_file():
        sys.exit("No signed APK at " + str(apk) + " (unsigned builds are named app-release-unsigned.apk)")
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
               or Path.home() / "AppData/Local/Android/Sdk")
    tools = sorted((sdk / "build-tools").glob("*/apksigner*"))
    if not tools:
        sys.exit("apksigner not found under " + str(sdk / "build-tools"))
    subprocess.run([str(tools[-1]), "verify", str(apk)], check=True)
    print("Signed", apk)
    print("sha256", hashlib.sha256(apk.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
