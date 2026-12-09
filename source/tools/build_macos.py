#!/usr/bin/env python3
"""Build the macOS ID6 App Installer application bundle and DMG."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    print("+", " ".join(str(arg) for arg in args))
    subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def main():
    os.chdir(ROOT)
    run(sys.executable, "tools/stage_payload.py", "--check")
    dest = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "dist"
    dest.mkdir(parents=True, exist_ok=True)

    builds = []
    for arch in ("amd64", "arm64"):
        binary = dest / ("ID6 App Installer-" + arch)
        env = os.environ.copy()
        env.update(GOOS="darwin", GOARCH=arch, CGO_ENABLED="0")
        run("go", "build", "-mod=vendor", "-trimpath", "-ldflags=-s -w",
            "-o", str(binary), ".", env=env)
        builds.append(binary)

    bundle = dest / "ID6 App Installer.app"
    if bundle.exists():
        shutil.rmtree(bundle)
    macos = bundle / "Contents" / "MacOS"
    resources = bundle / "Contents" / "Resources"
    macos.mkdir(parents=True)
    resources.mkdir(parents=True)

    universal = macos / "ID6 App Installer"
    if shutil.which("lipo"):
        run("lipo", "-create", *builds, "-output", str(universal))
    else:
        shutil.copyfile(builds[-1], universal)
    universal.chmod(0o755)

    plist = """<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>ID6 App Installer</string>
  <key>CFBundleDisplayName</key><string>ID6 App Installer</string>
  <key>CFBundleIdentifier</key><string>com.custom-id6-apps.installer</string>
  <key>CFBundleExecutable</key><string>ID6 App Installer</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
</dict>
</plist>
"""
    (bundle / "Contents" / "Info.plist").write_text(plist)

    dmg = dest / "ID6-App-Installer-macOS.dmg"
    if dmg.exists():
        dmg.unlink()
    if shutil.which("hdiutil"):
        staging = dest / "_dmg_staging"
        if staging.exists():
            shutil.rmtree(staging)
        staging.mkdir()
        shutil.copytree(bundle, staging / bundle.name, symlinks=True)
        run("hdiutil", "create", "-volname", "ID6 App Installer",
            "-srcfolder", str(staging), "-ov", "-format", "UDZO", str(dmg))
        shutil.rmtree(staging)
    else:
        dmg = dest / "ID6-App-Installer-macOS.zip"
        if dmg.exists():
            dmg.unlink()
        with zipfile.ZipFile(dmg, "w", zipfile.ZIP_DEFLATED) as archive:
            for file in bundle.rglob("*"):
                if file.is_file():
                    archive.write(file, file.relative_to(dest))

    for binary in builds:
        binary.unlink()

    hashes = {}
    for file in sorted(p for p in (ROOT / "payload").rglob("*") if p.is_file()):
        hashes[file.relative_to(ROOT).as_posix()] = hashlib.sha256(file.read_bytes()).hexdigest()
    hashes[bundle.name] = hashlib.sha256(universal.read_bytes()).hexdigest()
    if dmg.exists():
        hashes[dmg.name] = hashlib.sha256(dmg.read_bytes()).hexdigest()
    (dest / "SHA256SUMS-macOS.json").write_text(
        json.dumps(hashes, indent=2) + "\n")
    print("Built", bundle)
    print("Packaged", dmg)


if __name__ == "__main__":
    import json
    main()
