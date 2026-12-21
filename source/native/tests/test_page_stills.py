"""Each full-screen app's iDrive pages show a still of their own screen, not the plain page (owner's video
2026-12-18: a quarter to half a second of plain page at every app open and OPTION, tools/page_stills.py).
For every app page_stills.py knows: each page that had the plain picture names a picture in the app's images zip,
that picture is the page's still as page_stills.render() draws it now (so a generator re-run without page_stills.py
fails here), and the zip stays under the size the head unit loads (tests/test_plugin_xml.py checks every zip too).
Usage: python -B tests/test_page_stills.py"""
import io
import re
import sys
import unittest
import zipfile
from pathlib import Path

from PIL import Image, ImageChops

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))
import page_stills  # noqa: E402
import plain_page  # noqa: E402


def page_picture(app, page):
    text = page_stills.plugin_xml(app).read_text(encoding="utf-8")
    start = text.index(f'<hmiState id="{page}"')
    state = text[start:text.index("</hmiState>", start)]
    model = re.search(r'<image id="\d+" model="(\d+)">', state).group(1)
    return int(re.search(rf'<imageIdModel id="{model}" imageId="(\d+)"', text).group(1))


class PageStills(unittest.TestCase):
    def test_every_page_shows_its_still(self):
        for app in page_stills.APPS:
            looks, ids = page_stills.looks(app), page_stills.still_ids(app)
            for page in looks:   # the page file names the page's still
                with self.subTest(app=app, page=page):
                    self.assertEqual(page_picture(app, page), ids[page])
            for zp, pak in page_stills.targets(app):   # and every copy of the zip holds it, from the pack beside it
                with self.subTest(app=app, zip=str(zp.relative_to(NATIVE))):
                    with zipfile.ZipFile(zp) as z:
                        for page, look in looks.items():
                            self.assertIn(f"{ids[page]}.png", z.namelist(), f"page {page}")
                            got = Image.open(io.BytesIO(z.read(f"{ids[page]}.png"))).convert("RGBA")
                            want = Image.open(io.BytesIO(page_stills.still_png(pak, look, app))).convert("RGBA")
                            self.assertIsNone(ImageChops.difference(got, want).getbbox(alpha_only=False), f"page {page}: not its still")
                    self.assertLess(zp.stat().st_size, 1_000_000)


if __name__ == "__main__":
    unittest.main()
