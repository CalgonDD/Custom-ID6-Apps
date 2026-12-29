"""Writes a version-2 full-screen pack (format: src/dash_view.h) from a plain description, for the apps whose
full-screen pages are laid out by their own tool (tools/make_mtools_fullscreen.py, MCodes next) instead of from an
iDrive page (tools/make_dash_pack.py). The same bytes make_dash_pack.py / make_mstrobe_fullscreen.py write.

write_pack(path, background, comps, defaults, images, models, texts, styles)
  comps     [(model, x, y, w, h)] in drawing order (the header is added last)
  defaults  {model: image id} what each image model shows until the plugin says otherwise
  images    {image id: RGBA picture or None (nothing)} at the size they are drawn
  models    every model the plugin may send (image and text), in slot order
  texts     [(model, x, ref_y, w, style, align[, (alert style, image model, picture)])] align 0 left, 1 centred in w, 2 right in w; ref_y is the pen's y
            (the middle of the line for "lm" styles)
  styles    {(size, bold, (r, g, b), anchor): style id}
  fonts     optional {style id: [(code, advance, picture, pen x, pen y)]}: letters drawn elsewhere (tools/design,
            the design's own font) instead of Arial from the style key
  graphs    optional [(model, kind, first, count, steps, x, y, w, h, line, fill)]: history graphs (src/dash_view.h),
            or kind 2, a track shape: texts model..model+count-1 (consecutive models), first = the dot's text model,
            line / fill premultiplied 0xAARRGGBB. None or empty: the pack is as it always was"""
import struct

import fs_header
import make_dash_pack
import make_screen_pack
import pack_index  # the picture index (tools/pack_index.py, 2026-12-13)


def write_pack(path, background, comps, defaults, images, models, texts, styles, fonts=None, graphs=None):
    slots = {}
    for m in models:
        slots.setdefault(m, len(slots))
    assert len(slots) < make_dash_pack.HEADER_SLOT
    images = dict(images)
    images[fs_header.IMAGE_ID] = fs_header.header_for(*_HEADER[0]) if _HEADER else None
    out_comps = [(slots[m], x, y, w, h) for m, x, y, w, h in comps]
    out_comps.append((make_dash_pack.HEADER_SLOT, 0, 0, fs_header.W, fs_header.BAND))
    image_defaults = {slots[m]: i for m, i in defaults.items()}
    image_defaults[make_dash_pack.HEADER_SLOT] = fs_header.IMAGE_ID
    out = [make_dash_pack.MAGIC, 2, 0xFF000000 | background, len(out_comps), len(image_defaults), 0]
    for slot, x, y, w, h in out_comps:
        out += [slot, x & 0xFFFFFFFF, y & 0xFFFFFFFF, w, h]
    for slot in sorted(image_defaults):
        out += [slot, image_defaults[slot]]
    kept = 0
    for image_id in sorted(images):
        pic = images[image_id]
        ox, oy, cw, ch, words = make_screen_pack.runs(pic) if pic is not None else (0, 0, 0, 0, [])
        out += [image_id, ox & 0xFFFFFFFF, oy & 0xFFFFFFFF, cw, ch] + words
        kept += 1
    out[5] = kept
    out += [len(slots)]
    for model, slot in slots.items():
        out += [model, slot]
    out += [len(texts)]
    for model, x, ref_y, w, style, align, *alert in texts:   # alert: (style, image model, picture) (dash_view.h)
        a_style, a_model, a_image = alert[0] if alert and alert[0] else (style, None, 0)
        out += [v & 0xFFFFFFFF for v in (slots[model], x, ref_y, w, style, a_style, align,
                                         slots[a_model] if a_model is not None else 0, a_image)]
    out += [len(styles)]
    for key, style_id in styles.items():
        glyphs = fonts[style_id] if fonts else make_dash_pack.font_glyphs(*key)
        out += [style_id, len(glyphs)]
        for code, advance, cell, px, py in glyphs:
            ox, oy, cw, ch, words = make_screen_pack.runs(cell)
            out += [code, advance, (ox - px) & 0xFFFFFFFF, (oy - py) & 0xFFFFFFFF, cw, ch] + words
    if graphs:
        out += [len(graphs)]
        for model, kind, first, *rest in graphs:   # kind 2 (a track shape): `first` is the car's dot text model
            out += [slots[model], kind, slots[first] if kind == 2 else first] + [v & 0xFFFFFFFF for v in rest]
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out)))
    return kept


_HEADER = []


def set_header(app, name):
    """The header the next write_pack() puts in (the app's M-stripe header with its name)."""
    _HEADER[:] = [(app, name)]
