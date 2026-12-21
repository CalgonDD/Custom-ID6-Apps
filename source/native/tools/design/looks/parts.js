// What each gauge app sends, once for every look (looks/<Look>.js says where things go and how they look).
// The model and picture numbers are the ones explained in apps/MTemps.js, apps/MBoost.js, apps/MLaunch.js and
// src/shift_view.h (MShift). Each function takes X (export.js) and the look's plan o.
const FULL = [0, 0, 1280, 480], FIXED = 200;   // FIXED: a model no app sends, for what never changes behind the rest
const DIGITS = "0123456789-. ";
// Parts of a design function: only what it puts behind (with its lettering), or only its lit parts (without).
const behind = f => { const s = P.st, r = P.rings; f(); P.st = s; P.rings = r; };
const lit_ = f => { const n = P.tx.length; f(); P.tx.length = n; };
const shapes = f => { const n = P.tx.length, s = P.st; f(); P.tx.length = n; P.st = s; };
// Where things go: a text the app sends, and the pictures of a word that changes.
const at = (x, y, z, width, a = "l", o = {}) => ({ x, y, z, width, a, w: 500, c: C.text, ...o });
const around = (x, y, z, width, a) => [Math.round(a === "r" ? x - width : a === "m" ? x - width / 2 : x), Math.round(y - z), width, Math.round(1.4 * z)];
const wordAt = (x, y, z, width, a, c, w = 500) => ({ box: around(x, y, z, width, a), draw: (s, k) => L(x, y, s, { w, z, c: c || k, a }) });
const guideAt = (x, y, z, width) => ({ box: around(x, y, z, width, "r"), draw: rpm => L(x, y, `Warm-up guide  ${rpm} RPM`, { w: 600, z, c: C.amber, a: "r" }) });
const markAt = (x, y, z, width, a, c, before = "Shift at ") => ({ box: around(x, y, z, width, a), draw: rpm => L(x, y, before + rpm, { w: 500, z, c, a }) });
const dot = (x, y, r = 7) => ({ box: [x - 2 * r, y - 2 * r, 4 * r, 4 * r], draw: bad => st(circ(x, y, r, bad ? C.red : "#7C8491")) });   // not green: it also shows with no data
const runs = (x, y, dy, z, width, best) => i => at(x, y + i * dy, z, width, "r", { w: 600, c: i ? C.text : best || C.amber });
const runNames = (x, y, dy, z) => ["Best", "Last", "Previous", "Third"].forEach((s, i) => t(x, y + i * dy, s, z, C.label));
// MTemps sends steps: 1-14 up to the "warm at" mark, 15-19 warm, 20 too hot. On a dial or bar: the mark, too hot.
const WARM = .7, HOT = .96;
const heat = (s, cold) => s <= 6 ? cold : s <= 14 ? C.amber : s <= 19 ? C.green : C.red;
const widest = (z, w, f = "I") => { M.font = `${w} ${z}px ${F[f]}`; return Math.ceil(Math.max(...[..."0123456789"].map(c => M.measureText(c).width))); };
const weight = w => LK ? LK.w[w] : w;

// Top and height of a number: the seven-part digits stand a full letter size high.
const tall = n => n.f === "D" ? [Math.round(n.y - 1.04 * n.z), Math.round(1.1 * n.z)] : [Math.round(n.y - .85 * n.z), n.z];

// Number cells: overlapping, one and a half digits wide; the second picture set stands half a digit to the right.
// glyphs[g] is a letter, "" (nothing) or a function(x, y) that draws the unit small beside the number.
async function cellSet(X, ids, box, cw, glyphs, o) {
  for (const [base, shift] of ids)
    for (let g = 0; g < glyphs.length; g++) {
      if (!glyphs[g]) { X.blank(base + g); continue; }
      const x = box[0] + shift * cw / 2;
      await X.picture(base + g, box, () => typeof glyphs[g] === "function" ? glyphs[g](x, o.y)
        : L(x + cw / 2, o.y, glyphs[g], { f: o.f, w: o.w, z: o.z, c: o.c, a: "m" }));
    }
}

async function tempsParts(X, o) {
  await X.picture(58000, FULL, o.fixed, "page");
  X.comp(FIXED, FULL, 58000);
  for (let s = 0; s <= 20; s++)
    await X.picture(58100 + s, o.step.box(0), () => o.step.draw(s, s > 14 ? 1 : s / 14,
      s === 0 ? "" : s <= 6 ? "Cold" : s <= 14 ? "Warming up" : s <= 19 ? "Warm" : "Too hot"));
  for (let i = 0; i < 3; i++) X.comp(60 + i, o.step.box(i), 58100);
  const n = o.number, cw = widest(n.z, weight(n.w), n.f), H = tall(n);
  const cell = (i, k) => [Math.round(n.x(i) - 2 * cw + k * cw), H[0] , Math.ceil(1.5 * cw), H[1]];
  const unit = s => (x, y) => L(x + 4, y - n.z * .45, s, { w: 600, z: n.uz, c: n.uc });
  await cellSet(X, [[58700, 0], [58720, 1]], cell(0, 0), cw, ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "-", "", unit("°C"), unit("°F")], n);
  [[70, 71, 72, 79], [73, 74, 75, 82], [76, 77, 78, 85]].forEach((ms, i) => ms.forEach((m, k) => X.comp(m, cell(i, k), [58730, 58730, 58732, 58731][k])));
  for (let k = 0; k <= 18; k++) {
    const c = 30 + 5 * k, f = Math.floor((c * 9 + 2) / 5) + 32;
    for (const [id, t] of [[58740 + k, c], [58760 + k, f]]) await X.picture(id, o.warm.box(0), () => o.warm.draw(t));
  }
  [58751, 58749, 58742].forEach((d, i) => X.comp(88 + i, o.warm.box(i), d));
  for (const [id, third] of [[58150, "Gearbox"], [58151, "Gearbox"], [58152, "Differential"]])
    await X.picture(id, FULL, () => o.names(third));
  X.comp(65, FULL, 58150);
  X.blank(58160);
  for (const [id, rpm] of [[58161, 2500], [58162, 3500]]) await X.picture(id, o.guide.box, () => o.guide.draw(rpm));
  X.comp(54, o.guide.box, 58160);
  X.text(53, o.status, o.status.width);
}

const UNITS = ["psi", "bar", "kPa", "deg", "°C", "°F", "%", "V", "rpm", "km/h", "mph", "g/s", "L/h"];
async function boostParts(X, o) {
  await X.picture(56300, FULL, o.fixed, "page");
  X.comp(69, FULL, 56300);
  await X.picture(55500, o.strip.box, () => o.strip.draw(false));
  await X.picture(58399, o.strip.box, () => o.strip.draw(true));
  X.comp(68, o.strip.box, 55500);
  X.text(119, o.strip.text, o.strip.text.width, { c: o.strip.alert || C.red, model: 68, image: 58399 });
  X.blank(55000); X.blank(56100); X.blank(58400);
  for (const p of [0, 1, 3, 7]) for (let s = 1; s <= 16; s++)
    await X.picture(55000 + p * 16 + s, o.small.bar(0), () => o.small.draw(s / 16, o.palette[p]));
  for (const p of [0, 1, 3, 7, 8]) for (let s = 1; s <= 16; s++)
    await X.picture(56100 + p * 16 + s, o.hero.bar, () => o.hero.draw(s / 16, o.palette[p]));
  for (let s = 0; s < 8; s++) {
    const i = s < 4 ? s * 2 : (s - 4) * 2 + 1;   // the app's left column, then its right one
    if (!o.small.bar(i)) continue;   // a look with room for fewer
    X.comp(320 + s, o.small.bar(i), 55000);
    X.text(370 + s, o.small.name(i), o.small.name(i).width);
    X.text(300 + s, o.small.value(i), o.small.value(i).width);
  }
  X.comp(328, o.hero.bar, 56100);
  X.text(378, o.hero.name, o.hero.name.width);
  X.text(308, { chars: DIGITS, ...o.hero.value }, o.hero.value.width);
  for (let k = 0; k < UNITS.length; k++) await X.picture(55450 + k, o.hero.unit.box, () => o.hero.unit.draw(UNITS[k]));
  X.comp(362, o.hero.unit.box, 58400);
}

const LAUNCH_MODES = ["0-60 mph", "60-130 mph", "0-100 km/h", "100-200 km/h", "0-100 mph", "100-200 mph", "0-60 km/h", "0-200 km/h"];
async function launchParts(X, o) {
  await X.picture(58700, FULL, o.fixed, "page");
  X.comp(760, FULL, 58700);
  X.blank(58701);
  for (let n = 0; n < 5; n++) await X.picture(58710 + n, o.lights.box, () => LIGHTS.forEach((s, i) => o.lights.draw(i, s, i === n - 1)));
  X.comp(762, o.lights.box, 58710);
  for (let c = 0; c < 4; c++) for (let s = 0; s <= 31; s++) {
    if (!s) { X.blank(58800 + 32 * c); continue; }
    await X.picture(58800 + 32 * c + s, o.bar.box, () => o.bar.draw(s / 31, o.bar.colours[c]));
  }
  X.comp(763, o.bar.box, 58800);
  await X.picture(58720, o.unit.box, () => o.unit.draw("mph"));
  await X.picture(58721, o.unit.box, () => o.unit.draw("km/h"));
  X.comp(764, o.unit.box, 58720);
  if (o.mode) {
    for (let m = 0; m < 8; m++) await X.picture(58730 + m, o.mode.box, () => o.mode.draw(LAUNCH_MODES[m]));
    X.comp(765, o.mode.box, 58730);
  }
  const words = [["Waiting", C.amber], ["Ready", C.text], ["Running", C.green], ["Done", C.text], ["New best", C.amber], ["Aborted", C.red], ["No data", C.dim]];
  for (let w = 0; w < words.length; w++) await X.picture(58740 + w, o.word.box, () => o.word.draw(...words[w]));
  X.comp(766, o.word.box, 58746);
  const T0 = o.time, tb = [T0.x - (T0.a === "r" ? T0.width : T0.a === "m" ? T0.width / 2 : 0), T0.y - T0.z, T0.width, Math.round(T0.z * 1.2)];
  await X.picture(58750, tb, () => L(T0.x, T0.y, "0.00", { f: T0.f, w: T0.w, z: T0.z, c: C.dim, a: T0.a }));
  X.comp(767, tb, 58701);
  const [mx, my, mw, mh] = o.tiles, gap = 12, tw = Math.round((mw - 3 * gap) / 4), tile = k => [mx + k * (tw + gap), my, tw, mh];
  const SETS = [[0, 4, 1, 5], [6, 2, 7, 3]];
  for (let set = 0; set < 2; set++) for (let k = 0; k < 4; k++) for (const on of [0, 1])
    await X.picture(58760 + 8 * set + 2 * k + on, tile(k), () => B(...tile(k), LAUNCH_MODES[SETS[set][k]], { on: !!on, z: 24 }));
  const pad = 12, ringBox = k => { const [x, y, w, h] = tile(k); return [x - pad, y - pad, w + 2 * pad, h + 2 * pad]; };
  await X.picture(58780, ringBox(0), () => ring(...tile(0)));
  for (let k = 0; k < 4; k++) { X.comp(770 + k, tile(k), 58760 + 2 * k); X.comp(780 + k, ringBox(k), 58701); }
  X.text(790, { chars: DIGITS, ...T0, c: T0.c || C.text }, T0.width);
  X.text(791, { chars: DIGITS, ...T0, c: C.amber }, T0.width);
  X.text(792, { chars: DIGITS, ...o.speed }, o.speed.width);
  for (let i = 0; i < (o.runs || 4); i++) X.text(793 + i, o.run(i), o.run(i).width);
  X.text(797, o.split, o.split.width);
  X.text(798, o.peak, o.peak.width);
  X.text(799, { ...o.gap, c: C.green }, o.gap.width);
  X.text(800, { ...o.gap, c: C.red }, o.gap.width);
}

// MShift: only pictures. o.half.draw(h, n): the rev counter's lower (0) or upper (1) half with n of 16 steps lit (250
// RPM each). o.moves: the drawing has one part that moves (a needle), so the upper half's pictures are drawn whole, on
// top of the lower half's needle at its end.
async function shiftParts(X, o) {
  await X.picture(55600, FULL, o.fixed, "page");
  X.comp(FIXED, FULL, 55600);
  for (const [h, model, base] of [[0, 54, 55800], [1, 59, 55833]]) {
    for (let n = 0; n <= 16; n++) {
      if (!n && !(o.moves && !h)) { X.blank(base); continue; }
      if (o.moves && h) await X.picture(base + n, o.half.box(h), () => { o.fixed(); o.half.draw(h, n); }, "page");
      else await X.picture(base + n, o.half.box(h), () => o.half.draw(h, n));
    }
    X.comp(model, o.half.box(h), base);
  }
  X.blank(55914); X.blank(55763);
  const targets = [...Array(16).keys()].map(i => 5500 + 100 * i);
  for (let i = 0; i < 16; i++) await X.picture(55721 + i, o.mark.box, () => o.mark.draw(targets[i]));
  X.comp(68, o.mark.box, 55731);
  for (let n = 0; n <= 13; n++) o.lights ? await X.picture(55866 + n, o.lights.box, () => o.lights.draw(n)) : X.blank(55866 + n);
  if (o.lights) X.comp(55, o.lights.box, 55866);
  if (o.scale) {
    for (let n = 0; n <= 45; n++) await X.picture(55951 + n, o.scale.box, () => o.scale.draw(n / 45));
    X.comp(58, o.scale.box, 55951);
  }
  for (const [base, warn] of [[55764, false], [55776, true]])
    for (const [g, s] of ["1", "2", "3", "4", "5", "6", "7", "8", "P", "R", "N", "-"].entries()) await X.picture(base + g, o.gear.box, () => o.gear.draw(s, warn));
  X.comp(76, o.gear.box, 55775);
  await X.picture(55760, o.word.box, () => o.word.draw("gear"));
  await X.picture(55930, o.word.box, () => o.word.draw("nodata"));
  await X.picture(55788, o.word.box, () => o.word.draw("shift"));
  X.comp(69, o.word.box, 55930);
  const n = o.number, cw = widest(n.z, weight(n.w), n.f), glyphs = ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "-", ""];
  const cell = (x, slots, k) => [Math.round(x - slots * cw / 2 + k * cw), tall(n)[0], Math.ceil(1.5 * cw), tall(n)[1]];
  await cellSet(X, [[55890, 0], [55817, 1]], cell(n.speed, 3, 0), cw, glyphs, n);
  await cellSet(X, [[55902, 0]], cell(n.speed, 3, 0), cw, glyphs, { ...n, c: C.red });
  if (n.rpm) for (let k = 0; k < 4; k++) X.comp(60 + k, cell(n.rpm, 4, k), 55901);
  for (let k = 0; k < 3; k++) X.comp(70 + k, cell(n.speed, 3, k), 55901);
  await X.picture(55761, o.legend.box, () => o.legend.draw("mph"));
  await X.picture(55762, o.legend.box, () => o.legend.draw("km/h"));
  X.comp(73, o.legend.box, 55761);
}
