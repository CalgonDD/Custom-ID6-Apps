"""Generate the extra MShift pictures from the released theme layouts."""
import argparse
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

import make_mshift_art as art
import pack_index
import struct
import make_screen_pack


REDLINES = range(7000, 8001, 100)
EXTRA_TARGETS = range(7100, 8001, 100)
REDLINE_MODEL = 77
REDLINE_BASE = 56030


def pack_bytes(words):
    return struct.pack(f"<{len(words)}I", *words)


def record(image_id, picture):
    x, y, width, height, rows = make_screen_pack.runs(picture)
    return [image_id, x, y, width, height, *rows]


def redline_marker(rpm):
    """A bright red bracket outside the track, distinct from the inner shift marker."""
    layer, draw = art.canvas(art.WING_W, art.WING_H)
    point, tangent = art.at(art.TACH, art.length(art.TACH) * rpm / 8000)
    normal = art.inward(tangent, True)

    def coordinate(inset, along):
        return tuple(point[i] + normal[i] * inset + tangent[i] * along for i in range(2))

    path = [coordinate(0, -4), coordinate(-6, -4), coordinate(-6, 4), coordinate(0, 4)]
    draw.line(art.scaled(path), fill=(255, 63, 69, 255), width=3 * art.SS, joint="curve")
    return art.done(layer, art.WING_W, art.WING_H)


def caption(text, size, fonts, redline=False):
    w, h = size
    im = Image.new("RGBA", size)
    draw = ImageDraw.Draw(im)
    if redline:
        draw.rounded_rectangle((0, 0, w - 1, h - 1), radius=4, fill=(16, 16, 18, 240),
                               outline=(255, 66, 76, 255))
    for height in range(min(22, h - 4), 5, -1):
        font = ImageFont.truetype(str(fonts / "arialbd.ttf"), height)
        if draw.textlength(text, font) <= w - 8:
            break
    else:
        raise ValueError(f"Text does not fit in {size}: {text}")
    draw.text((w / 2, h / 2), text, fill=(255, 176, 180) if redline else (245, 245, 250),
              font=font, anchor="mm", stroke_width=0 if redline else 1, stroke_fill=(16, 16, 18, 220))
    return im


def redline_box(components, combined):
    """Reserve a small badge clear of live pictures and the M Apps navigation strip."""
    width, height = 134, 23
    left = 110 if combined else 18
    live = []
    for model, x, y, w, h in components:
        if w * h >= 1280 * 400:
            continue
        # The marker layer can span most of the gauge, although its high-target text is only a 29 px strip.
        if model == 68 and h > 29:
            y += (h - 29) // 2
            h = 29
        live.append((x, y, w, h))
    # Start at the header's right edge, then look through the gaps between live components.
    columns = [1126, *range(left, 1126, 8)]
    rows = [12, *range(2, 455, 4)]
    for y in rows:
        for x in columns:
            if not any(x < a + w + 3 and x + width + 3 > a and y < b + h + 3 and y + height + 3 > b
                       for a, b, w, h in live):
                return x, y, width, height
    raise ValueError("No clear redline badge position")


def make_patch(data, current, combined, fonts):
    from struct import unpack_from
    header = unpack_from("<6I", data)
    components = [unpack_from("<5I", data, 24 + i * 20) for i in range(header[3])]
    boxes = {model: (x, y, w, h) for model, x, y, w, h in components}
    if REDLINE_MODEL in boxes or 68 not in boxes:
        raise ValueError("Unexpected shift marker or redline model")
    marker = boxes[68]
    redline = marker if current else redline_box(components, combined)
    records = []
    for i, rpm in enumerate(EXTRA_TARGETS):
        if current:
            label = art.small_text(art.TARGET_LABEL[2:], str(rpm), (240, 170, 170), 20)
            number = art.status_part(rpm, True)
            target = art.target_marker(rpm)
            for image_id, im, model in ((56000 + i, label, 56), (56020 + i, number, 74),
                                         (56010 + i, target, 68)):
                records.append(record(image_id, im.resize(boxes[model][2:], Image.Resampling.LANCZOS)))
        else:
            width, height = marker[2:]
            text = caption(f"SHIFT {rpm}", (width, min(height, 29)), fonts)
            im = Image.new("RGBA", (width, height))
            im.alpha_composite(text, (0, (height - text.height) // 2))
            records.append(record(56010 + i, im))
    for i, rpm in enumerate(REDLINES):
        im = (redline_marker(rpm).resize(redline[2:], Image.Resampling.LANCZOS) if current
              else caption(f"REDLINE {rpm}", redline[2:], fonts, redline=True))
        records.append(record(REDLINE_BASE + i, im))
    raw = [header[0], 1, header[2], 1, 1, len(records), REDLINE_MODEL, *redline,
           REDLINE_MODEL, REDLINE_BASE, *(value for record in records for value in record)]
    return pack_index.with_index(pack_bytes(raw))


def generate(plugin, fonts=None):
    if fonts is not None:
        art.FONTS = fonts
    for app, pack in (("MShift", "MShift_screen.pak"), ("MApps", "MApps_MShift_screen.pak")):
        base = plugin / "looks" / app
        looks = {p.parent.name: p for p in base.glob("*/" + pack)}
        looks["Current"] = plugin / pack
        for look, source in sorted(looks.items()):
            try:
                asset = make_patch(source.read_bytes(), look in ("Current", "Current-noM"), app == "MApps", art.FONTS)
            except ValueError as error:
                raise ValueError(f"{app}/{look}: {error}") from error
            destination = base / look / "MShift_extended.pak"
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(asset)
        print(f"{app}: {len(looks)} extended shift-point picture packs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plugin", type=Path, default=art.ROOT / "plugin")
    parser.add_argument("--fonts", type=Path, help="override the system Arial folder")
    args = parser.parse_args()
    generate(args.plugin, args.fonts)


if __name__ == "__main__":
    main()
