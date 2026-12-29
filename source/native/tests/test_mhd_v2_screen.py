"""MHDLive's V2 look (2026-12-11): src/mhd_screen.c with plugin/mhdlive-v2/MHDLive_screen.pak draws the approved V2
page (tools/make_mhd_v2.py frame(): the same pictures drawn with PIL): the Active buttons, the knob ring around its
button, the status line top centre and the readings (the text after a tab in "show", with "°") top right.
Usage: python -E -s tests/test_mhd_v2_screen.py   (needs build/mhd-screen)"""
import os
import sys
import time
import unittest
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tests"))
sys.path.insert(0, str(NATIVE / "tools"))
import make_mhd_v2 as v2  # noqa: E402
import test_mhd_screen as base  # noqa: E402

PACK = v2.pack_path()
READINGS = "14.2 V     OIL: 92°C     COOLANT: 88°C"


NAMED = ("Street", "", "RACE GAS 1", "")   # Map 1 and Map 3 named, as typed; Map 2 and Map 4 keep their words
JUNK = bytes((i * 37 + 11) % 256 for i in range(300))


class MHDV2ScreenTest(base.MHDScreenTest):
    NAMES = {"test_map_names_drawn": b"Street\n\nRACE GAS 1\n", "test_no_names_file_is_todays_page": False,
             "test_damaged_names_file": JUNK}
    test_classic_ignores_names = None   # Classic's own (tests/test_mhd_screen.py)

    def setUp(self):
        base.PACK = PACK
        super().setUp()

    def control(self, text):
        self.send.sendto(text.encode("latin-1"), ("127.0.0.1", base.CONTROL_PORT))

    def assertV2(self, focus, active, status, readings="", names=()):
        got = self.frame_image()
        want = v2.frame(focus, active, status, readings, names)
        worst, mean = base.differences(got, want, (0, 53, 1280, 480))
        self.assertLessEqual(worst, 6, "cards / buttons / ring differ from the approved V2 page")
        self.assertLess(mean, 0.05)
        worst, mean = base.differences(got, want, (0, 0, 1280, 52))
        self.assertLess(mean, 0.3, "top bar (logo, status, readings) differs from the approved V2 page")

    def test_show_knob_state_hide_and_timeout(self):
        # Map 2, Force Open, Max Cooling Off; knob on Map 2; readings top right.
        seen = self.run_for(0.8, "show 1 2 2 1 1 VEHICLE CONTROLS\t" + READINGS)
        self.assertIn((1, 1), seen)
        self.assertV2(1, {1, 5, 8}, "VEHICLE CONTROLS", READINGS)
        # Knob on Max Cooling ON (k 7), cooling on, a note, readings not known yet.
        self.run_for(0.5, "show 7 2 2 2 2 Accepted by DME: Max Cooling On\t12.1 V     OIL: --     COOLANT: --")
        self.assertV2(7, {1, 5, 7}, "Accepted by DME: Max Cooling On", "12.1 V     OIL: --     COOLANT: --")
        # No tab: no readings (as Classic's plugin sends).
        self.run_for(0.5, "show 9 0 0 0 3 Waiting for the DME")
        self.assertV2(None, set(), "Waiting for the DME")

    def test_quit_restores_render_order(self):
        super().test_quit_restores_render_order()

    def box(self, k):
        return next((x, y, x + w, y + h) for kk, _label, x, y, w, h in v2.buttons() if kk == k)

    def test_map_names_drawn(self):
        """The user's map names (2026-12-27) in place of "MAP 1" / "MAP 3", as typed; the rest of the page as it was."""
        plain = v2.frame(None, {0, 4, 8}, "VEHICLE CONTROLS")
        for show, focus, active in (("show 9 1 1 1 1", None, {0, 4, 8}),      # Map 1 active: the ACTIVE tag stays
                                    ("show 0 3 1 1 2", 0, {2, 4, 8}),         # Map 3 active, the knob on named Map 1
                                    ("show 1 2 1 1 3", 1, {1, 4, 8})):        # an unnamed map active
            self.run_for(0.8 if focus is None else 0.5, show + " VEHICLE CONTROLS")
            self.assertV2(focus, active, "VEHICLE CONTROLS", names=NAMED)
            got = self.frame_image()
            if focus is None:
                for k in (1, 3, 5, 8):   # buttons without a name: today's pictures
                    self.assertLessEqual(base.differences(got, plain, self.box(k))[0], 6, k)
                for k in (0, 2):         # and a named one is really not today's
                    self.assertGreater(base.differences(got, plain, self.box(k))[0], 100, k)

    def test_a_name_looks_like_the_words_it_replaces(self):
        """Typed "MAP 1", the name sits where today's "MAP 1" is, same letters: nothing else on the button moves."""
        today, named = v2.frame(None, {0}, ""), v2.frame(None, {0}, "", names=("MAP 1", "MAP 2", "", ""))
        for k in (0, 1):
            x0, y0, x1, y1 = self.box(k)
            self.assertLess(base.differences(today, named, (x0, y0, x1, y1))[1], 0.6, k)
            self.assertEqual(base.differences(today, named, (x0, y0, x0 + 40, y1))[0], 0)             # the dot
            self.assertEqual(base.differences(today, named, (x0 + v2.NAME_RIGHT, y0, x1, y1))[0], 0)   # the ACTIVE tag

    def test_no_names_file_is_todays_page(self):
        self.run_for(0.8, "show 1 2 2 1 1 VEHICLE CONTROLS")
        self.assertV2(1, {1, 5, 8}, "VEHICLE CONTROLS")

    def test_damaged_names_file(self):
        self.run_for(0.8, "show 1 2 2 1 1 VEHICLE CONTROLS")
        self.assertV2(1, {1, 5, 8}, "VEHICLE CONTROLS")

    def test_pack_has_name_letters(self):
        """The 20 px name letters are in the V2 file only: that is why Classic can't draw a name."""
        import struct
        import pack_index

        def read(path):
            w = pack_index.plain(Path(path).read_bytes())
            first, recs, _end = pack_index._records(w)
            models = dict(zip(w[6 + 5 * w[3]:first:2], w[7 + 5 * w[3]:first:2]))
            return {w[a] for a, _b in recs}, models
        pictures, models = read(PACK)
        widths = v2.name_glyphs()
        self.assertEqual(sorted(widths), list(range(32, 127)))
        for c, (advance, _cell) in widths.items():
            self.assertEqual(models.get(v2.name_advance_model(c)), advance, chr(c))
            self.assertTrue(c == 32 or v2.NAME_GLYPH + c in pictures, chr(c))
        self.assertLessEqual(sum(sorted(a for a, _c in widths.values())[-1:] * 10), v2.NAME_RIGHT - v2.NAME_X)   # ten of the widest fit
        own = {v2.name_advance_model(c) for c in widths}
        self.assertEqual(len(own), 95)                                    # a model of its own for every letter's width
        self.assertEqual(len(models), 95 + len(v2.glyphs()) + 9 + 9 + 1 + 4)   # beside the old ones: none shared
        classic_pictures, classic_models = read(base.NATIVE / "plugin" / "MHDLive_screen.pak")
        self.assertFalse({p for p in classic_pictures if p >= v2.NAME_GLYPH})
        self.assertFalse([c for c in widths if classic_models.get(v2.name_advance_model(c))])


if __name__ == "__main__":
    unittest.main()
