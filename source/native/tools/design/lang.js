// Picture words in other languages (app languages, 2026-12-22): export.html?...&lang=en,de,ru draws an app's look once
// per language and saves only the pictures with a word that some language translates (<code>__<App>_<Look>_<id>.png).
// Nothing in a look changes: a text is swapped where export.js turns it into letters. "en" gives the approved pictures
// again; tools/make_lang_themes.py checks them against the look's screen file. Translations: its /tr/<code>.
// Fit: a word may be as wide as the space it stands in (up to the next drawn edge, text, or the picture's box); a
// longer one is drawn smaller, down to SMALLEST of its size; then its shorter form (short_words.json) is tried, then narrower
// letters, down to NARROWEST; the report lists it when that is not enough.
const SMALLEST = .7, NARROWEST = .85, WALL = 16, OTHER = { ja: "Yu Gothic", "zh-Hans": "Microsoft YaHei" };
globalThis.LANG = (() => {
  const codes = Q.get("lang").split(","), tables = {}, plans = new Map(), report = [], shown = [];
  const boxes = {};   // redesign_parts.js: the English pictures' boxes
  let code = "", page = null, live = [], room = null, covered = {};
  const key = (t, box) => [code, t.s, t.x, t.y, t.z, t.w, t.f, t.a, box].join("|");
  const word = s => codes.some(c => tables[c]?.[s]);
  const ask = async (url, body) => (await fetch(url, { method: "POST", body: JSON.stringify(body) })).json();
  // kit.js fonts(): the font file inside the style, because a picture drawn from SVG cannot fetch it.
  async function add(u, css) {
    const a = new Uint8Array(await (await fetch(u)).arrayBuffer());
    let s = "";
    for (const c of a) s += String.fromCharCode(c);
    return css.replace(u, "data:font/woff2;base64," + btoa(s));
  }
  // kit.js loads each design font's plain letters; the others the language needs come from the same place.
  async function moreFonts() {
    let css = "";
    for (const one of Object.values(FONT)) for (const m of one.matchAll(/font-family:\s*'?([^;']+)'?/g)) covered[m[1]] ??= [[0x20, 0xFF], [0x131, 0x131], [0x152, 0x153], [0x2013, 0x2026]];
    for (const family of [...new Set([F.I, F.O].map(f => f.replace(/'/g, "")))]) {
      const w = [...new Set([...(FONT[family] || "").matchAll(/font-weight:\s*(\d+)/g)].map(m => +m[1]))].sort();
      const r = await fetch(`https://fonts.googleapis.com/css2?family=${family.replace(/ /g, "+")}${w.length ? ":wght@" + w.join(";") : ""}&display=swap`);
      if (!r.ok) continue;
      for (const b of (await r.text()).split("/*").slice(1)) {
        if (!/^\s*(latin-ext|cyrillic|greek) \*\//.test(b)) continue;
        const f = b.slice(b.indexOf("@")), u = f.match(/url\((.*?)\)/)[1];
        css += await add(u, f);
        for (const [, a, z] of f.matchAll(/U\+([0-9A-F]+)(?:-([0-9A-F]+))?/gi)) (covered[family] ??= []).push([parseInt(a, 16), parseInt(z || a, 16)]);
      }
    }
    const e = document.createElement("style"); e.textContent = css; document.head.append(e);
    await Promise.all([...document.fonts].map(f => f.load()));
    return css;
  }
  const has = (f, s) => { const r = covered[F[f].replace(/'/g, "")] || []; return [...s].every(c => r.some(([a, z]) => c.codePointAt(0) >= a && c.codePointAt(0) <= z)); };
  const wide = t => { M.font = `${t.w} ${t.z}px ${F[t.f]}`; return M.measureText(t.s).width; };
  const boxOf = t => { const l = lay(t, t.s); return [l.x0, t.y - .8 * t.z, l.x0 + l.w, t.y + .22 * t.z]; };
  // The free space beside a text: [left, right], seen in the picture itself without its letters, on the page behind it.
  async function space(p, t, box, own) {
    const [x0, y0, x1, y1] = boxOf(t);
    const body = (own ? "" : page.bg + page.st) + p.bg + p.st;
    if (!plans.has(body)) plans.set(body, (await raster(body, (own ? "" : page.defs) + p.defs, true)).getContext("2d").getImageData(0, 0, 1280, 480).data);
    const px = plans.get(body), top = Math.max(0, Math.round(y0)), bot = Math.min(479, Math.round(t.y));
    const edge = (x, d) => { for (let y = top; y <= bot; y++) { const a = 4 * (y * 1280 + x), b = a + 4 * d; for (let c = 0; c < 4; c++) if (Math.abs(px[a + c] - px[b + c]) > WALL) return true; } return false; };
    let left = Math.max(1, Math.floor(x0)), right = Math.min(1278, Math.ceil(x1));
    while (left > Math.max(1, box[0]) && !edge(left, -1)) left--;
    while (right < Math.min(1278, box[0] + box[2]) && !edge(right, 1)) right++;
    left += 5; right -= 5;
    for (const b of [...(own ? [] : page.tx.map(boxOf)), ...p.tx.filter(o => o !== t).map(boxOf), ...live]) {
      if (b[3] <= y0 || b[1] >= y1) continue;
      if (b[0] >= x1 - 2) right = Math.min(right, b[0] - 8); else if (b[2] <= x0 + 2) left = Math.max(left, b[2] + 8);
    }
    return [left, right];
  }
  return {
    get measuring() { return code === ""; },
    async phases(look, app) {
      Object.assign(this, { fonts: "", app, look });
      return ["", ...codes];
    },
    async begin(c, out) {
      if (c && !code) {   // the first drawing round showed every text: ask for its translations
        live = out.texts.map(([, x, y, w, id]) => { const z = out.sizes[id] || 20; return [x, y - .8 * z, x + w, y + .22 * z]; });
        for (const k of codes) tables[k] = await ask("/tr/" + k, [...new Set(shown)]);
        this.fonts = await moreFonts();
      }
      code = c;
      log(c ? `language ${c}` : "reading the texts");
    },
    see(p, box, layers) { shown.push(...p.tx.map(t => t.s)); if (!page && layers === "page" && box[2] === 1280 && box[3] === 480) page = { ...p, tx: [...p.tx] }; },
    words: p => p.tx.some(t => word(t.s)),
    prefix: () => code + "__",
    // own: p is the whole page already (else the page's picture is behind it)
    async plan(p, box, own = page && p.page === page.page) {
      if (!code) return this.see(p, box, "");
      for (const t of p.tx) {
        const s = tables[code][t.s];
        if (!s || plans.has(key(t, box))) continue;
        const before = wide(t), [left, right] = await space(p, t, box, own);
        const l = boxOf(t), mid = (l[0] + l[2]) / 2;
        const most = Math.max(before, t.a === "r" ? l[2] - left : t.a === "m" ? 2 * Math.min(mid - left, right - mid) : right - l[0]);
        const tries = s.map(s => {
          const n = { ...t, s };
          if (!has(t.f, s)) { F.other = `'${OTHER[code] || "Segoe UI"}'`; n.f = "other"; n.w = Math.max(600, t.w); if (OTHER[code]) n.z = Math.round(t.z * .86); }   // their letters fill the whole line height: drawn a little smaller so they clear what sits above a label (Brass: the M stripes)   // their regular weights are too thin beside the design's letters
          while (wide(n) > most && n.z > Math.ceil(SMALLEST * t.z)) n.z--;
          return n;
        });
        const over = n => wide(n) / most, n = tries.find(n => over(n) <= 1.07) || tries.sort((a, b) => over(a) - over(b))[0];
        if (over(n) > 1) n.fit = Math.max(most, NARROWEST * wide(n));   // a little too long: its letters are drawn narrower
        const w = n.fit || wide(n);
        report.push({ app: this.app, look: this.look, nom: !!window.NOM, code, english: t.s, translation: n.s, size: n.z, original_size: t.z, width: Math.round(w), limit: Math.round(most), fits: w <= most + .5 });
        plans.set(key(t, box), n);
      }
      room = box;
    },
    box(id, all) { if (all) boxes[code + id] = all; return code === "en" ? null : boxes["en" + id]; },
    text(t) { const n = code && plans.get(key(t, room)); return n ? { ...n, c: t.c } : t; },   // the lit label is the same word in another colour
    async canvas(id, canvas, x, y) {   // a picture that starts at x, y from its place, also left of or above it
      await save(`${code}__${this.app}_${this.look}${window.NOM ? "_noM" : ""}_${id}.png?x=${x}&y=${y}`, await png(canvas));
    },
    finish: () => ask("/report", report),
  };
})();
