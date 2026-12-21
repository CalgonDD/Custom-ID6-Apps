// Elegant: thin lines, champagne.
const DESIGN_LOOK = {
  async MTemps(X) {
    const x = i => 40 + i * 420, w = 360;
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { if (i) bg(R(x(i) - 30, 80, 1, 310, C.line2)); bg(R(x(i), 300, w, 1, C.line2) + R(x(i) + w * WARM, 299, w * (HOT - WARM), 3, C.green) + R(x(i) + w * HOT, 299, w * (1 - HOT), 3, C.red)); } bg(R(40, 414, 1200, 1, C.line2)); },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + w / 2, 112, s, 30, C.label, 500, "m")),
      step: { box: i => [x(i) - 14, 284, w + 28, 118], draw(s, f, word) { if (!s) return; const p = x(0) + w * s / 20, c = heat(s, C.cold); st(R(x(0), 299, p - x(0), 3, c) + tri([[p, 288], [p + 12, 300], [p, 312], [p - 12, 300]], c)); L(x(0) + w / 2, 390, word, { w: 500, z: 28, c, a: "m" }); } },
      number: { x: i => x(i) + w / 2, y: 250, z: 136, w: 500, c: C.text, uz: 32, uc: C.dim },
      warm: { box: i => [x(i) + w * WARM - 40, 322, 80, 30], draw: v => L(x(0) + w * WARM, 344, v + "°", { w: 500, z: 22, c: C.dim, a: "m" }) },
      guide: guideAt(1240, 452, 26, 440), status: at(40, 452, 26, 700),
    });
  },
  async MBoost(X) {
    const c = i => [i % 2 ? 880 : 40, 62 + (i >> 1) * 86], a = v => 135 + 270 * v;
    await boostParts(X, {
      palette: { 0: C.cyan, 1: C.cold, 3: C.cyan, 7: C.red, 8: C.cyan },
      fixed() { head("Boost", ""); bg(arc(640, 250, 178, 135, 405, 1.5, C.line2)); for (let i = 0; i <= 8; i++) bg(seg(640, 250, 168, 178, a(i / 8), 2, C.label)); for (let i = 0; i < 8; i++) bg(R(c(i)[0], c(i)[1] + 74, 360, 1, C.line2)); },
      strip: { ...dot(340, 453, 5), text: at(640, 460, 22, 570, "m", { c: C.label }) },
      small: { bar: i => [c(i)[0], c(i)[1] + 73, 360, 3], draw: (f, k) => st(R(40, 135, Math.round(360 * f), 3, k)),
        name: i => at(c(i)[0], c(i)[1] + 56, 27, 180, "l", { c: C.label }), value: i => at(c(i)[0] + 360, c(i)[1] + 58, 38, 206, "r") },
      hero: { bar: [450, 60, 380, 340], draw(f, k) { const [x, y] = pt(640, 250, 178, a(f)); st(arc(640, 250, 178, 135, a(f), 4, k) + circ(x, y, 9, k)); },
        name: at(640, 176, 28, 230, "m", { c: C.label }), value: at(640, 286, 92, 312, "m"), unit: wordAt(640, 340, 30, 110, "m", C.dim) },
    });
  },
  async MLaunch(X) {
    await launchParts(X, {
      fixed() { head("Launch", ""); for (let i = 0; i < 4; i++) bg(circ(52, 97 + i * 76, 9, "none", `stroke="${C.line2}" stroke-width="2"`)); bg(R(220, 70, 1, 300, C.line2) + R(850, 70, 1, 300, C.line2) + R(250, 320, 570, 1, C.line2)); runNames(880, 212, 48, 26); for (let i = 1; i < 4; i++) bg(R(880, 178 + i * 48, 360, 1, C.line)); },
      lights: { box: [30, 66, 180, 300], draw(i, s, on) { const y = 106 + i * 76; if (on) st(circ(52, y - 9, 9, [C.amber, C.text, C.green, C.red][i])); t(80, y, s, 30, on ? C.text : C.dim); } },
      bar: { box: [250, 319, 570, 3], colours: [C.cyan, C.green, C.amber, C.red], draw: (f, c) => st(R(250, 319, Math.round(570 * f), 3, c)) },
      mode: wordAt(250, 104, 28, 260, "l", C.label), word: wordAt(820, 104, 28, 200, "r"), unit: wordAt(1124, 146, 28, 96, "l", C.dim),
      time: at(535, 268, 168, 580, "m"), speed: at(1110, 146, 90, 220, "r"), run: runs(1240, 212, 48, 30, 190),
      split: at(250, 362, 26, 210, "l", { c: C.label }), peak: at(540, 362, 26, 220, "m", { c: C.label }), gap: at(820, 362, 26, 150, "r"), tiles: [24, 394, 1232, 62],
    });
  },
  async MShift(X) {
    const cx = 640, cy = 262, r = 200, a = v => 135 + 270 * v;
    await shiftParts(X, {
      moves: true,
      fixed() { head("Shift", ""); for (let i = 0; i <= 80; i++) { const b = i % 10 === 0; bg(seg(cx, cy, r - (b ? 18 : 9), r, a(i / 80), b ? 2 : 1, i >= 65 ? C.red : b ? C.text : C.dim)); } for (let i = 0; i <= 8; i++) { const [x, y] = pt(cx, cy, r - 38, a(i / 8)); t(x, y + 8, i, 24, i > 6 ? C.red : C.label, 500, "m"); } t(1068, 340, "rpm", 28, C.dim, 500, "m"); },
      half: { box: () => [418, 40, 444, 392], draw(h, n) { const v = (16 * h + n) / 32, c = v >= 6500 / 8000 ? C.red : C.cyan, [x, y] = pt(cx, cy, r + 9, a(v)); st((v ? arc(cx, cy, r + 9, a(0), a(v), 4, c) : "") + circ(x, y, 9, c)); } },
      mark: markAt(1068, 400, 24, 240, "m", C.label),
      gear: { box: [560, 180, 160, 144], draw: (g, bad) => L(640, 312, g, { w: 500, z: 160, c: bad ? C.red : C.text, a: "m" }) },
      word: { box: [560, 324, 160, 48], draw: k => t(640, 356, { gear: "gear", nodata: "no data", shift: "Shift" }[k], k === "shift" ? 34 : 24, k === "shift" ? C.red : C.dim, 500, "m") },
      number: { speed: 212, rpm: 1068, y: 292, z: 128, w: 500, c: C.text }, legend: wordAt(212, 340, 28, 110, "m", C.dim),
    });
  },
};
