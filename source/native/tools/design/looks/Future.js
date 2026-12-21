// Future: a spaceship's hologram display. The turbine's 32 blades and the stacked rings light up in the app's steps.
const K = LOOKS.Future, LIME = "#C6FF3D", ramp = v => mix("#F7FBFF", LIME, Math.min(1, v));
const DESIGN_LOOK = {
  async MTemps(X) {
    const x = i => 24 + i * 416, w = 400, y = j => 366 - 13.4 * j;
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { const q = x(i) + 100; tile(x(i), 58, w, 348); bg(K.ell(q, 378, 88, 17, "#8FB0C2", 1.5, 'stroke-dasharray="18 7"')); for (let j = 0; j < 20; j++) bg(K.ell(q, y(j), 72, 11, "#33454F", 2)); bg(R(q + 62, y(13.5) - 2, 34, 4, "#FFFFFF")); } },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + w - 20, 100, s, 30, C.text, 600, "r")),
      step: { box: i => [x(i) + 14, 90, 372, 314], draw(s, f, word) { const c = s <= 6 ? "#8FD8FF" : s <= 14 ? C.amber : s <= 19 ? LIME : C.red, q = x(0) + 100; for (let j = 0; j < s; j++) st(K.ell(q, y(j), 72, 11, c, 4)); st(R(q + 62, y(13.5) - 2, 34, 4, "#FFFFFF")); L(x(0) + w - 20, 388, word, { w: 500, z: 28, c, a: "r" }); } },
      number: { x: i => x(i) + 288, y: 300, z: 74, w: 600, c: C.text, uz: 28, uc: C.dim },
      warm: { box: i => [x(i) + 200, Math.round(y(13.5)) - 18, 150, 36], draw: v => L(x(0) + 204, y(13.5) + 8, v + "° warm", { w: 500, z: 22, c: C.label }) },
      guide: guideAt(1256, 456, 26, 460), status: at(24, 456, 26, 680),
    });
  },
  async MBoost(X) {
    const c = i => [436 + ((i >> 1) + (i % 2) * 4) % 4 * 207, 60 + (i % 2) * 188], X0 = 226, Y = 250, N = 32;
    const blade = i => [[102, 0], [134, 6], [168, 17.5], [168, 24.5], [134, 13.5], [102, 8]].map(([r, q]) => pt(X0, Y, r, 90 + i * 360 / N + q));
    await boostParts(X, {
      palette: { 0: C.amber, 1: "#8FD8FF", 3: LIME, 7: C.red, 8: null },
      fixed() { head("Boost", ""); bg(circ(X0, Y, 178, "none", 'stroke="#4B6270" stroke-width="1.5" stroke-dasharray="40 8"') + circ(X0, Y, 96, "#070C10", 'stroke="#8FB0C2" stroke-width="1.5"')); for (let i = 0; i < N; i++) bg(shape(blade(i), "#1C2932")); for (let i = 0; i < 8; i++) { tile(...c(i), 199, 176); for (let j = 0; j < 16; j++) bg(R(c(i)[0] + 18 + j * 10.3, c(i)[1] + 140, 5, 18, "#263640")); } },
      strip: { ...dot(446, 449, 6), text: at(468, 458, 26, 780) },
      small: { bar: i => [c(i)[0] + 18, c(i)[1] + 140, 164, 18], draw: (f, k) => { for (let j = 0; j < Math.round(16 * f); j++) st(R(454 + j * 10.3, 200, 5, 18, k)); },
        name: i => at(c(i)[0] + 18, c(i)[1] + 38, 24, 170, "l", { c: C.label }), value: i => at(c(i)[0] + 18, c(i)[1] + 98, 32, 180, "l", { w: 600 }) },
      hero: { bar: [50, 74, 352, 352], draw: (f, k) => { for (let i = 0; i < Math.round(N * f); i++) st(shape(blade(i), k || ramp(i / 18))); },
        name: at(X0, 206, 24, 160, "m", { c: C.label }), value: at(X0, 270, 54, 190, "m", { w: 600 }), unit: wordAt(X0, 316, 28, 110, "m", LIME) },
    });
  },
  async MLaunch(X) {
    const flag = (i, on, c) => { const p = K.slant(24 + i * 206, 58, 200, 48, 14); return shape(p, on ? c : "#131E26") + line(p, on ? "#EFFFC4" : "#33454F", 1.5); };
    const step = i => { const h = 6 + 34 * (i / 30) ** 1.6, x = 24 + i * 26.4; return [[x + 5, 334 - h], [x + 22, 334 - h * 1.04], [x + 17, 334], [x, 334]]; };
    await launchParts(X, {
      fixed() { head("Launch", ""); for (let i = 0; i < 4; i++) bg(flag(i)); for (let i = 0; i < 31; i++) bg(shape(step(i), "#1C2932")); t(714, 268, "s", 42, C.dim); tile(864, 58, 392, 322); runNames(888, 208, 47, 26); },
      lights: { box: [16, 50, 836, 64], draw(i, s, on) { if (on) st(flag(i, 1, [C.amber, "#EAF2F7", LIME, C.red][i])); t(124 + i * 206, 91, s, 28, on ? C.on : C.dim, 600, "m"); } },
      bar: { box: [20, 290, 832, 48], colours: [null, LIME, C.amber, C.red], draw: (f, c) => { for (let i = 0; i < Math.round(31 * f); i++) st(shape(step(i), c || ramp(i / 30))); } },
      mode: wordAt(24, 146, 28, 290, "l", C.label), word: wordAt(842, 146, 28, 220, "r", null, 600), unit: wordAt(1144, 148, 28, 96, "l", C.dim),
      time: at(700, 268, 158, 600, "r", { w: 600 }), speed: at(1130, 148, 86, 240, "r", { w: 600 }), run: runs(1234, 208, 47, 28, 190),
      split: at(24, 374, 26, 260), peak: at(432, 374, 26, 260, "m"), gap: at(842, 374, 26, 170, "r"), tiles: [24, 398, 1232, 60],
    });
  },
  async MShift(X) {
    const at_ = u => [40 + 1200 * u, 322 + 104 * Math.sin(Math.PI * u), 7 + 14 * Math.sin(Math.PI * u)];
    const piece = i => { const a = at_((i + .1) / 64), b = at_((i + .82) / 64); return [[a[0], a[1] - a[2]], [b[0], b[1] - b[2]], [b[0], b[1] + b[2]], [a[0], a[1] + a[2]]]; };
    const beam = c => shape([[500, 336], [560, 92], [720, 92], [780, 336]], grad(0, 92, 0, 336, [[0, c, 0], [1, c, .20]])) + K.ell(640, 336, 150, 24, c, 3) + K.ell(640, 336, 108, 16, c, 1.5, 'stroke-opacity=".6"');
    await shiftParts(X, {
      fixed() { head("Shift", ""); bg(K.ell(640, 336, 190, 33, "#8FB0C2", 1.5, 'stroke-dasharray="26 10"') + K.ell(640, 92, 96, 12, "#8FB0C2", 1.5, 'stroke-dasharray="14 8"')); for (let i = 0; i < 64; i++) bg(shape(piece(i), i >= 52 ? "#4A1D16" : "#1C2932"));
        for (let i = 1; i < 8; i++) { const a = at_(i / 8); t(a[0], a[1] - a[2] - 10, i, 22, i > 6 ? C.red : C.dim, 600, "m"); } t(230, 116, "Speed", 28, C.label, 500, "m"); t(1050, 116, "Engine", 28, C.label, 500, "m"); t(1050, 294, "rpm", 30, C.dim, 500, "m"); },
      half: { box: h => [30 + 610 * h, 304, 610, 150], draw(h, n) { for (let i = 32 * h; i < 32 * h + 2 * n; i++) st(shape(piece(i), i >= 52 ? C.red : ramp(i / 42))); } },
      mark: { box: [820, 340, 330, 136], draw(v) { const m = at_(v / 8000); st(R(m[0] - 2, m[1] - m[2] - 8, 4, 2 * m[2] + 16, "#FFFFFF")); L(m[0] + 14, m[1] + m[2] + 32, "Shift " + v, { w: 500, z: 22, c: C.label, a: "l" }); } },
      gear: { box: [480, 90, 320, 274], draw(g, bad) { st(beam(bad ? C.red : LIME)); L(640, 302, g, { w: 600, z: 190, c: bad ? C.red : C.text, a: "m" }); } },
      word: { box: [560, 104, 160, 42], draw: k => t(640, 134, { gear: "Gear", nodata: "No data", shift: "Shift" }[k], 26, k === "shift" ? C.red : C.label, 600, "m") },
      number: { speed: 230, rpm: 1050, y: 246, z: 128, w: 500, c: C.text }, legend: wordAt(230, 294, 30, 120, "m", C.dim),
    });
  },
};
