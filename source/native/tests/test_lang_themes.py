"""tools/make_lang_themes.py: which theme words are translated, and that a design that changed is never shipped."""
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest import mock

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import make_lang_themes as themes  # noqa: E402

TABLE = {"NOW": "JETZT", "SHIFT AT %d": "SCHALTEN BEI %d", "Boost": "Ladedruck", "Cold": "Kalt"}


def picture(folder, code, name, colour):
    (folder / code).mkdir(parents=True, exist_ok=True)
    Image.new("RGBA", (4, 2), colour).save(folder / code / name)


class Words(unittest.TestCase):
    def setUp(self):
        table = (TABLE, {k.upper(): v.upper() for k, v in TABLE.items()}, "de")
        p = mock.patch.object(themes, "tables", return_value=table)
        p.start()
        self.addCleanup(p.stop)
        self.addCleanup(themes.MISSING.clear)

    def test_short_words_numbers_and_capitals(self):
        with mock.patch.dict(themes.SHORT, {"de": {"SHIFT AT %d": ["AB %d"]}}):
            self.assertEqual(themes.translations("de", ["NOW", "SHIFT AT 5500", "COLD"]),
                             {"NOW": ["JETZT"], "SHIFT AT 5500": ["SCHALTEN BEI 5500", "AB 5500"], "COLD": ["KALT"]})

    def test_app_names_and_units_stay_and_a_missing_word_is_reported(self):
        self.assertEqual(themes.translations("de", ["Boost", "0-60 MPH", "RPM x1000", "-8s", "OK", "Too hot", "GO"]), {})
        self.assertEqual(themes.MISSING, {("de", "Too hot"), ("de", "GO")})

    def test_one_side_of_a_two_part_text(self):   # MHybrid looks draw "charging  /  using" as two words
        with mock.patch.dict(TABLE, {"charging  /  using": "lädt  /  verbraucht"}):
            self.assertEqual(themes.translations("de", ["charging", "using"]), {"charging": ["lädt"], "using": ["verbraucht"]})


class Pictures(unittest.TestCase):
    def test_only_changed_pictures_and_never_a_changed_design(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            for name in ("MBoost_Neon_7.png", "MBoost_Neon_8.png", "MBoost_Neon_noM_7.png"):
                picture(out, "en", name, "red")
                picture(out, "de", name, "blue" if "_7" in name else "red")
            words = [v for n in (7, 8) for v in themes.record(n, out / "en" / f"MBoost_Neon_{n}.png")]
            screen = struct.pack(f"<{9 + len(words)}I", 0x3150534D, 2, 0, 0, 0, 2, *words, 0, 0, 0)
            for look in ("Neon", "Neon-noM"):
                (out / "payload/looks/MBoost" / look).mkdir(parents=True)
                (out / "payload/looks/MBoost" / look / "MBoost_screen.pak").write_bytes(screen)
            make = lambda: themes.patches(out, ["de"], out / "payload", lambda c: out / "made" / c, "MBoost", "Neon")  # noqa: E731
            sizes = make()["de"]
            self.assertEqual({rel: n for rel, (n, _) in sizes.items()}, {
                "payload/looks/MBoost/Neon/MBoost_screen.pak": 1, "payload/looks/MBoost/Neon-noM/MBoost_screen.pak": 1})
            data = zlib.decompress((out / "made/de" / list(sizes)[0]).read_bytes()[4:])
            self.assertEqual(struct.unpack("<I", data[:4]), (7,))
            picture(out, "en", "MBoost_Neon_8.png", "blue")   # the design draws something else than the screen file
            with self.assertRaisesRegex(RuntimeError, "export the look again"):
                make()

    def look(self, out, nom_file="MBoost_screen.pak", nom_pictures=(7, 8)):
        """A two-picture look in out/payload, drawn in en and de (picture 7 has a word); returns the patches() call."""
        for name in ("MBoost_Neon_7.png", "MBoost_Neon_8.png", "MBoost_Neon_noM_7.png"):
            picture(out, "en", name, "red")
            picture(out, "de", name, "blue" if "_7" in name else "red")
        for look, numbers, file in (("Neon", (7, 8), "MBoost_screen.pak"), ("Neon-noM", nom_pictures, nom_file)):
            words = [v for n in numbers for v in themes.record(n, out / "en" / f"MBoost_Neon_{n}.png")]
            (out / "payload/looks/MBoost" / look).mkdir(parents=True)
            (out / "payload/looks/MBoost" / look / file).write_bytes(
                struct.pack(f"<{7 + len(numbers) + len(words)}I", 0x3150534D, 2, 0, 0, 0, len(numbers), *words, *[0] * (len(numbers) + 1)))
        return lambda: themes.patches(out, ["de"], out / "payload", lambda c: out / "made" / c, "MBoost", "Neon")

    def test_a_menu_apps_look_without_the_m_is_a_patch_file(self):   # MHybrid, SaveDiag, MTools (2026-12-23)
        with tempfile.TemporaryDirectory() as tmp:
            sizes = self.look(Path(tmp), "MBoost_patch.pak", (7,))()["de"]
            self.assertEqual({rel: n for rel, (n, _) in sizes.items()}, {
                "payload/looks/MBoost/Neon/MBoost_screen.pak": 1, "payload/looks/MBoost/Neon-noM/MBoost_patch.pak": 1})

    def test_the_apps_other_translated_pages_stay(self):   # 2026-12-24: MTools' colour pages went back to English
        with tempfile.TemporaryDirectory() as tmp:
            out, make = Path(tmp), self.look(Path(tmp))
            rel = "payload/looks/MBoost/Neon/MBoost_screen.pak"
            old, new = (themes.record(8, out / code / "MBoost_Neon_7.png") for code in ("en", "de"))
            page = themes.make_lang_patches.piece(new, old)
            (out / "made/de" / rel).parent.mkdir(parents=True)
            (out / "made/de" / rel).write_bytes(themes.make_lang_patches.small([page]))
            (out / "en/MBoost_Neon_8.png").unlink()   # the design draws picture 7 only
            for _ in range(2):   # a second run gives the same
                self.assertEqual(make()["de"][rel][0], 2)
                self.assertEqual(themes.make_lang_patches.pieces((out / "made/de" / rel).read_bytes())[8], page)

    def test_a_look_that_was_not_drawn_is_not_counted_as_redrawn(self):
        with tempfile.TemporaryDirectory() as tmp:
            make = self.look(Path(tmp))
            for file in (Path(tmp) / "en").glob("*.png"):
                file.unlink()
            with self.assertRaisesRegex(RuntimeError, "not drawn"):
                make()

    def test_a_look_without_words_counts_as_drawn_only_when_its_page_finished(self):   # 2026-12-24: 34 looks refused
        with tempfile.TemporaryDirectory() as tmp:
            make = self.look(Path(tmp))
            for file in (Path(tmp) / "en").glob("*.png"):
                file.unlink()
            for nom in (False, True):
                themes.drawn(tmp, "MBoost", "Neon", nom).touch()
            self.assertEqual(make()["de"]["payload/looks/MBoost/Neon/MBoost_screen.pak"], (0, 0))

    def test_another_browser_may_draw_the_english_a_pixel_aside(self):   # MHybrid Neon: 41 pictures 1 px right and down
        with tempfile.TemporaryDirectory() as tmp:
            make = self.look(Path(tmp))
            for code in ("en", "de"):
                (Path(tmp) / code / "MBoost_Neon_8.at").write_text("1 1")
            self.assertEqual(make()["de"]["payload/looks/MBoost/Neon/MBoost_screen.pak"][0], 1)

    def test_mapps_shows_the_same_picture_smaller(self):
        rec = (7, 100, 100, 40, 40) + (1, 0, 40, *[0xFFFF0000] * 40) * 40
        small = themes.in_mapps("MBoost", rec)
        self.assertEqual(small[0], 7)
        self.assertLess(small[3], 40)


if __name__ == "__main__":
    unittest.main()
