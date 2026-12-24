"""Picture words per language (app languages, 2026-12-21): tools/lang_draw.py draws a generator's words in a language,
tools/make_lang_patches.py keeps only the pictures that changed. Needs Windows' own fonts (Arial, Segoe UI)."""
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
import lang_draw  # noqa: E402
import make_lang_patches  # noqa: E402
import pack_index  # noqa: E402

ARIAL = "C:/Windows/Fonts/arial.ttf"


def generator_copy(tmp):
    """A native/ with the tools and the language files: the Airplay page maker writes only plugin/Airplay_screen.pak."""
    native = Path(tmp) / "native"
    shutil.copytree(NATIVE / "tools", native / "tools", ignore=shutil.ignore_patterns("__pycache__", "design"))
    shutil.copytree(NATIVE / "i18n", native / "i18n")
    (native / "plugin").mkdir()
    return native


def run(native, *args):
    subprocess.run([sys.executable, "-B", *map(str, args)], cwd=native, check=True, capture_output=True)
    return (native / "plugin" / "Airplay_screen.pak").read_bytes()


class LangDraw(unittest.TestCase):
    def tearDown(self):
        lang_draw.reset()

    def test_the_english_copy_is_rebuilt_when_a_tool_changes(self):
        # 2026-12-22: an English copy kept from before a lang_draw.py change matched no look picture.
        with tempfile.TemporaryDirectory() as tmp:
            tools, done = Path(tmp) / "tools", Path(tmp) / "done"
            tools.mkdir()
            (tools / "menu_look.py").write_text("a")
            self.assertTrue(make_lang_patches.english_stale(done, tools))
            done.write_text(make_lang_patches.tools_stamp(tools))
            self.assertFalse(make_lang_patches.english_stale(done, tools))
            (tools / "menu_look.py").write_text("b")
            self.assertTrue(make_lang_patches.english_stale(done, tools))

    def test_pillow_keeps_its_named_settings_while_words_are_recorded(self):
        # 2026-12-22: menu_look.LookFont reads anchor= through inspect.signature; under the wrapper it was always "la",
        # so 8 looks drew their words a pixel off and matched no English picture.
        import inspect
        lang_draw.use("en", record=True)
        for name in ("getmask2", "getbbox"):
            self.assertIn("anchor", inspect.signature(getattr(ImageFont.FreeTypeFont, name)).parameters)
        self.assertIn("anchor", inspect.signature(ImageDraw.ImageDraw.text).parameters)

    def test_english_run_is_byte_identical(self):
        with tempfile.TemporaryDirectory() as tmp:
            native = generator_copy(tmp)
            plain = run(native, "tools/make_airplay_app.py", "--pak")
            (native / "plugin" / "Airplay_screen.pak").unlink()
            self.assertEqual(run(native, "tools/lang_draw.py", "en", "tools/make_airplay_app.py", "--pak"), plain)

    def test_german_run_translates_and_the_patch_holds_only_changed_pictures(self):
        with tempfile.TemporaryDirectory() as tmp:
            native = generator_copy(tmp)
            english = run(native, "tools/lang_draw.py", "en", "tools/make_airplay_app.py", "--pak")
            german = run(native, "tools/lang_draw.py", "de", "tools/make_airplay_app.py", "--pak")
        self.assertTrue(german != english, "\"Waiting for your iPhone\" is a picture word with a German line")
        # a pack of two pictures where only one has words: the patch holds that one only
        words = lambda data: pack_index.plain(data)  # noqa: E731
        en, de = words(english), words(german)
        first, recs, end = pack_index._records(en)
        record = en[recs[0][0]:recs[0][1]]
        blank = [59001, 0, 0, 0, 0]

        def pack(rec):
            flat = en[:3] + [0, 0, 2] + rec + blank + [0, 0, 0]
            return pack_index.with_index(struct.pack(f"<{len(flat)}I", *flat), compress=False)
        de_first, de_recs, _ = pack_index._records(de)
        de_record = de[de_recs[0][0]:de_recs[0][1]]
        changed = make_lang_patches.changed_pictures(pack(record), pack(de_record))
        self.assertEqual(sorted(changed), [record[0]])
        self.assertEqual(changed[record[0]], tuple(de_record))

    def test_the_download_keeps_only_what_a_word_changed(self):
        # source/lang_pictures.go puts it together again
        row = lambda *px: [1, 0, len(px), *px]  # noqa: E731
        panel = [row(*range(100, 160)) for _ in range(20)]
        word = [list(r) for r in panel]
        word[5][20:30] = range(900, 910)
        flat = lambda rows: [v for r in rows for v in r]  # noqa: E731
        english = (7, 10, 10, 60, 20, *flat(panel))
        german = (7, 10, 9, 60, 21, *row(5, 6), *flat(word))   # the word needs a line more
        data = make_lang_patches.small([make_lang_patches.piece(german, english)])
        self.assertEqual(data[:4], b"ID6P")
        raw = zlib.decompress(data[4:])
        w = struct.unpack(f"<{len(raw) // 4}I", raw)
        self.assertEqual(w[:5], german[:5])
        rows, at, i = [], 5, 7
        while i < 7 + w[6]:
            at += w[i] - (w[i] >> 31 << 32)
            rows += [*english[at:at + w[i + 1]], *w[i + 3:i + 3 + w[i + 2]]]
            at, i = at + w[i + 1], i + 3 + w[i + 2]
        self.assertEqual((i, tuple(rows)), (len(w), german[5:]))
        self.assertLess(len(w), 60)

    def test_a_long_translation_shrinks_never_below_70_percent_and_is_reported(self):
        font = ImageFont.truetype(ARIAL, 40)
        english = ImageDraw.Draw(Image.new("L", (800, 100))).textlength("Stop", font=font)
        lang_draw.use("de", table={"Stop": "Stopp", "Back": "Zurückgehen jetzt sofort bitte"})
        draw = ImageDraw.Draw(Image.new("L", (800, 100)))
        fits = draw.textlength("Stop", font=font)   # a little long: drawn a little smaller, inside 1.15 x English
        self.assertLessEqual(fits, english * 1.15 + 0.5)
        self.assertEqual(lang_draw.REPORT, [])
        draw.text((400, 50), "Back", font=font, anchor="mm", fill=255)   # far too long: 70 %, then reported
        self.assertEqual(len(lang_draw.REPORT), 1)
        item = lang_draw.REPORT[0]
        self.assertEqual((item["english"], item["translation"], item["size"]), ("Back", "Zurückgehen jetzt sofort bitte", 28))
        self.assertGreater(item["width"], item["limit"])

    def test_words_before_a_number_or_unit_are_translated_names_stay(self):
        lang_draw.use("de", table={"Tile": "Kachel", "READY": "BEREIT", "Service": "Wartung", "Back": "Zurück"})
        self.assertEqual(lang_draw.translation("Tile 3"), "Kachel 3")
        self.assertEqual(lang_draw.translation("READY 0-60 MPH"), "BEREIT 0-60 MPH")
        self.assertEqual(lang_draw.translation("BACK"), "ZURÜCK")
        self.assertIsNone(lang_draw.translation("Service"))   # the app name without the M (title band)
        self.assertIsNone(lang_draw.translation("0-60 MPH"))

    def test_a_name_measured_whole_then_drawn_in_two_lines_is_split_in_the_language(self):
        lang_draw.use("de", table={"Paddock Wink": "Fahrerlager Zwinkern"})   # make_mstrobe_fullscreen.fit_label
        font = ImageFont.truetype(ARIAL, 20)
        self.assertGreater(font.getlength("PADDOCK WINK"), 0)
        self.assertEqual((lang_draw.translation("PADDOCK"), lang_draw.translation("WINK")), ("FAHRERLAGER", "ZWINKERN"))
        lang_draw.use("ru", table={"Lights Out": "Огни гаснут", "Lights": "Свет"})   # the name's lines, not the words
        self.assertGreater(font.getlength("LIGHTS OUT"), 0)
        self.assertEqual((lang_draw.translation("LIGHTS"), lang_draw.translation("OUT")), ("ОГНИ", "ГАСНУТ"))
        lang_draw.use("de", table={"Shift Lights": "Schaltlichter"})   # one word: split in the middle
        self.assertGreater(font.getlength("SHIFT LIGHTS"), 0)
        self.assertEqual((lang_draw.translation("SHIFT"), lang_draw.translation("LIGHTS")), ("SCHALTL-", "ICHTER"))
        lang_draw.use("de", table={"Turbo Spool": "Turbo-Anlauf"})   # a hyphen: split there, once
        self.assertGreater(font.getlength("TURBO SPOOL"), 0)
        self.assertEqual((lang_draw.translation("TURBO"), lang_draw.translation("SPOOL")), ("TURBO-", "ANLAUF"))

    def test_a_heading_after_a_whole_name_is_not_its_second_line(self):   # 2026-12-24: MTools' COLOUR heading said MEDIDA
        lang_draw.use("es", table={"CUSTOM COLOUR": "COLOR A MEDIDA", "COLOUR": "COLOR"})
        ImageDraw.Draw(Image.new("L", (400, 40))).text((0, 0), "CUSTOM COLOUR", font=ImageFont.truetype(ARIAL, 20), fill=255)
        self.assertEqual(lang_draw.translation("COLOUR"), "COLOR")

    def test_letters_the_font_lacks_come_from_the_fallback(self):
        font = ImageFont.truetype(ARIAL, 30)
        lang_draw.use("ja", table={"Back": "戻る"})
        draw = ImageDraw.Draw(Image.new("L", (300, 60)))
        self.assertGreater(draw.textlength("Back", font=font), 0)
        img = Image.new("L", (300, 60))
        ImageDraw.Draw(img).text((150, 30), "Back", font=font, anchor="mm", fill=255)
        tofu = Image.new("L", (300, 60))
        lang_draw.reset()
        ImageDraw.Draw(tofu).text((150, 30), "戻る", font=font, anchor="mm", fill=255)   # Arial alone: boxes
        self.assertNotEqual(img.tobytes(), tofu.tobytes())

    def test_a_step_that_fails_in_english_too_is_reported(self):   # 2026-12-24: MTools' colour pages stayed English
        failed = ["make_mapps.py", "menu_look.py Dusk MTools"]
        self.assertEqual(make_lang_patches.real_failures(failed, failed), ["menu_look.py Dusk MTools"])
        self.assertEqual(make_lang_patches.real_failures(failed, []), failed)

    def test_one_app_alone_can_be_rebuilt(self):
        """After a change to one app's page (MDrive's bigger Dyno text) only its steps run and only its files change."""
        steps = make_lang_patches.recipe("MDrive")
        self.assertIn(["make_mdrive.py"], steps)
        self.assertIn(["menu_look.py", "Classic", "MDrive"], steps)
        self.assertTrue(all("mdrive" in " ".join(s).lower() for s in steps), steps)
        self.assertGreater(len(make_lang_patches.recipe()), 10 * len(steps))
        self.assertTrue(make_lang_patches.of_app("payload/MDrive/MDrive_screen.pak", "MDrive"))
        self.assertTrue(make_lang_patches.of_app("payload/looks/MDrive/Classic-noM/MDrive_patch.pak", "MDrive"))
        self.assertFalse(make_lang_patches.of_app("payload/MxDrive/MxDrive_screen.pak", "MDrive"))
        self.assertFalse(make_lang_patches.of_app("payload/looks/MDPF/Classic/MDPF_screen.pak", "MDrive"))
        self.assertTrue(make_lang_patches.of_app("payload/MTools/MTools_screen.pak", None))

    def test_mstrobe_alone_takes_its_copy_in_m_apps_looks(self):   # 2026-12-23: those copies stayed English in every look
        steps = make_lang_patches.recipe("MStrobe")
        for step in (["make_mstrobe_fullscreen.py"], ["add_still_previews.py", "MStrobe"], ["menu_look.py", "Classic", "MStrobe"],
                     ["make_mapps_looks.py", "Classic"]):
            self.assertIn(step, steps)
        self.assertLess(steps.index(["menu_look.py", "Classic", "MStrobe"]), steps.index(["make_mapps_looks.py", "Classic"]))
        self.assertNotIn(["make_mapps_looks.py", "Classic"], make_lang_patches.recipe("MDrive"))
        self.assertIn(["make_mapps_looks.py", "Classic"], make_lang_patches.recipe())
        self.assertTrue(make_lang_patches.of_app("payload/looks/MApps/Neon-noM/MApps_MStrobe_screen.pak", "MStrobe"))
        self.assertFalse(make_lang_patches.of_app("payload/looks/MApps/Neon/MApps_MBoost_screen.pak", "MStrobe"))
        self.assertFalse(make_lang_patches.of_app("payload/MApps/MApps_MStrobe_screen.pak", "MStrobe"))


if __name__ == "__main__":
    unittest.main()
