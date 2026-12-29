"""BM3 and MG Flasher: a card's note (the live value beside the card's name) sits at the card's right edge.

It used to start where the ENGLISH name ended, so a longer translated name ran into it (seen in the language sheets,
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

    # A map button's name (live text, 2026-12-23 BM3, 2026-12-27 MG Flasher): three boxes a button (plain, lit, grey),
    # each 2 px inside the button and centred on it; the button's picture has no word of its own.
    def check_names(self, m, firsts, count):
        for first in firsts:
            for i in range(count):
                (bx, by, bw, bh), page, _action, title, _sub = m.PLACES[i]
                (x, y, w, align), = [(t[1], t[2], t[3], t[5]) for t in m.TEXTS if t[0] == first + i]
                self.assertEqual((page, title), (100, ""), i)
                self.assertEqual((x, w, y, align), (bx + 2, bw - 4, by + bh // 2, 1), (first, i))
        self.assertEqual(len({t[0] for t in m.TEXTS}), len(m.TEXTS))   # no text model used twice

    def test_bm3_names(self):
        self.check_names(make_bm3, (make_bm3.T_NAME, make_bm3.T_NAME_ON, make_bm3.T_NAME_GREY), 4)

    def test_mg_flasher_names(self):
        m = make_mgflasher
        self.check_names(m, (m.T_NAME, m.T_NAME_ON, m.T_NAME_GREY), 5)
        import fs_tiles
        from PIL import Image, ImageDraw
        size, bold = m.STYLES["name"][:2]
        width = ImageDraw.Draw(Image.new("RGB", (8, 8))).textlength("Race Gas", font=fs_tiles.font(size, bold))
        self.assertLessEqual(width, 103)                                # eight mixed-case letters fit the button
        self.assertEqual([m.EXAMPLE.get((100, m.T_NAME + i)) or m.EXAMPLE.get((100, m.T_NAME_ON + i)) for i in range(5)],
                         [f"Slot {i}" for i in range(5)])               # the page still and the previews: today's words


if __name__ == "__main__":
    unittest.main()
