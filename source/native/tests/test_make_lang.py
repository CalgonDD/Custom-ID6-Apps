"""tools/make_lang.py (app languages, 2026-12-21): the text list, the checks and the car's language file."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import make_lang  # noqa: E402


class MakeLang(unittest.TestCase):
    def test_c_strings(self):
        self.assertEqual(make_lang.c_string('"Oil " "temp"'), "Oil temp")
        self.assertEqual(make_lang.c_string(r'"a\"b\n\x41"'), 'a"b\nA')
        self.assertEqual(make_lang.c_string('"98 \\xc2\\xb0" "C"'), "98 °C")

    def test_calls_found_comments_ignored(self):
        code = 'x = tr("Speed"); y = N_("Gauge %u: %s"); // tr("Old")\n/* N_("Gone") */ z = "not marked";'
        found = [make_lang.c_string(m.group(1)) for m in make_lang._CALL.finditer(make_lang.strip_comments(code))]
        self.assertEqual(found, ["Speed", "Gauge %u: %s"])

    def test_names_and_units_stay_english(self):
        # "5,500 RPM": MShift's shift-point buttons, which the installer finds by their exact English text (mshift_range.go)
        for keep in ["MBoost", "M Apps", "AFR", "E%", "km/h", "°C", "12.5", "5,500 RPM", "7,000 RPM"]:
            self.assertTrue(make_lang.KEEP.match(keep), keep)
        self.assertFalse(make_lang.KEEP.match("Oil temp"))

    def test_greek_capitals_have_no_accents(self):
        self.assertEqual(make_lang.capitals("Θερμοκρασία λαδιού", "el"), "ΘΕΡΜΟΚΡΑΣΙΑ ΛΑΔΙΟΥ")
        self.assertEqual(make_lang.capitals("Teplota chlazení", "cs"), "TEPLOTA CHLAZENÍ")

    def test_every_language_has_its_two_files(self):
        for folder in (make_lang.I18N, make_lang.NATIVE.parent / "web" / "i18n"):
            here = {p.stem for p in folder.glob("*.json")} - {"en", "strings", "picture_words"}
            self.assertEqual(here, set(make_lang.CODES), folder)

    def test_specs(self):
        self.assertEqual(make_lang.specs("%d of %5.1f, 100%%"), ["%d", "%5.1f"])

    def test_problems(self):
        make_lang.load = lambda code: {"Gauge %u: %s": "Anzeige %s: %u", "Oil temp": "Öltemp.", "Gone": "Weg"}
        found = make_lang.problems("de", {"Gauge %u: %s": [], "Oil temp": [], "Speed": []}, strict=True)
        self.assertTrue(any("placeholders" in p for p in found))
        self.assertTrue(any("'Gone' is no longer used" in p for p in found))
        self.assertTrue(any("'Speed' is not translated" in p for p in found))
        self.assertFalse(any("Oil temp" in p for p in found))

    def test_bin_is_sorted_and_safe(self):
        make_lang.load = lambda code: {"Speed": "Tempo", "Oil temp": "Öltemp.", "Gauge %u": "Anzeige %s"}
        data = make_lang.lang_bin("de", {"Speed": [], "Oil temp": [], "Gauge %u": []})
        self.assertEqual(data, b"ID6LANG1 de\nOil temp\0\xc3\x96ltemp.\0Speed\0Tempo\0")   # bad placeholder left out

    def test_a_language_may_have_its_own_word_for_afr(self):
        make_lang.load = lambda code: {"AFR": "Gem.-Verh.", "PSI": "x"}
        self.assertEqual(make_lang.lang_bin("de", {}), b"ID6LANG1 de\nAFR\0Gem.-Verh.\0")
        self.assertFalse(any("AFR" in p for p in make_lang.problems("de", {}, strict=True)))
        make_lang.load = lambda code: {}   # the other languages keep the English and are not asked for one
        self.assertEqual(make_lang.problems("fr", {}, strict=True), [])

    def test_xml(self):
        xml = '<a text="Gauge style"/>\r\n<b text="MBoost"/><c text="Tom &amp; Jerry"/>'
        out = make_lang.translate_xml(xml, {"Gauge style": "Anzeige \"Stil\"", "Tom & Jerry": "T & J"})
        self.assertEqual(out, '<a text="Anzeige &quot;Stil&quot;"/>\r\n<b text="MBoost"/><c text="T &amp; J"/>')


if __name__ == "__main__":
    unittest.main()
