"""Still hover previews for MBoost, MTemps, MLaunch, MStrobe and Airplay (owner approved 2026-11-27, "Yes, build all";
Previews/Still_previews_2026-11-27/sheet.png).

Why: without a StatePreview, iDrive renders an app's real page while it is only hovered in the app list, and that
counts as the page being open - so since these apps went full-screen, hovering them opened full-screen (car,
2026-11-27 14:30). A StatePreview points at a separate page holding one picture; the real page only opens when the
app is chosen (tools/preview.py explains it; MShift and MHDLive already work this way).

The pictures are the owner's MShift artwork (native/art/previews/MShift.png: carbon, M logo) with the app's name in
Arial Black; MBoost's replaces the owner's old "GAUGE" one (kept as MBoost_GAUGE_2026-11-12.png). IDs: model 950
(StatePreview -> state 196), model 951 (the picture, image 59000), component 960 - free in all four apps (checked).
Run from native/ after make_dash_pack.py / make_airplay_app.py: python tools/add_still_previews.py [App ...]
(with app names: only those apps; make_dash_pack.py rewrites an app's XML and zip, so run this for it afterwards)"""
import io
import re
import shutil
import sys
import zipfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageStat

sys.path.insert(0, str(Path(__file__).resolve().parent))
import preview  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
ART = NATIVE / "art" / "previews"
PREVIEW_MODEL, PICTURE_MODEL, PREVIEW_STATE, COMPONENT, IMAGE_ID = 950, 951, 196, 960, 59000
APPS = {"MBoost": "BOOST", "MTemps": "TEMPS", "MLaunch": "LAUNCH", "Airplay": "AIRPLAY",
        # 2026-11-27: MStrobe goes full-screen too (approved Previews/Fullscreen_four_2026-11-27)
        "MStrobe": "STROBE"}
# Apps that already had a preview page (model 120 -> state 106, picture 57020 for MCodes) only get the picture
# replaced (car 2026-11-27 19:28: MCodes' old preview looked like its menu page, not a still picture).
REPLACE_ONLY = {"MCodes": ("CODES", 57020)}
# Previews without the M logo (owner 2026-11-30: "remove the M logo from just the Airplay App"): the carbon alone with
# the name in the middle.
NAME_ONLY = {"Airplay"}
LOGO_ROWS = (97, 331)     # where the M logo and the name sit in MShift.png (rows with bright pixels)
CARBON_REPEAT = 51        # the carbon weave repeats every 51 rows (measured: the best match of a 40-row strip)
FONT = "C:/Windows/Fonts/ariblk.ttf"


def artwork(word):
    """The owner's MShift preview with its name replaced (the carbon patched from a matching strip below)."""
    base = Image.open(ART / "MShift.png").convert("RGB")
    W, H = base.size
    px = base.load()
    rows = [y for y in range(230, H) if sum(1 for x in range(W) if sum(px[x, y]) > 600) > 20]
    top, bot = min(rows), max(rows)
    y0, y1 = top - 8, bot + 8

    def score(sy):
        a = base.crop((0, sy - 6, W, sy)); b = base.crop((0, y0 - 6, W, y0))
        c = base.crop((0, sy + (y1 - y0), W, sy + (y1 - y0) + 6)); d = base.crop((0, y1, W, y1 + 6))
        return sum(ImageStat.Stat(ImageChops.difference(a, b)).mean) + sum(ImageStat.Stat(ImageChops.difference(c, d)).mean)

    best = min(range(y1 + 6, H - (y1 - y0) - 6), key=score)
    clean = base.copy()
    clean.paste(base.crop((0, best, W, best + (y1 - y0))), (0, y0))
    size = 10
    while -ImageFont.truetype(FONT, size + 1).getbbox("H", anchor="ls")[1] <= bot - top:
        size += 1
    font = ImageFont.truetype(FONT, size)
    while font.getlength(word) > W - 30:
        size -= 1
        font = ImageFont.truetype(FONT, size)
    ImageDraw.Draw(clean).text((W / 2, bot + 1), word, font=font, fill=(255, 255, 255), anchor="ms")
    return clean


def name_only_artwork(word):
    """The carbon of the owner's MShift preview with the logo rows refilled from clean carbon a whole number of weave
    repeats lower, and the name alone in the middle."""
    base = Image.open(ART / "MShift.png").convert("RGB")
    W, H = base.size
    out = base.copy()
    top, bottom = LOGO_ROWS
    for y in range(top, bottom):
        k = 1
        while y + CARBON_REPEAT * k < bottom:
            k += 1
        out.paste(base.crop((0, y + CARBON_REPEAT * k, W, y + CARBON_REPEAT * k + 1)), (0, y))
    size = 120   # a word with "\n" is drawn on several centred lines, sized to the longest
    font = ImageFont.truetype(FONT, size)
    while max(font.getlength(line) for line in word.split("\n")) > W - 60:
        size -= 1
        font = ImageFont.truetype(FONT, size)
    ImageDraw.Draw(out).multiline_text((W / 2, H / 2), word, font=font, fill=(255, 255, 255), anchor="mm",
                                       align="center", spacing=size // 5)
    return out


def add_to_xml(path):
    """Adds the entry's preview (model 950 -> state 196, picture model 951). Each part only if missing: an art tool
    that rewrites the <models> block (make_mtemps_art.py, 2026-12-07) dropped the two models while the entry and the
    state stayed, so the entry pointed at a model that was not there."""
    raw = path.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    t = raw.replace("\r\n", "\n")
    has_entry = f'previewModel="{PREVIEW_MODEL}"' in t
    has_models = f'<raPreviewModel id="{PREVIEW_MODEL}"' in t and f'<imageIdModel id="{PICTURE_MODEL}"' in t
    has_state = f'<hmiState id="{PREVIEW_STATE}"' in t
    if has_entry and has_models and has_state:
        return False
    if not has_models:
        assert f'id="{PREVIEW_MODEL}"' not in t and f'id="{PICTURE_MODEL}"' not in t, path
    if not has_state:
        assert f'<image id="{COMPONENT}"' not in t, path
    if not has_entry:
        t, n = re.subn(r'<entryButton id="1" action="10"', f'<entryButton id="1" action="10" previewModel="{PREVIEW_MODEL}"', t, 1)
        assert n == 1, path
    if not has_models:
        m = re.search(r"\n( *)</models>", t)
        ind = m.group(1) + "  "
        t = (t[:m.start()] + f'\n{ind}<raPreviewModel id="{PREVIEW_MODEL}" modelType="StatePreview" previewState="{PREVIEW_STATE}" />'
             f'\n{ind}<imageIdModel id="{PICTURE_MODEL}" imageId="{IMAGE_ID}" />' + t[m.start():])
    if not has_state:
        m = re.search(r"\n( *)</hmiStates>", t)
        ind = m.group(1) + "  "
        state = (f'\n{ind}<hmiState id="{PREVIEW_STATE}" text="{path.stem}">\n{ind}  <components>\n'
                 f'{ind}    <image id="{COMPONENT}" model="{PICTURE_MODEL}">\n{ind}      <properties>\n'
                 f'{ind}        <property id="3" value="true" />\n{ind}        <property id="9" value="{preview.WIDTH}" />\n'
                 f'{ind}        <property id="10" value="{preview.HEIGHT}" />\n{ind}        <property id="20" value="0" />\n'
                 f'{ind}        <property id="21" value="0" />\n{ind}      </properties>\n{ind}    </image>\n'
                 f'{ind}  </components>\n{ind}</hmiState>')
        t = t[:m.start()] + state + t[m.start():]
    if crlf:
        t = t.replace("\n", "\r\n")
    path.write_bytes(t.encode("utf-8"))
    return True


def add_picture(app, picture):
    path = NATIVE / "plugin" / f"{app}_ALL_Images.zip"
    name = f"{IMAGE_ID}.png"
    with zipfile.ZipFile(path) as old:
        entries = [(i, old.read(i.filename)) for i in old.infolist() if i.filename != name]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as new:
        for info, data in entries:
            new.writestr(info, data)
        new.writestr(zipfile.ZipInfo(name), preview.png(picture), zipfile.ZIP_DEFLATED)


if __name__ == "__main__":
    if (ART / "MBoost.png").exists() and not (ART / "MBoost_GAUGE_2026-11-12.png").exists():
        shutil.copyfile(ART / "MBoost.png", ART / "MBoost_GAUGE_2026-11-12.png")
    for app, word in APPS.items():
        if sys.argv[1:] and app not in sys.argv[1:]:
            continue
        (name_only_artwork(word) if app in NAME_ONLY else artwork(word)).save(ART / f"{app}.png")
        picture = preview.picture(app, lambda: None).convert("RGB")   # fitted to 549x484 like the others
        add_picture(app, picture)
        changed = [str(p.relative_to(NATIVE)) for p in (NATIVE / "plugin" / f"{app}.xml",
                                                         NATIVE / "tools" / "layouts" / f"{app}.xml")
                   if p.exists() and add_to_xml(p)]
        print(app, "preview added to", changed or "(already there)")
