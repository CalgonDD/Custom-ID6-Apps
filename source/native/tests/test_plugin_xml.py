"""Every installed iDrive page file (plugin/*.xml) is whole (2026-12-07):
- no two actions, models, states or components share an id (duplicate component ids reset the head
  unit), and no component has a page's number (2026-12-28, emulator: Tools' picture 300 beside its page 300: no tile
  opened its page and the knob was dead). MBoost's model 126 is both a Richtext and its plain picture since 2026-11-27, car-proven, so it is allowed;
- every reference resolves: a component's action / selectAction / model / textModel / imageModel, an hmiAction's
  target, a state's parentId, the entry's action and previewModel, a preview model's previewState (2026-12-07: a
  regenerated MTemps.xml kept its entry's previewModel 950 after the model itself was dropped);
- every picture an imageIdModel names is in the app's images zip, and the zip stays under 1,000,000 bytes
  (about 1 MiB or more is dropped).
Usage: python -B tests/test_plugin_xml.py"""
import unittest
import zipfile
from collections import Counter
from pathlib import Path
from xml.etree import ElementTree as ET

NATIVE = Path(__file__).resolve().parents[1]
ALLOWED_DUPLICATE_MODELS = {"MBoost": {"126"}, "MApps": {"126"}}   # M Apps keeps MBoost's ids
COMPONENT_TAGS = {"button", "label", "image", "radiobutton", "checkbox", "list", "toolbarButton", "gauge", "input",
                  "separator"}


def apps():
    return sorted(p.stem for p in (NATIVE / "plugin").glob("*.xml") if (NATIVE / "plugin" / f"{p.stem}.manifest").exists())


class PluginXmlTest(unittest.TestCase):
    def test_every_page_file(self):
        names = apps()
        self.assertIn("MTemps", names)
        for app in names:
            with self.subTest(app=app):
                self.check(app)

    def test_every_car_data_subscription_is_watched_by_the_freeze_rescue(self):
        # 2026-12-21: one that was not froze iDrive. mapps.cpp only passes on what its apps already sent through here.
        sources = [*(NATIVE / "src").glob("*.cpp"), NATIVE / "mtools" / "src" / "mtools_plugin.cpp"]
        self.assertGreater(len(sources), 12)
        for source in sources:
            if source.name != "mapps.cpp":
                self.assertNotIn("cdsAddPropertyChangedEventHandler", source.read_text(encoding="utf-8"), source.name)

    def check(self, app):
        pa = ET.parse(NATIVE / "plugin" / f"{app}.xml").getroot().find("pluginApp")
        actions = Counter(e.get("id") for a in pa.find("actions") for e in a.iter() if e.get("id"))
        models = Counter(m.get("id") for m in pa.find("models"))
        states = Counter(s.get("id") for s in pa.find("hmiStates"))
        comps = Counter(c.get("id") for s in pa.find("hmiStates") for c in s.iter()
                        if c.tag not in ("hmiState", "property", "properties", "components", "optionComponents")
                        and c.get("id"))
        for kind, ids, allowed in (("action", actions, set()), ("model", models, ALLOWED_DUPLICATE_MODELS.get(app, set())),
                                   ("state", states, set()), ("component", comps, set())):
            dup = sorted(k for k, n in ids.items() if n > 1 and k not in allowed)
            self.assertEqual(dup, [], f"{app}: duplicate {kind} ids")
        self.assertEqual(sorted(states.keys() & comps.keys()), [], f"{app}: a component has a page's id")
        bad = []
        for s in pa.find("hmiStates"):
            if s.get("parentId") and s.get("parentId") not in states:
                bad.append(("parentId", s.get("parentId")))
            for c in s.iter():
                for a in ("action", "selectAction"):
                    if c.get(a) and c.get(a) not in actions:
                        bad.append((a, c.get(a)))
                for a in ("model", "textModel", "imageModel"):
                    if c.get(a) and c.get(a) not in models:
                        bad.append((a, c.get(a)))
        for a in pa.find("actions"):
            for e in a.iter():
                if e.get("target") and e.get("target") not in states:
                    bad.append(("target", e.get("target")))
        entry = pa.find("entryButton")
        if entry.get("action") not in actions:
            bad.append(("entry action", entry.get("action")))
        if entry.get("previewModel") and entry.get("previewModel") not in models:
            bad.append(("entry previewModel", entry.get("previewModel")))
        for m in pa.find("models"):
            if m.get("previewState") and m.get("previewState") not in states:
                bad.append(("previewState", m.get("previewState")))
        self.assertEqual(bad, [], f"{app}: references to nothing")
        zpath = NATIVE / "plugin" / f"{app}_ALL_Images.zip"
        names = set(zipfile.ZipFile(zpath).namelist())
        missing = sorted({m.get("imageId") for m in pa.find("models") if m.tag == "imageIdModel"} -
                         {n[:-4] for n in names})
        self.assertEqual(missing, [], f"{app}: pictures not in {zpath.name}")
        self.assertLess(zpath.stat().st_size, 1000000, f"{app}: {zpath.name} too big")


if __name__ == "__main__":
    unittest.main()
