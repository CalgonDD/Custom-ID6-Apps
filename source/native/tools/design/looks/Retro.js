// Retro: amber digits of the 1980s. The unlit parts behind the digits are left out where the number can move.
const seven = { f: "D" }, col = (x, y0, n, w, h, f, c, up) => { for (let j = 0; j < n; j++) (f === null ? bg : j < f ? st : () => 0)(up ? R(x, y0 - j * h, w, h - 4, f === null ? C.off : c(j)) : R(x + j * h, y0, h - 4, w, f === null ? C.off : c(j))); };
const DESIGN_LOOK = {
  async MTemps(X) {
    const x = i => 24 + i * 416;
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { tile(x(i), 58, 400, 350); col(x(i) + 24, 380, 20, 56, 13.5, null, null, 1); bg(R(x(i) + 84, 193, 18, 3, "#FFE0B0")); } tile(24, 418, 1232, 48); },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 20, 98, s, 30, C.label)),
      step: { box: i => [x(i) + 4, 112, 392, 290], draw(s, f, word) { col(x(0) + 24, 380, 20, 56, 13.5, s, j => j > 18 ? C.red : C.text, 1); L(x(0) + 380, 376, word, { z: 28, w: 500, c: s > 19 ? C.red : C.text, a: "r" }); } },
      number: { ...seven, x: i => x(i) + 250, y: 300, z: 74, w: 500, c: C.text, uz: 26, uc: C.dim },
      warm: { box: i => [x(i) + 104, 178, 80, 34], draw: v => L(x(0) + 108, 202, v + "°", { w: 500, z: 24, c: C.label }) },
      guide: guideAt(1236, 450, 26, 400), status: at(44, 450, 26, 640),
    });
  },
  async MBoost(X) {
    const c = i => [536 + (i % 2) * 364, 58 + (i >> 1) * 88];
    const p = { 0: C.text, 1: "#8FC7FF", 3: C.text, 7: C.red, 8: C.text };
    await boostParts(X, {
      palette: p,
      fixed() { head("Boost", ""); tile(24, 58, 500, 350); col(44, 316, 16, 60, 28.8, null); for (let i = 0; i < 8; i++) { tile(...c(i), 356, 84); col(c(i)[0] + 14, c(i)[1] + 58, 16, 12, 9, null); } tile(24, 418, 1232, 48); },
      strip: { box: [44, 432, 20, 20], draw: bad => st(R(44, 432, 20, 20, bad ? C.red : "#3A2A12")), text: at(80, 451, 28, 1100) },
      small: { bar: i => [c(i)[0] + 14, c(i)[1] + 58, 144, 12], draw: (f, k) => col(550, 116, 16, 12, 9, Math.round(16 * f), () => k),
        name: i => at(c(i)[0] + 14, c(i)[1] + 38, 24, 160, "l", { c: C.label }), value: i => at(c(i)[0] + 342, c(i)[1] + 54, 32, 176, "r") },
      hero: { bar: [44, 316, 461, 60], draw: (f, k) => col(44, 316, 16, 60, 28.8, Math.round(16 * f), j => j > 14 ? C.red : k),
        name: at(44, 98, 32, 340, "l", { c: C.label }), value: at(496, 264, 108, 450, "r", seven), unit: wordAt(504, 98, 32, 100, "r", C.dim) },
    });
  },
  async MLaunch(X) {
    await launchParts(X, {
      fixed() { head("Launch", ""); tile(24, 58, 180, 322); tile(214, 58, 620, 322); tile(844, 58, 412, 322); LIGHTS.forEach((s, i) => bg(R(44, 80 + i * 78, 34, 34, C.off))); col(234, 296, 31, 14, 18.7, null); t(782, 270, "s", 36, C.dim); runNames(864, 212, 46, 26); },
      lights: { box: [40, 70, 150, 300], draw(i, s, on) { const y = 100 + i * 78; if (on) st(R(44, y - 20, 34, 34, i === 3 ? C.red : C.text)); t(92, y + 6, s, 28, on ? C.text : C.dim); } },
      bar: { box: [234, 296, 580, 14], colours: [C.text, C.text, "#FFE0B0", C.red], draw: (f, c) => col(234, 296, 31, 14, 18.7, Math.round(31 * f), () => c) },
      mode: wordAt(234, 98, 28, 260, "l", C.label), word: wordAt(814, 98, 28, 200, "r"), unit: wordAt(1156, 154, 28, 84, "l", C.dim),
      time: at(770, 270, 130, 540, "r", seven), speed: at(1140, 154, 70, 220, "r", seven), run: runs(1236, 212, 46, 30, 180),
      split: at(234, 352, 26, 216), peak: at(546, 352, 26, 216, "m"), gap: at(814, 352, 26, 150, "r"), tiles: [24, 394, 1232, 62],
    });
  },
  async MShift(X) {
    const N = 32, s = 38.5, H = i => Math.round(20 + 112 * Math.pow(i / (N - 1), .75));
    const rev = (i, put, c) => { for (let j = 0; j < H(i); j += 9) put(R((24 + i * s).toFixed(1), 190 - j, 32, 6, c)); };
    await shiftParts(X, {
      fixed() { head("Shift", ""); for (let i = 0; i < N; i++) rev(i, bg, C.off); for (let i = 0; i <= 8; i++) t(i === 8 ? 1256 : 24 + i * 154, 226, i, 26, i > 6 ? C.red : C.label, 500, i === 0 ? "l" : i === 8 ? "r" : "m");
        tile(24, 246, 440, 220); tile(476, 246, 280, 220); tile(768, 246, 488, 220); t(44, 280, "SPEED", 24, C.label); t(788, 280, "ENGINE RPM", 24, C.label); },
      half: { box: h => [24 + 616 * h, 50, 616, 150], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) rev(i, st, i * 250 >= 6500 ? C.red : i * 250 >= 5000 ? C.amber : C.text); } },
      mark: markAt(560, 92, 26, 280, "r", C.label),
      word: { box: [486, 254, 260, 34], draw: k => t(616, 280, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT" }[k], 26, k === "shift" ? C.red : C.label, 500, "m") },
      gear: { box: [500, 300, 232, 160], draw: (g, bad) => L(616, 434, g, { ...(/\d/.test(g) ? seven : {}), w: 500, z: /\d/.test(g) ? 128 : 150, c: bad ? C.red : C.text, a: "m" }) },
      number: { ...seven, speed: 216, rpm: 1012, y: 434, z: 122, w: 500, c: C.text },
      legend: wordAt(450, 280, 26, 90, "r", C.dim),
    });
  },
};
