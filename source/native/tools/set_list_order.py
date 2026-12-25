"""The apps in alphabetical order in the iDrive list (owner rule, 2026-11-27).

iDrive lists apps by applicationWeight, higher first. Weights are handed out from TOP down in alphabetical
order (case-insensitive), one per app.
Usage: python tools/set_list_order.py [--check]"""
import re
import sys
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[1]
TOP = 239   # 239-224, then 205 and 204 (2026-12-25, MTyres; 2026-12-21, MDrive, MxDrive and MDPF added; 237-224 from 2026-12-12, SaveDiag): clear of upstream iDriveDeck (206-219, 240-252) and the Doom fork (220-223),
            # so neither set of apps ties with the other in the list (tests/test_upstream_ports.py)
RESERVED = set(range(206, 224))   # those two sets: the 17th app continues at 205
# Every XML that sets an installed app's weight: the plugin XMLs, the design layouts, MTools' package copy.
APPS = ["Airplay", "BM3", "MBoost", "MCodes", "MDPF", "MDrive", "MGFlasher", "MHDLive", "MHybrid", "MLaunch", "MService", "MShift", "MStrobe", "MTemps", "MTools", "MTyres", "MxDrive", "SaveDiag"]


def weights():
    out, w = {}, TOP
    for app in sorted(APPS, key=str.lower):
        while w in RESERVED:
            w -= 1
        out[app], w = w, w - 1
    return out


def files(app):
    out = [NATIVE / "plugin" / f"{app}.xml", NATIVE / "tools" / "layouts" / f"{app}.xml"]
    if app == "MTools":
        out.append(NATIVE / "mtools" / "package" / "MTools.xml")
    return [p for p in out if p.exists()]


# Apps never installed together with the one named share its weight (M Apps replaces MBoost and four others,
# 2026-12-07; "M Apps" sorts just above MBoost, so the list stays in order).
SHARED = {"MApps": "MBoost"}


def main(check):
    wrong = []
    table = weights()
    table.update({app: table[same] for app, same in SHARED.items()})
    for app, weight in table.items():
        for path in files(app):
            raw = path.read_bytes().decode("utf-8")
            new, n = re.subn(r'(<pluginApp\b[^>]*\bapplicationWeight=")\d+(")', rf"\g<1>{weight}\g<2>", raw, count=1)
            assert n == 1, path
            if new != raw:
                wrong.append(f"{path.relative_to(NATIVE)} -> {weight}")
                if not check:
                    path.write_bytes(new.encode("utf-8"))
    if check and wrong:
        print("not in alphabetical order:", *wrong, sep="\n  ")
        return 1
    print("changed:" if wrong else "already in order", *wrong, sep="\n  ")
    return 0


if __name__ == "__main__":
    sys.exit(main("--check" in sys.argv))
