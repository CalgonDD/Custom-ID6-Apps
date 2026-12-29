"""The iDrive theme downloads of a release (themes.go): for every iDrive version, the five packs under their release
names and the list the installer checks them against.

  python tools/make_theme_lists.py PACKS_DIR OUT_DIR
      PACKS_DIR/<firmware>/<name>/<name>.pack   made privately per firmware (BMW-derived: only ever in a release, never in git)
      OUT_DIR/ID6-Theme-<name>-<iDrive>.pack, OUT_DIR/ID6-Themes-<iDrive>.json
  then sign every list with the release signing key:  go run ./tools/packkey sign OUT_DIR/ID6-Themes-<iDrive>.json
Only the versions below get themes: each needs packs made from that version's own files."""
import hashlib
import json
import os
import shutil
import sys

NAMES = ["vice", "stripe", "greenhell", "tokyo", "christmas"]
# firmware (swfl 2720) -> the iDrive versions that carry exactly its files
VERSIONS = {
    "006_006_006": ["NBTevo_M17345I"], "006_025_001": ["NBTevo_O18184I"], "006_027_001": ["NBTevo_P18362I"],
    "006_072_002": ["NBTevo_R19144I"], "007_001_016": ["NBTevo_S19221I"], "007_005_013": ["NBTevo_S19322I"],
    "007_007_008": ["NBTevo_U20083I"], "007_022_002": ["NBTevo_V20153I", "NBTevo_W20204I"],
    "007_030_001": ["NBTevo_X20511I"], "007_039_008": ["NBTevo_Y21432J"], "007_047_001": ["NBTevo_Y22292I"],
    "007_049_001": ["NBTevo_Y23236I"],
}


def main(packs, out):
    os.makedirs(out, exist_ok=True)
    for firmware, idrives in VERSIONS.items():
        themes = {}
        for name in NAMES:
            src = os.path.join(packs, firmware, name, name + ".pack")
            data = open(src, "rb").read()
            assert data[:8] == b"MTTHEME\x01", src
            themes[name] = {"sha256": hashlib.sha256(data).hexdigest(), "size": len(data)}
            for idrive in idrives:
                shutil.copyfile(src, os.path.join(out, f"ID6-Theme-{name}-{idrive}.pack"))
        for idrive in idrives:
            text = json.dumps({"format": 1, "idrive": idrive, "themes": themes}, indent=1, sort_keys=True)
            open(os.path.join(out, f"ID6-Themes-{idrive}.json"), "w", encoding="utf-8", newline="\n").write(text + "\n")
            print(idrive, firmware, sum(t["size"] for t in themes.values()) >> 20, "MB")


if __name__ == "__main__":
    main(*sys.argv[1:3])
