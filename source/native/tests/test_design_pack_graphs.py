"""make_design_pack.py reports a history graph the car's reader refuses (src/dash_view.h dv_parse: kind above 1, or
kind 0 with steps outside 1..4096), instead of writing a pack that shows nothing.

    python tests/test_design_pack_graphs.py"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import make_design_pack  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]


def found(graph):
    spec = {"app": "MTemps", "nom": False, "background": "#05070B", "comps": [[65, 0, 0, 1280, 480]],
            "defaults": {"65": 58150}, "images": {"58150": None}, "texts": [], "styles": {}, "models": [65, 60],
            "graphs": [graph]}
    return "\n".join(make_design_pack.problems(spec, NATIVE))


def graph(kind, steps):
    return [60, kind, 58100, 21, steps, 170, 300, 330, 90, "#40E080", "#40E08040"]


class GraphKindAndStepsTest(unittest.TestCase):
    def test_what_the_car_reads_has_no_problems(self):
        for kind, steps in ((0, 1), (0, 21), (0, 4096), (1, 0), (1, 5000)):
            self.assertEqual(found(graph(kind, steps)), "", (kind, steps))

    def test_a_kind_above_1_is_reported(self):
        self.assertIn("graph on model 60: kind 2", found(graph(2, 21)))

    def test_kind_0_steps_outside_1_to_4096_are_reported(self):
        for steps in (0, 4097):
            self.assertIn(f"graph on model 60: {steps} steps", found(graph(0, steps)))


if __name__ == "__main__":
    unittest.main()
