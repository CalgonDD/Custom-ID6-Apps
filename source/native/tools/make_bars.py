"""Generate shared, compact bar frames and the MBoost RHMI screens."""
from io import BytesIO
from pathlib import Path
from xml.etree import ElementTree as ET
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

from PIL import Image, ImageDraw, ImageFont

import preview

ROOT = Path(__file__).resolve().parents[1]
# Units are emitted as C string literals. The HMI renders model text as
# Latin-1 (UTF-8 \302\260 showed on the car as "A-circumflex + degree"), so the
# degree sign is the single Latin-1 byte \260. Temperatures are shown in Celsius.
DEG_C = r'\260C'
BARS = (
    ('Boost', 'psi', 0, 35), ('AFR', '', 9, 19), ('Timing', 'deg', -20, 50),
    ('Intake air', DEG_C, -20, 100), ('Transmission', DEG_C, 0, 150),
    ('Rail pressure', 'psi', 0, 250), ('Oil pressure', 'psi', 0, 8), ('Coolant', DEG_C, 0, 130),
    ('Ethanol', '%', 0, 100),
)
COLORS = (
    ('BMW Orange', '#ff4f1a'), ('Blue', '#58ceff'), ('Green', '#6cdb93'), ('White', '#e2eaf0'),
    ('Purple', '#ad72ff'), ('Pink', '#ff6cba'), ('Cyan', '#20f1e6'), ('Red', '#ff4545'),
)
# One swatch per gauge in Multicolor mode, so BARS and MULTICOLOR must stay
# the same length - this assert catches a future BARS entry added without one.
MULTICOLOR = ('#58ceff', '#5de0bf', '#cbacff', '#ffbe70',
              '#6cdb93', '#60c5ff', '#ffb76a', '#6fd9ba', '#ffd166')
assert len(MULTICOLOR) == len(BARS)
THEMES = tuple(name for name, _ in COLORS) + ('Multicolor',)
STEPS, FIRST = 32, 55000
# Ethanol is a visually distinct accent bar (the earlier
# layout, packages/dashboard.zip), drawn vertically with its own coarser
# palette range so it never collides with the 55000-series horizontal art.
ETHANOL_STEPS, ETHANOL_FIRST = 20, 56100
PREVIEW_IMAGE = 55600  # hover preview picture (free: bars use 55000-55512)
# Gauge names, drawn once into one transparent picture under the gauges (model NAMES_MODEL keeps its XML
# default forever, so it costs no screen write). Each gauge's text label then holds only its value, so
# nothing is cut off: "Transmission   45.0 C" in one 216 px label was clipped on the car (2026-11-18).
NAMES_IMAGE, NAMES_MODEL, NAMES_COMPONENT = 55700, 70, 230
NAMES_SIZE = (1210, 420)
NAME_FONT_SIZE = 32   # a caption a little smaller than the HMI's label text (Arial ~38 on the car's photos)
NAME_COLOR = (196, 206, 216, 255)

def add_props(component, x, y, w, h, image=False):
    props = ET.SubElement(component, 'properties')
    for prop, value in [(20,x), (21,y), (9,w), (10,h)] + ([(2,'false'),(3,'true')] if image else []):
        ET.SubElement(props, 'property', id=str(prop), value=str(value))

def label(parent, identifier, model):
    return ET.SubElement(parent, 'label', id=str(identifier), model=str(model))

def button(parent, identifier, action, text):
    ET.SubElement(parent,'button',id=str(identifier),action=str(action),text=text)

def build_assets():
    with ZipFile(ROOT/'plugin/MBoost_ALL_Images.zip','w', compression=ZIP_DEFLATED) as archive:
        for color, fill in enumerate(tuple(fill for _, fill in COLORS) + MULTICOLOR):
            for step in range(STEPS+1):
                if color and not step:
                    continue
                image = Image.new('RGBA',(240,12))
                draw = ImageDraw.Draw(image)
                draw.rounded_rectangle((0,0,239,11),radius=4,fill='#263342')
                if step:
                    width = max(6, round(240*step/STEPS))
                    draw.rounded_rectangle((0,0,width-1,11),radius=4,fill=fill)
                data = BytesIO()
                image.save(data,format='PNG',optimize=True)
                identifier = FIRST+color*STEPS+step
                archive.writestr(ZipInfo(f'{identifier}.png'),data.getvalue(),ZIP_DEFLATED)
            # Same palette blocks, drawn as a vertical tank-style accent bar
            # (fills from the bottom) for the Ethanol gauge's own image range.
            for step in range(ETHANOL_STEPS+1):
                if color and not step:
                    continue
                image = Image.new('RGBA',(40,250))
                draw = ImageDraw.Draw(image)
                draw.rounded_rectangle((0,0,39,249),radius=4,fill='#242b36')
                if step:
                    height = max(6, round(250*step/ETHANOL_STEPS))
                    draw.rounded_rectangle((0,250-height,39,249),radius=4,fill=fill)
                data = BytesIO()
                image.save(data,format='PNG',optimize=True)
                identifier = ETHANOL_FIRST+color*ETHANOL_STEPS+step
                archive.writestr(ZipInfo(f'{identifier}.png'),data.getvalue(),ZIP_DEFLATED)

def name_font():
    for folder in (Path('C:/Windows/Fonts'), Path('/System/Library/Fonts/Supplemental')):
        for name in ('arial.ttf', 'Arial.ttf'):
            if (folder/name).is_file():
                return ImageFont.truetype(str(folder/name), NAME_FONT_SIZE)
    return ImageFont.truetype('DejaVuSans.ttf', NAME_FONT_SIZE)

def names_picture(places):
    """The gauge names at their places [(name, x, y)], top-left of each name's text."""
    image = Image.new('RGBA', NAMES_SIZE, (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    font = name_font()
    for name, x, y in places:
        draw.text((x, y), name, font=font, fill=NAME_COLOR)
    data = BytesIO()
    image.save(data, format='PNG', optimize=True)
    return data.getvalue()

def main():
    root = ET.Element('pluginApps')
    app = ET.SubElement(root,'pluginApp',applicationType='VehicleInformation',applicationWeight='219',text='MBoost')
    entry = ET.SubElement(app,'entryButton',id='1',action='10')
    ET.SubElement(ET.SubElement(entry,'properties'),'property',id='23',value='2')
    actions = ET.SubElement(app,'actions')
    for identifier, target in ((10,100),(31,104)):
        ET.SubElement(actions,'hmiAction',id=str(identifier),target=str(target))
    for identifier in range(40,40+len(THEMES)):
        ET.SubElement(actions,'raAction',id=str(identifier))
    for identifier in (49,50):
        ET.SubElement(actions,'raAction',id=str(identifier))
    models = ET.SubElement(app,'models')
    states = ET.SubElement(app,'hmiStates')
    gauges = ET.SubElement(states,'hmiState',id='100',text='MBoost')
    options = ET.SubElement(gauges,'optionComponents')
    button(options,33,31,'Gauge color')
    button(options,34,49,'Units: Metric')
    button(options,35,50,'Units: Imperial')
    content = ET.SubElement(gauges,'components')
    # The earlier layout: the 8 original gauges sit in a 4-column x 2-row grid of
    # short bars, each with its label above its own bar. Ethanol is not a 9th
    # grid cell - it's a separate, visually distinct vertical accent bar off
    # to the side, in its own image range (see ETHANOL_FIRST/ETHANOL_STEPS).
    # Each gauge: its name (in the names picture), its value label under that, then its bar.
    COLS, COL_PITCH, ROW_PITCH = 4, 258, 208
    BAR_W, BAR_H, LABEL_W, LABEL_H = 210, 15, 250, 46
    BAR_X0, BAR_Y0, LABEL_DY, NAME_DY = 39, 153, -52, -96
    ETHANOL_BAR = (1106, 71, 40, 250)
    ETHANOL_NAME = (1063, 326)
    ETHANOL_LABEL = (1063, 368, 160, 46)   # "100.0 %" is 140 px
    ET.SubElement(models,'imageIdModel',id=str(NAMES_MODEL),imageId=str(NAMES_IMAGE))
    names = ET.SubElement(content,'image',id=str(NAMES_COMPONENT),model=str(NAMES_MODEL))
    add_props(names,0,0,NAMES_SIZE[0],NAMES_SIZE[1],True)
    places = []
    for i, (name, unit, lo, hi) in enumerate(BARS):
        ET.SubElement(models,'raDataModel',id=str(50+i),modelType='Richtext')
        ethanol = name == 'Ethanol'
        ET.SubElement(models,'imageIdModel',id=str(60+i),
                      imageId=str(ETHANOL_FIRST if ethanol else FIRST))
        bar = ET.SubElement(content,'image',id=str(200+i),model=str(60+i))
        reading = label(content,150+i,50+i)
        if ethanol:
            bx,by,bw,bh = ETHANOL_BAR
            lx,ly,lw,lh = ETHANOL_LABEL
            places.append((name,)+ETHANOL_NAME)
        else:
            col,row = i//2,i%2
            bx,by = BAR_X0+COL_PITCH*col,BAR_Y0+ROW_PITCH*row
            bw,bh,lw,lh = BAR_W,BAR_H,LABEL_W,LABEL_H
            lx,ly = bx,by+LABEL_DY
            places.append((name,bx,by+NAME_DY))
        add_props(bar,bx,by,bw,bh,True)
        add_props(reading,lx,ly,lw,lh)
    ET.SubElement(models,'raDataModel',id='110',modelType='Richtext')
    color_screen = ET.SubElement(states,'hmiState',id='104',parentId='100',text='Gauge color')
    content = ET.SubElement(color_screen,'components')
    label(content,389,110)
    for i,name in enumerate(THEMES):
        button(content,390+i,40+i,name)
    # Static hover preview (added last so existing state numbers do not move).
    preview.add(app,PREVIEW_IMAGE,'MBoost')
    ET.indent(root,space='  ')
    ET.ElementTree(root).write(ROOT/'plugin/MBoost.xml',encoding='utf-8',xml_declaration=True)
    scales = [f'    {{{lo}, {hi}, "{name}", "{unit}"}}' for name,unit,lo,hi in BARS]
    colors = ', '.join(f'"{name}"' for name in THEMES)
    (ROOT/'src/dial_scales.h').write_text(
        '// Generated by tools/make_bars.py.\n'
        f'static const unsigned kDialSteps = {STEPS};\n'
        f'static const unsigned kBarFirst = {FIRST};\n'
        f'static const unsigned kEthanolSteps = {ETHANOL_STEPS};\n'
        f'static const unsigned kEthanolFirst = {ETHANOL_FIRST};\n'
        f'static const unsigned kMulticolor = {len(COLORS)};\n'
        f'static const char *const kColorNames[] = {{{colors}}};\n'
        'static const struct DialScale { double minimum, maximum; const char *name, *unit; } kDialScales[] = {\n'
        + ',\n'.join(scales) + '\n};\n')
    build_assets()
    with ZipFile(ROOT/'plugin/MBoost_ALL_Images.zip','a',compression=ZIP_DEFLATED) as archive:
        picture=preview.picture('MBoost',lambda: preview.gauges([name for name,_,_,_ in BARS]))
        archive.writestr(ZipInfo(f'{PREVIEW_IMAGE}.png'),preview.png(picture),ZIP_DEFLATED)
        archive.writestr(ZipInfo(f'{NAMES_IMAGE}.png'),names_picture(places),ZIP_DEFLATED)

if __name__ == '__main__':
    main()
