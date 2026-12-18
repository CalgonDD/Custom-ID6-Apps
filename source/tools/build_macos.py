#!/usr/bin/env python3
"""Build the macOS ID6 App Installer application bundle and DMG."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    print("+", " ".join(str(arg) for arg in args))
    subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def parse_args():
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_dir_pos", nargs="?", type=Path,
                        help="output directory (default: dist/)")
    payload = parser.add_mutually_exclusive_group()
    payload.add_argument("--payload-dir", type=Path,
                         help="directory containing a complete staged payload")
    payload.add_argument("--payload-archive", type=Path,
                         help="ZIP containing payload/<app>/ folders (default: payload/ID6-App-Installer-payloads.zip)")
    parser.add_argument("--output-dir", type=Path,
                        help="output directory (default: dist/)")
    return parser.parse_args()


PAYLOAD_FOLDERS = (
    "Airplay", "BM3", "MApps", "MBoost", "MCodes", "MGFlasher", "MHDLive",
    "MHybrid", "MLaunch", "MService", "MShift", "MStrobe", "MTemps", "MTools",
    "SaveDiag", "mhdlive-v2", "mstrobe-cars", "tools",
)


def extract_payload_archive(archive, destination):
    allowed = set(PAYLOAD_FOLDERS)
    extracted = 0
    with zipfile.ZipFile(archive) as source:
        for info in source.infolist():
            if not info.filename.startswith("payload/"):
                continue
            relative = Path(*Path(info.filename).parts[1:])
            if not relative.parts or relative.parts[0] not in allowed:
                continue
            if any(part in ("", ".", "..") for part in relative.parts):
                raise SystemExit(f"Unsafe payload archive path: {info.filename}")
            mode = (info.external_attr >> 16) & 0o170000
            if mode == 0o120000:
                raise SystemExit(f"Symlinks are not allowed in payload archives: {info.filename}")
            target = destination / relative
            if info.is_dir():
                target.mkdir(parents=True, exist_ok=True)
                continue
            if mode not in (0, 0o100000):
                raise SystemExit(f"Unsupported payload archive entry: {info.filename}")
            target.parent.mkdir(parents=True, exist_ok=True)
            with source.open(info) as src, target.open("xb") as dst:
                shutil.copyfileobj(src, dst)
            extracted += 1
    if extracted == 0:
        raise SystemExit(f"No supported payload files found in {archive}")


def install_payload(source):
    payload = ROOT / "payload"
    source = source.expanduser().resolve()
    if not source.is_dir():
        raise SystemExit(f"Payload directory does not exist: {source}")
    run(sys.executable, "tools/stage_payload.py", "--check-payload", "--payload-dir", source)
    if source != payload.resolve():
        for name in PAYLOAD_FOLDERS:
            item = source / name
            existing = payload / name
            if not item.is_dir():
                if existing.exists():
                    raise SystemExit(f"Payload source is missing {name}, but {existing} already exists.")
                continue
            if existing.exists():
                if not existing.is_dir() or not same_payload_tree(item, existing):
                    raise SystemExit(
                        f"Refusing to replace different or unsafe payload data in {existing}. "
                        "Move that folder aside before building."
                    )
                continue
            shutil.copytree(item, existing)
    run(sys.executable, "tools/stage_payload.py", "--check-payload", "--payload-dir", payload)


def same_payload_tree(left, right):
    def files(root):
        result = {}
        for path in root.rglob("*"):
            if path.is_symlink():
                return None
            if path.is_file():
                result[path.relative_to(root)] = path
        return result

    left_files, right_files = files(left), files(right)
    if left_files is None or right_files is None or left_files.keys() != right_files.keys():
        return False
    return all(left_files[name].read_bytes() == right_files[name].read_bytes() for name in left_files)


def prepare_payload(payload_dir, payload_archive):
    if payload_dir is not None:
        install_payload(payload_dir)
        return
    if payload_archive is None:
        candidate = ROOT / "payload" / "ID6-App-Installer-payloads.zip"
        payload_archive = candidate if candidate.is_file() else None
    if payload_archive is not None:
        payload_archive = payload_archive.expanduser().resolve()
        if not payload_archive.is_file():
            raise SystemExit(f"Payload archive does not exist: {payload_archive}")
        with tempfile.TemporaryDirectory(prefix="id6-payload-") as temp:
            extracted = Path(temp)
            extract_payload_archive(payload_archive, extracted)
            install_payload(extracted)
        return

    # If all QNX products are already available in this checkout, stage and
    # compare them. Otherwise validate the transferred payload independently.
    if (ROOT / "native" / "out" / "appinstaller-fileops").is_file():
        run(sys.executable, "tools/stage_payload.py")
        run(sys.executable, "tools/stage_payload.py", "--check")
    else:
        run(sys.executable, "tools/stage_payload.py", "--check-payload")


def main():
    os.chdir(ROOT)
    args = parse_args()
    prepare_payload(args.payload_dir, args.payload_archive)
    dest = (args.output_dir or args.output_dir_pos or ROOT / "dist").expanduser().resolve()
    if not shutil.which("lipo"):
        raise SystemExit("lipo is required to create the advertised universal macOS app; install Xcode Command Line Tools.")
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
    run("lipo", "-create", *builds, "-output", str(universal))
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
  <key>NSLocalNetworkUsageDescription</key><string>Connect to the vehicle's iDrive head unit and diagnostic gateway over a directly attached ENET cable.</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
</dict>
</plist>
"""
    (bundle / "Contents" / "Info.plist").write_text(plist)

    if shutil.which("codesign"):
        entitlements = dest / "_id6_entitlements.plist"
        entitlements.write_text("""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>com.apple.security.network.client</key><true/>
</dict>
</plist>
""")
        run("codesign", "--force", "--deep", "--sign", "-", "--entitlements",
            str(entitlements), str(bundle))
        entitlements.unlink()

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
