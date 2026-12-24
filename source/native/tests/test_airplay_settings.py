"""The Airplay app's Settings page (2026-12-22, owner approved): OPTION > Settings on the main page opens state 101
with the delay and receiver-name labels and four buttons. The page file, the tool that writes it and the plugin's
handlers must agree, or a button does nothing on the car.
Usage: python -B tests/test_airplay_settings.py"""
import re
import sys
import unittest
from pathlib import Path
from xml.etree import ElementTree as ET

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / "tools"))

BUTTONS = [("80", "Picture earlier (+20 ms)"), ("81", "Picture later (-20 ms)"), ("82", "Change receiver name"),
           ("83", "Reset to defaults")]


class AirplaySettingsPage(unittest.TestCase):
    def check(self, root):
        app = root.find("pluginApp")
        actions = {a.get("id"): a for a in app.find("actions")}
        models = {m.get("id"): m for m in app.find("models")}
        states = {s.get("id"): s for s in app.find("hmiStates")}
        option = states["100"].find("optionComponents").findall("button")
        self.assertEqual([(b.get("text"), actions[b.get("action")].tag, actions[b.get("action")].get("target"))
                          for b in option], [("Settings", "hmiAction", "101")])
        page = states["101"]
        self.assertEqual((page.get("parentId"), page.get("text")), ("100", "Settings"))
        parts = list(page.find("components"))
        self.assertEqual([p.tag for p in parts], ["label", "button", "button", "label", "button", "button"])
        self.assertEqual([p.get("model") for p in parts if p.tag == "label"], ["53", "54"])   # delay, receiver name
        for label in ("53", "54"):
            self.assertEqual((models[label].tag, models[label].get("modelType")), ("raDataModel", "Richtext"))
        self.assertEqual([(p.get("action"), p.get("text")) for p in parts if p.tag == "button"], BUTTONS)
        for action, _ in BUTTONS:
            self.assertEqual(actions[action].tag, "raAction")
        # the main page itself is unchanged: one picture, never written
        self.assertEqual([c.tag for c in states["100"].find("components")], ["image"])

    def test_page_file(self):
        self.check(ET.parse(NATIVE / "plugin" / "Airplay.xml").getroot())

    def test_the_tool_writes_the_same_page(self):
        import make_airplay_app
        self.check(ET.fromstring(make_airplay_app.XML.split("?>", 1)[1]))

    def test_the_plugin_handles_every_button_and_the_page(self):
        source = (NATIVE / "src" / "airplay_app.cpp").read_text(encoding="utf-8")
        for action, _ in BUTTONS:
            self.assertRegex(source, rf"addHandler\({action}u,action\)")
        for event in ("11", "1"):
            self.assertRegex(source, rf"addHandler\(101u,{event}u,action\)")
        self.assertEqual(re.findall(r"kDelayLabel = (\d+)u, kNameLabel = (\d+)u", source), [("53", "54")])


if __name__ == "__main__":
    unittest.main()
