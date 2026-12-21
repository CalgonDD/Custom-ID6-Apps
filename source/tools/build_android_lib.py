#!/usr/bin/env python3
"""Build the installer as the Android app's library: libid6installer.so for arm64. It carries no apps: it downloads them
(appfiles.go). ID6_RELEASE_TAG stamps the version (no tag: downloads stay off); ID6_RELEASES_URL /
ID6_RELEASES_API and ID6_PACK_PUBLIC_KEY point a test build at a test server and test key, as in tools/build_release.py.

Usage: python -B tools/build_android_lib.py [OUT_DIR]   (default: ../android/app/src/main/jniLibs/arm64-v8a)
Needs the Android NDK: ANDROID_NDK_HOME, or the newest folder under %LOCALAPPDATA%/Android/Sdk/ndk.
"""
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]          # source/
DEFAULT_OUT = ROOT.parent / "android" / "app" / "src" / "main" / "jniLibs" / "arm64-v8a"
MIN_SDK = 29                                          # Android 10 (plan: minSdk 29)


def find_ndk():
    if os.environ.get("ANDROID_NDK_HOME"):
        return Path(os.environ["ANDROID_NDK_HOME"])
    base = Path(os.environ.get("LOCALAPPDATA", "")) / "Android" / "Sdk" / "ndk"
    versions = sorted((p for p in base.glob("*") if p.is_dir()),
                      key=lambda p: [int(x) if x.isdigit() else 0 for x in p.name.split(".")])
    if not versions:
        raise SystemExit("No Android NDK found: install it or set ANDROID_NDK_HOME")
    return versions[-1]


def fits_16k_pages(elf):
    """Every loadable part of this 64-bit library is aligned for phones with 16 KB memory pages (Android 15+)."""
    start = struct.unpack_from("<Q", elf, 32)[0]
    size, count = struct.unpack_from("<HH", elf, 54)
    headers = [struct.unpack_from("<IIQQQQQQ", elf, start + i * size) for i in range(count)]
    loads = [h for h in headers if h[0] == 1]
    return bool(loads) and all(h[7] >= 0x4000 for h in loads)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_OUT
    bin_dir = find_ndk() / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64" / "bin"
    cc = bin_dir / f"aarch64-linux-android{MIN_SDK}-clang.cmd"
    if not cc.exists():
        raise SystemExit(f"NDK compiler not found: {cc}")
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GOOS="android", GOARCH="arm64", CGO_ENABLED="1", CC=str(cc))
    lib = out / "libid6installer.so"
    ldflags = "-s -w -extldflags=-Wl,-z,max-page-size=16384"
    for env_name, var in (("ID6_RELEASE_TAG", "installerVersion"), ("ID6_BUILD_ID", "buildID"), ("ID6_RELEASES_URL", "releasesURL"),
                          ("ID6_RELEASES_API", "releasesAPI"),
                          ("ID6_PACK_PUBLIC_KEY", "packPublicKey")):  # test builds only
        if os.environ.get(env_name):
            ldflags += f" -X 'main.{var}={os.environ[env_name]}'"
    tags = ["-tags=withapps"] if os.environ.get("ID6_WITH_APPS") else []   # a test build: try apps before their release
    subprocess.run(["go", "build", "-mod=vendor", "-trimpath", "-buildmode=c-shared", *tags, "-ldflags=" + ldflags,
                    "-o", str(lib), "."], cwd=ROOT, env=env, check=True)
    (out / "libid6installer.h").unlink(missing_ok=True)   # c-shared writes a header the app doesn't use
    if not fits_16k_pages(lib.read_bytes()):
        raise SystemExit(f"{lib} would not load on phones with 16 KB memory pages")
    print(f"Built {lib} ({lib.stat().st_size // (1 << 20)} MB)")


if __name__ == "__main__":
    main()
