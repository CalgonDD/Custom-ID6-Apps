// Grid Runner: light bikes, glowing discs, the grid floor. Own drawings: no film name, logo or artwork anywhere.
const K = LOOKS.Grid_Runner, HOTC = "#FF3B30";
const bike = (x, y, c, k = 1) => circ(x + 16 * k, y, 15 * k, "none", `stroke="${c}" stroke-width="${5 * k}"`) + circ(x + 68 * k, y, 15 * k, "none", `stroke="${c}" stroke-width="${5 * k}"`) + line([[4, -20], [36, -31], [64, -22], [76, -12]].map(([a, b]) => [x + a * k, y + b * k]), "#FFFFFF", 5 * k);
const DESIGN_LOOK = {
  async MTemps(X) {   // three lanes: each bike rides to its warm mark
    const y = i => 58 + i * 122, nose = s => 440 + 24.5 * s, m = nose(20 * WARM);
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) bg(line([[24, y(i) + 108], [1256, y(i) + 108]], "#1A5866", 2)); },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(24, y(i) + 46, s, 29, C.text, 600)),
      step: { box: i => [20, y(i) + 24, 940, 92], draw(s, f, word) { const e = nose(s) - 84, Y = y(0), c = s <= 6 ? C.cyan : s <= 14 ? C.amber : s <= 19 ? "#54F0A0" : HOTC;
        if (s) st(R(354, Y + 44, e - 354, 52, c, 'opacity=".25"') + R(354, Y + 44, e - 354, 5, c) + bike(e, Y + 82, c)); st(R(m - 2, Y + 30, 4, 78, "#FFFFFF")); L(24, Y + 84, word, { w: 500, z: 24, c }); } },
      number: { x: () => 1100, y: y(0) + 94, dy: 122, z: 84, w: 600, c: C.text, uz: 26, uc: C.dim },
      warm: { box: i => [m - 70, y(i), 140, 26], draw: v => L(m, y(0) + 20, `warm ${v}°`, { w: 500, z: 20, c: C.label, a: "m" }) },
      guide: guideAt(1256, 460, 22, 460), status: at(24, 460, 22, 740),
    });
  },
  async MBoost(X) {   // the bike rides along the floor with the big reading
    const c = i => [440 + (i % 4) * 206, 56 + (i >> 2) * 104], y = 292;
    await boostParts(X, {
      palette: { 0: C.amber, 1: "#5B9BFF", 3: "#BDF9FF", 7: HOTC, 8: C.cyan },
      fixed() { head("Boost", ""); bg(line([[0, y], [1280, y]], "#1A5866", 1) + line([[0, y + 100], [1280, y + 100]], "#1A5866", 2)); for (let i = 0; i <= 8; i++) bg(R(Math.min(1254, 24 + 154 * i), y + 102, 2, i % 4 ? 8 : 16, C.dim)); for (let i = 0; i < 8; i++) { const p = cut(...c(i), 196, 96, 14); bg(shape(p, "#01070A") + line(p, "#1A5866", 1.5) + R(c(i)[0] + 14, c(i)[1] + 84, 168, 4, C.off)); } },
      strip: { ...dot(40, 444, 6), text: at(62, 452, 23, 1190) },
      small: { bar: i => [c(i)[0] + 14, c(i)[1] + 80, 168, 12], draw: (f, k) => st(R(454, 136, 168 * f, 12, k, 'fill-opacity=".2"') + R(454, 140, 168 * f, 4, k)),
        name: i => at(c(i)[0] + 14, c(i)[1] + 32, 20, 172, "l", { c: C.label }), value: i => at(c(i)[0] + 184, c(i)[1] + 70, 25, 172, "r", { w: 600 }) },
      hero: { bar: [0, y, 1280, 100], draw(f, k) { const e = 24 + 1100 * f; st(R(24, y + 12, e - 24, 84, k, 'opacity=".25"') + R(24, y + 12, e - 24, 7, k) + bike(e, y + 72, k, 1.6)); },
        name: at(24, 100, 27, 380, "l", { c: C.label }), value: at(326, 206, 66, 304, "r", { w: 600 }), unit: wordAt(336, 214, 28, 96, "l", C.cyan) },
    });
  },
  async MShift(X) {
    const at_ = v => 134 + 1106 * v / TOP;
    await shiftParts(X, {
      moves: true,
      fixed() { head("Shift", ""); behind(() => K.disc(640, 196, 148, 1, C.cyan)); t(240, 118, "SPEED", 26, C.label, 500, "m"); t(1040, 118, "ENGINE", 26, C.label, 500, "m"); t(1040, 282, "rpm", 28, C.dim, 500, "m");
        for (let i = 0; i <= NK; i++) t(at_(i * 1000), 470, i, 22, i * 1000 >= RED ? C.red : C.label, 600, "m"); },
      half: { box: () => [0, 354, 1280, 96], draw(h, n) { const x = at_((16 * h + n) * STEP), c = 16 * h + n >= 26 ? C.red : C.cyan; st(K.wall(24, x - 112, 436, 44, c) + K.bike(x, 438, c)); } },
      mark: { box: [780, 370, 500, 82], draw(v) { const x = at_(v); st(R(x - 2, 376, 4, 72, C.red) + R(x - 8, 376, 16, 72, C.red, 'fill-opacity=".2"')); L(x + (x > 1100 ? -14 : 14), 394, "Shift " + v, { w: 500, z: 20, c: C.amber, a: x > 1100 ? "r" : "l" }); } },
      gear: { box: [456, 12, 368, 368], draw(g, bad) { lit_(() => K.disc(640, 196, 148, 1, bad ? C.red : C.cyan)); L(640, 258, g, { w: 600, z: 132, c: bad ? C.red : C.text, a: "m" }); } },
      word: { box: [560, 100, 160, 40], draw: k => t(640, 128, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT" }[k], 24, k === "shift" ? C.red : C.label, 600, "m") },
      number: { speed: 240, rpm: 1040, y: 230, z: 94, w: 600, c: C.text }, legend: wordAt(240, 282, 28, 130, "m", C.dim),
    });
  },
};
