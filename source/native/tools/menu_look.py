"""The extra looks (owner 2026-12-21: "Do the menu apps") for the menu apps: MCodes, MTools, MService, MHybrid, MStrobe
and SaveDiag. Each app's own page maker runs again with the look's colours, letters and button style; the models and
picture numbers stay (checked against src/dash_models_<App>.h), so the plugins and iDrive pages are shared. The main
pages of MTools, MHybrid and SaveDiag have a layout of their own in every look: export them first, as for the gauge apps
(tools/design/serve.py <design source> build/redesign, then export.html?app=<App>&look=<Look>).

  python tools/menu_look.py <Look> <App>   one look of one app (run from native/), into plugin/looks/<App>/
      <Look>/<App>_screen.pak         the screen
      <Look>-noM/<App>_patch.pak      without the M: only the title, the name alone; the installer puts it in the screen
                                      (and the main page of a design that draws M colours on it: export it with &nom=1 too)
  python tools/menu_look.py <Look> cars    MStrobe's other cars: looks/mstrobe-cars/<car>/<Look>_patch.pak, only the
                                           car and lamp pictures
  python tools/menu_look.py <Look> stills  for every app's <Look> (run last): <Look>[-noM]/<App>_stills.zip, what
                                           iDrive's own pages show while the screen comes up (tools/page_stills.py)
source/look_pictures.go puts the patches and stills in while installing. None of these files are kept in git.
The colours and shapes are the approved drawings' (Previews/Looks_for_everyone_2026-12-21/source/looks.js, looks2.js).
Letters: Google Fonts (open licence), the ones tools/design uses; fetched once into build/fonts, only drawn here."""
import inspect
import io
import json
import re
import struct
import sys
import urllib.request
import zipfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fs_header  # noqa: E402
import fs_pack  # noqa: E402
import fs_tiles  # noqa: E402
import make_dash_pack  # noqa: E402
import make_design_pack  # noqa: E402
import pack_index  # noqa: E402

NATIVE = Path(__file__).resolve().parents[1]
W, H, SS = 1280, 480, 3
NAMES = {"MCodes": "Codes", "MTools": "Tools", "MService": "Service", "MHybrid": "Hybrid", "MStrobe": "Strobe",
         "SaveDiag": "Save Diagnostics", "MDrive": "Drive", "MxDrive": "xDrive", "MDPF": "DPF", "MTyres": "Tyres"}
MAKERS = {"MCodes": "make_mcodes_fullscreen", "MTools": "make_mtools_fullscreen", "MService": "make_mservice",
          "MHybrid": "make_mhybrid", "MStrobe": "make_mstrobe_fullscreen", "SaveDiag": "make_savediag",
          "MDrive": "make_mdrive", "MxDrive": "make_mxdrive", "MDPF": "make_mdpf", "MTyres": "make_mtyres"}
BEHIND, BEHIND_IMAGE = 7000, 56880   # what stays behind every page: a model no plugin sends, and its picture

# fonts: (family, weight) for normal and bold letters, and k: how big they are next to Arial.
# btn / on / card: shape ("round", "cut", "slant"), corner (most, share of the height), fill (one or two colours), line
# (colour, width); btn and on also the title and second line. foot: a darker strip along the bottom (colour, height).
CHROME = ((0, "F4F6F8"), (.2, "9097A0"), (.5, "2A2E34"), (.8, "A6ACB3"), (1, "ECEFF2"))   # an edge in several colours, top to bottom
LOOKS = {
    "Classic": dict(
        fonts=(("Sofia Sans Semi Condensed", 500), ("Sofia Sans Semi Condensed", 600)), k=1.12,
        c=dict(bg="080809", line="26262A", line2="38383D", off="232327", text="F6F3EE", label="B9B4AC", dim="A09B93",
               green="4FC36A", amber="FF8A1E", cyan="FF8A1E", ring="FFB56B", art="B9B4AC"),
        btn=("round", (10, 1), ("2C2C30", "18181B"), ("3E3E44", 1), "E2DED7", "A09B93"),
        on=("round", (10, 1), ("FF9B3B", "E56E05"), ("FFC58A", 1), "120900", "2B1500"),
        card=("round", (10, 1), ("1D1D20", "101012"), ("333338", 1))),
    "Track": dict(
        fonts=(("Saira Condensed", 500), ("Saira Condensed", 700)), k=1.14,
        c=dict(bg="000000", line="2B2D30", line2="3A3D42", off="1E2023", text="FFFFFF", label="C2C6CC", dim="A4A9B1",
               green="19D25B", amber="FFE000", cyan="FFE000", ring="FFFFFF", art="C2C6CC"),
        btn=("round", (0, 1), ("26282C",), None, "FFFFFF", "C2C6CC"), foot=("4A4E55", 4),
        on=("round", (0, 1), ("FFE000",), None, "000000", "1A1700"),
        card=("round", (0, 1), ("17181A",), None)),
    "Easy_Read": dict(
        fonts=(("Atkinson Hyperlegible Next", 500), ("Atkinson Hyperlegible Next", 600)), k=.98,
        c=dict(bg="000000", line="2A313B", line2="3A4350", off="2A313B", text="FFFFFF", label="D5DBE3", dim="B4BDC9",
               green="4ADE80", amber="FFC247", cyan="66BFFF", ring="FFFFFF", art="D5DBE3"),
        btn=("round", (16, 1 / 3), ("2C3440",), None, "FFFFFF", "D5DBE3"),
        on=("round", (16, 1 / 3), ("66BFFF",), None, "00131F", "00263D"),
        card=("round", (18, 1 / 3), ("1A1F26",), None)),
    "Retro": dict(
        fonts=(("Share Tech Mono", 400), ("Share Tech Mono", 400)), k=.93,
        c=dict(bg="080401", line="3A2008", line2="5A330D", off="271606", text="FFB04A", label="D98A2B", dim="C47D28",
               green="FFB04A", amber="FFC97A", cyan="FFB04A", ring="FFE0B0", art="D98A2B"),
        btn=("round", (3, 1), ("1D1006",), ("5A330D", 2), "FFB04A", "C47D28"),
        on=("round", (3, 1), ("FFB04A",), ("FFD79E", 2), "1A0D00", "3A1E00"),
        card=("round", (4, 1), ("140B04",), ("5A330D", 2))),
    "Neon": dict(
        fonts=(("Oxanium", 500), ("Oxanium", 600)), k=1.0,
        c=dict(bg="080414", line="2B1B52", line2="4A2E8C", off="1C1238", text="FFFFFF", label="BDB2E6", dim="A398CE",
               green="2BF5B5", amber="FFB13D", cyan="22E1FF", ring="FF8AE2", art="22E1FF"),
        btn=("round", (12, 1 / 3), ("160D31",), ("5A3BA6", 2), "E6DFFF", "A398CE"),
        on=("round", (12, 1 / 3), ("45103F",), ("FF2DAA", 2), "FFFFFF", "FFC2EC"),
        card=("round", (12, 1 / 3), ("100A24D9",), ("4A2E8C", 1.5))),
    "Elegant": dict(
        fonts=(("Jost", 400), ("Jost", 500)), k=1.02,
        c=dict(bg="0B0908", line="2A241D", line2="4B4032", off="2A241D", text="F5EFE4", label="C8BCA8", dim="B0A48F",
               green="A9C39A", amber="E5BE7C", cyan="E0C08A", ring="F0D6A4", art="C8BCA8"),
        btn=("round", (2, 1), ("0E0C0A",), ("4B4032", 1), "E6DCCB", "B0A48F"),
        on=("round", (2, 1), ("2B2317",), ("E0C08A", 2), "F6DDAE", "B0A48F"),
        card=None),
    "Dusk": dict(
        fonts=(("Nunito", 600), ("Nunito", 800)), k=1.02,
        c=dict(bg="141C25", line="43525F", line2="435466", off="43525F", text="F1F5F9", label="C6D1DC", dim="ABB8C6",
               green="5EDB98", amber="FFB763", cyan="82BEFA", ring="9CCBFB", art="C6D1DC"),
        btn=("round", (16, 1 / 3), ("2B3947",), ("435466", 1), "E3EAF1", "ABB8C6"), foot=("0C1218", 2), on_foot="084E9E",
        on=("round", (16, 1 / 3), ("1667C2",), None, "FFFFFF", "DCEBFF"),
        card=("round", (16, 1 / 3), ("2B3947",), ("43525F", 1))),
    "Light_Grid": dict(
        fonts=(("Chakra Petch", 500), ("Chakra Petch", 600)), k=1.0,
        c=dict(bg="010507", line="0B3540", line2="0F5566", off="07242C", text="EAFDFF", label="93D3DE", dim="7DB6C2",
               green="54F0C0", amber="FF8A2B", cyan="3DEBFF", ring="FFFFFF", art="3DEBFF"),
        btn=("cut", (14, 1 / 4), ("03161C",), ("12687C", 1.5), "BFF3FA", "7DB6C2"),
        on=("cut", (14, 1 / 4), ("06414E",), ("3DEBFF", 2.5), "FFFFFF", "BFF3FA"),
        card=("cut", (16, 1 / 4), ("020C10",), ("0F5566", 1.5))),
    "Grid_Runner": dict(
        fonts=(("Chakra Petch", 500), ("Orbitron", 700)), k=1.0, bold_k=.82,
        c=dict(bg="000203", line="0C2E38", line2="1A5866", off="0A2129", text="F1FDFF", label="A9DDE6", dim="8ABAC4",
               green="6FF3FF", amber="FF9A2E", cyan="6FF3FF", ring="FFFFFF", art="6FF3FF"),
        btn=("cut", (16, 1 / 3), ("020C10",), ("2B8595", 1.5), "D5F8FD", "8ABAC4"),
        on=("cut", (16, 1 / 3), ("8DF4FF",), ("FFFFFF", 2), "01161B", "0A3A44"),
        card=("cut", (18, 1 / 3), ("01070AE6",), ("1A5866", 1.5))),
    "Future": dict(
        fonts=(("Exo 2", 400), ("Exo 2", 600)), k=1.0,
        c=dict(bg="04070A", line="22303A", line2="4B6270", off="17222A", text="F7FBFF", label="C2D2DC", dim="9FB3BF",
               green="C6FF3D", amber="FFB23E", cyan="C6FF3D", ring="FFFFFF", art="C2D2DC"),
        btn=("slant", (14, 1 / 4), ("131E26",), ("4B6270", 1.5), "EAF2F7", "9FB3BF"),
        on=("slant", (14, 1 / 4), ("C6FF3D",), ("EFFFC4", 1.5), "0F1A00", "2C4200"),
        card=("round", (0, 1), ("101A21D1",), None)),
    # Studio and Chrome (owner 2026-12-22, Previews/Looks_Studio_Chrome_2026-12-22/source/looks3.js)
    "Studio": dict(
        fonts=(("Jost", 400), ("Jost", 500)), k=1.02,
        c=dict(bg="101317", line="1F2328", line2="2C3138", off="22262C", text="F2F4F6", label="A3AAB3", dim="80878F",
               green="7FD6A0", amber="F0B35A", cyan="DDE2E7", ring="FFFFFF", art="C9CED4"),
        btn=("round", (22, 1 / 2), ("15181C",), ("343A42", 1.5), "DDE2E7", "80878F"),
        on=("round", (22, 1 / 2), ("E9ECEF",), None, "0B0D10", "3A4048"),
        card=("round", (14, 1 / 3), ("14171B",), ("2C3138", 1))),
    "Chrome": dict(   # the edge is polished metal: light, dark in the middle, light again
        fonts=(("Exo 2", 400), ("Exo 2", 600)), k=1.0,
        c=dict(bg="0A0D11", line="1C2026", line2="2E343C", off="22272E", text="FFFFFF", label="B7BEC7", dim="8C949E",
               green="6EE39A", amber="FFB54A", cyan="A9D0FF", ring="A9D0FF", art="C9CED4"),
        btn=("round", (20, 1 / 2), ("14171C",), (CHROME, 2), "E4E8EC", "8C949E"),
        on=("round", (20, 1 / 2), ("F2F4F6", "B4BAC1"), (CHROME, 2), "0A0C0F", "2E343C"),
        card=("round", (14, 1 / 3), ("12151A",), (CHROME, 2))),
    # The looks of 2026-12-22 (design kit looks5.js, looks7.js: owner "Approve all ten")
    "Carbon": dict(
        fonts=(("Titillium Web", 600), ("Titillium Web", 700)), k=1.0,
        c=dict(bg="0E0F11", line="26282D", line2="3A3D44", off="24262B", text="FFFFFF", label="B8BCC4", dim="8C919B",
               green="36E07A", amber="FFB020", cyan="FF6A00", ring="FF6A00", art="B8BCC4"),
        btn=("round", (8, 1), ("1D1F23",), ("3A3D44", 1), "FFFFFF", "8C919B"),
        on=("round", (8, 1), ("FF6A00",), None, "0E0F11", "4A2000"),
        card=("round", (8, 1), ("16171A",), ("3A3D44", 1))),
    "Comic": dict(
        fonts=(("Bangers", 400), ("Bangers", 400)), k=1.05,
        c=dict(bg="E9E1CF", line="111111", line2="111111", off="D9D0BC", text="111111", label="262626", dim="4A4A4A",
               green="1B7F35", amber="B65400", cyan="1C57B5", ring="111111", art="111111"),
        btn=("round", (0, 1), ("FBF6EA",), ("111111", 3), "111111", "4A4A4A"),
        on=("round", (0, 1), ("111111",), ("111111", 3), "FFFFFF", "DDDDDD"),
        card=("round", (0, 1), ("FBF6EA",), ("111111", 4))),
    "Arcade": dict(
        fonts=(("VT323", 400), ("VT323", 400)), k=1.2,
        c=dict(bg="14103A", line="2E2870", line2="4A42A8", off="241E5C", text="FFFFFF", label="C4BEFF", dim="9C96E6",
               green="3CF06E", amber="FFD23C", cyan="3CD8FF", ring="FFE14A", art="3CD8FF"),
        btn=("round", (0, 1), ("1C1750",), ("4A42A8", 3), "FFFFFF", "9C96E6"),
        on=("round", (0, 1), ("FFD23C",), ("FFF3B0", 3), "14103A", "3A2F00"),
        card=("round", (0, 1), ("1C1750",), ("4A42A8", 3))),
    "Avionics": dict(
        fonts=(("B612 Mono", 400), ("B612 Mono", 700)), k=.8,
        c=dict(bg="050806", line="123A22", line2="1F5C38", off="0E2A1A", text="D8FFE4", label="7CE6A4", dim="5CB884",
               green="3CFF8F", amber="FFC23C", cyan="3CFF8F", ring="3CFF8F", art="7CE6A4"),
        btn=("round", (0, 1), ("08110B",), ("1F5C38", 1.5), "C8F8D6", "5CB884"),
        on=("round", (0, 1), ("3CFF8F",), None, "050806", "0E3A20"),
        card=("round", (0, 1), ("08110B",), ("2E8A55", 1.5))),
    "Broadcast": dict(
        fonts=(("Barlow Condensed", 500), ("Barlow Condensed", 700)), k=1.14,
        c=dict(bg="0B0D12", line="1E2330", line2="2E3546", off="1E2330", text="FFFFFF", label="C9CED8", dim="9AA1AE",
               green="2BD46A", amber="FFC21A", cyan="FFFFFF", ring="FFFFFF", art="C9CED8"),
        btn=("round", (0, 1), ("151922",), ("2E3546", 1), "FFFFFF", "9AA1AE"),
        on=("round", (0, 1), ("FFFFFF",), ("E10600", 2), "0B0D12", "333A48"),
        card=("round", (0, 1), ("151922",), None)),
    "Chronograph": dict(
        fonts=(("Josefin Sans", 400), ("Josefin Sans", 600)), k=1.02,
        c=dict(bg="0D1A2C", line="22344F", line2="3A4E6C", off="22344F", text="F6EEDC", label="D8C9A2", dim="A99C7C",
               green="9FD0A0", amber="E8C77E", cyan="E8D29C", ring="E8D29C", art="D8C9A2"),
        btn=("round", (10, 1 / 3), ("12223A",), ("8C7C58", 1), "F0E6CC", "A99C7C"),
        on=("round", (10, 1 / 3), ("E8D29C",), ("F6EEDC", 1), "0D1A2C", "3A2F14"),
        card=("round", (10, 1 / 3), ("12223A",), ("8C7C58", 1))),
    "Blueprint": dict(
        fonts=(("IBM Plex Mono", 400), ("IBM Plex Mono", 600)), k=.9,
        c=dict(bg="0A2444", line="1B3E6A", line2="3E6FA6", off="163A63", text="EEF6FF", label="B4D0F0", dim="8CAFD6",
               green="7CF0B0", amber="FFD27A", cyan="EEF6FF", ring="EEF6FF", art="B4D0F0"),
        btn=("round", (0, 1), ("0C2A4E",), ("6E9ACB", 1.5), "EEF6FF", "8CAFD6"),
        on=("round", (0, 1), ("EEF6FF",), None, "0A2444", "244A78"),
        card=("round", (0, 1), ("0C2A4E",), ("9CC0E8", 1.5))),
    "Industrial": dict(
        fonts=(("Oswald", 500), ("Oswald", 700)), k=1.0,
        c=dict(bg="1B1C1E", line="34373B", line2="4A4E54", off="34373B", text="FFFFFF", label="D0D3D8", dim="A2A7AE",
               green="3DDC84", amber="FFC400", cyan="FFC400", ring="FFC400", art="FFC400"),
        btn=("round", (0, 1), ("2A2C2F",), ("55595F", 2), "FFFFFF", "A2A7AE"),
        on=("round", (0, 1), ("FFC400",), None, "141414", "3A2E00"),
        card=("round", (0, 1), ("2A2C2F",), None)),
    "Synthwave": dict(
        fonts=(("Audiowide", 400), ("Audiowide", 400)), k=.84,
        c=dict(bg="1A0B2E", line="3A1C5E", line2="5A2E86", off="3A1C5E", text="FFF4F8", label="F7C2DB", dim="C99AC0",
               green="3DE8D8", amber="FFA06A", cyan="3DE8D8", ring="3DE8D8", art="F7C2DB"),
        btn=("cut", (10, 1 / 4), ("24103F",), ("5A2E86", 2), "FFF4F8", "C99AC0"),
        on=("cut", (10, 1 / 4), ("3DE8D8",), ("B8FFF8", 2), "1A0B2E", "0B4440"),
        card=("round", (6, 1), ("24103F",), None)),
    "Thermal": dict(
        fonts=(("Rajdhani", 500), ("Rajdhani", 700)), k=1.08,
        c=dict(bg="000000", line="1E1E1E", line2="2E2E2E", off="1A1A1A", text="FFFFFF", label="C4C4C4", dim="929292",
               green="E8E8E8", amber="FFB000", cyan="FFFFFF", ring="FFFFFF", art="C4C4C4"),
        btn=("round", (0, 1), ("0B0B0B",), ("3A3A3A", 1.5), "FFFFFF", "929292"),
        on=("round", (0, 1), ("FFFFFF",), None, "000000", "333333"),
        card=("round", (0, 1), ("0B0B0B",), ("262626", 1))),
    # The owner's five reference looks and Telemetry (design kit looks10.js, looks4.js)
    "Pop": dict(
        fonts=(("Bangers", 400), ("Bangers", 400)), k=1.05,
        c=dict(bg="161A20", line="000000", line2="3A4048", off="2A2F37", text="FFFFFF", label="FFFFFF", dim="B4BAC4",
               green="3DCB6A", amber="F0B43A", cyan="2ED0F5", ring="2ED0F5", art="FFFFFF"),
        btn=("round", (0, 1), ("2A2F37",), ("000000", 3), "FFFFFF", "B4BAC4"),
        on=("round", (0, 1), ("2ED0F5",), ("000000", 3), "000000", "103040"),
        card=("round", (0, 1), ("262B33",), ("000000", 4))),
    "Tactical": dict(
        fonts=(("IBM Plex Mono", 400), ("IBM Plex Mono", 600)), k=.88,
        c=dict(bg="080C0A", line="1C3A2A", line2="2A5A40", off="13201A", text="F2FFF6", label="CFE8D8", dim="7FA090",
               green="3CE07A", amber="F0B43A", cyan="3CE07A", ring="3CE07A", art="CFE8D8"),
        btn=("round", (0, 1), ("0B120E",), ("2A4A3A", 1.5), "E8FFF0", "7FA090"),
        on=("round", (0, 1), ("123A22",), ("3CE07A", 1.5), "3CE07A", "7FA090"),
        card=("round", (0, 1), ("0B120E",), ("2A5A40", 1.5))),
    "Brass": dict(
        fonts=(("Manrope", 500), ("Manrope", 700)), k=.94,
        c=dict(bg="0B1512", line="22382F", line2="3A4A40", off="1A2C26", text="F3EAD2", label="E6DCC0", dim="A99E82",
               green="6FCF8A", amber="E8B65A", cyan="D8B46A", ring="D8C08A", art="E6DCC0"),
        btn=("round", (8, 1), ("1A2E28", "101C18"), ("5A6A5C", 1.5), "F3EAD2", "A99E82"),
        on=("round", (8, 1), ("F1DCA0", "B8924A"), ("F1DCA0", 1.5), "1A1208", "3A2A10"),
        card=("round", (10, 1), ("13241F",), ("5A6A5C", 1))),
    "Stripe": dict(
        fonts=(("Titillium Web", 600), ("Titillium Web", 700)), k=.98,
        c=dict(bg="121519", line="262B33", line2="343A44", off="262B33", text="FFFFFF", label="C8CDD6", dim="8E959F",
               green="3FD07A", amber="F0B43A", cyan="2D8CF0", ring="2D8CF0", art="C8CDD6"),
        btn=("round", (5, 1), ("20252C",), None, "FFFFFF", "8E959F"),
        on=("round", (5, 1), ("2D8CF0",), None, "FFFFFF", "D8EAFF"),
        card=("round", (6, 1), ("1A1E24",), None)),
    "Cyber": dict(
        fonts=(("Rajdhani", 500), ("Rajdhani", 700)), k=1.08,
        c=dict(bg="0C0A18", line="2A1F4A", line2="3A2E66", off="1E1838", text="FFFFFF", label="E4DEFF", dim="9C94C8",
               green="3CF0A0", amber="FFC23C", cyan="3CE0FF", ring="FF5FD2", art="E4DEFF"),
        btn=("cut", (10, 1 / 4), ("14102A",), ("3A2E66", 1.5), "FFFFFF", "9C94C8"),
        on=("cut", (10, 1 / 4), ("FF5FD2",), ("FFB0EC", 1.5), "0C0A18", "4A1040"),
        card=("cut", (12, 1 / 4), ("14102A",), ("3A2E66", 1.5))),
    "Telemetry": dict(
        fonts=(("Saira Condensed", 500), ("Saira Condensed", 700)), k=1.1,
        c=dict(bg="050A12", line="13233A", line2="1F3A5E", off="14243A", text="F2F7FF", label="B4C6DE", dim="8197B3",
               green="4FD36B", amber="FFB23E", cyan="3FA9FF", ring="FFFFFF", art="7FB4F0"),
        btn=("round", (6, 1), ("0A1322",), ("2E5C92", 1.5), "DCE8F7", "8197B3"),
        on=("round", (6, 1), ("123A6B",), ("7FC8FF", 2), "FFFFFF", "B4D8FF"),
        card=("round", (8, 1), ("0A1322",), ("1F3A5E", 1))),
    # Amber and Segment in five colours (design kit looks11.js, looks12.js; 2026-12-22)
    "Amber": dict(
        fonts=(("Barlow Condensed", 500), ("Barlow Condensed", 700)), k=.95,
        c=dict(bg="030201", line="3A1A08", line2="5C2A0A", off="1E0C03", text="FFB05A", label="FF7A1A", dim="B0602A",
               green="FFB05A", amber="FF7A1A", cyan="FFC880", ring="FF7A1A", art="FF7A1A"),
        btn=("round", (6, 1), ("140803",), ("5C2A0A", 1), "FFB05A", "B0602A"),
        on=("round", (6, 1), ("FF7A1A",), ("FFB05A", 1), "120804", "4A1E04"),
        card=("round", (8, 1), ("0C0603",), ("5C2A0A", 1))),
    "Segment_Amber": dict(
        fonts=(("Barlow", 500), ("Barlow", 600)), k=.95,
        c=dict(bg="020203", line="1A1C1F", line2="3A3D42", off="1A1C1F", text="FF7A1A", label="FFA96A", dim="8A8F96",
               green="FF7A1A", amber="FF7A1A", cyan="FFA96A", ring="FF7A1A", art="FFA96A"),
        btn=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1), "E6ECF2", "8A8F96"),
        on=("round", (4, 1), ("FF7A1A",), ("FFA96A", 1), "020203", "020203"),
        card=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1))),
    "Segment_Blue": dict(
        fonts=(("Barlow", 500), ("Barlow", 600)), k=.95,
        c=dict(bg="020203", line="1A1C1F", line2="3A3D42", off="1A1C1F", text="2F9BFF", label="78BEFF", dim="8A8F96",
               green="2F9BFF", amber="2F9BFF", cyan="78BEFF", ring="2F9BFF", art="78BEFF"),
        btn=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1), "E6ECF2", "8A8F96"),
        on=("round", (4, 1), ("2F9BFF",), ("78BEFF", 1), "020203", "020203"),
        card=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1))),
    "Segment_Red": dict(
        fonts=(("Barlow", 500), ("Barlow", 600)), k=.95,
        c=dict(bg="020203", line="1A1C1F", line2="3A3D42", off="1A1C1F", text="FF3B30", label="FF8078", dim="8A8F96",
               green="FF3B30", amber="FF3B30", cyan="FF8078", ring="FF3B30", art="FF8078"),
        btn=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1), "E6ECF2", "8A8F96"),
        on=("round", (4, 1), ("FF3B30",), ("FF8078", 1), "020203", "020203"),
        card=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1))),
    "Segment_Green": dict(
        fonts=(("Barlow", 500), ("Barlow", 600)), k=.95,
        c=dict(bg="020203", line="1A1C1F", line2="3A3D42", off="1A1C1F", text="2FE08A", label="78EBB3", dim="8A8F96",
               green="2FE08A", amber="2FE08A", cyan="78EBB3", ring="2FE08A", art="78EBB3"),
        btn=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1), "E6ECF2", "8A8F96"),
        on=("round", (4, 1), ("2FE08A",), ("78EBB3", 1), "020203", "020203"),
        card=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1))),
    "Segment_White": dict(
        fonts=(("Barlow", 500), ("Barlow", 600)), k=.95,
        c=dict(bg="020203", line="1A1C1F", line2="3A3D42", off="1A1C1F", text="E6ECF2", label="EFF3F7", dim="8A8F96",
               green="E6ECF2", amber="E6ECF2", cyan="EFF3F7", ring="E6ECF2", art="EFF3F7"),
        btn=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1), "E6ECF2", "8A8F96"),
        on=("round", (4, 1), ("E6ECF2",), ("EFF3F7", 1), "020203", "020203"),
        card=("round", (4, 1), ("0A0B0C",), ("3A3D42", 1))),
}
LOOK = LOOK_NAME = None


def rgb(name):
    """A colour of the look by name, or a hex colour, as (r, g, b) or (r, g, b, a)."""
    h = LOOK["c"].get(name, name)
    return tuple(int(h[i:i + 2], 16) for i in range(0, len(h), 2))


def rgba(name):
    return (rgb(name) + (255,))[:4]


# ---- letters ----
def font_file(family, weight):
    path = NATIVE / "build" / "fonts" / f"{family.replace(' ', '')}-{weight}.ttf"
    if not path.is_file():
        path.parent.mkdir(parents=True, exist_ok=True)
        get = lambda url: urllib.request.urlopen(url, timeout=30).read()  # noqa: E731
        css = get(f"https://fonts.googleapis.com/css2?family={family.replace(' ', '+')}:wght@{weight}").decode()
        path.write_bytes(get(re.search(r"url\((https://fonts\.gstatic\.com/[^)]+\.ttf)\)", css).group(1)))
    return str(path)


arial = fs_tiles.font
GETMASK2 = inspect.signature(ImageFont.FreeTypeFont.getmask2)


class LookFont(ImageFont.FreeTypeFont):
    """A look's letters, moved so they stand where Arial's would: the page makers' positions are Arial's."""
    def getmask2(self, text, *args, **kw):
        mask, (x, y) = super().getmask2(text, *args, **kw)
        anchor = GETMASK2.bind(self, text, *args, **kw).arguments.get("anchor") or "la"   # Pillow passes it by place or name
        return mask, (x, y + self.shift.get(anchor[1], 0))


def font(size, bold=False):
    k = LOOK.get("bold_k", LOOK["k"]) if bold else LOOK["k"]
    f = LookFont(font_file(*LOOK["fonts"][bold]), max(12, round(size * k)))
    a = arial(size, bold)
    cap = lambda f: -f.getbbox("H", anchor="ls")[1]  # noqa: E731
    middle = lambda f: (f.getmetrics()[0] - f.getmetrics()[1]) / 2 - cap(f) / 2  # noqa: E731  capitals below the "m" line
    f.shift = {"m": round(middle(a) - middle(f)), "a": a.getmetrics()[0] - f.getmetrics()[0]}
    return f


def fitted(text, size, bold, room):
    while size > 11 and font(size, bold).getlength(text) > room:
        size -= 1
    return font(size, bold)


def advances(f):
    """How far each letter moves on: digits all the same (values must not wobble), Retro's wide letters closer together."""
    out = {ch: round(f.getlength(ch)) - (LOOK_NAME == "Retro" and f.size > 16) for ch in map(chr, make_dash_pack.CODES)}
    return {**out, **dict.fromkeys("0123456789", max(out[c] for c in "0123456789"))}


def messages(app):
    """The texts the app's plugin can show, with example values."""
    src = NATIVE / ("mtools/src/mtools_plugin.cpp" if app == "MTools" else f"src/{app.lower()}.cpp")
    out = {"Engine oil, Microfilter, Spark plugs"} if app == "MService" else set()   # put together by the plugin
    for text in re.findall(r'"((?:[^"\\\n]|\\.)*)"', src.read_text(encoding="utf-8")):
        if len(text) > 2 and re.match(r"[A-Z0-9%'(]", text) and not re.search(r"[=_\\]|%0?\d*l|[A-Z]{4}$", text):
            text = re.sub(r"entr%s", "entries", re.sub(r"%[-0-9.]*[uxdX]", "88", text))
            out.add(re.sub(r"(?<=\w)%s", "s", text).replace("%s", "Engine").replace("%%", "%"))
    return out


def main_page(app, comps, images, models, texts, styles):
    """The look's own main page (tools/design/looks/redesign.js, exported to build/redesign) in place of the normal
    layout; the app's other pages stay. It brings its places, pictures, texts and letters under the app's own numbers."""
    file = NATIVE / "build" / "redesign" / f"{app}_{LOOK_NAME}.json"
    if app not in REDESIGNED:
        return comps, images, texts, styles
    spec = json.loads(file.read_text(encoding="utf-8"))
    new = {}
    for m, *box in spec["comps"]:
        new.setdefault(m, []).append((m, *box))
    images = {**images, **{int(i): f and Image.open(file.parent / f).convert("RGBA") for i, f in spec["images"].items()}}
    ours = {row[0] for row in spec["texts"]}
    assert ours | set(new) | set(spec["gone"]) <= set(models), f"{file.name}: numbers {app} does not have"
    out = [c for m in spec["first"] for c in new.pop(m)]   # behind the page, seen through a hole in it
    for c in comps:
        if c[0] not in spec["gone"] + spec["first"]:
            out += new.pop(c[0]) if c[0] in new else [] if c[0] in {n[0] for n in out} & {m for m, *_ in spec["comps"]} else [c]
    texts = [t for t in texts if t[0] not in ours | set(spec["gone"])] + [(*t[:4], 100 + t[4], t[5]) for t in spec["texts"]]
    DRAWN.clear()
    DRAWN.update({100 + int(i): make_design_pack.letters(file.parent, st) for i, st in spec["styles"].items()})
    styles = {k: n for k, n in {**styles, **{("drawn", n, None, None): n for n in DRAWN}}.items() if n in {t[4] for t in texts}}
    if app == "MTools":   # the main page's colour shows through the drop: plain, without the bar's lines
        import mtools_accent_pages as accent
        for i, (_, colour) in enumerate(accent.colours()):
            for first in (accent.MAIN_EDGE0, accent.MAIN_BODY0):
                images[first + i] = Image.new("RGBA", (26, 20), rgba(colour.lstrip("#")))
    return out, images, texts, styles


REDESIGNED = {"MTools", "MHybrid", "SaveDiag"}
DRAWN = {}   # style: its letters, drawn with the main page


def fit_styles(app, texts, styles):
    """A style's letters get smaller until every message that fits its text boxes today (Arial) fits them in the look."""
    SMALLER.clear()
    for style, number in styles.items():
        size, bold = style[:2]
        if size == "drawn":
            continue
        a = arial(size, bold)
        boxes = {row[3] for row in texts if row[4] == number and row[0] not in SHORT.get(app, ())}
        today = [(m, w) for m in messages(app) for w in boxes if sum(round(a.getlength(c)) for c in m) <= w]
        for less in range(size // 5 + 1):
            SMALLER[style] = less
            step = advances(font(size - less, bold))
            if all(sum(step.get(c, 0) for c in m) <= w for m, w in today):
                break


# texts that only ever show a word or two, not the app's messages
SHORT = {"MCodes": {600, 601, 602, 610}, "MService": {119}, "MTools": {831}}
SMALLER = {}   # style: how many pixels fit_styles took off


def font_glyphs(size, bold, colour, anchor):
    """make_dash_pack.font_glyphs in the look's letters."""
    if size == "drawn":
        return DRAWN[bold]
    f = font(size - SMALLER.get((size, bold, colour, anchor), 0), bold)
    step = advances(f)
    out = []
    for code in make_dash_pack.CODES:
        ch = chr(code)
        cell = Image.new("RGBA", (step[ch] + 2 * size, 4 * size), (0, 0, 0, 0))
        ImageDraw.Draw(cell).text((size + (step[ch] - round(f.getlength(ch))) // 2, 2 * size), ch, font=f,
                                  fill=colour + (255,), anchor=anchor)
        out.append((code, step[ch], cell, size, 2 * size))
    return out


# ---- shapes ----
def outline(kind, box, r):
    x0, y0, x1, y1 = box
    if kind == "cut":
        return [(x0 + r, y0), (x1, y0), (x1, y1 - r), (x1 - r, y1), (x0, y1), (x0, y0 + r)]
    return [(x0 + r, y0), (x1, y0), (x1 - r, y1), (x0, y1)]   # slant


def shrink(mask, pixels):
    """The shape made smaller by the same distance from every edge, slanted ones too."""
    padded = Image.new("L", (mask.width + 40, mask.height + 40), 0)
    padded.paste(mask, (20, 20))
    return padded.filter(ImageFilter.MinFilter(int(round(pixels)) * 2 + 1)).crop((20, 20, 20 + mask.width, 20 + mask.height))


def shape(w, h, style, foot=None):
    """A w x h button or card. foot: (colour, pixels) showing under its bottom edge."""
    kind, (most, share), fill, line = style[:4]
    s = SS
    face = h - (foot[1] if foot else 0)
    r = min(most, h * share) * s
    im = Image.new("RGBA", (w * s, h * s), (0, 0, 0, 0))

    def mask(bottom):
        m = Image.new("L", im.size, 0)
        box = [0, 0, w * s - 1, bottom * s - 1]
        if kind == "round":
            ImageDraw.Draw(m).rounded_rectangle(box, r, fill=255)
        else:
            ImageDraw.Draw(m).polygon(outline(kind, box, r), fill=255)
        return m

    def paint(colour, m):
        layer = Image.new("RGBA", im.size, colour[:3] + (0,))
        layer.putalpha(m.point(lambda v: v * colour[3] // 255))
        im.alpha_composite(layer)

    if foot:
        paint(rgba(foot[0]), mask(h))
    outer = mask(face)
    if len(fill) == 2:
        shade = Image.linear_gradient("L").resize(im.size)
        im.paste(Image.composite(Image.new("RGBA", im.size, rgba(fill[1])), Image.new("RGBA", im.size, rgba(fill[0])), shade),
                 (0, 0), outer)
    else:
        paint(rgba(fill[0]), outer)
    if line:
        edge = ImageChops.subtract(outer, shrink(outer, line[1] * s))
        if isinstance(line[0], str):
            paint(rgba(line[0]), edge)
        else:   # stops (place 0-1, colour) down the height
            ramp = Image.new("RGBA", (1, im.height))
            for y in range(im.height):
                f = y / (im.height - 1)
                (f0, c0), (f1, c1) = next(pair for pair in zip(line[0], line[0][1:]) if f <= pair[1][0])
                k = (f - f0) / (f1 - f0)
                ramp.putpixel((0, y), tuple(round(a + (b - a) * k) for a, b in zip(rgba(c0), rgba(c1))))
            im.paste(ramp.resize(im.size), (0, 0), edge)
    return im.resize((w, h), Image.LANCZOS)


def button(w, h, on=False):
    foot = LOOK.get("foot")
    if foot and on:
        foot = (LOOK["on_foot"], foot[1]) if "on_foot" in LOOK else None
    return shape(w, h, LOOK["on" if on else "btn"], foot)


def words(on):
    return [rgb(c) for c in LOOK["on" if on else "btn"][4:6]]


def tile(w, h, title, sub=None, badge=None, title_size=26, on=False):
    """fs_tiles.tile in the look. A badge ("Added") lights the whole tile, with the badge's word under the title."""
    on = on or bool(badge)
    sub = badge or sub
    t = button(w, h, on)
    d = ImageDraw.Draw(t)
    c, c2 = words(on)
    lines = title.split("\n")
    up = 14 if h >= 76 else 11   # low buttons: the two lines closer together
    cy = h / 2 - (up if sub else 0)
    f = fitted(max(lines, key=font(title_size, True).getlength), title_size, True, w - 18)
    for i, line in enumerate(lines):
        d.text((w / 2, cy + (i - (len(lines) - 1) / 2) * (title_size + 4)), line, font=f, fill=c, anchor="mm")
    if sub:
        d.text((w / 2, cy + 2 * up + 1 + (len(lines) - 1) * 15), sub, font=fitted(sub, 18, False, w - 14), fill=c2, anchor="mm")
    return t


def ring(w, h):
    """The knob ring: the look's colour and corners, a soft edge, in fs_tiles.RING_PAD round the tile."""
    p, s, colour = fs_tiles.RING_PAD, SS, rgb("ring")
    kind, (most, share) = LOOK["btn"][:2]
    r = min(most, h * share) + 3 if kind == "round" else 6
    out = Image.new("RGBA", ((w + 2 * p) * s, (h + 2 * p) * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(out)
    for inset, width, alpha, extra in ((1, 9, 41, 6), (3, 7, 102, 4), (5, 4, 255, 2)):
        d.rounded_rectangle([inset * s, inset * s, out.width - 1 - inset * s, out.height - 1 - inset * s], (r + extra) * s,
                            outline=colour + (alpha,), width=width * s)
    d.rounded_rectangle([9 * s, 9 * s, out.width - 1 - 9 * s, out.height - 1 - 9 * s], max(0, r - 1) * s, fill=(0, 0, 0, 0))
    return out.resize((w + 2 * p, h + 2 * p), Image.LANCZOS)


def card(w, h):
    if LOOK["card"]:
        im = shape(w, h, LOOK["card"], ("0C1218", 2) if LOOK_NAME == "Dusk" else None)
    else:
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if LOOK_NAME == "Elegant":   # no boxes, only fine lines
        d.line([(0, h - 1), (w, h - 1)], fill=rgba("line2"))
        if h > 60:
            d.line([(0, 0), (w, 0)], fill=rgba("line2"))
    elif LOOK_NAME == "Grid_Runner" and h > 60:
        for width, alpha in ((7, 40), (4, 90), (2, 255)):
            d.line([(1, 58), (1, 18), (18, 1), (74, 1)], fill=rgb("cyan") + (alpha,), width=width)
    elif LOOK_NAME == "Future":
        k, a, b, c = min(14, h // 3), w - 2, h - 2, rgba("8FB0C2")
        for x, y, dx, dy in ((1, 1, k, k), (a, 1, -k, k), (1, b, k, -k), (a, b, -k, -k)):
            d.line([(x + dx, y), (x, y), (x, y + dy)], fill=c, width=2)
    return im


def panel(im, box, kind="card"):
    """fs_tiles.panel: a list row, a line of text's bar or a card on a page background."""
    x0, y0, x1, y1 = (round(v) for v in box)
    im.alpha_composite(card(x1 - x0 + 1, y1 - y0 + 1), (x0, y0))


def glow(im, cx, cy, rx, ry, colour, strength):
    m = Image.radial_gradient("L").resize((2 * rx, 2 * ry)).point(lambda v: round(255 * strength * (1 - v / 255) ** 1.6))
    layer = Image.new("RGBA", m.size, rgb(colour) + (0,))
    layer.putalpha(m)
    whole = Image.new("RGBA", im.size, (0, 0, 0, 0))
    whole.paste(layer, (cx - rx, cy - ry))
    im.alpha_composite(whole)


def behind():
    """What every page of the look stands on, the whole screen."""
    im = Image.new("RGBA", (W, H), rgba("bg"))
    over = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(over)
    if LOOK_NAME == "Neon":
        for y in range(H):
            d.line([(0, y), (W, y)], fill=tuple(round(a + (b - a) * y / (H - 1)) for a, b in zip((8, 4, 20), (18, 6, 42))))
    elif LOOK_NAME == "Light_Grid":
        for x in range(0, W + 1, 40):
            d.line([(x, 0), (x, H)], fill=rgb("line") + (97,))
        for y in range(0, H + 1, 40):
            d.line([(0, y), (W, y)], fill=rgb("line") + (97,))
    elif LOOK_NAME == "Grid_Runner":
        top, c = 318, rgb("2BB7CC") + (77,)
        glow(im, 640, top, 900, 120, "1497AE", .30)
        for i in range(-26, 27):
            x1 = 640 + i * 150
            d.line([(640 + (x1 - 640) * (top - 262) / (480 - 262), top), (x1, 480)], fill=c, width=2)
        for i in range(1, 9):
            y = top + 162 * (i / 8) ** 2
            d.line([(0, y), (W, y)], fill=c, width=2)
        d.rectangle([0, top - 1, W, top], fill=rgb("8DF4FF") + (115,))
    elif LOOK_NAME == "Future":
        glow(im, 640, 500, 760, 300, "2C4E63", .42)
        for y in range(60, H, 30):
            for x in range(20, W, 40):
                d.rectangle([x, y, x + 1, y + 1], fill=rgb("5E7886") + (89,))
    im.alpha_composite(over)
    return im


def header(name, nom=False):
    """The title as the look's gauge apps have it: the M and the name, or the name alone."""
    s, im = SS, Image.new("RGBA", (W * SS, fs_header.BAND * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if not nom:
        x0, y0, _, y1 = fs_header._M_BOX
        k = 24 / (y1 - y0)
        for colour, points in fs_header._M_SHAPES:
            d.polygon([((18 + (x - x0) * k) * s, (10 + (y - y0) * k) * s) for x, y in points], fill=colour + (255,))
    f = ImageFont.truetype(font_file(*LOOK["fonts"][1]), 32 * s)
    d.text(((18 if nom else 92) * s, 34 * s), name, font=f, fill=rgba("text"), anchor="ls")
    return im.resize((W, fs_header.BAND), Image.LANCZOS)


# ---- the page makers' own special parts ----
def flap_tile(state, title, active, w=192, h=192):
    import exhaust_art
    t = button(w, h, active)
    size = int(h * .56)
    t.alpha_composite(exhaust_art.valve(state, size), ((w - size) // 2, int(h * .05)))
    d = ImageDraw.Draw(t)
    c, c2 = words(active)
    lines = title.split("\n")
    for i, line in enumerate(lines):
        d.text((w / 2, h * (.72 if len(lines) == 1 else .68) + i * 21), line, font=fitted(line, 18, True, w - 16), fill=c,
               anchor="mm")
    if active:
        d.text((w / 2, h - 18), "Active", font=font(17), fill=c2, anchor="mm")
    return t


def tab_bg(w, h, chosen=False):
    """MStrobe's tile backgrounds. The name over a chosen tab is the same picture as over the others, so the tab keeps
    its colour and gets a thick frame and a bar."""
    if not chosen:
        return button(w, h)
    accent = LOOK["on"][3][0] if LOOK_NAME == "Neon" else "cyan"
    t = shape(w, h, LOOK["btn"][:3] + ((accent, 3),))
    ImageDraw.Draw(t).rectangle([w // 2 - 45, h - 10, w // 2 + 45, h - 7], fill=rgba(accent))
    return t


def line_car(pic):
    """MStrobe's car picture: the front and the rear each on a card (the patterns view hides them with the cars),
    drawn in the look's line colour, see-through between the lines (the picture's own panel grey is about 27)."""
    r, g, b, _ = pic.convert("RGBA").split()
    alpha = ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda v: max(0, min(255, round((v - 34) * 2.2))))
    lines = Image.new("RGBA", pic.size, rgb("art") + (0,))
    lines.putalpha(alpha)
    out = cards()
    out.alpha_composite(lines)
    return out


def cards():
    out = Image.new("RGBA", (1056, 252), (0, 0, 0, 0))
    for x in (4, 532):
        out.alpha_composite(card(516, 252), (x, 0))
    return out


def hint(_pic):
    im = Image.new("RGBA", (320, 24), (0, 0, 0, 0))
    d, size = ImageDraw.Draw(im), 19  # accented letters of a translation are taller: smaller, never cut off
    while size > 12:
        box = d.textbbox((160, 12), "Select a light pattern", font=font(size), anchor="mm")
        if box[0] >= 0 and box[1] >= 0 and box[2] <= 320 and box[3] <= 24:
            break
        size -= 1
    d.text((160, 12), "Select a light pattern", font=font(size), fill=rgba("label"), anchor="mm")
    return im


def tune_tile(_kind, w, h, title, sub=None, on=False, grey=False, size=22):
    t = tile(w, h, title, sub, None, size, on)
    if grey:   # not usable now: the same button, faint (every look; it was drawn like a plain one)
        t.putalpha(t.getchannel("A").point(lambda a: a * 2 // 5))
    return t


def tune_card(d, _kind, box, name):
    panel(d._image, box)
    d.text((box[0] + 18, box[1] + 20), name, font=font(20, True), fill=rgb("text"), anchor="lm")
    return d.textlength(name, font=font(20, True))


def use(look):
    """Turns the page makers' shared parts into the look's. Before importing any of them: they copy the colours."""
    global LOOK, LOOK_NAME
    LOOK, LOOK_NAME = LOOKS[look], look
    back = behind()
    fs_tiles.TEXT, fs_tiles.DIM, fs_tiles.RING, fs_tiles.ORANGE = rgb("text"), rgb("dim"), rgb("ring"), rgb("cyan")
    fs_tiles.BG = int(LOOK["c"]["bg"], 16)
    fs_tiles.font, fs_tiles.tile, fs_tiles.ring, fs_tiles.panel = font, tile, ring, panel
    fs_tiles.chosen = lambda w, h, title, size: tile(w, h, title, None, None, size, True)
    fs_header.header_for = lambda app, name: header(NAMES[app])
    make_dash_pack.font_glyphs = font_glyphs
    pack_index._keep_plain = set   # the accent tool leaves screens it does not know alone, so compress every picture
    import tune_page
    tune_page.THEME["hybrid"].update(bg=fs_tiles.BG, on=rgb("green"), text=rgb("text"), dim=rgb("dim"), warn=rgb("amber"),
                                     blue=rgb("cyan"), off=rgb("off"), line=rgb("line2"))
    extra = tune_page.EXTRA_STYLES["hybrid"]
    for name, colour in dict(value="text", detail="text", green="green", unit="dim", warn="amber", button="text").items():
        extra[name] = extra[name][:2] + (rgb(colour),) + extra[name][3:]
    tune_page.tile, tune_page.ring, tune_page.card = tune_tile, lambda _kind, w, h: ring(w, h), tune_card
    tune_page.page = lambda _kind: back.copy()
    tune_page.box = lambda im, x, y, w, h: panel(im, (x, y, x + w - 1, y + h - 1))
    import exhaust_art
    exhaust_art.tile = flap_tile
    real = fs_pack.write_pack

    def write_pack(path, background, comps, defaults, images, models, texts, styles, *rest):
        app = path.name.split("_")[0]
        comps, images, texts, styles = main_page(app, comps, images, models, texts, styles)
        fit_styles(app, texts, styles)
        return real(path, background, [(BEHIND, 0, 0, W, H)] + comps, {**defaults, BEHIND: BEHIND_IMAGE},
                    {**images, BEHIND_IMAGE: back}, list(models) + [BEHIND], texts, styles, *rest)
    fs_pack.write_pack = write_pack


def same_numbers(path, text, **_):
    """In place of writing src/dash_models_<App>.h: a look must use exactly the numbers the plugin was built with."""
    assert text in path.read_text(encoding="utf-8"), f"{path.name}: this look's numbers differ from the plugin's"


def make(app, pack, car_zip=None):
    """The app's own page maker, writing its screen pack to `pack`."""
    maker = __import__(MAKERS[app])
    text, data = Path.write_text, Path.write_bytes
    Path.write_text = same_numbers
    Path.write_bytes = lambda path, b: data(pack if path.name == f"{app}_screen.pak" else path, b)
    try:
        if app in ("MHybrid", "SaveDiag", "MDrive", "MxDrive", "MDPF", "MTyres"):   # built the MHybrid way (tools/tune_app.py)
            import tune_app
            tune_app.pack(maker)
        elif app == "MStrobe":
            maker.no_border, maker.tile_bg, maker.hint = line_car, tab_bg, hint
            maker.STATUS_STYLE, maker.TITLE_STYLE = (19, False, rgb("label"), "lm"), (22, True, rgb("text"), "lm")
            maker.build(images_zip=car_zip, pack=pack, header=False, behind=(BEHIND, BEHIND_IMAGE, behind()))
        else:
            maker.pack()
    finally:
        Path.write_text, Path.write_bytes = text, data


def png(im):
    """As png_small.small_png (the format proven on the car), with colours chosen so the faint gradients stay smooth."""
    out = io.BytesIO()
    im.convert("RGB").quantize(256, dither=Image.Dither.NONE).convert("RGBA").save(out, "PNG", optimize=True)
    return out.getvalue()


def stills(app, folder):
    """<App>_stills.zip in that folder of plugin/looks/<App>/."""
    import page_stills
    import plain_page
    home = NATIVE / "plugin" / "looks" / app
    nom, look = folder.endswith("-noM"), folder.removesuffix("-noM")
    pack = home / folder / f"{app}_screen.pak"
    if app in NAMES:
        pack = home / look / f"{app}_screen.pak"
        if nom:
            data, _ = without_m(app, look, pack.read_bytes())
            pack = NATIVE / "build" / f"{look}-noM-{app}_screen.pak"
            pack.write_bytes(data)
    if app == "MTools":   # its pages all show the plain picture
        im = behind()
        im.alpha_composite(header(NAMES[app], nom))
        pictures = {plain_page.IMAGE_ID: png(im)}
    elif app == "MStrobe":   # empty cards: the same still for every car
        import make_mstrobe_fullscreen as m
        im = page_stills.render(pack, {m.CAR_MODEL: m.BLANK_IMAGE})
        im.alpha_composite(cards().resize((m.CAR_W, m.CAR_H), Image.LANCZOS), (m.CAR_X, m.CAR_Y))
        pictures = {plain_page.IMAGE_ID: png(im)}
    else:
        looks = page_stills.looks(app)
        draw = (lambda page: page_stills.still_png(pack, looks[page], app)) if app in page_stills.SMALL else \
            (lambda page: png(page_stills.render(pack, looks[page])))
        pictures = {i: draw(page) for page, i in page_stills.still_ids(app).items()}
    out = home / folder / f"{app}_stills.zip"
    out.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for i, data in sorted(pictures.items()):
            z.writestr(zipfile.ZipInfo(f"{i}.png"), data, zipfile.ZIP_DEFLATED)


patch = pack_index.patch


def without_m(app, look, data):
    """(the screen without the M, the numbers of its pictures that differ): the title, and the main page when the design
    was exported without the M too (Telemetry draws M stripes on MHybrid's and SaveDiag's)."""
    from make_nom_current import swap_picture
    data, changed = swap_picture(data, fs_header.IMAGE_ID, header(NAMES[app], True)), {fs_header.IMAGE_ID}
    file = NATIVE / "build" / "redesign" / f"{app}_{look}_noM.json"
    if app in REDESIGNED and file.is_file():
        page = {"MTools": 55960}.get(app, 56900)
        name = json.loads(file.read_text(encoding="utf-8"))["images"][str(page)]
        data, changed = swap_picture(data, page, Image.open(file.parent / name).convert("RGBA")), changed | {page}
    return data, changed


def build(look, app):
    use(look)
    home = NATIVE / "plugin" / "looks" / app
    pack, nom = home / look / f"{app}_screen.pak", home / f"{look}-noM" / f"{app}_patch.pak"
    pack.parent.mkdir(parents=True, exist_ok=True)
    nom.parent.mkdir(parents=True, exist_ok=True)
    make(app, pack)
    nom.write_bytes(patch(*without_m(app, look, pack.read_bytes())))
    print(look, app, pack.stat().st_size // 1024, "KB")


def build_cars(look):
    use(look)
    for car in sorted((NATIVE / "plugin" / "mstrobe_cars").iterdir()):
        out = NATIVE / "plugin" / "looks" / "mstrobe-cars" / car.name / f"{look}_patch.pak"
        out.parent.mkdir(parents=True, exist_ok=True)
        make("MStrobe", out, car / "MStrobe_ALL_Images.zip")
        out.write_bytes(patch(out.read_bytes(), range(57600, 57617)))
    print(look, "cars", out.stat().st_size // 1024, "KB each")


if __name__ == "__main__":
    _look, _what = sys.argv[1:3]
    if _what == "cars":
        build_cars(_look)
    elif _what == "stills":
        if _look in LOOKS:   # Clean (the gauge apps) needs none of the colours
            use(_look)
        for _home in sorted((NATIVE / "plugin" / "looks").iterdir()):
            if (_home / _look / f"{_home.name}_screen.pak").is_file() and _home.name != "MApps":
                stills(_home.name, _look)
                stills(_home.name, _look + "-noM")
        print(_look, "stills")
    else:
        build(_look, _what)
