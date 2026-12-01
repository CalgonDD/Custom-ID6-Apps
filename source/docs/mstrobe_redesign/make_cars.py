"""MStrobe mockup car diagrams: the owner's F22 M240i coupe (M Sport), front and rear, blueprint line art.
(The earlier wide F8x/G-series drawing is kept as make_cars_v3_widecar.py.txt.)

One source for both outputs:
  python make_cars.py preview   -> cars_preview.png (lamps off, then lamps on), rendered with PyMuPDF
  python make_cars.py html      -> mstrobe_redesign_mockup.html (v3), the cars embedded inline

Lamp groups carry ids lampFL/lampFR/lampRL/lampRR and class "lamp head|tail" for the mockup's script.
Presentation attributes give the off look; the page's CSS (.lamp.on ...) overrides them when lit.
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LINE, DETAIL, DARK = "#8C8C8C", "#5C6066", "#0B0D10"
W, H, CX = 560, 244, 280


def mirror_x(x):
    return W - x


def p(d, stroke=LINE, width=1.5, fill="none", extra=""):
    return f'<path d="{d}" stroke="{stroke}" stroke-width="{width}" fill="{fill}" stroke-linejoin="round" stroke-linecap="round" {extra}/>'


def mirror_path(d):
    """Mirror an absolute-coordinate path (M/L/Q/C/Z with x,y pairs) around the centre line."""
    out, tokens = [], d.replace(",", " ").split()
    i = 0
    while i < len(tokens):
        t = tokens[i]
        if t.isalpha():
            out.append(t)
            i += 1
            continue
        x, y = float(tokens[i]), float(tokens[i + 1])
        out.append(f"{mirror_x(x):g} {y:g}")
        i += 2
    return " ".join(out)


def both(d, **kw):
    return p(d, **kw) + p(mirror_path(d), **kw)


def ground(y):
    return (f'<ellipse cx="{CX}" cy="{y}" rx="220" ry="12" fill="#FFFFFF" fill-opacity="0.05"/>'
            f'<ellipse cx="{CX}" cy="{y}" rx="150" ry="6" fill="#FFFFFF" fill-opacity="0.05"/>')


def tyre(x, y, w=42, h=24):
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="5" fill="{DARK}" stroke="{LINE}" stroke-width="1.5"/>'
            f'<line x1="{x + 6}" y1="{y + 8}" x2="{x + w - 6}" y2="{y + 8}" stroke="{DETAIL}" stroke-width="1"/>'
            f'<line x1="{x + 6}" y1="{y + 15}" x2="{x + w - 6}" y2="{y + 15}" stroke="{DETAIL}" stroke-width="1"/>')


def front(lit=False):
    """F22 M240i, M Sport, from the owner's photos (2026-11-18)."""
    ring = "#FFFFFF" if lit else LINE
    s = [ground(214), tyre(122, 192, 36, 22), tyre(W - 122 - 36, 192, 36, 22)]
    # Compact coupe: narrower body, taller glasshouse than a supercar.
    s.append(p("M 230 48 Q 222 48 216 54 L 184 98 C 162 101 140 106 126 114 L 113 124 Q 107 130 107 142 "
               "L 108 184 Q 109 196 124 198 L 436 198 Q 451 196 452 184 L 453 142 Q 453 130 447 124 "
               "L 434 114 C 420 106 398 101 376 98 L 344 54 Q 338 48 330 48 Z", fill=DARK))
    s.append(p("M 232 52 L 328 52 L 368 95 L 192 95 Z", stroke=DETAIL, width=1.2))          # windscreen
    s.append(both("M 184 98 L 162 93 Q 151 93 151 101 L 154 108 L 175 106 Z", width=1.2,
                  fill=DARK))                                                             # gloss black mirrors
    s.append(p("M 126 114 Q 280 104 434 114", stroke=DETAIL, width=1.2))                  # bonnet shut line
    s.append(both("M 252 116 Q 247 106 240 99", stroke="#3A3F45", width=0.9))            # bonnet creases
    s.append(f'<circle cx="{CX}" cy="110" r="5" fill="none" stroke="{LINE}" stroke-width="1.2"/>')
    # Kidneys: gloss black, angled top-outer corner, vertical slats.
    surround = "M 279 114 L 256 116 L 246 124 L 246 145 Q 246 153 254 153 L 272 153 Q 279 153 279 146 Z"
    kidney = "M 276 117 L 258 119 L 250 126 L 250 143 Q 250 149 256 149 L 271 149 Q 276 149 276 144 Z"
    s.append(both(surround, width=1.5))
    s.append(both(kidney, stroke=DETAIL, width=1, fill="#050607"))
    for x in (255, 260, 265, 270):
        s.append(both(f"M {x} {123 if x < 258 else 120} L {x} 146", stroke=DETAIL, width=1))
    # Headlights (the car's right on the picture's left): tall rounded outer end sweeping up, the inner
    # end tucking down toward the kidney; LED eyebrow; two corona rings - the only part that lights.
    housing = ("M 116 122 Q 118 114 130 113 L 176 114 Q 214 118 240 126 L 244 129 L 238 134 "
               "Q 220 138 196 140 L 150 143 Q 126 144 118 136 Z")
    for lamp_id, mirror in (("lampFR", False), ("lampFL", True)):
        m = mirror_path if mirror else (lambda d: d)
        rings = [(146, 128, 10.5), (184, 130, 9)]
        if mirror:
            rings = [(mirror_x(x), y, r) for x, y, r in rings]
        s.append(f'<g id="{lamp_id}" class="lamp head">')
        s.append(p(m(housing)))
        s.append(p(m("M 130 117 Q 190 118 236 127"), stroke=DETAIL, width=1))          # LED eyebrow
        for x, y, r in rings:
            s.append(f'<circle class="ring" cx="{x}" cy="{y}" r="{r}" fill="none" stroke="{ring}" stroke-width="2"/>')
            s.append(f'<circle cx="{x}" cy="{y}" r="3" fill="none" stroke="{DETAIL}" stroke-width="1"/>')
        s.append('</g>')
    # M Sport bumper: plate above a wide centre intake, squarish outer intakes with two bars, lip splitter.
    s.append(f'<rect x="246" y="154" width="68" height="14" rx="2" fill="none" stroke="{LINE}" stroke-width="1.2"/>')
    s.append(p("M 196 172 L 364 172 L 372 186 L 188 186 Z"))
    s.append(p("M 194 179 L 366 179", stroke=DETAIL, width=1))
    s.append(both("M 120 156 L 168 158 L 178 182 L 130 184 Q 118 183 117 172 Z"))
    s.append(both("M 121 165 L 171 166", stroke=DETAIL, width=1))
    s.append(both("M 124 174 L 175 175", stroke=DETAIL, width=1))
    s.append(p("M 124 199 Q 280 204 436 199", width=2))                                    # gloss black lip
    s.append(both("M 124 199 L 114 194", width=1.5))                                       # lip winglets
    return "".join(s)


def rear(lit=False):
    """F22 M240i rear, from the owner's photos (2026-11-18)."""
    tube = "#E4002B" if lit else LINE
    s = [ground(214), tyre(118, 194, 36, 20), tyre(W - 118 - 36, 194, 36, 20)]
    s.append(p("M 232 52 Q 224 52 218 58 L 188 98 C 164 102 138 108 122 118 L 109 128 Q 103 134 103 148 "
               "L 104 184 Q 105 198 120 200 L 440 200 Q 455 198 456 184 L 457 148 Q 457 134 451 128 "
               "L 438 118 C 422 108 396 102 372 98 L 342 58 Q 336 52 328 52 Z", fill=DARK))
    s.append(p("M 234 56 L 326 56 L 362 94 L 198 94 Z", stroke=DETAIL, width=1.2))         # rear window
    s.append(p("M 184 102 Q 280 95 376 102 L 370 109 Q 280 102 190 109 Z", fill="#050607"))  # duckbill spoiler
    s.append(both("M 212 111 L 218 150", stroke=DETAIL, width=1.2))                       # boot shut lines
    s.append(p("M 218 150 L 342 150", stroke=DETAIL, width=1.2))
    s.append(f'<circle cx="{CX}" cy="117" r="5" fill="none" stroke="{LINE}" stroke-width="1.2"/>')
    s.append(f'<rect x="248" y="128" width="64" height="15" rx="2" fill="none" stroke="{LINE}" stroke-width="1.2"/>')
    # L-shaped taillights wrapping the corners; only the inner L tubes light, as on the real car at night.
    housing = ("M 112 128 Q 112 122 120 121 L 206 112 Q 214 112 213 120 L 211 128 L 160 134 Q 146 136 140 146 "
               "L 136 152 Q 132 156 124 156 L 116 156 Q 110 155 110 148 Z")
    tubes = ["M 120 150 L 124 133 Q 126 128 133 127 L 204 118", "M 129 151 L 133 139 Q 136 134 143 133 L 200 126"]
    for lamp_id, mirror in (("lampRL", False), ("lampRR", True)):
        m = mirror_path if mirror else (lambda d: d)
        s.append(f'<g id="{lamp_id}" class="lamp tail">')
        s.append(p(m(housing)))
        for t in tubes:
            s.append(p(m(t), stroke=tube, width=2.2, extra='class="tube"'))
        s.append('</g>')
    # Bumper with red reflectors, black finned diffuser, one round black tip at each end.
    s.append(p("M 106 164 Q 280 158 454 164", stroke=DETAIL, width=1.2))
    s.append(both("M 116 172 L 142 171", stroke=LINE, width=2.5))
    s.append(p("M 178 182 L 382 182 L 390 200 L 170 200 Z", fill="#050607"))
    for x in (212, 234, 256, 304, 326, 348):
        s.append(p(f"M {x} 182 L {x - 3} 200", stroke=DETAIL, width=1.2))
    for x in (156, W - 156):
        s.append(f'<circle cx="{x}" cy="191" r="8.5" fill="#050607" stroke="{LINE}" stroke-width="1.5"/>')
        s.append(f'<circle cx="{x}" cy="191" r="5" fill="none" stroke="{DETAIL}" stroke-width="1"/>')
    return "".join(s)


def svg(body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">{body}</svg>'


def preview():
    import fitz
    tiles = [front(False), rear(False), front(True), rear(True)]
    pngs = []
    for body in tiles:
        doc = fitz.open(stream=svg(f'<rect width="{W}" height="{H}" fill="#121417"/>' + body).encode(), filetype="svg")
        pngs.append(doc[0].get_pixmap(matrix=fitz.Matrix(1.6, 1.6)))
    from PIL import Image
    ims = [Image.frombytes("RGB", (pm.width, pm.height), pm.samples) for pm in pngs]
    tw, th = ims[0].size
    sheet = Image.new("RGB", (tw * 2 + 10, th * 2 + 10), (40, 40, 40))
    for i, im in enumerate(ims):
        sheet.paste(im, ((i % 2) * (tw + 10), (i // 2) * (th + 10)))
    out = HERE / "cars_preview.png"
    sheet.save(out)
    print("wrote", out)


def side_tags(left_x, right_x, left_text, right_text):
    return (f'<text x="{left_x}" y="236" text-anchor="middle" class="sideTag">{left_text}</text>'
            f'<text x="{right_x}" y="236" text-anchor="middle" class="sideTag">{right_text}</text>')


CSS = """
  :root {
    --page: #050607; --ink: #FFFFFF; --ink2: #A3A9B0; --ink3: #626870;
    --line: #2A2F36; --orange: #F28C00; --red: #E4002B; --white: #FFFFFF;
  }
  html, body { height: 100%; margin: 0; background: #000; }
  body { display: flex; align-items: center; justify-content: center;
    font-family: Arial, Helvetica, sans-serif; -webkit-font-smoothing: antialiased; }
  #stage { width: 1280px; height: 480px; transform-origin: center; position: relative; overflow: hidden; color: var(--ink);
    background: radial-gradient(1100px 420px at 50% 30%, #0E1114 0%, var(--page) 70%); }
  /* Soft-touch dashboard material: a very subtle radial falloff and a 1px top highlight. */
  .panel { border-radius: 6px; border: 1px solid var(--line);
    background: radial-gradient(ellipse 80% 90% at 50% 0%, #1A1E23 0%, #111417 55%, #0D0F12 100%);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, .07); }
  .cap { letter-spacing: .1em; text-transform: uppercase; }
  .btn { position: relative; height: 84px; border-radius: 6px; color: var(--ink); outline: none;
    border: 1px solid #2C3138;
    background: radial-gradient(ellipse 90% 120% at 50% 0%, #22262C 0%, #181B1F 60%, #141619 100%);
    box-shadow: inset 0 1px 0 rgba(255, 255, 255, .06); }
  .btn .label { font-weight: 700; font-size: 20px; letter-spacing: .06em; }
  .btn.side .label { font-size: 24px; letter-spacing: 0; }
  .btn .bar { position: absolute; left: 16px; right: 16px; bottom: 9px; height: 3px; border-radius: 2px; background: #262A30; }
  /* Focus = the rotary dial's target: crisp BMW orange frame, pressed-in inner shadow. */
  .btn.focus { border-color: var(--orange);
    box-shadow: inset 0 0 0 2px var(--orange), inset 0 3px 10px rgba(0, 0, 0, .75), inset 0 0 18px rgba(0, 0, 0, .55);
    background: radial-gradient(ellipse 90% 120% at 50% 0%, #1E2227 0%, #15181B 70%); }
  /* Active = playing: a static LED strip with a 2-3px micro-glow. */
  .btn.active.front .bar { background: var(--white); box-shadow: 0 0 2px #fff, 0 0 5px rgba(255, 255, 255, .55); }
  .btn.active.rear .bar  { background: var(--red);   box-shadow: 0 0 2px var(--red), 0 0 5px rgba(228, 0, 43, .6); }
  .btn.active.all .bar   { background: var(--orange); box-shadow: 0 0 2px var(--orange), 0 0 5px rgba(242, 140, 0, .6); }
  .group { display: flex; gap: 4px; padding: 4px; border-radius: 8px; border: 1px solid #1D2126;
    background: rgba(255, 255, 255, .015); }
  /* Cars (F22 M240i): blueprint line art. Lit = only the corona rings (front) or the L tubes (rear),
     like the real car at night; the housings stay outlines. A very small glow, no fills. */
  .lamp.on.head .ring { stroke: var(--white); stroke-width: 2.6; filter: drop-shadow(0 0 1.5px rgba(255, 255, 255, .9)); }
  .lamp.on.tail .tube { stroke: var(--red); stroke-width: 2.8; filter: drop-shadow(0 0 1.5px rgba(228, 0, 43, .95)); }
  .lamp.on .ring, .lamp.on .tube { animation: blink .5s steps(1, end) infinite; }
  @keyframes blink { 50% { opacity: .2 } }
  .sideTag { font-size: 12px; fill: var(--ink2); font-weight: 700; letter-spacing: .12em; font-family: Arial, sans-serif; }
"""


def html():
    import re
    v2 = (HERE / "mstrobe_redesign_mockup_v2_flat.html").read_text(encoding="utf-8")
    script = re.search(r"<script>\n(.*?)</script>", v2, re.S).group(1)
    row = re.search(r'(  <!-- Status line -->.*?)\n</div>\n\n<script>', v2, re.S).group(1)
    row = row.replace("(same grouping and order as v1)", "(same grouping and order as v1/v2)")
    front_svg = (f'<svg viewBox="0 0 {W} {H}" class="absolute inset-0 h-full w-full">'
                 + front() + side_tags(165, mirror_x(165), "R", "L") + "</svg>")
    rear_svg = (f'<svg viewBox="0 0 {W} {H}" class="absolute inset-0 h-full w-full">'
                + rear() + side_tags(160, mirror_x(160), "L", "R") + "</svg>")
    page = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>MStrobe Premium Mockup</title>
<!--
  MStrobe redesign v3: "modern premium OEM" (visual reference; not the car build).
  Generated by make_cars.py ("python make_cars.py html"); edit the generator, not this file.
  Earlier versions: v1 glass/neon (mstrobe_redesign_mockup_v1_glass.html), v2 flat matte
  (mstrobe_redesign_mockup_v2_flat.html). Layout, button grouping and the dial script are unchanged.
  Canvas: the iDrive page area, 1280 x 480, scaled to fit the window. Rotary simulation: Left/Right
  arrow keys or the mouse wheel move the focus; Enter or Space presses; clicking also works.
  Design spec: DESIGN.md.
-->
<script src="https://cdn.tailwindcss.com/3.4.1"></script>
<style>{CSS}</style>
</head>
<body>
<div id="stage">
  <!-- Top half: the two cars -->
  <div class="absolute left-[52px] top-[20px] flex w-[1176px] gap-[12px]">
    <div class="panel relative h-[248px] flex-1">
      <div class="cap absolute left-4 top-3 text-[13px] font-bold text-[var(--ink2)]">Front</div>
      {front_svg}
    </div>
    <div class="panel relative h-[248px] flex-1">
      <div class="cap absolute left-4 top-3 text-[13px] font-bold text-[var(--ink2)]">Rear</div>
      {rear_svg}
    </div>
  </div>

{row}
</div>

<script>
{script}</script>
</body>
</html>
"""
    out = HERE / "mstrobe_redesign_mockup.html"
    out.write_text(page, encoding="utf-8")
    print("wrote", out)


if __name__ == "__main__":
    {"preview": preview, "html": html}.get(sys.argv[1] if len(sys.argv) > 1 else "preview", preview)()
