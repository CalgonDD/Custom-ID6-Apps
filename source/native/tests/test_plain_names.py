"""With M branding off (install.go noMBrandingXML) only the page files change, so a sentence inside a program must not
name an app with its M (emulator, 2026-12-21: "Only entries added in MService can be deleted" in the no-M set)."""
import re
import unittest
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
NAME = re.compile(r"\bM ?(Boost|Shift|Temps|Launch|Strobe|Codes?|Service|Tools|Hybrid|Apps)\b")   # install.go mBrandedName
SHOWN = [*sorted((NATIVE / "src").glob("*.cpp")), NATIVE / "mtools" / "src" / "mtools_plugin.cpp",
         NATIVE / "src" / "mservice_worker.c", NATIVE / "src" / "collector.c", NATIVE / "tools" / "mtools_accent_pages.py"]


class PlainNamesTest(unittest.TestCase):
    def test_no_sentence_on_screen_has_an_m_name(self):
        found = []
        for path in SHOWN:
            for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                if "lookPlain_ ?" in line:   # picks the plain name itself when M is off (test_mtools_accent_plugin.cpp checks both)
                    continue
                for text in re.findall(r'"((?:[^"\\]|\\.)*)"', line.split("//")[0]):
                    text = text.replace("\\n", " ")
                    logged = path.suffix == ".c" and not text.startswith(("E ", "STATE "))   # what a worker's app shows
                    if " " in text and NAME.search(text) and not logged:
                        found.append(f"{path.name}:{number}: {text}")
        self.assertEqual(found, [])

    def test_save_diagnostics_has_its_full_name_above_the_preview(self):
        self.assertNotIn('text="SaveDiag"', (NATIVE / "plugin" / "SaveDiag.xml").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
