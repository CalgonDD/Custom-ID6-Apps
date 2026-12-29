"""The look tools (2026-12-20): make_design_pack.py refuses what the car cannot show, with a fix for each problem,
and make_nom_current.py swaps one picture in a pack and keeps everything else.

    python tests/test_looks_tools.py"""
import struct
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

from PIL import Image, ImageChops

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import fs_header  # noqa: E402
import fs_pack  # noqa: E402
import make_mapps  # noqa: E402
import make_design_pack  # noqa: E402
import make_nom_current  # noqa: E402
import pack_index  # noqa: E402
import page_stills  # noqa: E402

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


class GraphsTest(unittest.TestCase):
    """The looks' "last 8 seconds" graphs (2026-12-22, src/dash_view.h): an optional section at the pack's end."""
    GRAPHS = [(60, 0, 58100, 21, 21, 170, 300, 330, 90, 0xFF40E080, 0x40104020),
              (792, 1, 0, 0, 0, 900, 40, 200, 60, 0xFFFFFFFF, 0)]

    def pack(self, name, graphs):
        path = Path(tempfile.mkdtemp(prefix="graphs_")) / name
        fs_pack._HEADER.clear()
        fs_pack.write_pack(path, 0x05070B, [(60, 0, 0, 1280, 480)], {60: 58100}, {58100: None}, [60, 792], [], {},
                           graphs=graphs)
        return path

    def test_a_pack_keeps_its_graphs_and_one_without_is_as_before(self):
        got = make_mapps.read_pack(self.pack("a.pak", self.GRAPHS))["graphs"]
        self.assertEqual(got, [[0, 0, 58100, 21, 21, 170, 300, 330, 90, 0xFF40E080, 0x40104020],
                               [1, 1, 0, 0, 0, 900, 40, 200, 60, 0xFFFFFFFF, 0]])   # by slot, as the texts
        none = self.pack("b.pak", None)
        self.assertEqual(make_mapps.read_pack(none)["graphs"], [])
        self.assertEqual(none.read_bytes(), self.pack("c.pak", []).read_bytes())
        self.assertEqual(pack_index.plain(none.read_bytes())[-3:], [1, 0, 0])   # ends with no texts, no letters: no section
        data = self.pack("d.pak", self.GRAPHS).read_bytes()
        self.assertEqual(pack_index.with_index(data), data)   # the index tool leaves the section alone
        self.assertEqual(pack_index.plain(data)[-23:-22], [2])

    def test_m_apps_fits_the_graphs_with_the_page(self):
        source = self.pack("a.pak", self.GRAPHS)
        target = source.with_name("mapps.pak")
        t, _ = make_mapps.mapps_pack("MTemps", source, target, box=(0, 0, 1280, 480))
        self.assertLess(t.s, 1)
        self.assertEqual(make_mapps.read_pack(target)["graphs"],
                         [[slot, kind, first, count, steps, t.x(x), t.y(y), t.size(w), t.size(h), line, fill]
                          for slot, (_, kind, first, count, steps, x, y, w, h, line, fill) in enumerate(self.GRAPHS)])

    def test_the_design_tool_checks_and_passes_them_on(self):
        spec = DesignPackTest().spec(models=[65, 60])
        ok = [60, 0, 58100, 21, 21, 170, 300, 330, 90, "#40E080", "#40E08040"]
        self.assertEqual(make_design_pack.problems(dict(spec, graphs=[ok] * 16), NATIVE), [])
        found = "\n".join(make_design_pack.problems(dict(spec, graphs=[ok] * 16 + [[61, 1, 0, 0, 0, 1000, 420, 300, 90, "#FFFFFF", "#FFFFFF20"]]), NATIVE))
        self.assertIn("17 history graphs; the car draws at most 16", found)
        self.assertIn("graph on model 61: box 1000,420 300x90 is outside the 1280x480 screen", found)
        self.assertIn("graph on model 61: the look shows no such model", found)
        self.assertEqual(make_design_pack.graph_words([ok]), [(60, 0, 58100, 21, 21, 170, 300, 330, 90, 0xFF40E080, 0x40103820)])


class LooksAreCompleteTest(unittest.TestCase):
    """The extra looks (2026-12-21): a picture the app sends and the pack does not have would leave a hole on screen."""
    LOOKS = {"Track", "Classic", "Easy_Read", "Retro", "Neon", "Elegant", "Dusk", "Light_Grid", "Grid_Runner", "Future", "Studio", "Chrome",
             "Carbon", "Comic", "Arcade", "Avionics", "Broadcast", "Chronograph", "Blueprint", "Industrial", "Synthwave", "Thermal",
             "Pop", "Tactical", "Brass", "Stripe", "Cyber", "Telemetry",
             "Amber", "Segment_Amber", "Segment_Blue", "Segment_Red", "Segment_Green", "Segment_White"}
    # What MShift sends (src/shift_view.h): both halves of the rev counter, lights, speed scale, target mark, gear,
    # its red one, words, units, digits and their half-shifted and red sets.
    MSHIFT = {*range(55800, 55817), *range(55833, 55850), *range(55866, 55880), *range(55721, 55737),
              *range(55764, 55788), 55760, 55788, 55930, 55761, 55762, *range(55890, 55914), *range(55817, 55829)}

    def images(self, app, folder):
        words = pack_index.plain((NATIVE / "plugin" / "looks" / app / folder / f"{app}_screen.pak").read_bytes())
        return {words[start] for start, _ in pack_index._records(words)[1]}

    def test_every_look_is_there_with_and_without_the_m_and_has_its_picker_picture(self):
        web = NATIVE.parent / "web" / "looks"
        for app in ("MShift", "MBoost", "MTemps", "MLaunch"):
            want = self.images(app, "Track") - {58730 + m for m in range(8)}   # MLaunch's mode name: not in every look
            for look in self.LOOKS:
                for nom in ("", "-noM"):
                    with self.subTest(app=app, look=look, nom=nom):
                        self.assertEqual(want - self.images(app, look + nom), set())
                        self.assertTrue((web / f"{app}-{look}{nom}.jpg").is_file())
                        if app == "MShift":
                            self.assertEqual(self.MSHIFT - self.images(app, look + nom), set())

    def test_the_menu_apps_have_every_look_with_and_without_the_m(self):
        """Made by tools/menu_look.py, not kept in git."""
        looks, web = NATIVE / "plugin" / "looks", NATIVE.parent / "web" / "looks"
        if not (looks / "MCodes" / "Track").is_dir():
            self.skipTest("run tools/menu_look.py first (docs/BUILD.md)")
        records = lambda path: {w[s] for w in [pack_index.plain(path.read_bytes())] for s, _ in pack_index._records(w)[1]}
        for app in ("MCodes", "MTools", "MService", "MHybrid", "MStrobe", "SaveDiag"):
            want = records(NATIVE / "plugin" / f"{app}_screen.pak")
            for look in self.LOOKS:
                with self.subTest(app=app, look=look):
                    self.assertEqual(want - self.images(app, look), set())
                    # Telemetry draws M stripes on these two pages: without the M they need a page of their own (2026-12-24)
                    page = {56900} if look == "Telemetry" and app in ("MHybrid", "SaveDiag") else set()
                    self.assertEqual(records(looks / app / f"{look}-noM" / f"{app}_patch.pak"), {fs_header.IMAGE_ID} | page)
                    for nom in ("", "-noM"):
                        self.assertTrue((looks / app / (look + nom) / f"{app}_stills.zip").is_file())
                        self.assertTrue((web / f"{app}-{look}{nom}.jpg").is_file())


class RedesignedMainPagesTest(unittest.TestCase):
    """MTools' main page is drawn whole in every look: the app still sends its old tiles, which must not show on top,
    and its other pages must still be there."""

    def test_the_old_tiles_are_gone_and_the_other_pages_stay(self):
        home = NATIVE / "plugin" / "looks" / "MTools"
        if not (home / "Track").is_dir():
            self.skipTest("run tools/menu_look.py first (docs/BUILD.md)")
        for look in LooksAreCompleteTest.LOOKS:
            pack = home / look / "MTools_screen.pak"
            shown = lambda **m: page_stills.render(pack, {int(k[1:]): v for k, v in m.items()}).tobytes()
            with self.subTest(look=look):
                self.assertEqual(shown(m650=55960), shown(m650=55960, m660=55940, m663=55946, m664=55947, m680=63000, m822=63022))
                places = ((670, 55934), (671, 55930), (673, 55931), (674, 55931), (681, 55931), (823, 55931))
                rings = [shown(m650=55960, **{f"m{m}": i}) for m, i in places]
                self.assertEqual(len({shown(m650=55960), *rings}), 7)   # six places for the knob
                # Effects, the knob's first place, is the leftmost: in the middle the knob jumped over it (car 2026-12-21)
                bare = page_stills.render(pack, {650: 55960})
                box = lambda m, i: ImageChops.difference(bare, page_stills.render(pack, {650: 55960, m: i})).convert("RGB").getbbox()
                left = [box(m, i)[0] for m, i in places]
                self.assertEqual(left[0], min(left))
                # App themes (2026-12-27) is a picture of its own in every look, lit or faint, and its ring is on it
                lit, faint, ring = box(661, 55941), box(661, 55942), box(671, 55930)
                self.assertNotEqual(shown(m650=55960, m661=55941), shown(m650=55960, m661=55942))
                for tile in (lit, faint):
                    self.assertTrue(ring[0] < tile[2] and tile[0] < ring[2] and ring[1] < tile[3] and tile[1] < ring[3], (ring, tile))
                pages = [shown(**{f"m{m}": i}) for m, i in ((653, 63010), (654, 63011), (820, 63020), (651, 55961), (652, 55962))]
                self.assertEqual(len({shown(m650=55929), *pages}), 6)


class GreyedButtonsInLooksTest(unittest.TestCase):
    def test_a_greyed_button_is_fainter_than_a_plain_one_in_a_look(self):
        # emulator 2026-12-23: MxDrive and MDPF buttons looked usable without a car reply in Cyber and Brass
        import menu_look
        for look in ("Cyber", "Brass"):
            menu_look.LOOK, menu_look.LOOK_NAME = menu_look.LOOKS[look], look
            plain = menu_look.tune_tile("hybrid", 200, 80, "Open", "flap")
            grey = menu_look.tune_tile("hybrid", 200, 80, "Open", "flap", grey=True)
            a, b = sum(plain.getchannel("A").getdata()), sum(grey.getchannel("A").getdata())
            self.assertLess(b, a * 0.5, look)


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

    def test_every_still_page_is_the_screen_without_the_m(self):
        """The iDrive pages behind the full screen show for a moment on open, page change and OPTION."""
        for app in make_nom_current.NAMES.keys() & page_stills.APPS.keys():
            out = NATIVE / "plugin" / "looks" / app / "Current-noM"
            if not out.is_dir():
                self.skipTest("run make_nom_current.py first (docs/BUILD.md)")
            path = out / f"{app}_ALL_Images.zip"
            self.assertLess(path.stat().st_size, page_stills.ZIP_MAX, app)
            with zipfile.ZipFile(path) as z:
                for page, image in page_stills.still_ids(app).items():
                    with self.subTest(app=app, page=page):
                        want = page_stills.still_png(out / f"{app}_screen.pak", page_stills.looks(app)[page], app)
                        self.assertEqual(z.read(f"{image}.png"), want)

    def test_m_apps_side_strip_has_the_plain_names(self):
        """2026-12-21: with M branding off the five buttons still said MShift, MBoost..."""
        plain = make_mapps.strip_picture(1, ["Shift", "Boost", "Temps", "Launch", "Strobe"])
        self.assertNotEqual(plain.tobytes(), make_mapps.strip_picture(1).tobytes())
        pack = (NATIVE / "plugin" / "MApps_MBoost_screen.pak").read_bytes()
        new = pack_index.plain(make_nom_current.nom_pack(pack, "MApps_MBoost_screen.pak"))
        want = pack_index.plain(make_nom_current.swap_picture(pack, make_mapps.STRIP_IMAGE, plain))
        strip = lambda w: next(w[s:e] for s, e in pack_index._records(w)[1] if w[s] == make_mapps.STRIP_IMAGE)
        self.assertEqual(strip(new), strip(want))
        old = pack_index.plain(pack)
        changed = {old[s] for (s, e), (s2, e2) in zip(pack_index._records(old)[1], pack_index._records(new)[1])
                   if old[s:e] != new[s2:e2]}
        self.assertEqual(changed, {fs_header.IMAGE_ID, make_mapps.STRIP_IMAGE})

    def test_finds_the_my_vehicle_hover_picture(self):
        xml = ('<entryButton id="1" action="10" previewModel="950"/><models>'
               '<raPreviewModel id="950" modelType="StatePreview" previewState="196" />'
               '<imageIdModel id="951" imageId="59000" /><imageIdModel id="952" imageId="1" /></models>'
               '<hmiState id="100"><components><image id="5" model="952"/></components></hmiState>'
               '<hmiState id="196" text="X"><components><image id="960" model="951"></image></components></hmiState>')
        self.assertEqual(make_nom_current.preview_image_id(xml), 59000)
        self.assertIsNone(make_nom_current.preview_image_id('<entryButton id="1" action="10"/>'))

    def test_every_staged_app_with_an_m_hover_picture_is_covered(self):
        payload = Path(__file__).resolve().parents[2] / "payload"
        for app in sorted(p.name for p in payload.iterdir() if (p / f"{p.name}.xml").is_file()):
            if app in ("Airplay", "MHDLive"):
                continue
            self.assertIn(app, make_nom_current.PREVIEW_APPS, f"{app}: add its hover picture to tools/nom_preview.py APPS")


if __name__ == "__main__":
    unittest.main()
