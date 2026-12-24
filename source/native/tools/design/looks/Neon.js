// Neon: pink and blue light. MBoost's small lines take the app's own colours (cold, warm, too high).
const DESIGN_LOOK = {
  async MTemps(X) {   // three arches, one in the other
    const cx = 372, cy = 416, r = i => 318 - i * 76, cs = [C.amber, "#FF3DA5", C.cyan], y = i => 62 + i * 116;
    await tempsParts(X, {
      fixed() {
        head("Temps", ""); t(cx, 344, "warm at", 22, C.dim, 500, "m"); t(cx, 412, "the white line", 20, C.dim, 500, "m");
        cs.forEach((c, i) => { bg(arc(cx, cy, r(i), 180, 360, 44, C.off) + R(770, y(i), 6, 92, c) + R(cx - 90 + i * 66, 386, 48, 3, c)); t(cx - r(i), cy + 36, i + 1, 28, c, 600, "m"); t(800, y(i) + 38, i + 1, 34, c, 600); });
      },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(834, y(i) + 38, s, 28, C.text, 600)),
      step: { own(i, s, word) { const c = s > 19 ? C.red : cs[i], e = 180 + 9 * s; if (s) st(arc(cx, cy, r(i), 180, e, 62, c, 'stroke-opacity=".16"') + arc(cx, cy, r(i), 180, e, 44, c)); st(seg(cx, cy, r(i) - 26, r(i) + 26, 180 + 180 * WARM, 5, "#FFFFFF")); L(834, y(i) + 78, word, { w: 500, z: 27, c }); } },
      number: { x: () => 1130, y: y(0) + 80, dy: 116, z: 84, w: 600, c: C.text, uz: 28, uc: C.dim },
      warm: { box: i => [cx - 94 + i * 66, 358, 60, 30], draw: v => L(cx - 66, 380, v + "°", { w: 500, z: 22, c: C.text, a: "m" }) },
      guide: guideAt(1256, 462, 22, 360), status: at(290, 462, 22, 590),
    });
  },
  async MBoost(X) {   // light tubes: the big one climbs, the small ones stand beside their readings
    const c = i => [436 + (i % 4) * 208, 64 + (i >> 2) * 190], tube = (x, y, w, h, k) => R(x - 5, y - 5, w + 10, h + 10, k, `rx="${w / 2 + 5}" opacity=".2"`) + R(x, y, w, h, k, `rx="${w / 2}"`);
    const big = i => [24 + i * 23, 360 - i * 7, 16, 40 + i * 7];
    await boostParts(X, {
      palette: { 0: C.amber, 1: C.cyan, 3: C.pink, 7: C.red, 8: null },
      fixed() { head("Boost", ""); for (let i = 0; i < 16; i++) bg(R(...big(i), C.off, 'rx="8"')); for (let i = 0; i < 8; i++) bg(R(c(i)[0] + 6, c(i)[1], 22, 166, C.off, 'rx="11"')); },
      strip: { ...dot(34, 447, 6), text: at(56, 455, 22, 1190) },
      small: { bar: i => [c(i)[0], c(i)[1] - 6, 34, 178], draw(f, k) { const h = Math.max(22, Math.round(166 * f)); st(tube(442, 230 - h, 22, h, k)); },
        name: i => at(c(i)[0] + 44, c(i)[1] + 62, 21, 158, "l", { c: C.label }), value: i => at(c(i)[0] + 44, c(i)[1] + 104, 29, 160, "l", { w: 600 }) },
      hero: { bar: [16, 244, 390, 166], draw(f, k) { for (let i = 0; i < Math.round(16 * f); i++) st(tube(...big(i), k || mix(C.cyan, C.pink, i / 15))); },
        name: at(24, 100, 30, 380, "l", { c: C.label }), value: at(316, 220, 92, 300, "r", { w: 600 }), unit: wordAt(328, 224, 32, 96, "l", C.pink) },
    });
  },
  async MShift(X) {
    const cx = 640, cy = 412, r = 336;
    await shiftParts(X, {
      fixed() { head("Shift", ""); for (let i = -9; i <= 9; i++) bg(`<line x1="${640 + i * 60}" y1="412" x2="${640 + i * 210}" y2="480" stroke="#4A2E8C" stroke-opacity=".6"/>`); [412, 422, 437, 458].forEach(y => bg(R(0, y, 1280, 1, "#4A2E8C", 'opacity=".6"')));
        for (let i = 0; i < 64; i++) bg(arc(cx, cy, r, 180 + 180 * i / 64 + .5, 180 + 180 * (i + 1) / 64 - .5, 34, C.off)); for (let i = 0; i <= NK; i++) { const [x, y] = pt(cx, cy, r - 40, 180 + i * 180 / NK); t(x, i % NK ? y + 8 : y - 8, i, 24, i * 1000 >= RED ? C.red : C.label, 600, "m"); }
        t(24, 246, "Speed", 26, C.label); t(1256, 246, "Engine", 26, C.label, 500, "r"); t(1256, 386, "rpm", 28, C.pink, 500, "r"); },
      half: { box: h => [270 + 370 * h, 40, 370, 376], draw(h, n) { for (let i = 32 * h; i < 32 * h + 2 * n; i++) { const a = 180 + 180 * i / 64 + .5, b = 180 + 180 * (i + 1) / 64 - .5, c = i * STEP / 2 >= RED ? C.red : mix(C.cyan, C.pink, Math.min(1, i * STEP / 2 / RED)); st(arc(cx, cy, r, a - .4, b + .4, 58, c, 'stroke-opacity=".16"') + arc(cx, cy, r, a, b, 34, c)); } } },
      mark: { box: [540, 372, 200, 34], draw: v => t(640, 396, "Shift at " + v, 22, C.dim, 500, "m") },
      word: { box: [540, 144, 200, 44], draw: k => t(640, 176, { gear: "Gear", nodata: "No data", shift: "SHIFT" }[k], k === "shift" ? 34 : 26, k === "shift" ? C.red : C.label, 600, "m") },
      gear: { box: [540, 184, 200, 180], draw: (g, bad) => L(640, 352, g, { w: 600, z: 206, c: bad ? C.red : C.text, a: "m" }) },
      number: { speed: 122, rpm: 1140, y: 346, z: 88, w: 600, c: C.text }, legend: wordAt(24, 386, 28, 100, "l", C.cyan),
    });
  },
};
