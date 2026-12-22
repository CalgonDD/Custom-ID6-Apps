"""M Apps' one page and its OPTION menu (tools/make_mapps.py; single page 2026-12-08, owner: "it should all be one
app"; combined OPTION menu 2026-12-07: "pressing options always shows every option"):
  - ONE M Apps page (src/mapps_ids.h kMAppsState); the five apps' own main pages are gone, and no action, entry or
    page parent points at one of them any more;
  - its strip: five buttons whose actions are plain raActions (kMAppsStripPress0 + button: no page change, so iDrive
    has nothing to preview and no BACK history) with selectActions kMAppsStripSelect0 + button;
  - MLaunch's tiles and MStrobe's buttons on it, after the strip, start hidden and not selectable (MShift first);
  - its OPTION menu: every app's own entries in strip order, each text starting with its app's name and a unit
    entry saying which units (owner 2026-12-09); a settings entry is a
    combinedAction (its raAction in kMAppsSettingsAlias, then the hmiAction to that settings page); an act-at-once
    entry is a raAction in the alias table (the plugin switches to that app and runs the entry's own action);
  - no <events> (BACK is iDrive's own now).
Usage: python -E -s tests/test_mapps_options.py"""
import re
import unittest
from pathlib import Path
from xml.etree import ElementTree as ET

NATIVE = Path(__file__).resolve().parents[1]
APPS = ["MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"]
OFFSET = {"MShift": 6000, "MBoost": 0, "MTemps": 7000, "MLaunch": 8000, "MStrobe": 9000}


# M Apps' OPTION texts, in strip order (owner 2026-12-09: each says its app, and a unit entry its units).
MAPPS_TEXTS = [
    "MShift: Shift light setting", "MShift: Speed units (mph / km/h)",
    "MBoost: Settings and units (bar/psi, C/F, mph/km/h)",
    "MTemps: Temperature units (C / F)", "MTemps: Target temperatures", "MTemps: Third dial (gearbox / M differential)",
    "MLaunch: Units mph", "MLaunch: Units km/h",
    "MStrobe: Button 1, choose its pattern", "MStrobe: Button 2, choose its pattern",
    "MStrobe: Button 3, choose its pattern", "MStrobe: Button 4, choose its pattern",   # the owner's, 2026-12-12
    "MStrobe pattern: Wig-wag (high beams L/R)", "MStrobe pattern: Side chase (indicators L/R)",
    "MStrobe pattern: Police (L/R)", "MStrobe pattern: UK Covert", "MStrobe pattern: Rear wig-wag (brake lights L/R)",
    "MStrobe: High beam left/right test", "MStrobe: Rear lamp test (brake/indicator/reverse L/R)",
]


def own_entries():
    out = []
    for k, app in enumerate(APPS):
        pa = ET.parse(NATIVE / "plugin" / f"{app}.xml").getroot().find("pluginApp")
        acts = {a.get("id"): a for a in pa.find("actions")}
        main = next(s for s in pa.find("hmiStates") if s.get("id") == "100")
        for b in main.find("optionComponents"):
            a = acts[b.get("action")]
            page = a if a.tag != "combinedAction" else a.find("actions/hmiAction")   # MStrobe's "Button N"
            out.append((k, b.get("text"), int(b.get("action")) + OFFSET[app], a.tag,
                        int(page.get("target")) + OFFSET[app] if page.get("target") else None))
    return out


class OnePageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = ET.parse(NATIVE / "plugin" / "MApps.xml").getroot().find("pluginApp")
        cls.actions = {}
        for a in cls.root.find("actions"):
            for e in a.iter():
                if e.tag in ("raAction", "hmiAction", "combinedAction"):
                    cls.actions[e.get("id")] = e
        cls.states = {s.get("id"): s for s in cls.root.find("hmiStates")}
        header = (NATIVE / "src" / "mapps_ids.h").read_text()
        cls.page = re.search(r"kMAppsState = (\d+)u", header).group(1)
        rows = re.search(r"kMAppsOptionAlias\[\]\[3\] = \{(.*)\};", header).group(1)
        cls.alias = {int(a): (int(b), int(c)) for a, b, c in re.findall(r"\{(\d+), (\d+), (\d+)\}", rows)}
        rows = re.search(r"kMAppsPageAlias\[\]\[3\] = \{(.*)\};", header).group(1)
        cls.page_alias = {int(a): (int(b), int(c)) for a, b, c in re.findall(r"\{(\d+), (\d+), (\d+)\}", rows)}
        cls.settings = [int(x) for x in
                        re.search(r"kMAppsSettingsAlias\[\] = \{(.*)\};", header).group(1).split(", ")]
        cls.press0 = int(re.search(r"kMAppsStripPress0 = (\d+)u", header).group(1))
        cls.select0 = int(re.search(r"kMAppsStripSelect0 = (\d+)u", header).group(1))
        cls.entries = own_entries()

    def test_one_page_and_the_apps_own_pages_gone(self):
        self.assertIn(self.page, self.states)
        mains = {str(100 + OFFSET[a]) for a in APPS}
        self.assertFalse(mains & set(self.states))
        entry = self.actions[self.root.find("entryButton").get("action")]
        self.assertEqual((entry.tag, entry.get("target")), ("hmiAction", self.page))
        for a in self.actions.values():
            self.assertNotIn(a.get("target"), mains)
        for s in self.states.values():
            if s.get("parentId"):
                self.assertIn(s.get("parentId"), self.states, s.get("id"))
        self.assertIsNone(self.root.find("events"))

    def test_strip_buttons_never_change_the_page(self):
        comps = list(self.states[self.page].find("components"))
        self.assertEqual(comps[0].tag, "image")
        strip = comps[1:6]
        for k, b in enumerate(strip):
            a = self.actions[b.get("action")]
            self.assertEqual((a.tag, int(a.get("id"))), ("raAction", self.press0 + k))
            self.assertEqual(int(b.get("selectAction")), self.select0 + k)
        for b in comps[6:]:   # the apps' own buttons: hidden and not selectable until their app is shown
            props = {p.get("id"): p.get("value") for p in b.iter("property")}
            self.assertEqual((props.get("2"), props.get("3")), ("false", "false"), b.get("id"))
        self.assertEqual(len(comps[6:]), 4 + 6 + 17)   # MLaunch's four tiles, MStrobe's six + its patterns view

    def test_no_app_option_missing(self):
        """Every OPTION entry of the five apps, on any of their pages, is in M Apps' menu (owner 2026-12-09: "make
        sure all the options are in M Apps ... even new options we have added")."""
        theirs = []
        for app in APPS:
            pa = ET.parse(NATIVE / "plugin" / f"{app}.xml").getroot().find("pluginApp")
            for st in pa.find("hmiStates"):
                oc = st.find("optionComponents")
                theirs += [(app, int(b.get("action")) + OFFSET[app]) for b in (oc if oc is not None else [])]
        self.assertEqual(sorted(theirs), sorted((APPS[k], act) for k, text, act, tag, target in self.entries))
        texts = [b.get("text") for b in self.states[self.page].find("optionComponents")]
        for k, text, act, tag, target in self.entries:
            self.assertTrue(any(t.startswith(APPS[k]) for t in texts), text)

    def test_pattern_page_beside_the_strip(self):
        """MStrobe's pattern page is drawn full-screen by M Apps' own pack: its buttons at the pictures' places there."""
        pack = {c.get("id"): c for c in self.states[self.page].find("components")}
        comps = list(self.states["9101"].find("components"))
        self.assertEqual((comps[0].tag, len(comps)), ("image", 16))
        place = lambda b: [p.get("value") for p in b.iter("property") if p.get("id") in ("20", "21", "9", "10")]
        by_action = {c.get("action"): c for c in pack.values() if c.tag == "button"}
        for b in comps[1:]:
            self.assertEqual(place(b), place(by_action[b.get("action")]), b.get("id"))

    def test_every_option_in_strip_order(self):
        self.assertEqual(len(self.entries), 19)
        oc = list(self.states[self.page].find("optionComponents"))
        self.assertEqual([b.get("text") for b in oc], MAPPS_TEXTS)
        own = {"MShift": ["Shift light setting", "Speed units"], "MBoost": ["MBoost settings"],
               "MTemps": ["Temperature units", "Target temperatures", "Third dial: gearbox or M differential"], "MLaunch": ["Units: mph", "Units: km/h"]}
        for k, app in enumerate(APPS[:4]):
            self.assertEqual([e[1] for e in self.entries if e[0] == k], own[app])   # the apps' own menus unchanged
        ids = [b.get("id") for b in oc]
        self.assertEqual(len(ids), len(set(ids)))
        for b, (k, text, act, tag, target) in zip(oc, self.entries):
            a = self.actions[b.get("action")]
            self.assertNotEqual(target, int(self.page), text)   # a page of its own, or OPTION stays open (issue 58)
            if target:   # settings, MStrobe's pattern page: tell the plugin, then open that page
                self.assertEqual(a.tag, "combinedAction", text)
                inner = list(a.find("actions"))
                self.assertEqual([i.tag for i in inner], ["raAction", "hmiAction"])
                if tag == "combinedAction":   # the plugin switches to the app and tells it which button
                    n = int(re.search(r"Button (\d)", text).group(1))
                    self.assertEqual(self.page_alias[int(inner[0].get("id"))], (9090 + n - 1, k), text)
                else:
                    self.assertIn(int(inner[0].get("id")), self.settings, text)
                self.assertEqual(int(inner[1].get("target")), target, text)
                self.assertIn(str(target), self.states, text)
            else:                    # act at once: the alias the plugin answers
                self.assertEqual(a.tag, "raAction", text)
                self.assertEqual(self.alias[int(a.get("id"))], (act, k), text)


class ActionNumbersTest(unittest.TestCase):
    """GitHub #20 (Josh, 2026-12-13): MStrobe's actions 50, 51 and 60-63 were also model numbers, and on his car none
    of them ever reached the plugin ("Button N: choose pattern" did nothing). No action number may be a model's too."""

    def test_no_action_number_is_also_a_model_number(self):
        for name in ("MStrobe.xml", "MApps.xml"):
            text = (NATIVE / "plugin" / name).read_text(encoding="utf-8")
            actions = {int(i) for i in re.findall(r'<raAction id="(\d+)"', text)}
            models = {int(i) for i in re.findall(r'<\w*Model id="(\d+)"', text)}
            self.assertEqual(sorted(actions & models), [], name)


if __name__ == "__main__":
    unittest.main()
