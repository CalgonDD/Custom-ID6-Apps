// Neon: pink and blue light. MBoost's small lines take the app's own colours (cold, warm, too high).
const K = LOOKS.Neon, DX = 422, glowRing = (cx, cy, r, f, sw, c) => { const n = 40; for (const [w, o] of [[2.4, .18], [1, 1]]) for (let i = 0; i < Math.round(f * n); i++) st(arc(cx, cy, r, 135 + 270 * i / n - .4, 135 + 270 * (i + 1) / n + .4, sw * w, c(i / n), `stroke-opacity="${o}"`)); };
const DESIGN_LOOK = {
  async MTemps(X) {
    const X0 = 218, Y = 210, a = 135 + 270 * WARM;
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { bg(arc(X0 + i * DX, Y, 142, 135, 405, 20, C.off)); bg(seg(X0 + i * DX, Y, 124, 166, a, 4, "#FFFFFF")); } },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(X0 + i * DX, Y + 160, s, 30, C.text, 600, "m")),
      step: { box: i => [X0 - 170 + i * DX, 40, 340, 380], draw(s, f, word) { const h = heat(s, C.cyan); glowRing(X0, Y, 142, s / 20, 20, v => s > 14 ? mix(C.cyan, h, Math.min(1, v * 1.2)) : mix("#3B6BFF", s <= 6 ? C.cyan : C.pink, v * 20 / s)); bg(""); st(seg(X0, Y, 124, 166, a, 4, "#FFFFFF")); L(X0, Y + 196, word, { w: 500, z: 26, c: h, a: "m" }); } },
      number: { x: i => X0 + i * DX, y: Y + 32, z: 88, w: 600, c: C.text, uz: 26, uc: C.dim },
      warm: { box: i => [X0 + 118 + i * DX, 78, 80, 44], draw: v => { const [x, y] = pt(X0, Y, 190, a); L(x + 4, y + 8, v + "°", { w: 500, z: 22, c: C.label, a: "m" }); } },
      guide: guideAt(1256, 458, 24, 440), status: at(24, 458, 24, 620),
    });
  },
  async MBoost(X) {
    const c = i => [i % 2 ? 876 : 24, 62 + (i >> 1) * 88];
    await boostParts(X, {
      palette: { 0: C.amber, 1: C.cyan, 3: C.pink, 7: C.red, 8: null },
      fixed() { head("Boost", ""); bg(arc(640, 238, 172, 135, 405, 22, C.off) + circ(640, 238, 142, "none", 'stroke="#4A2E8C"')); for (let i = 0; i < 8; i++) bg(R(c(i)[0], c(i)[1] + 72, 380, 3, C.off)); },
      strip: { ...dot(340, 447, 6), text: at(640, 455, 22, 560, "m") },
      small: { bar: i => [c(i)[0], c(i)[1] + 69, 380, 9], draw: (f, k) => st(R(24, 131, Math.round(380 * f), 9, k, 'opacity=".25"') + R(24, 134, Math.round(380 * f), 3, k)),
        name: i => at(c(i)[0], c(i)[1] + 54, 25, 176, "l", { c: C.label }), value: i => at(c(i)[0] + 380, c(i)[1] + 56, 40, 222, "r", { w: 600 }) },
      hero: { bar: [430, 28, 420, 390], draw: (f, k) => glowRing(640, 238, 172, f, 22, v => k || mix(C.cyan, C.pink, v)),
        name: at(640, 172, 28, 220, "m", { c: C.label }), value: at(640, 274, 84, 278, "m", { w: 600 }), unit: wordAt(640, 324, 32, 110, "m", C.cyan) },
    });
  },
  async MLaunch(X) {
    const pill = (y, c, on) => (on ? R(21, y - 3, 186, 72, "none", `rx="36" stroke="${c}" stroke-width="8" stroke-opacity=".22"`) : "") + R(24, y, 180, 66, on ? mix("#100A24", c, .22) : "#100A24", `rx="33" stroke="${c}" stroke-width="2.5"`);
    await launchParts(X, {
      fixed() { head("Launch", ""); for (let i = 0; i < 4; i++) bg(pill(62 + i * 80, "#4A2E8C")); t(804, 256, "s", 40, C.cyan); for (let i = 0; i < 31; i++) bg(R(236 + i * 19.7, 284, 15, 14, C.off)); tile(872, 58, 384, 322); runNames(894, 208, 47, 26); },
      lights: { box: [12, 50, 204, 334], draw(i, s, on) { const y = 62 + i * 80; if (on) st(pill(y, [C.amber, C.cyan, C.green, C.red][i], 1)); t(114, y + 43, s, 28, on ? "#FFFFFF" : C.dim, 600, "m"); } },
      bar: { box: [236, 284, 610, 14], colours: [null, C.green, C.pink, C.red], draw: (f, c) => { for (let i = 0; i < Math.round(31 * f); i++) st(R(236 + i * 19.7, 284, 15, 14, c || mix(C.cyan, C.pink, i / 30))); } },
      mode: wordAt(236, 96, 28, 280, "l", C.label), word: wordAt(846, 96, 28, 200, "r", null, 600), unit: wordAt(1150, 148, 26, 90, "l", C.pink),
      time: at(790, 256, 164, 560, "r", { w: 600 }), speed: at(1136, 148, 84, 230, "r", { w: 600 }), run: runs(1234, 208, 47, 28, 180, C.pink),
      split: at(236, 354, 26, 230), peak: at(560, 354, 26, 230, "m"), gap: at(846, 354, 26, 150, "r"), tiles: [24, 396, 1232, 60],
    });
  },
  async MShift(X) {
    const cx = 640, cy = 412, r = 336;
    await shiftParts(X, {
      fixed() { head("Shift", ""); for (let i = -9; i <= 9; i++) bg(`<line x1="${640 + i * 60}" y1="412" x2="${640 + i * 210}" y2="480" stroke="#4A2E8C" stroke-opacity=".6"/>`); [412, 422, 437, 458].forEach(y => bg(R(0, y, 1280, 1, "#4A2E8C", 'opacity=".6"')));
        for (let i = 0; i < 64; i++) bg(arc(cx, cy, r, 180 + 180 * i / 64 + .5, 180 + 180 * (i + 1) / 64 - .5, 34, C.off)); for (let i = 0; i <= 8; i++) { const [x, y] = pt(cx, cy, r - 40, 180 + i * 22.5); t(x, i % 8 ? y + 8 : y - 8, i, 24, i > 6 ? C.red : C.label, 600, "m"); }
        t(24, 246, "Speed", 26, C.label); t(1256, 246, "Engine", 26, C.label, 500, "r"); t(1256, 386, "rpm", 28, C.pink, 500, "r"); },
      half: { box: h => [270 + 370 * h, 40, 370, 376], draw(h, n) { for (let i = 32 * h; i < 32 * h + 2 * n; i++) { const a = 180 + 180 * i / 64 + .5, b = 180 + 180 * (i + 1) / 64 - .5, c = i * 125 >= 6500 ? C.red : mix(C.cyan, C.pink, Math.min(1, i * 125 / 6500)); st(arc(cx, cy, r, a - .4, b + .4, 58, c, 'stroke-opacity=".16"') + arc(cx, cy, r, a, b, 34, c)); } } },
      mark: { box: [540, 372, 200, 34], draw: v => t(640, 396, "Shift at " + v, 22, C.dim, 500, "m") },
      word: { box: [540, 144, 200, 44], draw: k => t(640, 176, { gear: "Gear", nodata: "No data", shift: "SHIFT" }[k], k === "shift" ? 34 : 26, k === "shift" ? C.red : C.label, 600, "m") },
      gear: { box: [540, 184, 200, 180], draw: (g, bad) => L(640, 352, g, { w: 600, z: 206, c: bad ? C.red : C.text, a: "m" }) },
      number: { speed: 122, rpm: 1140, y: 346, z: 88, w: 600, c: C.text }, legend: wordAt(24, 386, 28, 100, "l", C.cyan),
    });
  },
};
