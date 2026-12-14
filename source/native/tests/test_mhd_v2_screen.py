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


class MHDV2ScreenTest(base.MHDScreenTest):
    def setUp(self):
        base.PACK = PACK
        super().setUp()

    def control(self, text):
        self.send.sendto(text.encode("latin-1"), ("127.0.0.1", base.CONTROL_PORT))

    def assertV2(self, focus, active, status, readings=""):
        got = self.frame_image()
        want = v2.frame(focus, active, status, readings)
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


if __name__ == "__main__":
    unittest.main()
