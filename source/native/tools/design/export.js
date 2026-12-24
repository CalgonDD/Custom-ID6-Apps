// Design export (2026-12-20): draws one app's look with a design kit (kit.js + pages*.js, e.g.
// Previews/Clean_design_no_M_2026-12-20/source) and saves, through tools/design/serve.py:
//   <App>[_noM].json        the layout: components by model, default pictures, text labels and their styles
//   <App>[_noM]_<id>.png    every picture the app can show (whole page backgrounds, bar steps, words...)
//   <App>[_noM]_font<n>.png each text style's letters in a row of equal cells (the car draws text letter by letter)
// tools/make_design_pack.py turns that into the app's screen pack. What each app shows comes from apps/<App>.js,
// which knows the app's model ids and draws each picture with the design's own parts (tile, bar, head, L, T...).
const CODES = [...Array(95).keys()].map(i => i + 32).concat([0xB0]);   // what the car can draw: ASCII and the degree sign
globalThis.LANG = null;   // lang.js: only the pictures with words, once per language
const LOG = [];
const log = s => { LOG.push(s); document.getElementById("log").textContent = LOG.join("\n"); };

async function save(name, body) {
  const r = await fetch("/out/" + name, { method: "POST", body });
  if (!r.ok) throw new Error(`could not save ${name}: the export server answered ${r.status}`);
}

function textsSvg(list) {
  return list.map(t => {
    if (LANG) t = LANG.text(t);
    const l = lay(t, t.s);
    const x = t.live ? l.xs.map(v => v.toFixed(1)).join(" ") : (l.x0 + (t.fit ? (l.w - t.fit) * ({ m: .5, r: 1 }[t.a] || 0) : 0)).toFixed(1);
    return `<text x="${x}" y="${t.y}" font-family="${F[t.f]}" font-weight="${t.w}" font-size="${t.z}" fill="${t.c}" xml:space="preserve"${t.fit ? ` textLength="${t.fit.toFixed(1)}" lengthAdjust="spacingAndGlyphs"` : ""}>${esc(t.s)}</text>`;
  }).join("");
}

async function raster(body, defs, shapes = false) {
  const letters = body.includes("<text");
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="1280" height="480" viewBox="0 0 1280 480"><style>${!letters ? "" : typeof FONT === "object" ? Object.entries(FONT).filter(([k]) => k === F.I.replace(/'/g, "") || k === F.D).map(e => e[1]).join("") + (LANG ? LANG.fonts : "") : CSS}</style><defs>${defs}</defs>${body}</svg>`;
  const im = new Image();
  im.src = URL.createObjectURL(new Blob([svg], { type: "image/svg+xml" }));
  await im.decode();
  const c = document.createElement("canvas");
  c.width = 1280; c.height = 480;
  if (LANG?.measuring && !shapes) return c;
  const x = c.getContext("2d");
  for (let i = 0; i < (letters ? 2 : 1); i++) {   // the first draw can miss the embedded font
    if (letters) await new Promise(r => setTimeout(r, 120));
    x.clearRect(0, 0, 1280, 480);
    x.drawImage(im, 0, 0);
  }
  return c;
}

function crop(canvas, [x, y, w, h]) {
  const c = document.createElement("canvas");
  c.width = w; c.height = h;
  c.getContext("2d").drawImage(canvas, -x, -y);
  return c;
}

const png = canvas => new Promise(r => canvas.toBlob(r, "image/png"));

// One text style's letters: each in a cell of the same size, the pen at (px, py) (the baseline's left end).
// Digits get the widest digit's width, centred, as the design lays out its live values.
async function fontStrip(style, file) {
  const m = document.createElement("canvas").getContext("2d");
  m.font = `${style.w} ${style.z}px ${F[style.f || "I"]}`;
  const dw = Math.max(...[..."0123456789"].map(c => m.measureText(c).width));
  const glyphs = CODES.filter(c => !style.chars || style.chars.includes(String.fromCharCode(c))).map(code => {
    const ch = String.fromCharCode(code), w = m.measureText(ch).width, digit = /\d/.test(ch);
    return { code, ch, advance: Math.round(digit ? dw : w), shift: digit ? (dw - w) / 2 : 0 };
  });
  const px = style.z, py = 2 * style.z, cw = Math.max(...glyphs.map(g => g.advance)) + 2 * style.z, ch = 3 * style.z;
  const c = document.createElement("canvas");
  c.width = cw * glyphs.length; c.height = ch;
  const x = c.getContext("2d");
  x.font = m.font; x.fillStyle = style.c; x.textBaseline = "alphabetic";
  glyphs.forEach((g, i) => x.fillText(g.ch, i * cw + px + g.shift, py));
  await save(file, await png(c));
  return { file, cell: [cw, ch], pen: [px, py], glyphs: glyphs.map(g => [g.code, g.advance]) };
}

async function exportApp(app, look = "") {
  try {
    if (!DESIGN_APPS[app]) throw new Error(`no export plan for "${app}": add tools/design/apps/${app}.js`);
    log(`${app}${window.NOM ? " without M branding" : ""}: loading the design font (needs the internet)…`);
    await fonts();
    if (look) use(look);
    const name = () => (LANG ? LANG.prefix() : "") + app + (look ? "_" + look : "") + (window.NOM ? "_noM" : "");
    const out = { app, nom: window.NOM, background: C.bg, comps: [], defaults: {}, images: {}, texts: [], styles: {}, models: [] };
    const styleKeys = new Map();
    const X = {
      nom: window.NOM, spec: out,
      // A picture the app can show: draw(...) with the design's parts, kept inside box [x, y, w, h].
      // layers: "page" keeps the page's background too (whole pages); default only the lit parts and texts.
      async picture(id, box, draw, layers = "parts") {
        start(app, "p" + id);
        draw();
        const p = P;
        if (LANG) {
          LANG.see(p, box, layers);
          if (LANG.measuring || !LANG.words(p)) return;
          await LANG.plan(p, box);
        }
        const body = (layers === "page" ? `<g>${p.bg}</g>` : "") + `<g>${p.st}</g>` + textsSvg(p.tx) + (p.rings ? `<g>${p.rings}</g>` : "");
        await X.canvas(id, crop(await raster(body, p.defs), box));
      },
      async canvas(id, canvas) {
        if (LANG?.measuring) return;
        out.images[id] = `${name()}_${id}.png`;
        await save(out.images[id], await png(canvas));
        log(`  picture ${id}`);
      },
      blank(id) { out.images[id] = null; },
      comp(model, box, image) {
        out.comps.push([model, ...box]);
        if (image !== undefined) out.defaults[model] = image;
        if (!out.models.includes(model)) out.models.push(model);
      },
      // A text the app sends for `model`, drawn like the design's text t = {x, y (baseline), w, z, c, a: l|m|r}
      // inside a box `width` wide. alert = {c, model, image}: drawn in colour c while `model` shows picture `image`.
      text(model, t, width, alert) {
        const styleOf = (st) => {
          st = { ...st, w: typeof LK === "undefined" || !LK ? st.w : LK.w[st.w] };
          const key = [st.f || "I", st.w, st.z, st.c, st.chars || ""].join();
          if (!styleKeys.has(key)) styleKeys.set(key, { id: styleKeys.size + 1, style: st });
          return styleKeys.get(key).id;
        };
        const x = t.a === "r" ? t.x - width : t.a === "m" ? t.x - width / 2 : t.x;
        out.texts.push([model, Math.round(x), t.y, width, styleOf(t), { l: 0, m: 1, r: 2 }[t.a || "l"],
          alert ? [styleOf({ ...t, c: alert.c }), alert.model, alert.image] : null]);
        if (!out.models.includes(model)) out.models.push(model);
      },
      // A "last 8 seconds" graph the car draws in box [x, y, w, h] (src/dash_view.h): kind 0 follows image model `model`
      // through its pictures first..first+count-1 (value = picture % steps), kind 1 the number in text model `model`.
      // line "#RRGGBB", fill "#RRGGBBAA". A look that declares none exports as it always did.
      graph(model, kind, first, count, steps, box, line, fill) {
        (out.graphs = out.graphs || []).push([model, kind, first, count, steps, ...box.map(Math.round), line, fill]);
      },
    };
    if (LANG) {
      for (const code of await LANG.phases(look, app)) {
        out.sizes = Object.fromEntries([...styleKeys.values()].map(k => [k.id, k.style.z]));
        await LANG.begin(code, out);
        await DESIGN_APPS[app](X);
      }
      await LANG.finish();
      log(`done: ${Object.values(out.images).filter(f => f).length} pictures with words`);
      document.title = "Design export done";
      return;
    }
    await DESIGN_APPS[app](X);
    for (const { id, style } of styleKeys.values()) out.styles[id] = await fontStrip(style, `${name()}_font${id}.png`);
    await save(`${name()}.json`, JSON.stringify(out));
    log(`done: ${name()}.json, ${Object.keys(out.images).length} pictures, ${out.texts.length} texts, ${styleKeys.size} text styles`);
    document.title = "Design export done";
  } catch (e) {
    log(`FAILED: ${e.message || e}`);
    document.title = "Design export failed";
    throw e;
  }
}
