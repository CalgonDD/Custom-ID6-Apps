"""BM3 and MG Flasher: a card's note (the live value beside the card's name) sits at the card's right edge.

It used to start where the ENGLISH name ended, so a longer translated name ran into it (owner's language sheets,
2026-12-23: Greek, Bulgarian, German). The texts' places are the same in every language, so the note may not depend on
how long the name is."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import make_bm3  # noqa: E402
import make_mgflasher  # noqa: E402


class CardNotes(unittest.TestCase):
    def check(self, texts, cards):
        self.assertTrue(cards)
        for box, model in cards:
            (x, w, align), = [(t[1], t[3], t[5]) for t in texts if t[0] == model]
            self.assertEqual(align, 2, model)                       # right-aligned
            self.assertEqual(x + w, box[2] - 18, model)             # ends just inside the card
            self.assertGreaterEqual(x, box[0], model)

    def test_bm3(self):
        self.check(make_bm3.TEXTS, [(box, model) for box, _name, model in make_bm3.CARDS[100]])

    def test_mg_flasher(self):
        m = make_mgflasher
        self.check(m.TEXTS, [(box, m.T_NOTE0 + i) for i, (box, _n) in enumerate(m.CARDS[100])] +
                   [(box, m.T_NOTE0 + 5 + i) for i, (box, _n) in enumerate(m.CARDS[101])])


if __name__ == "__main__":
    unittest.main()
