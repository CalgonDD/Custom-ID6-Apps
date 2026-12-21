"""Generate RHMI resources for the standalone MShift and MHD Maps apps."""
from pathlib import Path
from io import BytesIO
from xml.etree import ElementTree as ET
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo
from PIL import Image, ImageDraw, ImageFont
import shift_art as art
import preview

ROOT = Path(__file__).resolve().parents[1] / "plugin"

# MHDLive: page 1 = Exhaust; OPTION menu -> page 2 = Map 1-4, page 3 = Max Cooling.
# (art file stem, fallback label) per tile.
EXHAUST_MODES = (("exhaust_oem", "OEM"), ("exhaust_open", "Force Open"), ("exhaust_closed", "Force Closed"))
COOLING_MODES = (("cooling_on", "Cooling On"), ("cooling_off", "Cooling Off"))
MAP_TILE, MAP_GAP = 192, 28      # every page's tiles, full size
PAGE2_TILE, PAGE2_GAP = 160, 20   # hover preview only: exhaust + cooling tiles in one row
ROW_Y = 118


def save(doc, name):
    ET.indent(doc, space="  ")
    ET.ElementTree(doc).write(ROOT / name, encoding="utf-8", xml_declaration=True)


def entry(name, title, weight, connector, root_id, images=False):
    manifest = ET.parse(ROOT / "MBoost.manifest").getroot()
    manifest.find("name").text = name
    manifest.find("file").text = "{pluginDir}/" + name
    manifest.find("config/dependencies/pluginAppConnector/id").text = str(connector)
    params = manifest.find("config/parameters")
    params.find("DescFile").text = f"{{pluginDir}}/{name}.xml"
    if images:
        params.find("ImageDBFile").text = f"{{pluginDir}}/{name}_ALL_Images.zip"
    else:
        params.remove(params.find("ImageDBFile"))
    # The template is MBoost's manifest, so point the text DB at this app's own zip.
    texts = params.find("TextDBFile")
    if texts is not None:
        texts.text = f"{{pluginDir}}/{name}_ALL_Texts.zip"
    save(manifest, f"{name}.manifest")

    doc = ET.Element("pluginApps")
    app = ET.SubElement(doc, "pluginApp", applicationType="VehicleInformation",
                        applicationWeight=str(weight), text=title)
    entry_button = ET.SubElement(app, "entryButton", id="1", action="10")
    ET.SubElement(ET.SubElement(entry_button, "properties"), "property", id="23", value="2")
    actions = ET.SubElement(app, "actions")
    ET.SubElement(actions, "hmiAction", id="10", target=str(root_id))
    models = ET.SubElement(app, "models")
    states = ET.SubElement(app, "hmiStates")
    state = ET.SubElement(states, "hmiState", id=str(root_id), text=title)
    return doc, actions, models, states, state


def position(component, x, y, width, height):
    properties = ET.SubElement(component, "properties")
    for prop, value in ((20,x),(21,y),(9,width),(10,height)):
        ET.SubElement(properties, "property", id=str(prop), value=str(value))


def button(group, identifier, action, text):
    ET.SubElement(group, "button", id=str(identifier), action=str(action), text=text)


def shift_app():
    name="MShift"
    doc, actions, models, states, page = entry(name,"MShift",213,226,100,images=True)
    ET.SubElement(actions,"hmiAction",id="40",target="101")
    for i in range(len(art.TARGETS)):
        ET.SubElement(actions,"raAction",id=str(41+i))
    ET.SubElement(models,"raDataModel",id="53",modelType="Richtext")

    options=ET.SubElement(page,"optionComponents")
    button(options,30,40,"Shift light setting")
    content=ET.SubElement(page,"components")

    def graphic(model, asset, x, y, w, h):
        ET.SubElement(models,"imageIdModel",id=str(model),imageId=str(asset))
        image=ET.SubElement(content,"image",id=str(200+model-54),model=str(model))
        position(image,x,y,w,h)
        props=image.find("properties")
        ET.SubElement(props,"property",id="2",value="false")
        ET.SubElement(props,"property",id="3",value="true")

    graphic(54,art.BAR_BASE,52,287,art.BAR_WIDTH,90)
    graphic(55,art.LIGHT_BASE,52,10,1104,76)
    graphic(56,art.TARGET_BASE+art.DEFAULT_INDEX,1003,113,153,135)
    graphic(57,art.SHIFT_OFF,454,215,350,42)
    for i in range(4):
        graphic(60+i,art.DIGIT_BASE+(10 if i in (1,2) else 11),501+i*64,108,64,100)
    graphic(64,art.SPEED_LEGEND,53,108,200,179)
    graphic(65,art.RPM_LEGEND,764,169,68,35)
    graphic(66,art.SCALE,52,377,art.BAR_WIDTH,42)
    graphic(67,art.LOWER,52,420,1104,10)
    graphic(68,art.MARK_BASE+art.DEFAULT_INDEX,52,278,art.BAR_WIDTH,9)
    # Default "-- " = exactly what the app draws for "no data" (speed is left-aligned), so opening the
    # page with no live data needs no speed writes (src/mshift.cpp assumeScreenState()).
    for i in range(3):
        graphic(70+i,art.DIGIT_BASE+(10 if i<2 else 11),53+i*67,139,67,109)

    settings=ET.SubElement(states,"hmiState",id="101",parentId="100",text="Shift light setting")
    items=ET.SubElement(settings,"components")
    ET.SubElement(items,"label",id="300",model="53")
    for i,rpm in enumerate(art.TARGETS):
        button(items,301+i,41+i,f"{rpm:,} RPM")

    # Static hover preview (added last so existing state numbers do not move).
    preview.add(doc.find("pluginApp"),55950,"MShift")
    save(doc,f"{name}.xml")
    art.save_assets(ROOT/f"{name}_ALL_Images.zip",ROOT.parent/"src"/"shift_assets.h")
    with ZipFile(ROOT/f"{name}_ALL_Images.zip","a",ZIP_DEFLATED) as archive:
        archive.writestr(ZipInfo("55950.png"),preview.png(preview.picture(name,preview.shift)),ZIP_DEFLATED)


def map_app():
    """MHDLive, three pages, all with 192 px tiles and a status line below.
    Page 1 (state 100): Exhaust OEM / Force Open / Force Closed.
    Page 2 (state 105, OPTION menu "Maps"): Map 1-4.
    Page 3 (state 107, OPTION menu "Cooling"): Max Cooling On / Off.
    Each tile group is one image strip so its "current" tile is highlighted on
    its own; invisible buttons sit on each tile. The hover preview page (106)
    is added last."""
    name="MHDLive"
    doc, actions, models, states, page = entry(name,"MHDLive",216,225,100,images=True)
    ET.SubElement(models,"raDataModel",id="50",modelType="Richtext")   # page 1 status
    ET.SubElement(models,"raDataModel",id="51",modelType="Richtext")   # page 2 status
    ET.SubElement(models,"imageIdModel",id="62",imageId="56002")       # invisible button image
    ET.SubElement(models,"raDataModel",id="52",modelType="Richtext")   # page 3 status
    # OPTION menu on page 1 -> page 2 (maps) / page 3 (cooling).
    ET.SubElement(actions,"hmiAction",id="30",target="105")
    ET.SubElement(actions,"hmiAction",id="37",target="107")
    options=ET.SubElement(page,"optionComponents")
    button(options,30,30,"MHD Maps")
    button(options,36,37,"MHD Cooling")

    def strip_width(count, tile, gap):
        return count*tile+(count-1)*gap

    def place(content, component, model, asset, x, y, w, h):
        ET.SubElement(models,"imageIdModel",id=str(model),imageId=str(asset))
        image=ET.SubElement(content,"image",id=str(component),model=str(model))
        position(image,x,y,w,h)
        ET.SubElement(image.find("properties"),"property",id="2",value="false")
        ET.SubElement(image.find("properties"),"property",id="3",value="true")

    def tiles(content, first_id, first_action, count, x, y, tile, gap):
        for i in range(count):
            ET.SubElement(actions,"raAction",id=str(first_action+i))
            # iDrive draws its focus ring on these invisible buttons; the
            # labels are part of the tile art underneath. selectAction (action + 400) fires when the knob
            # moves the highlight onto the button: traced only (knob test for full screen, 2026-11-26).
            button_el=ET.SubElement(content,"button",id=str(first_id+i),action=str(first_action+i),
                                    selectAction=str(first_action+i+400),imageModel="62")
            position(button_el,x+i*(tile+gap),y,tile,tile)

    # Page 1: exhaust (status model 50). All three pages use full-size (192 px) tiles.
    content=ET.SubElement(page,"components")
    exhaust_x=600-strip_width(3,MAP_TILE,MAP_GAP)//2
    place(content,200,60,56000,420,35,360,48)                                            # heading
    place(content,211,71,56007,exhaust_x,ROW_Y,strip_width(3,MAP_TILE,MAP_GAP),MAP_TILE)  # exhaust tiles
    tiles(content,161,31,3,exhaust_x,ROW_Y,MAP_TILE,MAP_GAP)                              # actions 31-33
    position(ET.SubElement(content,"label",id="150",model="50"),exhaust_x,ROW_Y+MAP_TILE+20,strip_width(3,MAP_TILE,MAP_GAP),48)

    # Page 2: maps (status model 51).
    second=ET.SubElement(states,"hmiState",id="105",parentId="100",text="MHD Maps")
    content=ET.SubElement(second,"components")
    maps_x=600-strip_width(4,MAP_TILE,MAP_GAP)//2
    place(content,210,70,56011,420,35,360,48)                                            # heading
    place(content,201,61,56001,maps_x,ROW_Y,strip_width(4,MAP_TILE,MAP_GAP),MAP_TILE)     # map tiles
    tiles(content,151,21,4,maps_x,ROW_Y,MAP_TILE,MAP_GAP)                                 # actions 21-24
    position(ET.SubElement(content,"label",id="160",model="51"),maps_x,ROW_Y+MAP_TILE+20,strip_width(4,MAP_TILE,MAP_GAP),48)

    # Page 3: max cooling (status model 52). State 107: 106 is the hover preview.
    third=ET.SubElement(states,"hmiState",id="107",parentId="100",text="MHD Cooling")
    content=ET.SubElement(third,"components")
    cooling_x=600-strip_width(2,MAP_TILE,MAP_GAP)//2
    place(content,213,73,56015,420,35,360,48)                                              # heading
    place(content,212,72,56012,cooling_x,ROW_Y,strip_width(2,MAP_TILE,MAP_GAP),MAP_TILE)    # cooling tiles
    tiles(content,171,34,2,cooling_x,ROW_Y,MAP_TILE,MAP_GAP)                                # actions 34-35
    position(ET.SubElement(content,"label",id="170",model="52"),cooling_x,ROW_Y+MAP_TILE+20,strip_width(2,MAP_TILE,MAP_GAP),48)

    # The knob's select events (selectAction = action + 400), declared after the press actions.
    for a in (21,22,23,24,31,32,33,34,35):
        ET.SubElement(actions,"raAction",id=str(a+400))
    # Static hover preview (added last so existing state numbers do not move).
    preview.add(doc.find("pluginApp"),56020,"MHDLive")
    save(doc,f"{name}.xml")

    arial=Path("/System/Library/Fonts/Supplemental/Arial.ttf")
    windows_arial=Path("C:/Windows/Fonts/arial.ttf")
    if arial.is_file():
        font_path=str(arial)
    elif windows_arial.is_file():
        font_path=str(windows_arial)
    else:
        font_path="DejaVuSans.ttf"
    font=ImageFont.truetype(font_path,39)
    tile_font=ImageFont.truetype(font_path,26)
    small=ImageFont.truetype(font_path,18)

    def heading(text, width, custom=None):
        # The owner's own heading picture (art/mhd/<custom>), if present:
        # fitted inside width x 48 without stretching, centred, transparent around it.
        if custom and (ROOT.parent/"art"/"mhd"/custom).exists():
            picture=Image.open(ROOT.parent/"art"/"mhd"/custom).convert("RGBA")
            picture.thumbnail((width,48),Image.LANCZOS)
            image=Image.new("RGBA",(width,48))
            image.paste(picture,((width-picture.width)//2,(48-picture.height)//2),picture)
            return image
        image=Image.new("RGBA",(width,48))
        size=39
        while size>20 and ImageFont.truetype(font_path,size).getlength(text)>width-8:
            size-=1
        ImageDraw.Draw(image).text((width//2,24),text,font=ImageFont.truetype(font_path,size),anchor="mm",fill="#f0f4fb")
        return image

    art=ROOT.parent/"art"/"mhd"

    def tile(stem, label, current, size):
        """Owner art (art/mhd/<stem>[_current].png) scaled to size, or a plain fallback."""
        path=art/f"{stem}{'_current' if current else ''}.png"
        if path.is_file():
            image=Image.open(path).convert("RGBA")
            return image if image.size==(size,size) else image.resize((size,size),Image.LANCZOS)
        image=Image.new("RGBA",(size,size))
        draw=ImageDraw.Draw(image)
        edge=size-1
        if current:
            draw.rounded_rectangle((0,0,edge,edge),radius=8,fill="#2a1a14",outline="#ff4f1a",width=4)
        else:
            draw.rounded_rectangle((0,0,edge,edge),radius=8,fill="#192331",outline="#475c74",width=2)
        lines=label.split()
        top=size//2-(len(lines)-1)*15-(10 if current else 0)
        for n,line in enumerate(lines):
            draw.text((size//2,top+n*30),line,font=tile_font,anchor="mm",fill="#ffffff")
        if current:
            draw.text((size//2,size-22),"ACTIVE",font=small,anchor="mm",fill="#ff4f1a")
        return image

    def strip(group, active=-1, size=MAP_TILE, gap=MAP_GAP):
        image=Image.new("RGBA",(strip_width(len(group),size,gap),size))
        for i,(stem,label) in enumerate(group):
            t=tile(stem,label,i==active,size)
            image.paste(t,(i*(size+gap),0),t)
        return image

    maps=[(f"map{slot}",f"Map {slot}") for slot in range(1,5)]
    second_row=dict(size=PAGE2_TILE,gap=PAGE2_GAP)
    with ZipFile(ROOT/f"{name}_ALL_Images.zip","w",ZIP_DEFLATED) as archive:
        images=[(56000,heading("MHD | EXHAUST",360,"heading_exhaust.png")),(56002,Image.new("RGBA",(1,1))),
                (56011,heading("MHD | MAPS",360,"heading_maps.png")),
                (56015,heading("MHD | COOLING",360,"heading_cooling.png"))]
        # Maps: 56001 = none current; 56003..56006 = Map 1..4 current.
        images+=[(56001,strip(maps))]+[(56002+slot,strip(maps,slot-1)) for slot in range(1,5)]
        # Exhaust: 56007 = none; 56008..56010 = OEM / Force Open / Force Closed current.
        images+=[(56007,strip(EXHAUST_MODES))]+[(56008+i,strip(EXHAUST_MODES,i)) for i in range(3)]
        # Max Cooling: 56012 = none; 56013 = On current; 56014 = Off current.
        images+=[(56012,strip(COOLING_MODES))]+[(56013+i,strip(COOLING_MODES,i)) for i in range(2)]

        # Hover preview: the owner's picture, or both pages' tiles with nothing highlighted.
        def rows():
            return preview.mhdlive((strip(EXHAUST_MODES+COOLING_MODES,**second_row),strip(maps)))
        images+=[(56020,preview.picture(name,rows))]
        for identifier,image in images:
            data=BytesIO()
            image.save(data,format="PNG",optimize=True)
            archive.writestr(ZipInfo(f"{identifier}.png"),data.getvalue(),ZIP_DEFLATED)


FAULT_PANEL = 57030   # the Fault Codes page's header bar and text area, drawn by fault_panel()
FAULT_PANEL_X, FAULT_PANEL_Y, FAULT_PANEL_W, FAULT_PANEL_H = 36, 9, 1120, 352
# Six text lines in two columns (src/mcodes.cpp kFaultLines): code/status left, description wrapped right.
FAULT_LINES, FAULT_LINE_Y, FAULT_LINE_PITCH, FAULT_LINE_H = 6, 77, 47, 44
FAULT_LEFT_X, FAULT_LEFT_W = 62, 170
FAULT_RIGHT_X, FAULT_RIGHT_W = 250, 880


def fault_panel():
    """The Fault Codes page's background: a header bar, then one text area with a blue marker strip and a
    divider between the code/status column and the description column. Colours as the earlier Engine
    Fault Codes panel (image 56700); the four fixed rows became one
    area because a fault now takes two to four lines."""
    image = Image.new("RGBA", (FAULT_PANEL_W, FAULT_PANEL_H))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((0, 0, FAULT_PANEL_W - 1, 62), radius=12, fill=(34, 44, 56, 255))
    top = FAULT_LINE_Y - FAULT_PANEL_Y - 2
    bottom = min(FAULT_PANEL_H - 1, top + FAULT_LINES * FAULT_LINE_PITCH + 4)
    draw.rounded_rectangle((0, top, FAULT_PANEL_W - 1, bottom), radius=10, fill=(23, 27, 34, 255))
    draw.rounded_rectangle((9, top + 12, 13, bottom - 12), radius=2, fill=(98, 152, 197, 255))
    divider = (FAULT_LEFT_X + FAULT_LEFT_W + FAULT_RIGHT_X) // 2 - FAULT_PANEL_X
    draw.rectangle((divider, top + 10, divider + 1, bottom - 10), fill=(48, 57, 68, 255))
    return image


def fault_app():
    """MCodes (src/mcodes.cpp).
    Page 100 "MCodes": the menu - Fault Codes, Battery & service, Exhaust flap. It stays positioned (not
    left as an iDrive list): an unpositioned root page squeezes its *children* into the list's preview
    pane (CRhmiActivityBase's "weak"/forPreview parent relationship - see ID6_PLUGIN_DEVELOPMENT_NOTES.md),
    which is what once clipped the Exhaust Flap page's tiles.
    Page 101 "Fault Codes": a header line over six text lines in two columns (each fault: code, then
    status, on the left; its description word-wrapped on the right, so long official titles are not cut
    off) on fault_panel()'s art, with "Read Fault Codes", "Clear Fault Codes" and "Next page" below
    (Next page wraps round; Previous page is in OPTION too). Page 102 (Clear, from page 101) is a
    confirmation list.
    Pages 103 (Battery & service) and 104 (Exhaust flap) are unchanged.
    Text lines are Richtext models the app fills in from its own tick. Image IDs 57000+ are MCodes' own."""
    name="MCodes"
    doc, actions, models, states, page = entry(name,"MCodes",218,200,100,images=True)
    # 50 header, 84-89 code/status column, 90-95 description column, 70/74/75 clear page, 71-73 battery,
    # 77/78 flap
    for model in [50,70,71,72,73,74,75,77,78,79]+list(range(84,96)):   # 79: the wheel button's state
        ET.SubElement(models,"raDataModel",id=str(model),modelType="Richtext")
    ET.SubElement(models,"imageIdModel",id="80",imageId="57010")   # flap tiles, "Disabled" Active
    ET.SubElement(models,"imageIdModel",id="81",imageId="57002")   # invisible button image
    ET.SubElement(models,"imageIdModel",id="82",imageId=str(FAULT_PANEL))
    for action in list(range(21,30))+[34,35]:   # 34: the wheel button, 35: opens with revs
        ET.SubElement(actions,"raAction",id=str(action))
    for action, target in ((30,101),(31,102),(32,103),(33,104)):
        ET.SubElement(actions,"hmiAction",id=str(action),target=str(target))

    def label(group, identifier, model):
        ET.SubElement(group,"label",id=str(identifier),model=str(model))

    # Page 100: the menu.
    content=ET.SubElement(page,"components")
    for i,(identifier,act,text) in enumerate(((400,30,"Engine Fault Codes"),(403,32,"Battery & service"),
                                              (404,33,"Exhaust flap"))):
        btn=ET.SubElement(content,"button",id=str(identifier),action=str(act),text=text)
        position(btn,40,60+i*68,460,56)

    # Page 101: Fault Codes.
    codes=ET.SubElement(states,"hmiState",id="101",parentId="100",text="Engine Fault Codes")
    options=ET.SubElement(codes,"optionComponents")
    button(options,312,23,"Next page")
    button(options,313,24,"Previous page")
    button(options,314,31,"Clear fault codes...")
    button(options,316,29,"Read all modules")
    content=ET.SubElement(codes,"components")
    panel=ET.SubElement(content,"image",id="328",model="82")
    position(panel,FAULT_PANEL_X,FAULT_PANEL_Y,FAULT_PANEL_W,FAULT_PANEL_H)
    ET.SubElement(panel.find("properties"),"property",id="2",value="false")
    ET.SubElement(panel.find("properties"),"property",id="3",value="true")
    position(ET.SubElement(content,"label",id="320",model="50"),58,20,1067,55)
    for line in range(FAULT_LINES):
        y=FAULT_LINE_Y+line*FAULT_LINE_PITCH
        position(ET.SubElement(content,"label",id=str(321+line),model=str(84+line)),
                 FAULT_LEFT_X,y,FAULT_LEFT_W,FAULT_LINE_H)
        position(ET.SubElement(content,"label",id=str(330+line),model=str(90+line)),
                 FAULT_RIGHT_X,y,FAULT_RIGHT_W,FAULT_LINE_H)
    position(ET.SubElement(content,"button",id="310",action="21",text="Read Fault Codes"),49,370,400,52)
    position(ET.SubElement(content,"button",id="311",action="31",text="Clear Fault Codes"),465,370,400,52)
    position(ET.SubElement(content,"button",id="315",action="23",text="Next page"),881,370,244,52)

    # Page 102: confirm clearing, reached from page 101 (button or OPTION).
    clear=ET.SubElement(ET.SubElement(states,"hmiState",id="102",parentId="101",text="Clear engine fault codes?"),"components")
    button(clear,340,22,"Confirm clear fault codes")
    label(clear,350,74)
    label(clear,351,75)
    label(clear,352,70)

    battery=ET.SubElement(ET.SubElement(states,"hmiState",id="103",parentId="100",text="Battery & service"),"components")
    for i in range(3):
        label(battery,450+i,71+i)
    button(battery,455,25,"Read again")

    # Page 104: three tiles like MHDLive, invisible buttons on top.
    flap=ET.SubElement(ET.SubElement(states,"hmiState",id="104",parentId="100",text="Exhaust flap"),"components")
    size, gap = MAP_TILE, MAP_GAP
    strip_w=3*size+2*gap
    x=600-strip_w//2
    image=ET.SubElement(flap,"image",id="460",model="80")
    position(image,x,ROW_Y,strip_w,size)
    ET.SubElement(image.find("properties"),"property",id="2",value="false")
    ET.SubElement(image.find("properties"),"property",id="3",value="true")
    for i in range(3):
        tile_button=ET.SubElement(flap,"button",id=str(461+i),action=str(26+i),imageModel="81")
        position(tile_button,x+i*(size+gap),ROW_Y,size,size)
    position(ET.SubElement(flap,"label",id="464",model="77"),x,ROW_Y+size+20,strip_w,48)
    position(ET.SubElement(flap,"label",id="465",model="78"),x,ROW_Y+size+70,strip_w,48)

    preview.add(doc.find("pluginApp"),57020,"MCodes")
    save(doc,f"{name}.xml")

    font=ImageFont.truetype(str(__import__("system_fonts").FONTS/"arialbd.ttf"),26)
    small=ImageFont.truetype(str(__import__("system_fonts").FONTS/"arialbd.ttf"),16)

    def tile(text, active):
        image=Image.new("RGBA",(size,size))
        draw=ImageDraw.Draw(image)
        edge=size-1
        draw.rounded_rectangle((0,0,edge,edge),radius=10,fill="#1a2230",
                               outline="#ff5a1f" if active else "#3a4658",width=4 if active else 2)
        lines=text.split("\n")
        top=size//2-(len(lines)-1)*16-(12 if active else 0)
        for n,line in enumerate(lines):
            draw.text((size//2,top+n*32),line,font=font,anchor="mm",fill="#f0f4fb")
        if active:
            draw.rounded_rectangle((size//2-42,size-44,size//2+42,size-20),radius=12,fill="#ff5a1f")
            draw.text((size//2,size-32),"Active",font=small,anchor="mm",fill="#ffffff")
        return image

    labels=("Disabled\n(car)","Force\nOpen","Force\nClosed")
    def strip(active):
        image=Image.new("RGBA",(strip_w,size))
        for i,text in enumerate(labels):
            image.paste(tile(text,i==active),(i*(size+gap),0))
        return image

    def default_preview():
        image, draw = preview._canvas("MCodes")
        rows=("Fault Codes","Battery & service","Exhaust flap")
        for i,row in enumerate(rows):
            y=100+i*62
            draw.rounded_rectangle((40,y,509,y+48),radius=8,fill=preview.TRACK)
            draw.text((60,y+24),row,font=preview._font(24),anchor="lm",fill=preview.TEXT)
        return image

    with ZipFile(ROOT/f"{name}_ALL_Images.zip","w",ZIP_DEFLATED) as archive:
        images=[(57002,Image.new("RGBA",(1,1)))]+[(57010+mode,strip(mode)) for mode in range(3)]
        images.append((57020,preview.picture(name,default_preview)))
        images.append((FAULT_PANEL,fault_panel()))
        for identifier,image in images:
            archive.writestr(ZipInfo(f"{identifier}.png"),preview.png(image),ZIP_DEFLATED)


if __name__=="__main__":
    shift_app()
    map_app()
    fault_app()
