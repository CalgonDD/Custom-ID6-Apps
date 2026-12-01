"""Save a picture as a small PNG the head unit can read.

The head unit showed none of MBoost's or MShift's pictures when their image files were about 4 MB (car, 2026-11-23);
every image file that has worked on the car was under about 1 MB. Each picture is reduced to at most 256 colours
(no dithering) and then saved as an ordinary 8-bit RGBA PNG, the same format as every image that has worked, so it
compresses far better without changing the file type. Keep each app's _ALL_Images.zip under 950 KB.
"""
import io

from PIL import Image

LIMIT = 950 * 1024


def small_png(image):
    rgba = image.convert("RGBA")
    reduced = rgba.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).convert("RGBA")
    out = io.BytesIO()
    reduced.save(out, "PNG", optimize=True)
    return out.getvalue()


def check_size(zip_path):
    size = zip_path.stat().st_size
    if size > LIMIT:
        raise SystemExit(f"{zip_path.name} is {size // 1024} KB, over the {LIMIT // 1024} KB the head unit is known to load")
    return size
