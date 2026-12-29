#!/usr/bin/env python3
"""build_release.py --apk: the phone app goes into the release folder and SHA256SUMS.json."""
import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_release  # noqa: E402


class AddApkTest(unittest.TestCase):
    def test_apk_is_copied_under_the_release_name_with_its_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            apk = Path(tmp) / "app-release.apk"
            apk.write_bytes(b"PK fake apk")
            dest = Path(tmp) / "dist"
            dest.mkdir()
            hashes = {}
            build_release.add_apk(dest, apk, hashes)
            out = dest / "ID6-App-Installer-Android.apk"
            self.assertEqual(out.read_bytes(), b"PK fake apk")
            self.assertEqual(hashes, {out.name: hashlib.sha256(b"PK fake apk").hexdigest()})


class LauncherInfoTest(unittest.TestCase):
    def test_the_installer_update_list_has_the_exe_hash_size_and_version(self):
        import json
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "ID6 App Installer.exe"
            exe.write_bytes(b"MZ fake exe")
            self.assertEqual(json.loads(build_release.launcher_info(exe, "v2.2.0")), {
                "format": 1, "installer": "windows-x64", "version": "v2.2.0",
                "exe_sha256": hashlib.sha256(b"MZ fake exe").hexdigest(), "exe_size": 11})


class AndroidReleaseTagTest(unittest.TestCase):
    def test_a_beta_tag_is_refused_because_the_phone_app_could_never_get_apps(self):
        import build_android_release
        self.assertTrue(build_android_release.tag_ok("v1.9.0"))
        for tag in ("v1.9.0-beta.1", "1.9.0", "v1.9", ""):
            self.assertFalse(build_android_release.tag_ok(tag), tag)


class PageSizeTest(unittest.TestCase):
    """Phones with 16 KB memory pages (Android 15+) refuse a library whose parts are aligned to less."""

    @staticmethod
    def elf(align):
        head = bytearray(64)
        head[:6] = b"\x7fELF\x02\x01"
        struct.pack_into("<Q", head, 32, 64)        # program headers start
        struct.pack_into("<HH", head, 54, 56, 1)    # their size and count
        return bytes(head) + struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, 0, 0, align)

    def test_the_phone_update_number_comes_from_the_tag_not_the_branch(self):
        import build_android_release
        # It was the commit count: 222 at v2.1.0, but 49 on the public branch, so that build would not install over it.
        self.assertEqual(build_android_release.version_code("v2.1.1"), 20101)
        self.assertGreater(build_android_release.version_code("v2.1.1"), 258)   # above every number already released
        self.assertGreater(build_android_release.version_code("v2.2.0"), build_android_release.version_code("v2.1.9"))

    def test_4k_alignment_is_refused_and_16k_accepted(self):
        import build_android_lib
        self.assertFalse(build_android_lib.fits_16k_pages(self.elf(0x1000)))
        self.assertTrue(build_android_lib.fits_16k_pages(self.elf(0x4000)))


if __name__ == "__main__":
    unittest.main()
