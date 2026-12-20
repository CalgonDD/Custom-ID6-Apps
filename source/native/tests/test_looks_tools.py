"""The look tools (2026-12-20): make_design_pack.py refuses what the car cannot show, with a fix for each problem,
and make_nom_current.py swaps one picture in a pack and keeps everything else.

    python tests/test_looks_tools.py"""
import struct
import sys
import unittest
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import fs_header  # noqa: E402
import make_design_pack  # noqa: E402
import make_nom_current  # noqa: E402
import pack_index  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]


class DesignPackTest(unittest.TestCase):
    def spec(self, **changes):
        s = {"app": "MTemps", "nom": False, "background": "#05070B", "comps": [[65, 0, 0, 1280, 480]],
             "defaults": {"65": 58150}, "images": {"58150": None}, "texts": [], "styles": {}, "models": [65]}
        s.update(changes)
        return s

    def test_a_good_export_has_no_problems(self):
        self.assertEqual(make_design_pack.problems(self.spec(), NATIVE), [])

    def test_each_problem_says_what_to_change(self):
        found = make_design_pack.problems(self.spec(comps=[[65, 1200, 0, 200, 480]], defaults={"65": 1},
                                                    texts=[[53, 0, 400, 100, 1, 0]] * 29), NATIVE)
        joined = "\n".join(found)
        self.assertIn("29 text labels; the car draws at most 28", joined)
        self.assertIn("outside the 1280x480 screen. Fix its box in apps/MTemps.js", joined)
        self.assertIn("starts on picture 1, which the export did not draw", joined)
        self.assertIn("style 1 has no letters", joined)


class NoMCurrentTest(unittest.TestCase):
    def test_swaps_the_header_and_keeps_the_rest(self):
        pack = (NATIVE / "plugin" / "MTemps_screen.pak").read_bytes()
        new = make_nom_current.swap_picture(pack, fs_header.IMAGE_ID, fs_header.name_header("Temps"))
        old_words, new_words = pack_index.plain(pack), pack_index.plain(new)
        _, old_recs, old_end = pack_index._records(old_words)
        _, new_recs, new_end = pack_index._records(new_words)
        self.assertEqual([old_words[s] for s, _ in old_recs], [new_words[s] for s, _ in new_recs])
        changed = [old_words[s] for (s, e), (s2, e2) in zip(old_recs, new_recs) if old_words[s:e] != new_words[s2:e2]]
        self.assertEqual(changed, [fs_header.IMAGE_ID])
        self.assertEqual(old_words[old_end:], new_words[new_end:])   # map, texts and fonts untouched

    def test_a_pack_without_the_picture_is_left_alone(self):
        pack = (NATIVE / "plugin" / "MTemps_screen.pak").read_bytes()
        self.assertIsNone(make_nom_current.swap_picture(pack, 1, Image.new("RGBA", (4, 4))))


if __name__ == "__main__":
    unittest.main()
