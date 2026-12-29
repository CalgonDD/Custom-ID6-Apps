"""The generator shared by the two tune apps (tools/make_bm3.py, tools/make_mgflasher.py), the MService way
(tools/make_mservice.py): one full-screen pack drawn by src/dash_screen.c, and an iDrive XML of plain pages with real
buttons at the tile places (selectAction SELECT0 + place for the knob). Nothing is ever written to iDrive.

A spec (a module) gives: APP, KIND ("bm3"/"mg"), CONNECTOR, PAGES, PARENT, TITLE, GOTO (page -> hmiAction id),
PLACES [((x, y, w, h), page, ("ra", id) | ("goto", page), title, sub)], LIT (places with an "on" picture),
GREYABLE (places with a greyed picture), background(page) -> RGBA picture, TEXTS [(model, x, y, w, style, align)]
with style one of the STYLE names below, and PREVIEW_WORD (the list preview's word).

Writes plugin/<APP>_screen.pak, src/dash_models_<APP>.h, plugin/<APP>.xml, plugin/<APP>.manifest,
plugin/<APP>_ALL_Images.zip, plugin/<APP>_ALL_Texts.zip and art/previews/<APP>.png."""
import io
import zipfile
from pathlib import Path

from PIL import Image

import add_still_previews
import fs_pack
import make_texts
import plain_page
import preview
import tune_page

NATIVE = Path(__file__).resolve().parents[1]
W, H = 1280, 480
BG_MODEL0, TILE_MODEL0, RING_MODEL0, SELECT0 = 700, 710, 770, 640
BLANK, BG_IMAGE0, TILE_IMAGE0, ON_IMAGE0, GREY_IMAGE0, RING_IMAGE0 = 56899, 56900, 56910, 57100, 57150, 57210   # 50 places each
# Places 50 and up (2026-12-23) use a second id block, as tools/make_mservice.py does: places 0-49 keep their ids
BLOCK, MAX_PLACES = 50, 70
TILE_MODEL1, RING_MODEL1, SELECT1, TILE_IMAGE1, ON_IMAGE1, GREY_IMAGE1 = 850, 870, 600, 57400, 57420, 57440
BUTTON_IMAGE, BUTTON_MODEL = 57002, 81


def _id(base0, base1, k):
    return base0 + k if k < BLOCK else base1 + k - BLOCK


def tile_model(k): return _id(TILE_MODEL0, TILE_MODEL1, k)       # noqa: E704
def ring_model(k): return _id(RING_MODEL0, RING_MODEL1, k)       # noqa: E704
def select(k): return _id(SELECT0, SELECT1, k)                   # noqa: E704
def tile_image(k): return _id(TILE_IMAGE0, TILE_IMAGE1, k)       # noqa: E704
def on_image(k): return _id(ON_IMAGE0, ON_IMAGE1, k)             # noqa: E704
def grey_image(k): return _id(GREY_IMAGE0, GREY_IMAGE1, k)       # noqa: E704
FIRST_TEXT = 60


def styles(kind, spec=None):
    """The text styles by name; an app may add its own (STYLES: MDrive's big numbers)."""
    t = tune_page.THEME[kind]
    out = dict({"bar": (18, False, t["on"], "lm"), "note": (15, False, t["dim"], "lm"),
                "text": (18, False, t["text"], "lm"), "big": (26, True, t["text"], "lm")},
               **tune_page.EXTRA_STYLES.get(kind, {}), **getattr(spec, "STYLES", {}))
    # the screen centres a text itself (align); a letter must start at the pen, or a narrow one runs into the next
    assert all(s[3][0] == "l" for s in out.values()), [n for n, s in out.items() if s[3][0] != "l"]
    return out


def tile_pictures(spec, k):
    (x, y, w, h), page, action, title, sub = spec.PLACES[k]
    size = getattr(spec, "TILE_SIZE", {}).get(k, 22)
    art = getattr(spec, "tile_art", None)   # an app's own drawing on a button (MDrive: the strip's icons)
    if art:
        title = "\n" + title              # the name moves down a line, the icon goes above it
    out = {tile_image(k): tune_page.tile(spec.KIND, w, h, title, sub, size=size)}
    if k in spec.LIT:
        on_tile = getattr(spec, "on_tile", None)   # an app's own lit picture (MDrive: the accent strip button)
        out[on_image(k)] = (on_tile(w, h, title, sub, size) if on_tile else
                              tune_page.tile(spec.KIND, w, h, title, sub, on=True, size=size))
    if k in spec.GREYABLE:
        out[grey_image(k)] = tune_page.tile(spec.KIND, w, h, title, sub, grey=True, size=size)
    for picture in out.values() if art else ():
        art(k, picture)
    return out


def pack(spec):
    places, pages = spec.PLACES, spec.PAGES
    assert len(places) <= MAX_PLACES and SELECT1 + MAX_PLACES - BLOCK <= SELECT0
    fs_pack.set_header(spec.APP, getattr(spec, "HEADER_NAME", spec.APP))
    comps, defaults, images = [], {}, {BLANK: None}
    for i, page in enumerate(pages):
        comps.append((BG_MODEL0 + i, 0, 0, W, H))
        defaults[BG_MODEL0 + i] = BLANK
        images[BG_IMAGE0 + i] = spec.background(page)
    # EXTRA (optional): [(model, x, y, w, h, {image id: picture})] image models the plugin switches, drawn over the
    # backgrounds and under the tiles (MHybrid's detail view, bars and dial). Their default is BLANK.
    for model, x, y, w, h, pictures in getattr(spec, "EXTRA", []):
        taken = {BG_MODEL0 + i for i in range(len(pages))} | {f(k) for k in range(len(places)) for f in (tile_model, ring_model)}
        assert model not in taken, f"EXTRA model {model} is already a page/tile/ring model"
        comps.append((model, x, y, w, h))
        defaults[model] = BLANK
        images.update(pictures)
    for k, ((x, y, w, h), *_rest) in enumerate(places):
        comps.append((tile_model(k), x, y, w, h))
        defaults[tile_model(k)] = BLANK
        images.update(tile_pictures(spec, k))
    rings = {}
    for k, ((x, y, w, h), *_rest) in enumerate(places):
        p = tune_page.RING_PAD
        comps.append((ring_model(k), x - p, y - p, w + 2 * p, h + 2 * p))
        defaults[ring_model(k)] = BLANK
        rings.setdefault((w, h), RING_IMAGE0 + len(rings))
    for (w, h), image_id in rings.items():
        images[image_id] = tune_page.ring(spec.KIND, w, h)
    named = styles(spec.KIND, spec)
    style_ids = {named[n]: i + 1 for i, n in enumerate(named)}
    if len(style_ids) > 16:   # over the car's font limit: keep only the styles a text uses; other apps unchanged
        used = {t[4] for t in spec.TEXTS} | {t[6][0] for t in spec.TEXTS if len(t) > 6}
        named = {n: v for n, v in named.items() if n in used}
        style_ids = {v: i + 1 for i, v in enumerate(dict.fromkeys(named.values()))}
    # a 7th item (optional): (style, image model, picture): the text uses that style while the model shows the picture
    texts = [(m, x, y, w, style_ids[named[s]], a) + (((style_ids[named[al[0][0]]], al[0][1], al[0][2]),) if al else ())
             for m, x, y, w, s, a, *al in spec.TEXTS]
    assert len(texts) <= 128   # src/dash_view.h DV_MAX_TEXTS
    assert len(style_ids) <= 16, len(style_ids)   # src/dash_view.h DV_MAX_FONTS: more and the car refuses the pack (rc -27)
    # HIDDEN_TEXTS (optional): text models the screen program reads but never writes out (GRAPHS)
    models = [c[0] for c in comps] + [t[0] for t in texts] + list(getattr(spec, "HIDDEN_TEXTS", []))
    assert len(models) < 256
    path = out_dir(spec) / f"{spec.APP}_screen.pak"
    kept = fs_pack.write_pack(path, spec.BG, comps, defaults, images, models, texts, style_ids,
                              graphs=getattr(spec, "GRAPHS", None))
    ring_of = [rings[(w, h)] for (_, _, w, h), *_r in places]
    page_index = {p: i for i, p in enumerate(pages)}
    first = {page: min(k for k, p in enumerate(places) if p[1] == page) for page in pages}
    n = len(places)
    lst = lambda vals: ", ".join(str(v) for v in vals)  # noqa: E731
    (NATIVE / "src" / f"dash_models_{spec.APP}.h").write_text(
        f"/* Generated by tools/make_{spec.APP.lower()}.py (tools/tune_app.py): what the full-screen {spec.APP}"
        " program\n * (src/dash_screen.c) draws and the plugin switches. */\n"
        f"static const unsigned kDashModels[] = {{{lst(models)}}};\n"
        f"static const unsigned kDashModelCount = {len(models)}u;\n"
        f"static const unsigned kFsPages = {len(pages)}u;\n"
        f"static const unsigned kFsPage[{len(pages)}] = {{{lst(pages)}}};\n"
        f"static const unsigned kFsBgModel0 = {BG_MODEL0}u, kFsTileModel0 = {TILE_MODEL0}u, kFsRingModel0 = {RING_MODEL0}u;\n"
        f"static const unsigned kFsBgImage0 = {BG_IMAGE0}u, kFsBlank = {BLANK}u, kFsTileImage0 = {TILE_IMAGE0}u, "
        f"kFsOnImage0 = {ON_IMAGE0}u, kFsGreyImage0 = {GREY_IMAGE0}u;\n"
        f"static const unsigned kFsPlaces = {n}u, kFsSelect0 = {SELECT0}u;\n" +
        (f"static const unsigned kFsBlock = {BLOCK}u, kFsTileModel1 = {TILE_MODEL1}u, kFsRingModel1 = {RING_MODEL1}u, "
         f"kFsSelect1 = {SELECT1}u, kFsTileImage1 = {TILE_IMAGE1}u, kFsOnImage1 = {ON_IMAGE1}u;  /* places {BLOCK} and up */\n"
         if n > BLOCK else "") +
        f"static const unsigned kFsPlacePage[{n}] = {{{lst(p[1] for p in places)}}};\n"
        f"static const unsigned kFsPlacePageIndex[{n}] = {{{lst(page_index[p[1]] for p in places)}}};\n"
        f"static const unsigned kFsRingImage[{n}] = {{{lst(ring_of)}}};\n"
        f"static const unsigned kFsFirstPlace[{len(pages)}] = {{{lst(first[p] for p in pages)}}};\n"
        f"static const bool kFsLit[{n}] = {{{lst('true' if k in spec.LIT else 'false' for k in range(n))}}};\n"
        f"static const bool kFsGreyable[{n}] = {{{lst('true' if k in spec.GREYABLE else 'false' for k in range(n))}}};\n"
        f"static const unsigned kTextModels[] = {{{lst(t[0] for t in texts)}}};\n"
        f"static const unsigned kTextModelCount = {len(texts)}u;\n"
        f"static const unsigned kFirstText = {FIRST_TEXT}u, kLastText = {max(t[0] for t in texts)}u;\n",
        encoding="utf-8", newline="\n")
    return path, kept


def button(spec, ind, k):
    (x, y, w, h), page, (kind, value), _title, _sub = spec.PLACES[k]
    action = value if kind == "ra" else spec.GOTO[value]
    return (f'{ind}<button id="{500 + k}" action="{action}" selectAction="{select(k)}" imageModel="{BUTTON_MODEL}">\n'
            f'{ind}  <properties>\n{ind}    <property id="20" value="{x}" />\n{ind}    <property id="21" value="{y}" />\n'
            f'{ind}    <property id="9" value="{w}" />\n{ind}    <property id="10" value="{h}" />\n'
            f'{ind}  </properties>\n{ind}</button>\n')


def xml(spec, weight):
    options = getattr(spec, "OPTIONS", [])   # page 100's OPTION menu: [(text, ("ra", id) | ("goto", page))]
    ra = sorted({p[2][1] for p in spec.PLACES if p[2][0] == "ra"} | {a[1] for _t, a in options if a[0] == "ra"})
    out = ["<?xml version='1.0' encoding='utf-8'?>\n<pluginApps>\n",
           f'  <pluginApp applicationType="VehicleInformation" applicationWeight="{weight}" text="{getattr(spec, 'LIST_NAME', spec.APP)}">\n',
           f'    <entryButton id="1" action="{spec.GOTO[100]}" previewModel="{add_still_previews.PREVIEW_MODEL}">\n'
           '      <properties>\n        <property id="23" value="2" />\n      </properties>\n    </entryButton>\n',
           "    <actions>\n"]
    for page, action in sorted(spec.GOTO.items(), key=lambda kv: kv[1]):
        out.append(f'      <hmiAction id="{action}" target="{page}" />\n')
    out += [f'      <raAction id="{a}" />\n' for a in ra]
    out += [f'      <raAction id="{select(k)}" />\n' for k in range(len(spec.PLACES))]
    out.append("    </actions>\n    <models>\n")
    out.append(f'      <imageIdModel id="{BUTTON_MODEL}" imageId="{BUTTON_IMAGE}" />\n')
    out.append(f'      <imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}" />\n')
    out.append(f'      <raPreviewModel id="{add_still_previews.PREVIEW_MODEL}" modelType="StatePreview" '
               f'previewState="{add_still_previews.PREVIEW_STATE}" />\n')
    out.append(f'      <imageIdModel id="{add_still_previews.PICTURE_MODEL}" imageId="{add_still_previews.IMAGE_ID}" />\n')
    out.append("    </models>\n    <hmiStates>\n")
    ind = "          "
    for i, page in enumerate(spec.PAGES):
        parent = f' parentId="{spec.PARENT[page]}"' if page in spec.PARENT else ""
        out.append(f'      <hmiState id="{page}"{parent} text="{spec.TITLE[page]}">\n')
        if page == 100 and options:
            out.append("        <optionComponents>\n")
            out += [f'          <button id="{30 + i}" action="{a[1] if a[0] == "ra" else spec.GOTO[a[1]]}" '
                    f'text="{t}" />\n' for i, (t, a) in enumerate(options)]
            out.append("        </optionComponents>\n")
        out.append("        <components>\n")
        out.append(f'{ind}<image id="{299 - i}" model="{plain_page.MODEL}">\n{ind}  <properties>\n'
                   f'{ind}    <property id="20" value="0" />\n{ind}    <property id="21" value="0" />\n'
                   f'{ind}    <property id="9" value="{W}" />\n{ind}    <property id="10" value="{H}" />\n'
                   f'{ind}    <property id="2" value="false" />\n{ind}    <property id="3" value="true" />\n'
                   f'{ind}  </properties>\n{ind}</image>\n')
        out += [button(spec, ind, k) for k in range(len(spec.PLACES)) if spec.PLACES[k][1] == page]
        out.append("        </components>\n      </hmiState>\n")
    out.append(f'      <hmiState id="{add_still_previews.PREVIEW_STATE}" text="{getattr(spec, 'LIST_NAME', spec.APP)}">\n        <components>\n'
               f'{ind}<image id="{add_still_previews.COMPONENT}" model="{add_still_previews.PICTURE_MODEL}">\n'
               f'{ind}  <properties>\n{ind}    <property id="3" value="true" />\n'
               f'{ind}    <property id="9" value="{preview.WIDTH}" />\n{ind}    <property id="10" value="{preview.HEIGHT}" />\n'
               f'{ind}    <property id="20" value="0" />\n{ind}    <property id="21" value="0" />\n'
               f'{ind}  </properties>\n{ind}</image>\n        </components>\n      </hmiState>\n')
    out.append("    </hmiStates>\n  </pluginApp>\n</pluginApps>\n")
    (NATIVE / "plugin" / f"{spec.APP}.xml").write_text("".join(out), encoding="utf-8", newline="\n")


def manifest(spec):
    app = spec.APP
    (NATIVE / "plugin" / f"{app}.manifest").write_text(
        "<?xml version='1.0' encoding='utf-8'?>\n<plugin>\n"
        f"  <name>{app}</name>\n  <type>App</type>\n  <file>{{pluginDir}}/{app}</file>\n  <config>\n"
        "    <autoStart>yes</autoStart>\n    <dependencies>\n      <pluginAppConnector>\n        <type>Etch</type>\n"
        f"        <id>{spec.CONNECTOR}</id>\n        <asyncCallbacks>yes</asyncCallbacks>\n      </pluginAppConnector>\n"
        "    </dependencies>\n    <parameters>\n"
        f"      <DescFile>{{pluginDir}}/{app}.xml</DescFile>\n"
        f"      <ImageDBFile>{{pluginDir}}/{app}_ALL_Images.zip</ImageDBFile>\n"
        f"      <TextDBFile>{{pluginDir}}/{app}_ALL_Texts.zip</TextDBFile>\n"
        "    </parameters>\n  </config>\n</plugin>", encoding="utf-8", newline="\n")


def plain_picture(spec):
    """The plain iDrive page: the background colour and the header (as plain_page.picture)."""
    img = Image.new("RGBA", (W, H), tune_page.rgb(spec.KIND) + (255,))
    img.alpha_composite(tune_page.header(spec.APP), (0, 0))
    return img


def png(im, rgb=False):
    buf = io.BytesIO()
    (im.convert("RGB") if rgb else im).save(buf, "PNG", optimize=True)
    return buf.getvalue()


def out_dir(spec):
    """Where the pictures go: MG Flasher's logo is a private copy, never published, so the pack and images zip
    that show it go to native/private/plugin/ (tools/stage_payload.py takes private files first, like MHDLive's);
    with ID6_PUBLIC=1 or no logo the text-only ones go to native/plugin/."""
    if spec.KIND == "mg" and tune_page.mg_logo_available():
        (NATIVE / "private" / "plugin").mkdir(parents=True, exist_ok=True)
        return NATIVE / "private" / "plugin"
    return NATIVE / "plugin"


def image_zip(spec):
    still = add_still_previews.artwork(spec.PREVIEW_WORD)
    (NATIVE / "art" / "previews").mkdir(parents=True, exist_ok=True)
    still.save(NATIVE / "art" / "previews" / f"{spec.APP}.png")
    pictures = {
        f"{BUTTON_IMAGE}.png": png(Image.new("RGBA", (1, 1), (0, 0, 0, 0))),
        f"{plain_page.IMAGE_ID}.png": png(plain_picture(spec), rgb=True),
        f"{add_still_previews.IMAGE_ID}.png": preview.png(preview.picture(spec.APP, lambda: None).convert("RGB")),
    }
    with zipfile.ZipFile(out_dir(spec) / f"{spec.APP}_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in pictures.items():
            z.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED)


def preview_pages(spec, out_dir, state=None):
    """Every page as the program draws it: background, header, tiles (state(k) -> 'on' / 'grey' / None) and the
    spec's EXAMPLE texts (for checking against the approved previews)."""
    out_dir.mkdir(parents=True, exist_ok=True)
    named = styles(spec.KIND, spec)
    import fs_tiles
    from PIL import ImageDraw
    for page in spec.PAGES:
        im = plain_picture(spec)
        im.alpha_composite(spec.background(page))
        for k, ((x, y, w, h), p, _a, title, sub) in enumerate(spec.PLACES):
            if p != page:
                continue
            s = state(k) if state else None
            pics = tile_pictures(spec, k)
            pic = pics.get(on_image(k) if s == "on" else grey_image(k) if s == "grey" else tile_image(k), pics[tile_image(k)])
            im.alpha_composite(pic, (x, y))
        if hasattr(spec, "preview_extra"):   # what the program draws itself
            spec.preview_extra(page, im)
        d = ImageDraw.Draw(im)
        for model, x, y, w, style, align, *_alert in spec.TEXTS:
            text = getattr(spec, "EXAMPLE", {}).get((page, model))
            if not text:
                continue
            size, bold, colour, _anchor = named[style]
            ax = x if align == 0 else x + w // 2 if align == 1 else x + w
            d.text((ax, y), text, font=fs_tiles.font(size, bold), fill=colour, anchor="lm" if align == 0 else
                   "mm" if align == 1 else "rm")
        im.convert("RGB").save(out_dir / f"{spec.APP}_page_{page}.png")


def build(spec, weight, preview_dir=None, state=None):
    path, kept = pack(spec)
    xml(spec, weight)
    manifest(spec)
    image_zip(spec)
    make_texts.build(spec.APP)
    if preview_dir:
        preview_pages(spec, Path(preview_dir), state)
    print(f"{path.name}: {kept} pictures, {path.stat().st_size // 1024} KB; {len(spec.PLACES)} knob places")
