// Cuts a look's own screen (redesign.js) into the pictures its app switches. The app's state is drawn once per value; what
// is the same in every state goes in the page's picture, the rest in that value's picture. Model and picture numbers:
// apps/MLaunch.js, tools/make_mtools_fullscreen.py, tools/make_mhybrid.py, tools/make_savediag.py. MLaunch's export is a
// whole screen pack; the others' hold only the main page, tools/menu_look.py puts it in the app's pack.
const range = (n, f) => [...Array(n).keys()].map(f);
const inked = canvas => {   // the box of what is drawn: [x, y, w, h]
  const { width: W, height: H } = canvas, d = new Uint32Array(canvas.getContext("2d").getImageData(0, 0, W, H).data.buffer);
  let x0 = W, y0 = H, x1 = -1, y1 = -1;
  for (let y = 0, i = 0; y < H; y++) for (let x = 0; x < W; x++, i++) if (d[i] >>> 24) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; y1 = y; }
  return x1 < 0 ? null : [x0, y0, x1 - x0 + 1, y1 - y0 + 1];
};

async function redesigned(X, look, app) {
  const see = s => {
    const { page, parts, places } = REDESIGN.draw(look, app, s);
    const whole = v => v.replace(/url\(#(\w+)\)/g, (_, id) => page.defs.match(new RegExp(`id="${id}"(.*?)</(linear|radial)Gradient>`))[1]);
    const items = [...parts.map(v => ({ key: whole(v), svg: v })), ...page.tx.map(v => ({ key: JSON.stringify(v), tx: v, get svg() { return textsSvg([v]); } }))];
    return { page, places, items, keys: new Set(items.map(i => i.key)) };
  };
  const base = see({}), at = base.places, always = new Set(base.keys);
  const faded = (canvas, alpha) => {   // the same picture, faint (a thing that cannot be used now): mixed with the page's colour, as solid as it was
    if (!alpha) return canvas;
    const c = document.createElement("canvas");
    c.width = canvas.width; c.height = canvas.height;
    const x = c.getContext("2d"); x.drawImage(canvas, 0, 0);
    x.globalCompositeOperation = "source-atop"; x.globalAlpha = 1 - alpha; x.fillStyle = C.bg; x.fillRect(0, 0, c.width, c.height);
    return c;
  };
  // The pictures of one thing that changes: [[picture id, state]...]. Returns their shared box. faint: {picture id: alpha}.
  const pictures = async (list, rings, faint = {}) => {
    const seen = list.map(([id, s]) => [id, see(s)]), same = key => base.keys.has(key) && seen.every(([, v]) => v.keys.has(key));
    if (!rings) base.keys.forEach(k => same(k) || always.delete(k));
    if (LANG?.measuring) { seen.forEach(([, v]) => LANG.see(v.page, FULL, "page")); return FULL; }
    const cut = [], fixed = LANG?.box(list[0][0]);   // another language: the English pictures' place
    if (fixed) {
      for (const [id, v] of seen) {
        const own = v.items.filter(i => !same(i.key));
        if (!own.some(i => i.tx && LANG.words({ tx: [i.tx] }))) continue;
        await LANG.plan(v.page, FULL, true);
        const canvas = await raster(own.map(i => i.svg).join(""), v.page.defs), [x, y, w, h] = inked(canvas);
        await LANG.canvas(id, faded(crop(canvas, [x, y, w, h]), faint[id]), x - fixed[0], y - fixed[1]);   // a word may be longer than the English: the car draws the whole page each time
      }
      return fixed;
    }
    for (const [id, v] of seen) {
      const body = rings ? v.page.rings : v.items.filter(i => !same(i.key)).map(i => i.svg).join("");
      const canvas = body && await raster(body, v.page.defs), box = canvas && inked(canvas);
      cut.push([id, box, box && crop(canvas, box)]);
    }
    const boxes = cut.map(c => c[1]).filter(Boolean);
    if (!boxes.length) { list.forEach(([id]) => X.blank(id)); return null; }   // this look does not show it
    const x = Math.min(...boxes.map(b => b[0])), y = Math.min(...boxes.map(b => b[1]));
    const all = [x, y, Math.max(...boxes.map(b => b[0] + b[2])) - x, Math.max(...boxes.map(b => b[1] + b[3])) - y];
    LANG?.box(list[0][0], all);
    for (const [id, box, canvas] of cut) box ? await X.canvas(id, faded(crop(canvas, [x - box[0], y - box[1], all[2], all[3]]), faint[id])) : X.blank(id);
    return all;
  };
  const moved = ([x, y, w, h], from, to) => [Math.round(x + to.x - from.x), Math.round(y + to.y - from.y), w, h];
  const page = async (id, hole) => {   // last: `always` is known by then
    if (LANG) await LANG.plan(base.page, FULL, true);
    const canvas = await raster(`<g>${base.page.bg}</g>` + base.items.filter(i => always.has(i.key)).map(i => i.svg).join(""), base.page.defs);
    if (hole) {
      const x = canvas.getContext("2d");
      x.globalCompositeOperation = "destination-out"; x.drawImage(await raster(hole[0], ""), 0, 0);
      x.globalCompositeOperation = "source-over"; x.drawImage(await raster(hole[1], ""), 0, 0);
    }
    await X.canvas(id, canvas);
  };
  const put = (model, box, image) => box ? X.comp(model, box, image) : X.spec.gone.push(model);
  const text = (model, name, o) => at[name] ? X.text(model, { ...at[name], ...o }, at[name].width) : X.spec.gone.push(model);
  X.spec.gone = []; X.spec.first = [];

  if (app === "MLaunch") {
    X.comp(760, FULL, 58700);
    X.blank(58701);
    put(762, await pictures(range(5, n => [58710 + n, { light: n - 1 }])), 58710);
    put(763, await pictures(range(128, n => [58800 + n, { f: n % 32 / 31, colour: n >> 5 }])), 58800);
    put(764, await pictures(range(2, n => [58720 + n, { unit: n }])), 58720);
    put(765, await pictures(range(8, n => [58730 + n, { mode: n }])), 58730);
    put(766, await pictures(range(7, n => [58740 + n, { word: n }])), 58746);
    const n = at.time, zero = around(n.x, n.y, n.z, n.width, n.a);
    await X.picture(58750, zero, () => L(n.x, n.y, "0.00", { f: n.f, w: n.w, z: n.z, c: C.dim, a: n.a }));
    X.comp(767, zero, 58701);
    const SETS = [[0, 4, 1, 5], [6, 2, 7, 3]], from = ([x, y]) => ({ x, y });
    for (let k = 0; k < 4; k++) X.comp(770 + k, await pictures(range(4, v => [58760 + 8 * (v >> 1) + 2 * k + v % 2, { key: { at: k, mode: SETS[v >> 1][k], on: !!(v % 2) } }])), 58760 + 2 * k);
    const ringBox = await pictures([[58780, { focus: 0 }]], true);
    for (let k = 0; k < 4; k++) X.comp(780 + k, moved(ringBox, from(at.keys[0]), from(at.keys[k])), 58701);
    text(790, "time", { chars: DIGITS }); text(791, "time", { chars: DIGITS, c: C.amber }); text(792, "speed", { chars: DIGITS });
    if (at.graph && at.speed) X.graph(792, 1, 0, 0, 0, ...at.graph);
    for (let i = 0; i < 4; i++) text(793 + i, "run" + i);
    text(797, "split"); text(798, "peak"); text(799, "gap", { c: at.gap?.c === C.text ? C.green : at.gap?.c }); text(800, "gap", { c: at.gap?.bad || C.red });
    return page(58700);
  }
  if (app === "MTools") {
    X.comp(650, FULL);
    for (const id of [55940, 55946, 55947, 63000, 63022]) X.blank(id);   // the tiles: in the page
    // App themes (place 1): lit, or faint with "no themes on this car"; its ring is a picture of its own
    X.comp(661, await pictures([[55941, { apps: 1 }], [55942, { apps: 2 }]], false, { 55942: .45 }));
    X.comp(670, await pictures([[55934, { focus: 0 }]], true));
    X.comp(671, await pictures([[55930, { focus: 5, apps: 1 }]], true));
    const box = await pictures([[55931, { focus: 1 }]], true);
    [673, 674, 681, 823].forEach((m, k) => X.comp(m, moved(box, at.item1, at["item" + (k + 1)])));
    // the colour in use: the app's 26 x 20 pieces, behind the page and seen through the drop
    const drop = inked(await raster(at.drop[0], "")) || [0, 0, 0, 0];   // nothing is drawn while a language run reads the texts
    for (let y = 0; y < drop[3]; y += 20) for (let x = 0; x < drop[2]; x += 26) X.comp(683, [drop[0] + x, drop[1] + y, 26, 20]);
    X.spec.gone.push(682); X.spec.first.push(683);
    text(878, "effect"); text(771, "accent"); text(830, "theme");
    return page(55960, at.drop);
  }
  if (app === "MHybrid") {
    X.comp(700, FULL);
    X.comp(710, await pictures([[56910, { button: 1 }]]));
    X.comp(770, await pictures([[57210, { focus: 0 }]], true));
    const box = await pictures(range(34, n => [57310 + n + (n > 16 ? 3 : 0), { bar: n % 17 / 16, blue: n > 16 }]));
    for (let i = 0; i < 8; i++) put(740 + i, box && at["value" + i] && moved(box, at.value0, at["value" + i]));
    X.comp(750, await pictures([...range(41, n => [57350 + n, { kw: -20 + 1.5 * n }]), [57391, {}]]));
    ["hybrid", "warn", "most", "button"].forEach((s, k) => text(60 + k, s));
    for (let i = 0; i < 8; i++) { text(64 + i, "value" + i); text(72 + i, "unit" + i); text(80 + i, "label" + i); }
    text(88, "power");
    return page(56900);
  }
  X.comp(700, FULL);   // SaveDiag
  X.blank(56910);
  X.comp(770, await pictures([[57210, { focus: 0 }]], true));
  ["status", "step", "save"].forEach((s, k) => text(60 + k, s));
  for (let i = 0; i < 5; i++) text(63 + i, "snap" + i);
  return page(56900);
}
