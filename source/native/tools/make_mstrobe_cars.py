"""MStrobe's files for each car picture the installer offers (owner 2026-12-09; tools/mstrobe_cars.py draws the cars).

For every car but the default M240i it writes plugin/mstrobe_cars/<car>/:
  MStrobe_ALL_Images.zip     the M240i's zip with the car picture 57600 and lamp layers 57601-57616 swapped
                             (the iDrive page's own pictures when the full-screen program is not running);
  MStrobe_screen.pak         tools/make_mstrobe_fullscreen.py's pack built from that zip;
  MApps_MStrobe_screen.pak   tools/make_mapps.py's M Apps version of that pack.
Nothing else differs: the plugin, the XML and the program are the same for every car, so the installer only swaps
these three files (install.go mstrobeCarFiles). Run after make_mstrobe_fullscreen.py + add_still_previews.py and
make_mapps.py, then tools/make_accent_maps.py (its map lists every car's MStrobe_screen.pak).
Usage: python tools/make_mstrobe_cars.py"""
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_mapps  # noqa: E402
import make_mstrobe_fullscreen  # noqa: E402
import mstrobe_cars  # noqa: E402

PLUGIN = Path(__file__).resolve().parents[1] / "plugin"
OUT = PLUGIN / "mstrobe_cars"
FILES = ("MStrobe_ALL_Images.zip", "MStrobe_screen.pak", "MApps_MStrobe_screen.pak")


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    for car, _ in mstrobe_cars.CHOICES[1:]:
        d = OUT / car
        d.mkdir(parents=True)
        mstrobe_cars.images_zip(car, PLUGIN / FILES[0], d / FILES[0])
        make_mstrobe_fullscreen.build(d / FILES[0], d / FILES[1], header=False)
        make_mapps.mapps_pack("MStrobe", d / FILES[1], d / FILES[2])
        print(car, ", ".join(f"{n} {(d / n).stat().st_size // 1024} KB" for n in FILES))


if __name__ == "__main__":
    main()
