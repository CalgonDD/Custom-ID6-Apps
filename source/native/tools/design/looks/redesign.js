// Each look's own layout for MLaunch, MTools, MHybrid and SaveDiag (2026-12-21): they are
// redesigns as well as a different look. One function draws the whole screen for
// one state S of the app; redesign_parts.js draws it in every state the app can show and splits what changes into the
// app's pictures. live(): a text the app sends (its place, not its words). FITS: the longest things the app says there.
{   // a block: many names here are also names in the design kit
let S = {}, PLACES = {};
const FITS = {
  time: ["88.88"], speed: ["288"], run: ["88.88 s"], split: ["0-50 88.88 s"], peak: ["PEAK 288 KM/H"], gap: ["+88.88 s"],
  value: ["-352.4", "CLOSED", "NOT OK"], unit: ["\u00b0C", "kOhm"], label: ["DISCHARGE LIMIT", "BATTERY COOLANT", "CELL TEMP HIGH"], power: ["-20.0"],
  hybrid: ["OK - hybrid battery answering"], button: ["Battery detail"],
  warn: ["Hybrid battery not answering - pull diagnostics and send them", "Battery unit WWWWWWWWWW not recognised - send diagnostics"],
  save: ["Save diagnostics"], status: ["Saved 18:47 (stopped early: the iDrive is low on space)", "Press Save diagnostics straight after a problem."],
  step: ["Module checks skipped: MG Flasher was running", "Module checks skipped: M Memory was running", "Now saving: AirPlay and CarPlay logs"], snap: ["18:47  28 Dec  2.9 MB", "No snapshots saved yet"],
  most: ["MOST"],
  effect: ["Fairy lights - Medium", "Warp speed - Medium"], accent: ["Factory colour (put back)", "Custom #888888"], theme: ["BMW (put back)", "not available"],
};
const wide = (s, z, w, f = "I") => { M.font = `${weight(w)} ${z}px ${F[f]}`; const n = Math.max(...[..."0123456789"].map(c => M.measureText(c).width)); return [...s].reduce((a, c) => a + Math.round(/\d/.test(c) ? n : M.measureText(c).width), 0); };
const fitting = (words, z, w, width, f) => { while (z > 18 && words.some(s => wide(s, z, w, f) > width)) z--; return z; };
const live = (id, x, y, z, width, o = {}) => { const w = o.w || 500; PLACES[id] = { c: C.text, a: "l", ...o, x, y, w, width, z: fitting(FITS[id.replace(/\d+$/, "")], z, w, width, o.f) }; };
const says = (list, k, x, y, z, width, c, o = {}, w = 500) => { if (k !== undefined) t(x, y, list[k], fitting(list, z, w, width), c, w, o.a); };

// 0 effects, 1 car, 2 restart, 3 colour, 4 theme (iDrive screen), 5 save
const G = (x, y, s, body) => `<g transform="translate(${x} ${y}) scale(${s})">${body}</g>`;
const DROP = "M0 -42C18 -18 30 -6 30 12A30 30 0 0 1 -30 12C-30 -6 -18 -18 0 -42Z";
const ico = (i, x, y, s, c, w = 5) => {
  const a = `fill="none" stroke="${c}" stroke-width="${w}" stroke-linecap="round" stroke-linejoin="round"`;
  if (i === 3) PLACES.drop = [`<path d="${DROP}"/>`, `<path d="${DROP}" ${a}/>`].map(d => G(x, y, s / 100, d));   // the colour in use shows inside the outline
  return G(x, y, s / 100, [
    [0, 60, 120].map(d => `<g transform="rotate(${d})"><path d="M0 -42V42M-11 -34L0 -23L11 -34M-11 34L0 23L11 34" ${a}/></g>`).join(""),
    `<path d="M-42 26V6L-30 -4L-20 -24Q-18 -28 -13 -28H13Q18 -28 20 -24L30 -4L42 6V26Q42 30 38 30H-38Q-42 30 -42 26ZM-30 -4H30M-32 12H-18M18 12H32M-8 14H8" ${a}/>`,
    `<path d="M28 -24A37 37 0 1 0 37 6M32 -42V-20H10" ${a}/>`,
    `<path d="${DROP}" ${a}/>`,
    `<path d="M-42 -26H42V20H-42ZM-16 36H16M0 20V36M-42 -10H42M-14 -10V20" ${a}/>`,
    `<path d="M0 -40V10M-20 -8L0 12L20 -8M-38 14V36H38V14" ${a}/>`,
    `<path d="M-38 -38H-7V-7H-38ZM7 -38H38V-7H7ZM-38 7H-7V38H-38ZM7 7H38V38H7Z" ${a}/>`][i]);
};
const vline = (x, y, h, c) => bg(R(x, y, 1.5, h, c || C.line2)), hline = (x, y, w, c) => bg(R(x, y, w, 1.5, c || C.line2));
const knob = (cx, cy, r, c) => bg(circ(cx, cy, r, grad(0, cy - r, 0, cy + r, [[0, "#55555C"], [.5, "#1E1E21"], [1, "#3A3A40"]])) + circ(cx, cy, r - 7, grad(0, cy - r, 0, cy + r, [[0, "#26262A"], [1, "#101012"]])) + (c ? circ(cx, cy, r - 14, "none", `stroke="${c}" stroke-width="4"`) : ""));
const slope = (x, y, w, h, k = 22) => [[x + k, y], [x + w, y], [x + w - k, y + h], [x, y + h]];
const oval = (cx, cy, rx, ry, c, w, o = "") => `<ellipse cx="${cx}" cy="${cy}" rx="${rx}" ry="${ry}" fill="none" stroke="${c}" stroke-width="${w}" ${o}/>`;
const closed = p => [...p, p[0]];
const bike = (x, y, c, k = 1) => circ(x + 16 * k, y, 15 * k, "none", `stroke="${c}" stroke-width="${5 * k}"`) + circ(x + 68 * k, y, 15 * k, "none", `stroke="${c}" stroke-width="${5 * k}"`) + line([[4, -20], [36, -31], [64, -22], [76, -12]].map(([a, b]) => [x + a * k, y + b * k]), "#FFFFFF", 5 * k);

// ---- MTools: the six things on its main page. The knob goes Effects, App themes, Car picture, Restart iDrive, Accent
// colour, iDrive theme (ORDER), so they read in that order, left to right: with Effects in the middle the knob jumped
// over it (car 2026-12-21). pick(): where the knob is, with the ring round item i.
// App themes (item 5, 2026-12-27) is drawn only in the states that show it (apps: 1 lit, 2 "no themes on this
// car", which redesign_parts.js makes faint): it lands in the app's pictures 55941 / 55942, not in the page.
const ITEMS = ["Effects", "Car picture", "Restart iDrive", "Accent colour", "iDrive theme", "App themes"], SAID = { 1: "from USB or restore", 2: "asks first", 5: "the look of each app" }, SENT = { 0: "effect", 3: "accent", 4: "theme" };
const ORDER = [0, 5, 1, 2, 3, 4], NONE = "no themes on this car", pic = i => i === 5 ? 6 : i;
const said = i => i === 5 && S.apps === 2 ? NONE : SAID[i];
const name = (i, x, y, z, a = "l", c, w = 600) => t(x, y, ITEMS[i], z, c || C.text, w, a);
const under = (i, x, y, z, width, a = "l", c = C.dim) => SENT[i] ? live(SENT[i], x, y, z, width, { a, c }) : t(x, y, said(i), fitting(i === 5 ? [SAID[5], NONE] : [SAID[i]], z, 500, width), c, 500, a);
const apps = draw => {   // what draw() puts behind the page's parts goes in the picture too, under its other parts
  if (!S.apps) return;
  const b = P.bg, s = P.st, n = P.tx.length, r = P.rings;
  draw(); const behind = P.bg.slice(b.length); P.bg = b; P.st = s; P.tx.length = n; P.rings = r;
  st(behind); draw(); P.bg = b;
};
const each = (i, draw) => i === 5 ? apps(draw) : draw();
const halves = s => { const w = s.split(" "), k = Math.ceil(w.length / 2); return [w.slice(0, k).join(" "), w.slice(k).join(" ")]; };
const pick = (i, x, y, draw) => { PLACES["item" + i] = { x, y }; if (S.focus === i) draw(); };
const boxed = (i, x, y, w, h, r) => pick(i, x, y, () => ring(x, y, w, h, r));
const round = (i, x, y, r) => pick(i, x, y, () => { P.rings += circ(x, y, r, "none", `stroke="${C.ring}" stroke-width="5"`); });
const plate = (i, x, y, w, h) => { B(x, y, w, h, "", {}); boxed(i, x, y, w, h, 8); };

// ---- MHybrid: eight readings, the power from -20 to +40 kW, the state line and the Battery detail button.
const EIGHT = [0, 1, 2, 3, 4, 5, 6, 7];
const label = (i, x, y, z, w, o) => live("label" + i, x, y, z, w, { c: C.label, ...o });
const value = (i, x, y, z, w, o) => live("value" + i, x, y, z, w, { w: 600, ...o });
const unit = (i, x, y, z, w, o) => live("unit" + i, x, y, z, w, { c: C.dim, ...o });
const power = (x, y, z, w, o) => live("power", x, y, z, w, { w: 600, ...o });
const answer = (x, y, z, w, warn, o = {}) => { live("most", 1256, 34, 22, 90, { a: "r", w: 600, c: C.amber }); live("hybrid", x, y, z, w, { c: C.label, ...o }); live("warn", x, y, z, warn, { ...o, c: C.amber }); };
// on its own: the Battery detail view shows it too
const detail = (x, y, w, h, z = 22) => { if (S.button) B(x, y, w, h, "", {}); live("button", x + w / 2, Math.round(y + h / 2 + z * .36), z, w - 16, { w: 600, c: C.btn, a: "m" }); if (S.focus === 0) ring(x, y, w, h, 8); };
const PW = v => (v + 20) / 60, P0 = PW(0);
// draw(from, to, colour, tip): the lit part of the power scale, 0 to 1 along it
const flow = (draw, charging) => { if (S.kw !== undefined) draw(PW(Math.min(0, S.kw)), PW(Math.max(0, S.kw)), S.kw < 0 ? charging || C.green : C.amber, PW(S.kw)); };
// the bar over a reading, drawn for the first one: the app shows it over any (green, or blue for the battery's own temperatures)
const level = (i, draw, c) => { if (!i && S.bar !== undefined) draw(S.bar, S.blue ? "#5B9BFF" : c || C.green); };
const steps = (x, y, w, h, n, f, c, gap = 3) => bar(x, y, w, h, n, Math.round(n * f), c, gap);

// ---- SaveDiag
const MUST = "Engine must be running", WHEN = "Press it straight after a problem", THEN = "Then connect the laptop: Get diagnostics";
const snap = (i, x, y, z, w, o) => live("snap" + i, x, y, z, w, o);
const status = (x, y, z, w, o) => live("status", x, y, z, w, { w: 600, ...o });
const step = (x, y, z, w, o) => live("step", x, y, z, w, { c: C.label, ...o });
const save = (x, y, z, w, o) => live("save", x, y, z, w, { a: "m", w: 600, ...o });
const saveKey = (x, y, w, h, z, o = {}) => { B(x, y, w, h, "", o); save(x + w / 2, Math.round(y + h / 2 + z * .36), z, w - 24, { c: o.on ? C.on || "#FFFFFF" : C.btn }); if (S.focus === 0) ring(x, y, w, h, 8); };
const focused = draw => { if (S.focus === 0) draw(); };

// ---- MLaunch
const RUNS = ["Best", "Last", "Previous", "Third"], NAMED = ["0-60 mph", "60-130 mph", "0-100 km/h", "100-200 km/h", "0-100 mph", "100-200 mph", "0-60 km/h", "0-200 km/h"];
const WORDS = ["Waiting", "Ready", "Running", "Done", "New best", "Aborted", "No data"];
const time = (x, y, z, w, o) => live("time", x, y, z, w, o), speed = (x, y, z, w, o) => live("speed", x, y, z, w, o);
const run = (i, x, y, z, w, o) => live("run" + i, x, y, z, w, { c: i ? C.text : C.amber, ...o });
const split = (x, y, z, w, o) => live("split", x, y, z, w, o), peak = (x, y, z, w, o) => live("peak", x, y, z, w, o), gap = (x, y, z, w, o) => live("gap", x, y, z, w, o);
const mode = (x, y, z, w, o = {}) => says(NAMED, S.mode, x, y, z, w, o.c || C.label, o);
const mph = (x, y, z, w, o = {}) => says(["mph", "km/h"], S.unit, x, y, z, w, o.c || C.dim, o);
const word = (x, y, z, w, o = {}) => says(WORDS, S.word, x, y, z, w, o.c || [C.amber, C.text, C.green, C.text, C.amber, C.red, C.dim][S.word], o, 600);
const lightOf = i => [C.amber, C.text, C.green, C.red][i];
const lights = draw => ["Wait", "Ready", "Go", "Abort"].forEach((s, i) => draw(s, i, S.light === i, lightOf(i)));
// the bar's own colour while it runs; the app also sends it green, gold and red
const barOf = c => [c, C.green, C.amber, C.red][S.colour || 0];
const keysAt = (cells, z = 24) => { PLACES.keys = cells; const k = S.key; if (k) B(...cells[k.at], NAMED[k.mode], { on: k.on, z }); if (S.focus >= 0) B(...cells[S.focus], "", { focus: 1 }); };
const keys = (y = 394, h = 62) => keysAt([0, 1, 2, 3].map(i => [24 + i * 311, y, 299, h]));
// the live speed's last 8 seconds, drawn by the car in this box (line "#RRGGBB", fill "#RRGGBBAA")
const graph = (x, y, w, h, line, fill) => { PLACES.graph = [[x, y, w, h], line, fill]; };

const NEW = {
  // ============================================================== CLASSIC: round controls and dials
  Classic: {
    MTools() {
      const cx = 250, cy = 262, r = 186;
      knob(cx, cy, r, C.amber);
      for (let i = 0; i < 60; i++) bg(seg(cx, cy, r - 32, r - (i % 5 ? 24 : 18), i * 6, i % 5 ? 1.5 : 3, i % 5 ? "#6A6A70" : "#F6F3EE"));
      st(ico(0, cx, cy - 58, 66, C.amber)); name(0, cx, cy + 32, 42, "m"); under(0, cx, cy + 70, 25, 230, "m", C.label); round(0, cx, cy, r + 9);
      const at = (i, x, y, w, h) => { const m = y + h / 2; plate(i, x, y, w, h); st(circ(x + 64, m, 40, "#0E0E10", 'stroke="#4A4A50" stroke-width="3"') + ico(pic(i), x + 64, m, 46, C.text)); name(i, x + 122, m - 3, 29); under(i, x + 122, m + 27, 21, w - 140); };
      apps(() => at(5, 500, 78, 754, 112));
      for (let i = 1; i < 5; i++) at(i, 500 + (i - 1) % 2 * 384, 202 + (i > 2) * 124, 370, 116);
    },
    MHybrid() {
      const cx = 640, cy = 246, r = 186, a = v => 150 + 240 * v;
      LK.dial(cx, cy, r, { n: 6, v: 0, zone: 0, red: P0, lab: [-20, -10, 0, 10, 20, 30, 40], lz: 25 }); P.st = "";
      bg(arc(cx, cy, r - 12, a(P0), 390, 6, C.amber)); t(cx, cy + 140, "kW", 24, C.dim, 500, "m"); t(cx, cy + 50, "POWER", 21, C.label, 500, "m"); power(cx, cy + 108, 58, 170, { a: "m" });
      const at = S.kw === undefined ? P0 : PW(S.kw), s = P.bg, n = P.tx.length; LK.dial(cx, cy, r, { n: 6, v: at }); P.bg = s; P.tx.length = n;   // only its needle
      EIGHT.forEach(i => {
        const x = i < 4 ? 24 : 852, y = 62 + i % 4 * 90; tile(x, y, 404, 80); label(i, x + 20, y + 32, 22, 210); value(i, x + 338, y + 44, 40, 118, { a: "r" }); unit(i, x + 346, y + 44, 22, 50);
        level(i, (f, c) => steps(x + 20, y + 58, 364, 7, 16, f, c));
      });
      answer(24, 458, 22, 600, 900); detail(1010, 426, 246, 44);
    },
    SaveDiag() {
      const cx = 214, cy = 250, r = 170;
      knob(cx, cy, r, C.amber); st(ico(5, cx, cy - 50, 76, C.amber, 6)); save(cx, cy + 40, 36, 260); t(cx, cy + 78, "press the knob", 22, C.dim, 500, "m"); focused(() => { P.rings += circ(cx, cy, r + 9, "none", `stroke="${C.ring}" stroke-width="5"`); });
      status(430, 108, 40, 820); step(430, 148, 26, 820); hline(430, 174, 826); t(430, 218, MUST, 28, C.amber, 600); t(430, 256, WHEN, 24, C.label); t(430, 290, THEN, 24, C.label);
      t(430, 344, "Saved snapshots", 24, C.text, 600); [0, 1, 2, 3].forEach(i => { const x = 430 + i % 2 * 418, y = 358 + (i >> 1) * 54; tile(x, y, 408, 46, 8); snap(i, x + 18, y + 31, 24, 380); });
    },
    MLaunch() {
      const cx = 236, cy = 262, r = 190, f = S.f || 0;
      knob(cx, cy, r, C.amber); for (let i = 0; i < 60; i++) bg(seg(cx, cy, r - 30, r - 12, i * 6 - 90, i % 5 ? 1.5 : 4, i % 5 ? "#8E8A83" : "#F6F3EE")); bg(R(cx - 16, 52, 32, 24, "#3A3A40", 'rx="5"'));
      if (S.f !== undefined) st((f ? arc(cx, cy, r - 38, -90, -90 + 359.9 * f, 9, barOf(C.text)) : "") + seg(cx, cy, 134, r - 26, -90 + 360 * f, 6, "#FF5A1F"));
      time(cx, cy + 30, 92, 250, { a: "m" }); t(cx, cy + 62, "seconds", 24, C.dim, 500, "m"); word(cx, cy - 56, 26, 170, { a: "m" });
      lights((s, i, on, c) => { const x = 516 + i * 106; bg(circ(x, 92, 25, "#232327", 'stroke="#4A4A50" stroke-width="3"')); if (on) st(circ(x, 92, 24, c)); t(x, 144, s, 22, on ? C.text : C.dim, 600, "m"); });
      mode(456, 206, 30, 240, { c: C.text }); gap(866, 206, 30, 150, { a: "r" }); split(456, 246, 26, 220, { c: C.label }); peak(866, 246, 26, 185, { a: "r", c: C.label });
      tile(900, 62, 356, 196); speed(1136, 152, 96, 200, { a: "r" }); mph(1150, 152, 28, 90); t(924, 226, "Your speed", 24, C.dim);
      keysAt([[456, 276, 206, 86], [674, 276, 206, 86], [456, 376, 206, 86], [674, 376, 206, 86]]); tile(900, 272, 356, 190); RUNS.forEach((s, i) => { t(922, 312 + i * 42, s, 26, C.label); run(i, 1236, 312 + i * 42, 28, 160, { a: "r", w: 600 }); });
    },
  },

  // ============================================================== TRACK: blocks of solid colour, pit board
  Track: {
    MTools() {
      st(R(24, 56, 500, 408, C.amber) + ico(0, 274, 182, 170, "#000000", 7)); name(0, 274, 350, 84, "m", "#000000"); under(0, 274, 404, 40, 460, "m", "#000000"); boxed(0, 24, 56, 500, 408, 2);
      ORDER.slice(1).forEach((i, k) => each(i, () => { const y = 56 + k * 83; bg(R(548, y, 708, 76, "#1E2023") + R(548, y, 76, 76, "#33363B")); st(ico(pic(i), 586, y + 38, 46, "#FFFFFF", 6)); name(i, 646, y + 52, 38); under(i, 1236, y + 49, 26, 280, "r"); boxed(i, 548, y, 708, 76, 2); }));
    },
    MHybrid() {
      const X = v => 24 + 860 * v;
      bg(R(24, 56, 1232, 92, "#1E2023")); for (let i = 0; i <= 6; i++) t(X(i / 6) + (i ? 0 : 8), 172, i * 10 - 20 + "", 22, C.dim, 600, i ? "m" : "l");
      flow((a, b, c) => st(R(X(a), 56, X(b) - X(a), 92, c) + R(X(P0) - 2, 56, 4, 92, "#FFFFFF"))); bg(R(X(P0) - 2, 56, 4, 92, "#FFFFFF")); t(X(1 / 12), 172, "charging", 20, C.green, 600, "m"); t(X(5 / 12), 172, "using", 20, C.amber, 600, "m"); power(1130, 128, 84, 230, { a: "r" }); t(1142, 128, "kW", 36, C.dim);
      EIGHT.forEach(i => { const x = 24 + i % 4 * 311, y = 186 + (i >> 2) * 118, o = i ? {} : { c: "#000000" }; bg(R(x, y, 299, 110, i ? "#1E2023" : C.amber)); label(i, x + 14, y + 32, 25, 270, o); value(i, x + 226, y + 95, 64, 212, { a: "r", ...o }); unit(i, x + 234, y + 95, 28, 60, o); });
      answer(24, 456, 28, 560, 930, { c: C.green }); detail(980, 424, 276, 46, 28);
    },
    SaveDiag() {
      status(24, 118, 66, 1232); step(24, 162, 32, 900); bg(R(24, 184, 1232, 44, "#1E2023")); t(44, 217, MUST, 32, C.amber, 600); t(1236, 217, WHEN, 30, C.label, 500, "r");
      [0, 1, 2, 3, 4].forEach(i => { const x = 24 + i * 248; bg(R(x, 242, 240, 84, i ? "#1E2023" : "#33363B")); snap(i, x + 12, 296, 26, 222); });
      st(R(24, 342, 1232, 122, C.amber) + ico(5, 380, 403, 76, "#000000", 9)); save(690, 430, 78, 540, { c: "#000000" }); focused(() => ring(24, 342, 1232, 122, 2));
    },
    MLaunch() {
      lights((s, i, on, c) => { const x = 24 + i * 310; if (on) st(R(x, 52, 302, 66, c)); else bg(R(x, 52, 302, 66, "#1E2023")); t(x + 151, 100, s, 46, on ? "#000000" : C.dim, 600, "m"); });
      bg(R(24, 126, 760, 250, "#1E2023") + R(24, 366, 760, 10, "#3A3D42")); if (S.f) st(R(24, 366, 760 * S.f, 10, barOf("#FFFFFF"))); time(700, 340, 262, 660, { a: "r" }); t(716, 340, "s", 44, C.dim);
      bg(R(792, 126, 464, 160, "#1E2023")); speed(1110, 270, 140, 300, { a: "r" }); mph(1124, 268, 40, 120); t(812, 160, "Speed", 30, C.label, 600);
      bg(R(792, 294, 464, 82, "#FFFFFF")); word(812, 350, 44, 210, { c: "#000000" }); gap(1236, 350, 44, 210, { a: "r", c: "#0A7A2F", bad: "#C4160C" });
      RUNS.forEach((s, i) => { const x = 24 + i * 310; t(x, 408, s, 26, C.dim, 600); run(i, x + 286, 408, 32, 170, { a: "r", w: 600 }); }); keys(420, 46);
    },
  },

  // ============================================================== EASY READ: few things, very large
  Easy_Read: {
    MTools() {
      const cell = (i, x, y, w, h) => { B(x, y, w, h, "", {}); boxed(i, x, y, w, h, 16); };
      cell(0, 24, 58, 814, 196); st(ico(0, 154, 156, 130, C.cyan, 7)); name(0, 264, 156, 72); under(0, 264, 206, 36, 540, "l", C.label);
      apps(() => { cell(5, 854, 58, 402, 196); st(ico(6, 1055, 112, 76, C.text, 7)); name(5, 1055, 196, 44, "m"); under(5, 1055, 234, 26, 378, "m", C.label); });
      for (let i = 1; i < 5; i++) { const x = 24 + (i - 1) * 311; cell(i, x, 270, 299, 196); st(ico(i, x + 149.5, 336, 84, C.text, 7)); name(i, x + 149.5, 430, 36, "m"); }
    },
    MHybrid() {
      [0, 1, 2, 3].forEach(i => {
        const x = 24 + i % 2 * 374, y = 58 + (i >> 1) * 182; tile(x, y, 362, 172, 18); label(i, x + 24, y + 42, 26, 320); value(i, x + 24, y + 116, 76, 250); unit(i, x + 340, y + 116, 36, 80, { a: "r" });
        level(i, (f, c) => { bg(R(x + 24, y + 136, 314, 16, C.off, 'rx="8"')); if (f) st(R(x + 24, y + 136, Math.max(16, 314 * f), 16, c, 'rx="8"')); });
      });
      tile(772, 58, 484, 354, 18); t(800, 108, "Power", 36, C.label, 600); power(1150, 268, 134, 330, { a: "r" }); t(1164, 268, "kW", 44, C.dim);
      const x = 800, w = 428; bg(R(x, 320, w, 30, C.off, 'rx="15"') + R(x + w * P0 - 2, 308, 4, 54, C.text)); t(x, 392, "Charging", 26, C.label); t(x + w, 392, "Using", 26, C.label, 500, "r");
      flow((a, b, c) => { st(R(x + w * a, 320, w * (b - a), 30, c) + R(1052, 74, 180, 46, c, 'rx="23"') + R(x + w * P0 - 2, 308, 4, 54, C.text)); t(1142, 107, S.kw < 0 ? "Charging" : "Using", 30, "#000000", 600, "m"); });
      answer(24, 458, 26, 700, 910); detail(956, 424, 300, 46, 26);
    },
    SaveDiag() {
      B(24, 58, 560, 408, "", {}); focused(() => ring(24, 58, 560, 408, 16)); st(ico(5, 304, 190, 180, C.cyan, 8)); save(304, 374, 62, 530); t(304, 424, "about 2 minutes", 32, C.label, 500, "m");
      tile(604, 58, 652, 172, 18); status(632, 122, 44, 604); step(632, 176, 28, 604); st(R(604, 246, 652, 72, C.amber, 'rx="18"')); t(930, 296, MUST, 42, "#000000", 600, "m"); tile(604, 334, 652, 132, 18); t(632, 380, "Last saved", 30, C.label, 600); snap(0, 632, 432, 38, 604);
    },
    MLaunch() {
      bg(R(24, 58, 612, 296, "#1A2028", 'rx="22"')); tile(652, 58, 604, 296, 22);
      lights((s, i, on, c) => { if (!on) return; st(R(26.5, 60.5, 607, 291, c, `fill-opacity=".14" rx="20" stroke="${c}" stroke-width="5"`) + R(48, 76, 170, 60, c, 'rx="30"')); t(133, 119, s, 42, "#000000", 600, "m"); });
      word(610, 120, 38, 240, { a: "r" }); time(560, 316, 168, 510, { a: "r", w: 600 }); t(574, 316, "s", 46, C.dim); t(680, 118, "Speed", 38, C.label, 600); speed(1090, 316, 206, 420, { a: "r", w: 600 }); mph(1106, 316, 46, 134); keys(372, 94);
    },
  },

  // ============================================================== RETRO: terminal, LED columns, drag-strip tree
  Retro: {
    MTools() {
      tile(24, 56, 1232, 410, 4); t(48, 94, "MAIN MENU", 26, C.label); hline(48, 108, 1184);
      ORDER.forEach((i, k) => each(i, () => { const y = 116 + k * 57; t(66, y + 35, k + 1 + "", 28, C.text, 600); st(ico(pic(i), 130, y + 25, 30, C.text, 7)); t(170, y + 35, ITEMS[i].toUpperCase(), 30, C.text, 600); let d = ""; for (let x = 520; x < 780; x += 16) d += R(x, y + 31, 4, 4, C.dim); st(d); under(i, 1216, y + 35, 28, 410, "r", C.text);
        pick(i, 40, y, () => { P.rings += R(40, y, 1200, 50, C.amber, `fill-opacity=".28" rx="3" stroke="${C.ring}" stroke-width="4"`) + R(40, y, 14, 50, C.ring); }); }));
    },
    MHybrid() {
      EIGHT.forEach(i => { const x = 24 + i % 4 * 233, y = 56 + (i >> 2) * 180; tile(x, y, 225, 172, 3);
        level(i, (f, c) => { for (let k = 0; k < 16; k++) { bg(R(x + 14, y + 151 - k * 9.2, 34, 6, C.off)); if (k < Math.round(16 * f)) st(R(x + 14, y + 151 - k * 9.2, 34, 6, k > 13 ? "#FFD9A0" : c)); } }, C.amber);
        value(i, x + 212, y + 76, 42, 148, { a: "r" }); unit(i, x + 212, y + 112, 24, 100, { a: "r" }); label(i, x + 212, y + 152, 19, 152, { a: "r" }); });
      tile(960, 56, 296, 352, 3); t(984, 94, "POWER", 26, C.label); power(1190, 190, 62, 212, { a: "r", f: "D" }); t(1202, 190, "kW", 26, C.dim);
      for (let i = 0; i < 41; i++) { const y = 392 - i * 4.4, v = -20 + i * 1.5; bg(R(984, y - 2, 248, 3, C.off)); if (S.kw !== undefined && (S.kw < 0 ? v >= S.kw && v <= 0 : v >= 0 && v <= S.kw)) st(R(984, y - 2, 248, 3, "#FFD9A0")); }
      answer(24, 456, 26, 600, 930); detail(980, 424, 276, 46, 24);
    },
    SaveDiag() {
      tile(24, 56, 760, 410, 4); [["> CHECK", "ENGINE RUNNING"], ["> PRESS", "SAVE, RIGHT AFTER A PROBLEM"], ["> THEN", "CONNECT THE LAPTOP"]].forEach((q, i) => { t(48, 100 + i * 38, q[0], 26, C.dim); t(196, 100 + i * 38, q[1], 26, C.label); }); hline(48, 200, 712);
      status(48, 256, 38, 720, { c: "#FFD9A0" }); step(48, 300, 26, 720); st(R(48, 322, 18, 30, C.amber)); saveKey(48, 382, 712, 64, 30, { on: 1 });
      tile(800, 56, 456, 410, 4); t(824, 100, "SAVED ON THIS CAR", 26, C.label); hline(824, 116, 408); [0, 1, 2, 3, 4].forEach(i => snap(i, 824, 162 + i * 46, 26, 420)); hline(824, 372, 408); t(824, 408, "KEEPS THE NEWEST 5", 24, C.dim); t(824, 442, "NOTHING LEAVES THE CAR", 24, C.dim);
    },
    MLaunch() {
      const cx = 640; tile(552, 52, 176, 334, 4);
      lights((s, i, on) => { const y = 66 + i * 78; [-44, 44].forEach(d => { bg(circ(cx + d, y + 28, 26, C.off, `stroke="${C.line2}" stroke-width="3"`)); if (on) st(circ(cx + d, y + 28, 25, i === 3 ? C.red : "#FFC566")); }); t(cx, y + 72, s.toUpperCase(), 20, on ? C.text : C.dim, 600, "m"); });
      tile(24, 52, 516, 334, 4); mode(48, 92, 26, 230); word(516, 92, 26, 190, { a: "r" }); time(470, 232, 122, 440, { a: "r", f: "D", w: 600 }); t(482, 232, "s", 34, C.dim);
      for (let i = 0; i < 31; i++) { bg(R(48 + i * 15.2, 256, 11, 26, C.off)); if (i < Math.round(31 * (S.f || 0))) st(R(48 + i * 15.2, 256, 11, 26, [C.text, C.text, "#FFD9A0", C.red][S.colour || 0])); }
      split(48, 326, 24, 230); peak(516, 326, 24, 220, { a: "r" }); gap(48, 364, 26, 160, { c: "#FFD9A0" });
      tile(740, 52, 516, 334, 4); t(764, 92, "SPEED", 26, C.label); speed(1130, 200, 110, 330, { a: "r", f: "D", w: 600 }); mph(1146, 200, 28, 90); hline(764, 222, 468);
      RUNS.forEach((s, i) => { const x = 764 + i % 2 * 240, y = 262 + (i >> 1) * 62; t(x, y, s.toUpperCase(), 21, C.dim); run(i, x, y + 32, 28, 200, { w: 600 }); }); keys(400, 62);
    },
  },

  // ============================================================== NEON: light over a dark horizon, arches and tubes
  Neon: {
    MTools() {
      bg(line([[140, 216], [356, 196], [548, 176], [740, 170], [932, 184], [1136, 250]], C.line2, 4)); for (let i = -8; i <= 8; i++) bg(`<line x1="${640 + i * 50}" y1="430" x2="${640 + i * 190}" y2="480" stroke="#4A2E8C" stroke-opacity=".5"/>`); [430, 438, 451, 468].forEach(y => bg(R(0, y, 1280, 1, "#4A2E8C")));
      [[140, 216, 110], [548, 176, 74], [740, 170, 74], [932, 184, 74], [1136, 250, 74], [356, 196, 74]].forEach(([x, y, r], i) => each(i, () => {
        const c = i ? "#7C5CFF" : "#FF3DA5"; st(circ(x, y, r, "#0D0820") + circ(x, y, r, "none", `stroke="${c}" stroke-width="13" stroke-opacity=".2"`) + circ(x, y, r, "none", `stroke="${c}" stroke-width="4"`) + ico(pic(i), x, y - (i ? 0 : 26), i ? 76 : 88, i ? "#D9CCFF" : "#FFFFFF"));
        round(i, x, y, r + 12); if (i) name(i, x, y + r + 36, 24, "m"); else name(0, x, y + 58, 38, "m"); if (i === 5) under(5, x, y + r + 60, 19, 190, "m", C.label);
      }));
      under(0, 140, 370, 26, 262, "m", "#FF8CCB"); under(3, 932, 320, 20, 186, "m", C.label); under(4, 1136, 386, 20, 186, "m", C.label); t(640, 420, "Turn to choose, press to open", 24, C.label, 500, "m");
    },
    MHybrid() {
      const cx = 640, cy = 236, r = 158, A = v => 135 + 270 * v; bg(arc(cx, cy, r, 135, 405, 24, C.off) + seg(cx, cy, r - 24, r + 24, A(P0), 4, "#FFFFFF"));
      flow((a, b, c) => st(arc(cx, cy, r, A(a), A(b), 46, c, 'stroke-opacity=".2"') + arc(cx, cy, r, A(a), A(b), 24, c) + seg(cx, cy, r - 24, r + 24, A(P0), 4, "#FFFFFF")), C.cyan);
      t(cx, cy - 56, "POWER", 26, C.label, 600, "m"); power(cx, cy + 36, 92, 240, { a: "m" }); t(cx, cy + 80, "kW", 32, "#FF8CCB", 600, "m"); t(cx - 150, cy + 164, "charging", 22, C.cyan, 500, "m"); t(cx + 150, cy + 164, "using", 22, C.amber, 500, "m");
      EIGHT.forEach(i => { const x = i % 2 ? 876 : 24, y = 62 + (i >> 1) * 88; label(i, x, y + 48, 20, 200); value(i, x + 322, y + 50, 40, 118, { a: "r" }); unit(i, x + 330, y + 50, 22, 52); bg(R(x, y + 66, 380, 4, C.off)); level(i, (f, c) => { if (f) st(R(x, y + 62, 380 * f, 12, c, 'opacity=".22"') + R(x, y + 66, 380 * f, 4, c)); }, C.cyan); });
      answer(24, 458, 24, 500, 900); detail(1000, 424, 256, 44, 24);
    },
    SaveDiag() {
      const cx = 640, cy = 214; for (const [o, w] of [[.1, 26], [.22, 14], [1, 5]]) st(circ(cx, cy, 152, "none", `stroke="#FF3DA5" stroke-width="${w}" stroke-opacity="${o}"`));
      st(ico(5, cx, cy - 40, 92, "#FFFFFF")); save(cx, cy + 58, 34, 274); t(cx, cy + 94, "press", 22, "#FF8CCB", 500, "m"); focused(() => { P.rings += circ(cx, cy, 167, "none", `stroke="${C.ring}" stroke-width="5"`); });
      status(cx, 424, 34, 1230, { a: "m" }); step(cx, 460, 24, 1000, { a: "m" }); [MUST, "Press after a problem", "Then use the laptop"].forEach((s, i) => { const y = 106 + i * 96; st(circ(52, y - 8, 24, "#0D0820", `stroke="${C.cyan}" stroke-width="3"`)); t(52, y + 1, i + 1 + "", 26, C.cyan, 600, "m"); t(92, y, s, 27, C.text, 600); });
      t(1240, 88, "Saved snapshots", 26, C.label, 600, "r"); [0, 1, 2, 3, 4].forEach(i => { snap(i, 1240, 136 + i * 52, 26, 330, { a: "r" }); bg(R(900, 150 + i * 52, 340, 2, i ? C.off : "#7C5CFF")); });
    },
    MLaunch() {
      const cx = 640, cy = 238, r = 176; for (let i = 0; i < 31; i++) { const a = 125 + i * 290 / 31, b = a + 290 / 31 - 1.6; bg(arc(cx, cy, r, a, b, 26, C.off)); if (i < Math.round(31 * (S.f || 0))) { const c = barOf(mix(C.cyan, "#FF3DA5", i / 30)); st(arc(cx, cy, r, a, b, 46, c, 'stroke-opacity=".18"') + arc(cx, cy, r, a, b, 26, c)); } }
      mode(cx, cy - 76, 28, 220, { a: "m" }); time(cx, cy + 30, 112, 290, { a: "m", w: 600 }); word(cx, cy + 76, 30, 210, { a: "m" }); gap(cx, cy + 118, 28, 160, { a: "m" }); split(cx - 24, 458, 25, 220, { a: "r" }); peak(cx + 24, 458, 25, 220);
      keysAt([0, 1, 2, 3].map(i => [24, 62 + i * 102, 260, 88]), 28);
      lights((s, i, on, c) => { const x = i < 2 ? 364 : 916, y = i % 2 ? 350 : 104; if (on) st(circ(x, y, 34, c, 'fill-opacity=".25"') + circ(x, y, 34, "none", `stroke="${c}" stroke-width="12" stroke-opacity=".25"`) + circ(x, y, 34, "none", `stroke="${c}" stroke-width="4"`)); else bg(circ(x, y, 34, "none", `stroke="${C.line2}" stroke-width="3"`)); t(x, y + 66, s, 26, on ? C.text : C.dim, 600, "m"); });
      speed(1166, 150, 100, 190, { a: "r", w: 600 }); mph(1176, 150, 26, 80); RUNS.forEach((s, i) => { const y = 226 + i * 66; t(990, y, s, 26, C.label); run(i, 1256, y, 30, 160, { a: "r", w: 600 }); bg(R(990, y + 16, 266, 2, i ? C.off : "#FF3DA5")); });
    },
  },

  // ============================================================== ELEGANT: type and hairlines, no boxes
  Elegant: {
    MTools() {
      for (let k = 1; k < 6; k++) vline(24 + k * 205, 96, 300);
      ORDER.forEach((i, k) => each(i, () => { const x = 24 + k * 205, cx = x + 102.5; st(ico(pic(i), cx, 172, 76, C.label, 2.5)); name(i, cx, 286, 28, "m", C.text, 500); under(i, cx, 326, 21, 190, "m");
        pick(i, x, 408, () => { P.rings += R(x, 407, 205, 5, C.amber) + R(x + 1, 96, 204, 310, C.amber, 'fill-opacity=".10"'); }); }));
      hline(24, 410, 1230); t(640, 454, "Turn to choose, press to open", 24, C.dim, 500, "m");
    },
    MHybrid() {
      const X = v => 24 + 1232 * v; t(640, 82, "POWER", 24, C.dim, 500, "m"); power(640, 178, 100, 280, { a: "m", w: 500 }); t(640, 216, "kilowatts", 24, C.dim, 500, "m"); hline(24, 246, 1232); bg(R(X(P0) - 1, 234, 2, 24, C.text)); t(24, 224, "charging", 24, C.dim); t(1256, 224, "using", 24, C.dim, 500, "r");
      flow((a, b, c, p) => st(R(X(a), 245, X(b) - X(a), 3, c) + tri([[X(p), 235], [X(p) + 11, 246], [X(p), 257], [X(p) - 11, 246]], c)));
      EIGHT.forEach(i => { const x = 34 + i % 4 * 308, y = 282 + (i >> 2) * 74; if (i % 4) vline(x - 16, y, 58); label(i, x, y + 20, 20, 280); value(i, x, y + 58, 38, 190, { w: 500 }); unit(i, x + 276, y + 58, 22, 70, { a: "r" }); level(i, (f, c) => { bg(R(x, y + 65, 276, 1, C.line2)); if (f) st(R(x, y + 64, 276 * f, 3, c)); }); });
      answer(24, 462, 23, 600, 950); detail(1010, 432, 246, 40, 22);
    },
    SaveDiag() {
      status(640, 116, 54, 1230, { a: "m", w: 500 }); step(640, 158, 26, 900, { a: "m" }); saveKey(440, 188, 400, 72, 32); t(640, 304, MUST + ".  " + WHEN + ".", 25, C.amber, 500, "m"); t(640, 338, THEN + " in the installer.", 23, C.dim, 500, "m"); hline(24, 366, 1232);
      ["Newest", "Second", "Third", "Fourth", "Fifth"].forEach((s, i) => { const x = 24 + i * 246; if (i) vline(x, 384, 72); t(x + 123, 408, s, 21, C.dim, 500, "m"); snap(i, x + 123, 442, 20, 232, { a: "m", c: i ? C.text : C.amber }); });
    },
    MLaunch() {
      time(640, 226, 214, 700, { a: "m" }); mode(24, 106, 30, 260); lights((s, i, on, c) => { t(24, 144 + i * 32, s, 25, on ? C.text : C.dim); if (on) st(R(24, 151 + i * 32, 60, 3, c)); });
      speed(1176, 160, 104, 230, { a: "r" }); mph(1184, 160, 26, 74); word(1256, 210, 28, 220, { a: "r" }); gap(1256, 246, 28, 200, { a: "r" }); hline(24, 288, 1232);
      if (S.f) { const x = 24 + 1232 * S.f, c = barOf(C.text); st(R(24, 287, x - 24, 3, c) + tri([[x, 277], [x + 11, 288], [x, 299], [x - 11, 288]], c)); } split(24, 276, 25, 230); peak(1256, 276, 25, 230, { a: "r" });
      RUNS.forEach((s, i) => { const x = 24 + i * 308; if (i) vline(x - 8, 310, 64); t(x + 12, 354, s, 27, C.label); run(i, x + 284, 356, 34, 170, { a: "r" }); }); keys(404, 58);
    },
  },

  // ============================================================== DUSK: a phone-like home screen, dark enough for the night
  Dusk: {
    MTools() {
      const cs = ["#1D6FE8", "#1E9E72", "#E8703F", "#DDE4EC", "#7159E0", "#0F9AA8"];
      tile(24, 58, 452, 406, 26); bg(R(48, 82, 404, 190, cs[0], 'rx="20"')); st(ico(0, 250, 177, 140, "#FFFFFF", 6)); name(0, 48, 334, 50); under(0, 48, 384, 32, 400, "l", C.label); t(48, 432, "Press to change", 25, C.dim); boxed(0, 24, 58, 452, 406, 26);
      const card = (i, x, y, w, h) => { tile(x, y, w, h, 26); bg(R(x + 20, y + 24, 80, 80, cs[i], 'rx="22"')); st(ico(pic(i), x + 60, y + 64, 52, i === 3 ? "#16202B" : "#FFFFFF", 6)); name(i, x + 120, y + 62, 30); under(i, x + 120, y + 92, 20, w - 140); boxed(i, x, y, w, h, 26); };
      apps(() => card(5, 500, 58, 756, 128));
      for (let i = 1; i < 5; i++) card(i, 500 + (i - 1) % 2 * 384, 197 + (i > 2) * 139, 372, 128);
    },
    MHybrid() {
      EIGHT.forEach(i => { const x = 24 + i % 4 * 311, y = 58 + (i >> 2) * 136, cx = x + 54, cy = y + 52; tile(x, y, 299, 126, 20); level(i, (f, c) => { bg(circ(cx, cy, 32, "none", `stroke="${C.off}" stroke-width="11"`)); if (f) st(arc(cx, cy, 32, -90, -90 + 359.9 * f, 11, c)); }, "#3CC47C"); value(i, x + 232, y + 68, 42, 132, { a: "r" }); unit(i, x + 240, y + 70, 22, 54); label(i, x + 22, y + 112, 20, 260); });
      const x = 270, w = 690; tile(24, 330, 1232, 84, 20); t(48, 382, "Power", 30, C.text, 600); bg(R(x, 358, w, 26, C.off, 'rx="13"') + R(x + w * P0 - 2, 348, 4, 46, C.text)); flow((a, b, c) => st(R(x + w * a, 358, w * (b - a), 26, c) + R(x + w * P0 - 2, 348, 4, 46, C.text)));
      t(x - 10, 380, "charging", 22, C.dim, 500, "r"); t(x + w + 10, 380, "using", 22, C.dim); power(1180, 390, 50, 130, { a: "r" }); t(1190, 390, "kW", 26, C.dim); answer(24, 458, 24, 600, 940); detail(990, 426, 266, 44, 24);
    },
    SaveDiag() {
      [["Engine running", "or it cannot save"], ["Press Save", "Straight after a problem"], ["Collect it", "Laptop: Get diagnostics"]].forEach((q, i) => { const x = 24 + i * 278; tile(x, 58, 266, 196, 22); bg(circ(x + 48, 108, 28, ["#1E9E72", "#1D6FE8", "#7159E0"][i])); t(x + 48, 119, i + 1 + "", 32, "#FFFFFF", 600, "m"); t(x + 20, 178, q[0], 29, C.text, 600); t(x + 20, 216, q[1], 22, C.dim); });
      tile(24, 268, 822, 196, 22); status(48, 322, 36, 770); step(48, 358, 25, 770); saveKey(48, 380, 774, 66, 32, { on: 1 }); tile(860, 58, 396, 406, 22); t(884, 104, "Saved snapshots", 29, C.text, 600); [0, 1, 2, 3, 4].forEach(i => { const y = 124 + i * 66; bg(R(884, y, 348, 54, "#384858", 'rx="14"')); snap(i, 904, y + 36, 25, 316); });
    },
    MLaunch() {
      tile(24, 58, 270, 406, 24); keysAt([0, 1, 2, 3].map(i => [40, 74 + i * 95, 238, 86]), 27); tile(310, 58, 560, 280, 24); mode(338, 104, 30, 250); word(842, 104, 30, 220, { a: "r" }); time(770, 262, 158, 440, { a: "r", w: 600 }); t(784, 262, "s", 42, C.dim);
      bg(R(338, 294, 504, 20, C.off, 'rx="10"')); if (S.f) st(R(338, 294, Math.max(20, 504 * S.f), 20, barOf("#5AA9F5"), 'rx="10"'));
      lights((s, i, on, c) => { const x = 310 + i * 143; tile(x, 350, 131, 114, 20); bg(circ(x + 65, 392, 22, C.off)); if (on) st(circ(x + 65, 392, 22, c)); t(x + 65, 446, s, 25, on ? C.text : C.dim, 600, "m"); });
      tile(886, 58, 370, 166, 24); speed(1130, 154, 104, 220, { a: "r", w: 600 }); mph(1144, 154, 30, 90); peak(910, 204, 24, 190, { c: C.label }); gap(1234, 204, 26, 120, { a: "r" }); tile(886, 238, 370, 226, 24); RUNS.forEach((s, i) => { t(910, 282 + i * 40, s, 26, C.label); run(i, 1234, 282 + i * 40, 28, 170, { a: "r", w: 600 }); }); split(910, 446, 24, 300, { c: C.label });
    },
  },

  // ============================================================== LIGHT GRID: hexagons joined by light trails
  Light_Grid: {
    MTools() {
      const h = hexp(230, 256, 192);
      const box = (i, x, y, w, hh, trail) => { const q = cut(x, y, w, hh, 20), m = y + hh / 2; st(lit(trail, C.cyan, 3) + shape(q, "#03161C") + line(q, "#12687C", 2) + ico(pic(i), x + 54, m, 60, C.cyan, 4)); name(i, x + 104, m + 2, 27); under(i, x + 104, m + 33, 19, w - 122); boxed(i, x, y, w, hh, 8); };
      apps(() => box(5, 522, 62, 734, 116, [[522, 120], [450, 120], [396, 200]]));
      [[522, 192], [912, 192], [522, 322], [912, 322]].forEach(([x, y], k) => box(k + 1, x, y, 344, 116, x > 600 ? [[866, y + 58], [912, y + 58]] : k ? [[522, 380], [450, 380], [396, 312]] : [[522, 250], [396, 250]]));
      st(shape(h, "#06252E") + lit(h, C.cyan, 4) + ico(0, 230, 180, 104, "#FFFFFF")); name(0, 230, 302, 50, "m"); under(0, 230, 346, 28, 300, "m", C.cyan); pick(0, 230, 256, () => { P.rings += line(hexp(230, 256, 206), C.ring, 5); });
    },
    MHybrid() {
      EIGHT.forEach(i => { const x = 116 + i % 4 * 186 + (i >> 2) * 93, y = 158 + (i >> 2) * 160, h = hexp(x, y, 100); bg(shape(h, "#020C10") + line(h, "#0F5566", 3)); level(i, (f, c) => { if (f) st(lit(along(h, f), c, 4)); }, C.cyan); value(i, x, y + 12, 42, 156, { a: "m" }); unit(i, x, y - 42, 24, 70, { a: "m" }); label(i, x, y + 46, 19, 168, { a: "m" }); });
      const cx = 1066, cy = 238, h = hexp(cx, cy, 176), z = along(h, P0).pop(); bg(shape(h, "#020C10") + line(h, "#07242C", 16));
      flow((a, b, c) => { const p = along(h, a), q = along(h, b); st((b > a ? lit([p[p.length - 1], ...q.slice(p.length - 1)], c, 9) : "") + circ(z[0], z[1], 9, "#FFFFFF")); }, C.cyan); bg(circ(z[0], z[1], 9, "#FFFFFF"));
      t(cx, cy - 66, "POWER", 28, C.label, 600, "m"); power(cx, cy + 34, 92, 250, { a: "m" }); t(cx, cy + 82, "kW", 32, C.amber, 600, "m"); answer(24, 462, 24, 560, 930); detail(980, 426, 276, 44, 24);
    },
    SaveDiag() {
      const cx = 206, cy = 216, h = hexp(cx, cy, 146); st(shape(h, "#06252E") + lit(h, C.cyan, 4) + ico(5, cx, cy - 38, 92, "#FFFFFF")); save(cx, cy + 52, 27, 244); focused(() => { P.rings += line(hexp(cx, cy, 160), C.ring, 5); });
      status(410, 116, 46, 840); step(410, 160, 28, 840); t(410, 216, MUST, 30, C.amber, 600); t(410, 254, WHEN, 26, C.label); t(410, 290, THEN, 26, C.label);
      const p = [[cx, 380], [cx, 392], [1240, 392]]; st(line(p, "#0B3540", 6) + lit(p, C.cyan, 3)); [0, 1, 2, 3, 4].forEach(i => { const x = 128 + i * 254, q = hexp(x, 392, 15); st(shape(q, i ? "#03161C" : C.cyan) + line(q, C.cyan, 3)); snap(i, x, 446, 22, 208, { a: "m" }); });
    },
    MLaunch() {
      const p = [[700, 330], [700, 120], [752, 68], [1204, 68], [1256, 120], [1256, 300], [1204, 352], [1010, 352], [960, 302], [900, 302], [850, 352], [752, 352], [712, 336]]; bg(line(p, "#07242C", 18));
      if (S.f) { const q = along(p, S.f), e = q[q.length - 1]; st(lit(q, barOf(C.cyan), 9) + circ(e[0], e[1], 12, "#FFFFFF") + line([[684, 330], [716, 330]], "#FFFFFF", 6)); } bg(line([[684, 330], [716, 330]], "#FFFFFF", 6)); speed(978, 220, 136, 300, { a: "m", w: 600 }); mph(978, 264, 30, 110, { a: "m" });
      lights((s, i, on, c) => { const x = 24 + i * 160, q = cut(x, 58, 150, 48, 14); if (on) st(shape(q, mix("#03161C", c, .3)) + line(q, c, 3)); else bg(shape(q, "#03161C") + line(q, "#0F5566", 1.5)); t(x + 75, 92, s, 27, on ? "#FFFFFF" : C.dim, 600, "m"); });
      mode(24, 146, 27, 240); word(654, 146, 27, 200, { a: "r" }); time(590, 270, 150, 540, { a: "r", w: 600 }); t(604, 270, "s", 38, C.dim); split(24, 310, 25, 200); peak(340, 310, 25, 200, { a: "m" }); gap(654, 310, 25, 150, { a: "r" });
      RUNS.forEach((s, i) => { const x = 24 + i * 160; t(x, 346, s, 22, C.dim); run(i, x, 378, 26, 150, { w: 600 }); }); keys(400, 60);
    },
  },

  // ============================================================== GRID RUNNER: the floor, the light walls, the bikes
  Grid_Runner: {
    MTools() {
      const top = x => 78 + (x - 462) * .05;   // the wall's top edge falls away to the right
      [[[24, 70], [444, 70], [444, 410], [24, 410]], ...[0, 1, 2, 3, 4].map(k => { const x = 462 + k * 159, e = x + 146; return [[x, top(x)], [e, top(e)], [e, 480 - top(e)], [x, 480 - top(x)]]; })].forEach((p, k) => { const i = ORDER[k]; each(i, () => {
        const cx = (p[0][0] + p[1][0]) / 2, q = closed(p); st(shape(p, "#031519", 'fill-opacity=".92"') + line(q, C.cyan, 8, 'stroke-opacity=".16"') + line(q, C.cyan, i ? 2.5 : 4) + ico(pic(i), cx, i ? 190 : 184, i ? 68 : 140, i ? C.cyan : "#FFFFFF", i ? 5 : 4));
        if (i) { ITEMS[i].split(" ").forEach((s, n) => t(cx, 268 + 29 * n, s, 22, C.text, 600, "m")); if (i === 5) halves(said(5)).forEach((s, n) => t(cx, 334 + 20 * n, s, 18, C.label, 500, "m")); boxed(i, cx - 66, 120, 132, 250, 2); } else { name(0, cx, 318, 52, "m"); under(0, cx, 364, 28, 390, "m", C.cyan); boxed(0, 24, 70, 420, 340, 2); }
      }); });
      t(640, 456, "Turn to look along the wall", 23, C.label, 500, "m");
    },
    MHybrid() {
      const X = v => 24 + 800 * v;
      EIGHT.forEach(i => { const x = 24 + i % 4 * 311, y = i < 4 ? 56 : 290, p = cut(x, y, 299, 108, 16); bg(shape(p, "#031519") + line(p, "#0F5566", 1.5)); label(i, x + 18, y + 32, 19, 268); value(i, x + 222, y + 84, 44, 200, { a: "r" }); unit(i, x + 232, y + 84, 24, 60); level(i, (f, c) => { if (f) st(R(x + 18, y + 96, 262 * f, 4, c)); }, C.cyan); });
      bg(line([[24, 262], [1256, 262]], "#0F5566", 2) + line([[24, 186], [1256, 186]], "#0F5566", 1) + R(X(P0) - 2, 184, 4, 80, "#FFFFFF"));
      flow((a, b, c, p) => { const w = X(b) - X(a), e = S.kw < 0 ? Math.max(108, X(p)) : X(p); st(R(X(a), 206, w, 48, c, 'opacity=".28"') + R(X(a), 206, w, 5, c) + (S.kw < 0 ? `<g transform="translate(${2 * e} 0) scale(-1 1)">${bike(e, 240, c)}</g>` : bike(e, 240, c)) + R(X(P0) - 2, 184, 4, 80, "#FFFFFF")); }, C.cyan);
      t(24, 282, "charging", 19, C.cyan, 600); t(912, 282, "using", 19, C.amber, 600, "r"); power(1170, 246, 60, 230, { a: "r" }); t(1184, 246, "kW", 28, C.dim); answer(24, 456, 22, 560, 930); detail(980, 420, 276, 48, 22);
    },
    SaveDiag() {
      const cx = 640, cy = 220; bg(circ(cx, cy, 150, "#031519") + circ(cx, cy, 112, "none", 'stroke="#0F5566" stroke-width="2"')); for (const [w, o] of [[34, .12], [18, .3], [8, 1]]) st(circ(cx, cy, 142, "none", `stroke="${C.cyan}" stroke-width="${w}" stroke-opacity="${o}"`)); st(ico(5, cx, cy - 30, 84, "#FFFFFF")); save(cx, cy + 56, 22, 236); focused(() => { P.rings += circ(cx, cy, 160, "none", `stroke="${C.ring}" stroke-width="5"`); });
      status(cx, 420, 30, 1230, { a: "m" }); step(cx, 456, 22, 1100, { a: "m" }); [[[24, 64], [420, 92], [420, 346], [24, 374]], [[860, 92], [1256, 64], [1256, 374], [860, 346]]].forEach(p => bg(shape(p, "#031519", 'fill-opacity=".9"') + line(closed(p), "#0F5566", 2)));
      t(48, 130, "Before you press", 24, C.cyan, 600); [MUST, "Press after a problem", "Then use the laptop:", "Get diagnostics"].forEach((s, i) => t(48, 180 + i * 46, s, 22, i ? C.text : C.amber)); t(884, 130, "Saved snapshots", 24, C.cyan, 600); [0, 1, 2, 3, 4].forEach(i => snap(i, 884, 174 + i * 38, 21, 360));
    },
    MLaunch() {
      lights((s, i, on, c) => { const x = 64 + i * 100; bg(circ(x, 88, 24, "#031519", 'stroke="#0F5566" stroke-width="3"')); if (on) st(circ(x, 88, 24, c)); t(x, 138, s, 19, on ? C.text : C.dim, 600, "m"); });
      time(608, 156, 98, 356, { a: "m", w: 600 }); mode(806, 92, 21, 190); word(806, 128, 21, 190); gap(806, 164, 21, 150); speed(1166, 156, 68, 180, { a: "r", w: 600 }); mph(1176, 156, 21, 80);
      bg(R(0, 190, 1280, 128, "#02090B", 'opacity=".6"') + line([[0, 190], [1280, 190]], "#0F5566", 2) + line([[0, 254], [1280, 254]], "#0F5566", 1) + line([[0, 318], [1280, 318]], "#0F5566", 2)); t(1250, 232, "Finish", 22, C.dim, 600, "r"); split(24, 232, 24, 240); peak(500, 232, 24, 260, { a: "m" }); for (let i = 0; i < 8; i++) bg(R(1220 + i % 2 * 14, 258 + i * 7, 14, 7, "#FFFFFF"));
      if (S.f !== undefined) { const e = 24 + 1112 * S.f, c = barOf(C.cyan); st(R(24, 264, e - 24, 46, c, 'opacity=".25"') + R(24, 264, e - 24, 5, c) + bike(e, 296, c)); }
      RUNS.forEach((s, i) => { const x = 24 + i * 311; t(x, 362, s, 22, C.label); run(i, x + 290, 364, 28, 180, { a: "r", w: 600 }); bg(R(x, 376, 290, 2, i ? "#0F5566" : C.amber)); }); keys(398, 62);
    },
  },

  // ============================================================== FUTURE: holograms over a curved deck
  Future: {
    MTools() {
      const cx = 250; bg(shape([[166, 390], [334, 390], [410, 70], [90, 70]], grad(0, 390, 0, 70, [[0, "#C6FF3D", .34], [1, "#C6FF3D", 0]]))); st([[108, 25, 3, 1], [150, 36, 2, .5], [196, 48, 1.5, .3]].map(([a, b, w, o]) => oval(cx, 394, a, b, "#C6FF3D", w, `stroke-opacity="${o}"`)).join("") + ico(0, cx, 146, 160, "#FFFFFF", 3)); name(0, cx, 286, 54, "m"); under(0, cx, 328, 30, 320, "m", "#C6FF3D"); pick(0, cx, 394, () => { P.rings += oval(cx, 394, 122, 32, C.ring, 7) + oval(cx, 394, 206, 54, C.ring, 4); });
      const pane = (i, x, y, w, h) => { const p = slope(x, y, w, h, 20), m = y + h / 2; st(shape(p, "#0E1A20", 'fill-opacity=".9"') + line(closed(p), "#3C5662", 2) + ico(pic(i), x + 66, m, 56, "#C6FF3D", 3.5)); name(i, x + 114, m - 2, 28); under(i, x + 114, m + 28, 20, w - 150); boxed(i, x, y, w, h, 6); };
      apps(() => pane(5, 486, 70, 760, 112));
      [[486, 196], [876, 196], [486, 322], [876, 322]].forEach(([x, y], k) => pane(k + 1, x, y, 370, 112));
    },
    MHybrid() {
      EIGHT.forEach(i => { const x = 24 + i % 4 * 311, y = 56 + (i >> 2) * 112, p = slope(x, y, 299, 102, 18); bg(shape(p, "#0E1A20", 'fill-opacity=".8"') + line([p[0], [p[0][0] + 60, y]], "#C6FF3D", 3)); label(i, x + 30, y + 32, 20, 250); value(i, x + 204, y + 82, 46, 176, { a: "r" }); unit(i, x + 214, y + 82, 24, 64); level(i, (f, c) => { if (f) st(R(x + 24, y + 93, 230 * f, 4, c)); }); });
      const cx = 640, cy = -905, r = 1300, A = v => 112.6 - 45.2 * v; for (let i = 0; i < 41; i++) { const a = A((i + .1) / 41), b = A((i + .9) / 41), v = -20 + i * 1.5; bg(arc(cx, cy, r, b, a, 30, C.off)); if (S.kw !== undefined && (S.kw < 0 ? v >= S.kw && v <= 0 : v >= 0 && v <= S.kw)) st(arc(cx, cy, r, b, a, 30, S.kw < 0 ? "#C6FF3D" : C.amber)); } if (S.kw !== undefined) st(seg(cx, cy, r - 24, r + 24, A(P0), 4, "#FFFFFF")); bg(seg(cx, cy, r - 24, r + 24, A(P0), 4, "#FFFFFF"));
      power(640, 346, 68, 190, { a: "m" }); t(742, 346, "kW", 28, C.dim); t(136, 372, "charging", 24, "#C6FF3D", 600); t(1144, 372, "using", 24, C.amber, 600, "r"); answer(640, 454, 22, 460, 720, { a: "m" }); detail(1010, 426, 246, 44, 22);
    },
    SaveDiag() {
      const cx = 640; bg(shape([[560, 366], [720, 366], [790, 100], [490, 100]], grad(0, 366, 0, 100, [[0, "#C6FF3D", .36], [1, "#C6FF3D", 0]]))); st([[104, 24, 3, 1], [146, 34, 2, .5], [190, 45, 1.5, .3]].map(([a, b, w, o]) => oval(cx, 366, a, b, "#C6FF3D", w, `stroke-opacity="${o}"`)).join("") + G(cx, 222, 1.5, '<path d="M-44 -62H22L48 -36V62H-44ZM22 -62V-36H48M-26 -14H28M-26 8H28M-26 30H8" fill="#C6FF3D" fill-opacity=".10" stroke="#E9FFC0" stroke-width="3"/>'));
      status(24, 92, 34, 1232); step(24, 132, 22, 460); t(24, 236, MUST, 27, C.amber, 600); t(24, 274, WHEN, 24, C.label); t(24, 312, "Then connect the laptop", 24, C.label); t(1256, 134, "Saved snapshots", 24, "#C6FF3D", 600, "r"); [0, 1, 2, 3, 4].forEach(i => { const p = slope(866 + i * 10, 146 + i * 48, 390 - i * 10, 42, 12); bg(shape(p, "#0E1A20") + line([p[0], p[3]], i ? "#3C5662" : "#C6FF3D", 3)); snap(i, 1236, 175 + i * 48, 24, 330, { a: "r" }); }); saveKey(340, 416, 600, 52, 30, { on: 1 });
    },
    MLaunch() {
      const cx = 640, cy = -1620, r = 2000, A = v => 106.26 - 32.52 * v; for (let i = 0; i < 31; i++) { const a = A((i + .12) / 31), b = A((i + .88) / 31), w = 16 + i * 1.1; bg(arc(cx, cy, r, b, a, w, C.off)); if (i < Math.round(31 * (S.f || 0))) st(arc(cx, cy, r, b, a, w, barOf(mix("#FFFFFF", "#C6FF3D", Math.min(1, i / 14))))); }
      bg(shape([[530, 330], [750, 330], [880, 60], [400, 60]], grad(0, 330, 0, 60, [[0, "#C6FF3D", .22], [1, "#C6FF3D", 0]]))); time(640, 236, 158, 460, { a: "m", w: 600 }); mode(640, 92, 27, 240, { a: "m" }); word(640, 282, 29, 220, { a: "m" });
      lights((s, i, on, c) => { const y = 62 + i * 54, p = slope(24 + i * 12, y, 190, 46, 14); if (on) st(shape(p, c)); else bg(shape(p, "#0E1A20")); t(119 + i * 12, y + 32, s, 25, on ? "#0A1200" : C.dim, 600, "m"); }); speed(392, 180, 80, 160, { a: "r", w: 600 }); mph(392, 216, 25, 90, { a: "r" });
      RUNS.forEach((s, i) => { const y = 62 + i * 54, p = slope(938 - i * 12, y, 318, 46, 14); bg(shape(p, "#0E1A20")); t(966 - i * 12, y + 32, s, 24, C.label); run(i, 1232 - i * 12, y + 33, 27, 150, { a: "r", w: 600 }); }); split(270, 282, 23, 200); gap(888, 282, 24, 140, { a: "r" }); peak(640, 326, 24, 220, { a: "m" }); keys(412, 52);
    },
  },
};

// ============================================================== STUDIO and CHROME: one layout, plain tiles and a ring (looks3.js)
NEW.Studio = NEW.Chrome = {
  MTools() {   // as approved: plain tiles, no drawings; the accent colour in use is a short bar. App themes stands above iDrive theme.
    t(24, 84, "Screen effects", 20, C.label); B(24, 100, 921, 130, "", {}); boxed(0, 24, 100, 921, 130, 14); name(0, 484, 158, 30, "m"); under(0, 484, 202, 22, 600, "m", C.cyan);
    t(957, 84, "Apps", 20, C.label); apps(() => { B(957, 100, 299, 130, "", {}); boxed(5, 957, 100, 299, 130, 14); name(5, 1107, 162, 26, "m"); under(5, 1107, 194, 18, 270, "m"); });
    t(24, 278, "Car", 20, C.label);
    for (let i = 1; i < 5; i++) { const x = 24 + (i - 1) * 311, cx = x + 150; B(x, 292, 299, 130, "", {}); boxed(i, x, 292, 299, 130, 14); name(i, cx, i === 3 ? 339 : 354, 26, "m"); under(i, cx, i === 3 ? 402 : 386, 18, 270, "m"); }
    PLACES.drop = [`<rect x="736" y="358" width="120" height="14" rx="3"/>`, `<rect x="736" y="358" width="120" height="14" rx="3" fill="none"/>`];
  },
  MHybrid() {
    EIGHT.forEach(i => { const x = 24 + i % 4 * 228, y = 62 + (i >> 2) * 174; tile(x, y, 218, 164, 14); label(i, x + 18, y + 36, 20, 184); value(i, x + 18, y + 100, 40, 150, { w: 500 }); unit(i, x + 204, y + 100, 18, 40, { a: "r" });
      level(i, (f, c) => steps(x + 18, y + 130, 182, 12, 16, f, c)); });
    const x = 956, w = 280; tile(936, 62, 320, 338, 14); t(x, 98, "Power", 20, C.label); power(1096, 200, 72, 280, { a: "m", w: 500 }); t(1096, 246, "kW", 24, C.dim, 500, "m");
    bar(x, 290, w, 34, 24, 0, C.off, 3); bg(R(x + w * P0 - 1, 280, 2, 54, C.text)); t(x, 366, "charging", 18, C.green); t(x + w, 366, "using", 18, C.amber, 500, "r");
    flow((a, b, c) => st(R(x + w * a, 290, w * (b - a), 34, c) + R(x + w * P0 - 1, 280, 2, 54, C.text)));
    tile(24, 412, 1232, 48, 14); live("most", 992, 36, 22, 90, { a: "r", w: 600, c: C.amber }); live("hybrid", 48, 444, 22, 600, { c: C.text }); live("warn", 48, 444, 22, 1180, { c: C.amber });
    detail(1008, 6, 250, 44, 20);
  },
  SaveDiag() {
    saveKey(1010, 10, 246, 36, 20); tile(24, 58, 610, 290, 14); status(48, 112, 28, 562); step(48, 160, 20, 562); t(48, 226, MUST + ".", 24, C.amber, 600);
    tile(646, 58, 610, 290, 14); t(670, 100, "Saved snapshots", 24, C.text, 600); [0, 1, 2, 3, 4].forEach(i => { hline(670, 110 + i * 44, 562); snap(i, 670, 142 + i * 44, 20, 562, { c: i ? C.label : C.text }); });
    t(24, 388, "Press Save diagnostics straight after a problem. It takes about 2 minutes.", 20, C.text);
    t(24, 422, "Next time you connect the laptop, Get diagnostics in the installer collects the snapshots.", 18, C.label);
    t(24, 454, "Keeps the newest 5 (3 MB each at most). Saves only on the iDrive; nothing leaves the car.", 18, C.label);
  },
  MLaunch() {
    const R_ = LK.RING; R_.dial(640, 222, 150, 0, { n: 50, m: 5 }); if (S.f) st(R_.k.arc(640, 222, 149, 135, 135 + 270 * S.f, barOf(R_.k.lit)));
    mode(640, 150, 22, 220, { a: "m" }); time(640, 262, 88, 250, { a: "m" }); t(640, 300, "SECONDS", 18, C.dim, 500, "m"); word(640, 340, 20, 200, { a: "m" });
    lights((s, i, on, c) => { const y = 104 + i * 54; bg(circ(52, y - 8, 9, "none", `stroke="${R_.k.tickOff}" stroke-width="2"`)); if (on) st(circ(52, y - 8, 9, c)); t(76, y, s, 24, on ? C.text : C.dim); });
    split(40, 330, 22, 330); peak(40, 368, 22, 330, { c: C.label }); speed(1170, 122, 64, 170, { a: "r" }); mph(1180, 122, 22, 60);
    RUNS.forEach((s, i) => { const y = 176 + i * 44; t(850, y, s.toUpperCase(), 20, C.label); run(i, 1240, y, 26, 160, { a: "r" }); }); gap(1240, 368, 22, 200, { a: "r" }); keys(400, 56);
  },
};

// The looks of 2026-12-22 (design kit looks5-10.js) keep their MLaunch beside their other pages, in looks/<Look>.js:
// LAUNCH_LOOK = h => function drawing the whole screen, h = these parts (h.S: the state being drawn).
// The Studio pages give tile() a corner radius; some looks' tiles take a colour there instead.
if (globalThis.LAUNCH_LOOK && LOOKS[LOOK]?.tile) { const K = LOOKS[LOOK], T = K.tile; K.tile = (x, y, w, h, c) => T.call(K, x, y, w, h, typeof c === "string" ? c : undefined); }
if (globalThis.LAUNCH_LOOK) NEW[LOOK] = { ...NEW.Studio, MLaunch: LAUNCH_LOOK({ get S() { return S; }, time, speed, run, split, peak, gap, mode, mph, word, lights, lightOf, barOf, keys, keysAt, RUNS, NAMED, WORDS, live, says, graph }) };

// The whole screen of one app in state s: what is behind, the parts and letters over it, the knob ring, the live texts.
globalThis.REDESIGN = {
  has: (look, app) => app in (NEW[look] || {}),
  draw(look, app, s) {
    S = s; PLACES = {};
    start(app + look, "r" + Object.entries(s).flat().map(v => typeof v === "object" ? Object.values(v).join("") : v).join("_"));
    const parts = [];   // each lit part on its own, to see which ones a state changes
    Object.defineProperty(P, "st", { get: () => parts.join(""), set(v) { const now = parts.join(""); if (v.startsWith(now)) return void parts.push(v.slice(now.length));
      while (parts.length && parts.join("").length > v.length) parts.pop();   // back to an earlier part (apps())
      if (parts.join("") !== v) parts.splice(0, parts.length, v); } });
    if (app === "MLaunch") head("Launch", ""); else if (LK.head) LK.head(); else bg(R(0, 0, 1280, 480, C.bg));   // the others: the car draws the title
    NEW[look][app]();
    return { page: P, parts: parts.filter(Boolean), places: PLACES };
  },
};
}
