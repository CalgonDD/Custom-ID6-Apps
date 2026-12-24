"""tools/make_lang_pack.py (app languages, 2026-12-21): a language download lists every file and the screen file
each letters file was made for, exactly as the installer checks it (source/applang*.go)."""
import hashlib
import io
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import make_lang_pack  # noqa: E402


class MakeLangPack(unittest.TestCase):
    def test_the_list_matches_the_zip_and_the_screen_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, letters, out = tmp / "source", tmp / "letters", tmp / "out"
            (source / "payload/MBoost").mkdir(parents=True)
            (source / "payload/MBoost/MBoost_screen.pak").write_bytes(b"screen")
            (letters / "payload/MBoost").mkdir(parents=True)
            (letters / "payload/MBoost/MBoost_screen.pak.letters").write_bytes(b"letters")
            out.mkdir()
            info = make_lang_pack.pack("v2.2.0", "de", out, letters, b"ID6LANG1 de\n", source)
            listed = json.loads((out / "ID6-Lang-de.json").read_bytes())
            self.assertEqual(listed, info)
            self.assertEqual((listed["format"], listed["version"], listed["language"]), (1, "v2.2.0", "de"))
            zdata = (out / "ID6-Lang-de.zip").read_bytes()
            self.assertEqual((listed["zip_size"], listed["zip_sha256"]), (len(zdata), hashlib.sha256(zdata).hexdigest()))
            with zipfile.ZipFile(io.BytesIO(zdata)) as z:
                self.assertEqual({n: hashlib.sha256(z.read(n)).hexdigest() for n in z.namelist()}, listed["files"])
            self.assertEqual(sorted(listed["files"]), ["lang/de/ID6-lang.bin",
                                                       "lang/de/letters/payload/MBoost/MBoost_screen.pak.letters"])
            self.assertEqual(listed["bases"], {"payload/MBoost/MBoost_screen.pak": hashlib.sha256(b"screen").hexdigest()})

    def test_picture_patches_are_listed_with_their_screen_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, letters, pictures, out = tmp / "source", tmp / "letters", tmp / "pictures", tmp / "out"
            (source / "payload/looks/MCodes/Classic-noM").mkdir(parents=True)
            (source / "payload/looks/MCodes/Classic-noM/MCodes_patch.pak").write_bytes(b"look patch")
            (pictures / "payload/looks/MCodes/Classic-noM").mkdir(parents=True)
            (pictures / "payload/looks/MCodes/Classic-noM/MCodes_patch.pak").write_bytes(b"words")
            letters.mkdir()
            out.mkdir()
            listed = make_lang_pack.pack("v2.2.0", "de", out, letters, b"ID6LANG1 de\n", source, pictures)
            self.assertEqual(sorted(listed["files"]), ["lang/de/ID6-lang.bin",
                                                       "lang/de/pictures/payload/looks/MCodes/Classic-noM/MCodes_patch.pak"])
            self.assertEqual(listed["files"]["lang/de/pictures/payload/looks/MCodes/Classic-noM/MCodes_patch.pak"],
                             hashlib.sha256(b"words").hexdigest())
            self.assertEqual(listed["bases"], {"payload/looks/MCodes/Classic-noM/MCodes_patch.pak":
                                               hashlib.sha256(b"look patch").hexdigest()})


    def test_every_screen_file_of_the_app_files_has_a_base(self):
        # 2026-12-22: the installer refuses a download with nothing listed for a screen file it sends; one with no
        # words or letters to change is listed by its hash alone.
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, letters, out = tmp / "source", tmp / "letters", tmp / "out"
            for rel, data in {"payload/MBoost/MBoost_screen.pak": b"screen", "payload/looks/MShift/Clean/MShift_screen_5000.pak":
                              b"dial", "payload/MBoost/MBoost.xml": b"page"}.items():
                (source / rel).parent.mkdir(parents=True, exist_ok=True)
                (source / rel).write_bytes(data)
            letters.mkdir()
            out.mkdir()
            info = make_lang_pack.pack("v2.2.0", "de", out, letters, b"ID6LANG1 de\n", source)
            self.assertEqual(info["bases"], {"payload/MBoost/MBoost_screen.pak": hashlib.sha256(b"screen").hexdigest(),
                                             "payload/looks/MShift/Clean/MShift_screen_5000.pak": hashlib.sha256(b"dial").hexdigest()})

    def test_a_download_without_its_word_pictures_is_not_built(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, pictures = tmp / "source", tmp / "lang" / "pictures"
            (source / "payload/MBoost").mkdir(parents=True)
            (source / "payload/MBoost/MBoost_screen.pak").write_bytes(b"screen")
            (source / "payload/MBoost/MDrive_screen.pak").write_bytes(b"screen")
            self.assertIn("make_lang_patches.py", " ".join(make_lang_pack.pictures_problems(pictures, source)))
            pictures.mkdir(parents=True)
            def listing(files, failed=()):
                (pictures.parent / "patches.json").write_text(json.dumps({"failed_steps": list(failed), "files": files}))
                return make_lang_pack.pictures_problems(pictures, source)
            self.assertIn("make_lang_patches.py", " ".join(make_lang_pack.pictures_problems(pictures, source)))
            both = {"payload/MBoost/MBoost_screen.pak": {}, "payload/MBoost/MDrive_screen.pak": {}}
            self.assertEqual(listing(both), [])
            self.assertIn("payload/MBoost/MDrive_screen.pak", " ".join(listing({"payload/MBoost/MBoost_screen.pak": {}})))
            self.assertIn("make_mdpf.py", " ".join(listing(both, [["make_mdpf.py"]])))

    def test_a_theme_that_was_not_redrawn_is_not_built(self):
        # 2026-12-22: the gauge apps' themes come from the design kit's browser export, which make_lang_patches.py does
        # not redraw: their labels would stay English beside translated texts.
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, pictures = tmp / "source", tmp / "lang" / "pictures"
            files = {"payload/looks/MBoost/Brass/MBoost_screen.pak": {"pictures": 164, "unmatched": 163},
                     "payload/looks/MCodes/Brass/MCodes_screen.pak": {"pictures": 40, "unmatched": 0},
                     "payload/looks/MBoost/Current-noM/MBoost_screen.pak": {"pictures": 90, "unmatched": 1},   # the title
                     "payload/looks/MShift/Current/MShift_screen_5000.pak": {"pictures": 48, "unmatched": 48}}   # numbers
            for rel in files:
                (source / rel).parent.mkdir(parents=True, exist_ok=True)
                (source / rel).write_bytes(b"screen")
            pictures.mkdir(parents=True)
            (pictures.parent / "patches.json").write_text(json.dumps({"failed_steps": [], "files": files}))
            problems = make_lang_pack.pictures_problems(pictures, source)
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("MBoost: Brass", problems[0])

    def test_a_file_the_same_as_another_is_stored_once(self):
        # 2026-12-22: looks with and without M share most translated pictures; the installer reads "same" (applang_pack.go).
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, letters, pictures, out = tmp / "source", tmp / "letters", tmp / "pictures", tmp / "out"
            for look in ("Classic", "Classic-noM"):
                for d in (source, pictures, letters):
                    (d / "payload/looks/MTools" / look).mkdir(parents=True)
                (source / "payload/looks/MTools" / look / "MTools_screen.pak").write_bytes(look.encode())
                (pictures / "payload/looks/MTools" / look / "MTools_screen.pak").write_bytes(b"words")
                (letters / "payload/looks/MTools" / look / "MTools_screen.pak.letters").write_bytes(b"letters")
            out.mkdir()
            info = make_lang_pack.pack("v2.2.0", "de", out, letters, b"ID6LANG1 de\n", source, pictures)
            with zipfile.ZipFile(out / "ID6-Lang-de.zip") as z:
                self.assertEqual(sorted(z.namelist()), sorted(info["files"]))
            self.assertEqual(sorted(info["files"]), ["lang/de/ID6-lang.bin",
                                                     "lang/de/letters/payload/looks/MTools/Classic-noM/MTools_screen.pak.letters",
                                                     "lang/de/pictures/payload/looks/MTools/Classic-noM/MTools_screen.pak"])
            self.assertEqual(info["same"], {
                "lang/de/letters/payload/looks/MTools/Classic/MTools_screen.pak.letters":
                    "lang/de/letters/payload/looks/MTools/Classic-noM/MTools_screen.pak.letters",
                "lang/de/pictures/payload/looks/MTools/Classic/MTools_screen.pak":
                    "lang/de/pictures/payload/looks/MTools/Classic-noM/MTools_screen.pak"})
            self.assertEqual(len(info["bases"]), 2)

    def test_mstrobe_car_copies_are_left_out(self):
        # The installer never reads them (it keys by the screen file read and the look's patch; car pictures have no
        # words), and they were 40% of a download.
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source, letters, pictures, out = tmp / "source", tmp / "letters", tmp / "pictures", tmp / "out"
            for d in (source / "payload/mstrobe-cars/M140i", source / "payload/MStrobe", letters / "payload/mstrobe-cars/M140i",
                      pictures / "payload/mstrobe-cars/M140i", pictures / "payload/MStrobe", out):
                d.mkdir(parents=True)
            for f in ("payload/mstrobe-cars/M140i/MStrobe_screen.pak", "payload/MStrobe/MStrobe_screen.pak"):
                (source / f).write_bytes(b"screen")
                (pictures / f).write_bytes(b"patch")
            (letters / "payload/mstrobe-cars/M140i/MStrobe_screen.pak.letters").write_bytes(b"letters")
            info = make_lang_pack.pack("v2.2.0", "de", out, letters, b"ID6LANG1 de\n", source, pictures)
            self.assertEqual(sorted(info["files"]), ["lang/de/ID6-lang.bin", "lang/de/pictures/payload/MStrobe/MStrobe_screen.pak"])


class LangLetters(unittest.TestCase):
    def test_every_source_file_with_texts_belongs_to_an_app(self):
        """Emulator 2026-12-23: MDrive, MxDrive and MDPF showed "?" for every accented or non-Latin letter, because
        their source files were in no app's list and so their letters were never added to the screen files."""
        import make_lang_letters
        strings = json.loads((Path(__file__).resolve().parents[1] / "i18n" / "strings.json").read_text(encoding="utf-8"))
        prefixes = [p for p, _ in make_lang_letters.APP_OF] + list(make_lang_letters.SHARED)
        lost = sorted({f for files in strings.values() for f in files
                       if f.startswith("src/") and not any(f.split("/")[-1].startswith(p) for p in prefixes)})
        self.assertEqual(lost, [])


if __name__ == "__main__":
    unittest.main()
