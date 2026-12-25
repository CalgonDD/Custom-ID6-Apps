#!/usr/bin/env python3
"""Package the current Windows WebView2 installer from verified local payloads."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def add_apk(dest, apk, hashes):
    """Copies the signed phone app (tools/build_android_release.py) into the release under its public name."""
    out = dest / "ID6-App-Installer-Android.apk"
    shutil.copyfile(apk, out)
    hashes[out.name] = hashlib.sha256(out.read_bytes()).hexdigest()


def launcher_info(binary, tag):
    """The list the installer checks before it updates itself (selfupdate.go): the new exe's version, size and hash."""
    data = binary.read_bytes()
    return json.dumps({"format": 1, "installer": "windows-x64", "version": tag,
                       "exe_sha256": hashlib.sha256(data).hexdigest(), "exe_size": len(data)}, indent=1) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dest", nargs="?", type=Path, help="output folder (default: dist)")
    parser.add_argument("--apk", type=Path, help="signed Android app to add to the release")
    args = parser.parse_args()
    os.chdir(ROOT)
    subprocess.run([sys.executable, "tools/stage_payload.py", "--check"], check=True)
    os.environ.update(GOOS="windows", GOARCH="amd64", CGO_ENABLED="0")
    dest = args.dest.resolve() if args.dest else ROOT / "dist"
    dest.mkdir(parents=True, exist_ok=True)
    # Special builds (tools/build_mshift_test_installers.py) set these; the normal installer leaves them unset.
    name = os.environ.get("ID6_INSTALLER_NAME", "ID6 App Installer")
    label = os.environ.get("ID6_BUILD_LABEL", "")
    ldflags = "-s -w -H windowsgui" + (f" -X 'main.buildLabel={label}'" if label else "")
    # App downloads (appfiles.go): the release tag this installer's built-in apps are, and, for test builds
    # only, where to fetch app files from instead of GitHub. No tag: downloads stay off.
    tag = os.environ.get("ID6_RELEASE_TAG", "")
    if tag and not label:   # a real release (special builds carry a label): what the phone builder also refuses
        if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
            sys.exit("ID6_RELEASE_TAG must be a full release like v1.9.0")
        for test_only in ("ID6_RELEASES_URL", "ID6_RELEASES_API"):
            if os.environ.get(test_only):
                sys.exit(test_only + " is for test builds only: unset it for a release")
        if not os.environ.get("ID6_PACK_KEY"):
            sys.exit("ID6_PACK_KEY is not set: a release without signed app files can never download apps or update")
    if tag:
        ldflags += f" -X 'main.installerVersion={tag}'"
    for env, var in (("ID6_BUILD_ID", "buildID"), ("ID6_RELEASES_URL", "releasesURL"), ("ID6_RELEASES_API", "releasesAPI")):
        if os.environ.get(env):
            ldflags += f" -X 'main.{var}={os.environ[env]}'"
    binary = dest / f"{name}.exe"
    subprocess.run(["go", "build", "-mod=vendor", "-trimpath", "-ldflags=" + ldflags, "-o", str(binary), "."], check=True)
    archive = dest / (name.replace(" - ", "-").replace(" ", "-") + "-Windows-x64.zip" if label else "ID6-App-Installer-Windows-x64.zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(binary, binary.name)
        z.write(ROOT / "README.md", "Quick Start.md")
        z.write(ROOT.parent / "LICENSE", "LICENSE")   # the one GitHub shows; source/LICENSE is a copy
        for file in sorted((ROOT / "third-party").rglob("*")):
            if file.is_file():
                z.write(file, file.relative_to(ROOT))
    files = sorted(p for p in (ROOT / "payload").rglob("*") if p.is_file())
    hashes = {p.relative_to(ROOT).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
    hashes[binary.name] = hashlib.sha256(binary.read_bytes()).hexdigest()
    hashes[archive.name] = hashlib.sha256(archive.read_bytes()).hexdigest()
    # The signed app files the installer downloads (ID6-App-Files.zip/.json/.json.sig), when the owner's key
    # file is named in ID6_PACK_KEY.
    if tag and os.environ.get("ID6_PACK_KEY"):
        env = {k: v for k, v in os.environ.items() if k not in ("GOOS", "GOARCH")}
        subprocess.run(["go", "run", "-mod=vendor", "./tools/packkey", "pack", tag, str(dest)], check=True, env=env)
        packs = ["ID6-App-Files.zip", "ID6-App-Files.json", "ID6-App-Files.json.sig"]
        # The installer updating itself (selfupdate.go): signed with the same key. Upload the exe exactly as built
        # here; a special build (another name) is never offered as an update.
        if binary.name == "ID6 App Installer.exe":
            info = dest / "ID6-Installer-Windows.json"
            info.write_text(launcher_info(binary, tag), newline="\n")
            subprocess.run(["go", "run", "-mod=vendor", "./tools/packkey", "sign", str(info)], check=True, env=env)
            packs += [info.name, info.name + ".sig"]
        for pack in packs:
            hashes[pack] = hashlib.sha256((dest / pack).read_bytes()).hexdigest()
    if args.apk:
        add_apk(dest, args.apk.resolve(), hashes)
    (dest / "SHA256SUMS.json").write_text(json.dumps(hashes, indent=2) + "\n")
    print("Built", binary)
    print("Packaged", archive)


if __name__ == "__main__":
    main()
