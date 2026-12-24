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
  async MBoost(X) {   // one large number over a fine scale, the readings as two quiet columns
    const c = i => [580 + (i % 2) * 350, 58 + (i >> 1) * 94], fine = (x, y, w, c_ = C.line2) => R(x, y, w, 1.5, c_);
    await boostParts(X, {
      palette: { 0: C.cyan, 1: C.cold, 3: C.cyan, 7: C.red, 8: C.amber },
      fixed() { head("Boost", ""); bg(fine(24, 338, 500) + R(552, 70, 1.5, 356, C.line2)); for (let i = 0; i <= 8; i++) bg(R(24 + i * 62.4, 338, 1.5, i % 4 ? 10 : 18, C.dim)); for (let i = 0; i < 8; i++) bg(fine(c(i)[0], c(i)[1] + 82, 326)); },
      strip: { ...dot(34, 452, 5), text: at(54, 460, 24, 1200, "l", { c: C.label }) },
      small: { bar: i => [c(i)[0], c(i)[1] + 81, 326, 3], draw: (f, k) => st(R(580, 139, Math.round(326 * f), 3, k)),
        name: i => at(c(i)[0], c(i)[1] + 24, 22, 220, "l", { c: C.label }), value: i => at(c(i)[0], c(i)[1] + 68, 44, 326) },
      hero: { bar: [10, 324, 530, 30], draw(f, k) { const x = 24 + 500 * f; st(R(24, 337, x - 24, 3, k) + tri([[x, 326], [x + 12, 338], [x, 350], [x - 12, 338]], k)); },
        name: at(24, 100, 28, 400, "l", { c: C.dim }), value: at(420, 256, 108, 402, "r", { c: C.amber }), unit: wordAt(434, 272, 34, 100, "l", C.dim) },
    });
  },
  async MShift(X) {
    const cx = 640, cy = 262, r = 200, a = v => 135 + 270 * v;
    await shiftParts(X, {
      moves: true,
      fixed() { head("Shift", ""); for (let i = 0; i <= NK * 10; i++) { const b = i % 10 === 0; bg(seg(cx, cy, r - (b ? 18 : 9), r, a(i / NK / 10), b ? 2 : 1, i * 100 >= RED ? C.red : b ? C.text : C.dim)); } for (let i = 0; i <= NK; i++) { const [x, y] = pt(cx, cy, r - 38, a(i / NK)); t(x, y + 8, i, 24, i * 1000 >= RED ? C.red : C.label, 500, "m"); } t(1068, 340, "rpm", 28, C.dim, 500, "m"); },
      half: { box: () => [418, 40, 444, 392], draw(h, n) { const v = (16 * h + n) / 32, c = v >= 6500 / 8000 ? C.red : C.cyan, [x, y] = pt(cx, cy, r + 9, a(v)); st((v ? arc(cx, cy, r + 9, a(0), a(v), 4, c) : "") + circ(x, y, 9, c)); } },
      mark: markAt(1068, 400, 24, 240, "m", C.label),
      gear: { box: [560, 180, 160, 144], draw: (g, bad) => L(640, 312, g, { w: 500, z: 160, c: bad ? C.red : C.text, a: "m" }) },
      word: { box: [560, 324, 160, 48], draw: k => t(640, 356, { gear: "gear", nodata: "no data", shift: "Shift" }[k], k === "shift" ? 34 : 24, k === "shift" ? C.red : C.dim, 500, "m") },
      number: { speed: 212, rpm: 1068, y: 292, z: 128, w: 500, c: C.text }, legend: wordAt(212, 340, 28, 110, "m", C.dim),
    });
  },
};
