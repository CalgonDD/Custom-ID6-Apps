"""The Airplay app's iDrive resources (2026-11-27; owner approved the "page with hint" preview,
Previews/Airplay_app_2026-11-27/2_plain_page_with_hint.png): layout, manifest (connector 205), the one page picture
and the text archive. The page is one picture the app never writes: the full-screen background, the "Airplay"
header (the name alone, no M logo: tools/fs_header.py NAME_ONLY, owner 2026-11-30) and the hint.
OPTION > Settings (state 101, 2026-12-22): plain iDrive texts, see src/airplay_app.cpp; tests/test_airplay_settings.py.
Run from native/: python tools/make_airplay_app.py, then python tools/add_still_previews.py Airplay"""
import io
import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

from PIL import ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import plain_page  # noqa: E402
from system_fonts import FONTS  # noqa: E402  Arial installed on this computer (not shipped)
import pack_index  # noqa: E402  the picture index (tools/pack_index.py, 2026-12-13)

NATIVE = Path(__file__).resolve().parents[1]
PLUG = NATIVE / "plugin"
BACKGROUND = 0x08090B
CONNECTOR = 205

XML = f"""<?xml version='1.0' encoding='utf-8'?>
<pluginApps>
  <pluginApp applicationType="VehicleInformation" applicationWeight="221" text="Airplay">
    <entryButton id="1" action="10">
      <properties>
        <property id="23" value="2" />
      </properties>
    </entryButton>
    <actions>
      <hmiAction id="10" target="100" />
      <hmiAction id="40" target="101" />
      <raAction id="80" />
      <raAction id="81" />
      <raAction id="82" />
      <raAction id="83" />
    </actions>
    <models>
      <raDataModel id="53" modelType="Richtext" />
      <raDataModel id="54" modelType="Richtext" />
      <imageIdModel id="{plain_page.MODEL}" imageId="{plain_page.IMAGE_ID}" />
    </models>
    <hmiStates>
      <hmiState id="100" text="Airplay">
        <optionComponents>
          <button id="30" action="40" text="Settings" />
        </optionComponents>
        <components>
          <image id="{plain_page.COMPONENT_ID}" model="{plain_page.MODEL}">
            <properties>
              <property id="20" value="0" />
              <property id="21" value="0" />
              <property id="9" value="{plain_page.W}" />
              <property id="10" value="{plain_page.H}" />
              <property id="2" value="false" />
              <property id="3" value="true" />
            </properties>
          </image>
        </components>
      </hmiState>
      <hmiState id="101" parentId="100" text="Settings">
        <components>
          <label id="300" model="53" />
          <button id="301" action="80" text="Picture earlier (+20 ms)" />
          <button id="302" action="81" text="Picture later (-20 ms)" />
          <label id="303" model="54" />
          <button id="304" action="82" text="Change receiver name" />
          <button id="305" action="83" text="Reset to defaults" />
        </components>
      </hmiState>
    </hmiStates>
  </pluginApp>
</pluginApps>
"""

MANIFEST = f"""<?xml version='1.0' encoding='utf-8'?>
<plugin>
  <name>Airplay</name>
  <type>App</type>
  <file>{{pluginDir}}/Airplay</file>
  <config>
    <autoStart>yes</autoStart>
    <dependencies>
      <pluginAppConnector>
        <type>Etch</type>
        <id>{CONNECTOR}</id>
        <asyncCallbacks>yes</asyncCallbacks>
      </pluginAppConnector>
    </dependencies>
    <parameters>
      <DescFile>{{pluginDir}}/Airplay.xml</DescFile>
      <ImageDBFile>{{pluginDir}}/Airplay_ALL_Images.zip</ImageDBFile>
      <TextDBFile>{{pluginDir}}/Airplay_ALL_Texts.zip</TextDBFile>
    </parameters>
  </config>
</plugin>"""


def page_picture():
    """The approved preview 2: plain page + the hint."""
    img = plain_page.picture("Airplay", "Airplay", BACKGROUND)
    d = ImageDraw.Draw(img)
    d.text((640, 215), "Waiting for your iPhone", font=ImageFont.truetype(str(FONTS / "arialbd.ttf"), 30),
           fill=(236, 240, 244), anchor="mm")
    d.text((640, 262), "Control Centre  >  Screen Mirroring  >  BMW iDrive",
           font=ImageFont.truetype(str(FONTS / "arial.ttf"), 22), fill=(140, 151, 166), anchor="mm")
    return img.convert("RGB")


def write_pak():
    """2026-11-27 (owner: "I want the full screen waiting page"): the waiting picture for the receiver to show
    full-screen (on its backing surface 1306) while the page is open and no phone is mirroring. One pack v1
    (src/screen_pack.h): one component, model MODEL at 0,0 1280x480, showing IMAGE_ID = the approved page picture."""
    import struct
    import make_screen_pack
    img = page_picture().convert("RGBA")
    bg = ((BACKGROUND >> 16) & 255, (BACKGROUND >> 8) & 255, BACKGROUND & 255, 255)
    img.putdata([(0, 0, 0, 0) if px == bg else px for px in img.getdata()])   # the pack's background shows there
    ox, oy, cw, ch, words = make_screen_pack.runs(img)
    out = [make_screen_pack.MAGIC, 1, 0xFF000000 | BACKGROUND, 1, 1, 1,
           plain_page.MODEL, 0, 0, 1280, 480,
           plain_page.MODEL, plain_page.IMAGE_ID,
           plain_page.IMAGE_ID, ox, oy, cw, ch] + words
    path = PLUG / "Airplay_screen.pak"
    # uncompressed: the AirPlay receiver (separate GPL program) reads it with no inflate
    path.write_bytes(pack_index.with_index(struct.pack(f"<{len(out)}I", *out), compress=False))
    return path


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")


if __name__ == "__main__" and "--pak" in sys.argv:   # only the pack (the image zip also holds the hover preview)
    print(write_pak())
    sys.exit(0)
if __name__ == "__main__":
    (PLUG / "Airplay.xml").write_bytes(crlf(XML))
    (PLUG / "Airplay.manifest").write_bytes(crlf(MANIFEST))
    data = io.BytesIO()
    page_picture().save(data, "PNG", optimize=True)
    with ZipFile(PLUG / "Airplay_ALL_Images.zip", "w") as archive:
        archive.writestr(ZipInfo(f"{plain_page.IMAGE_ID}.png"), data.getvalue(), ZIP_DEFLATED)
    print("ok")
