// Easy Read: few, very large things. MBoost shows the first four small readings of the design, not all eight. MShift
// shows the rev lights and a bar instead of the RPM number, because its digits come in one size.
const DESIGN_LOOK = {
  async MTemps(X) {
    const x = i => 24 + i * 416, w = 400;
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { tile(x(i), 144, w, 270); bg(R(x(i) + 28, 336, w - 56, 22, C.off, 'rx="11"')); } },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 28, 194, s, 38, C.text, 600)),
      step: { box: i => [x(i), 330, w, 84], draw(s, f, word) { if (s) st(R(x(0) + 28, 336, Math.max(22, Math.round((w - 56) * f)), 22, heat(s, C.cyan), 'rx="11"')); L(x(0) + 28, 396, word, { w: 600, z: 32, c: heat(s, C.cyan) }); } },
      number: { x: i => x(i) + w / 2, y: 318, z: 128, w: 600, c: C.text, uz: 38, uc: C.label },
      warm: { box: i => [x(i) + 230, 366, 150, 40], draw: v => L(x(0) + w - 28, 396, `warm ${v}°`, { w: 500, z: 26, c: C.dim, a: "r" }) },
      guide: { box: [24, 58, 1232, 72], draw(rpm) { st(R(24, 58, 1232, 72, C.amber, 'rx="18"')); L(640, 112, `Warm-up guide  ${rpm} RPM`, { w: 600, z: 52, c: "#1C1200", a: "m" }); } },
      status: at(640, 454, 32, 1100, "m"),
    });
  },
  async MBoost(X) {
    const c = i => { const k = [0, 2, 4, 1].indexOf(i); return k < 0 ? null : [596 + (k % 2) * 336, 58 + (k >> 1) * 210]; };
    await boostParts(X, {
      palette: { 0: C.amber, 1: C.cyan, 3: C.text, 7: C.red, 8: C.cyan },
      fixed() { head("Boost", ""); tile(24, 58, 560, 408); bg(R(54, 344, 500, 34, C.off, 'rx="17"')); [0, 2, 4, 1].forEach(i => { const [x, y] = c(i); tile(x, y, 324, 198); bg(R(x + 24, y + 168, 276, 12, C.off, 'rx="6"')); }); },
      strip: { box: [36, 396, 536, 56], draw: bad => st(R(36, 396, 536, 56, bad ? C.red : "#2B313B", 'rx="16"')), text: at(304, 432, 20, 528, "m", { w: 600, c: C.green }), alert: "#000000" },
      small: { bar: i => c(i) && [c(i)[0] + 24, c(i)[1] + 168, 276, 12], draw: (f, k) => st(R(620, 226, Math.max(12, Math.round(276 * f)), 12, k, 'rx="6"')),
        name: i => at(c(i)[0] + 24, c(i)[1] + 50, 34, 276), value: i => at(c(i)[0] + 162, c(i)[1] + 130, 56, 318, "m", { w: 600 }) },
      hero: { bar: [54, 344, 500, 34], draw: (f, k) => st(R(54, 344, Math.max(34, Math.round(500 * f)), 34, k, 'rx="17"')),
        name: at(54, 112, 42, 370, "l", { w: 600 }), value: at(304, 292, 152, 552, "m", { w: 600 }), unit: wordAt(554, 112, 42, 130, "r", C.label) },
    });
  },
  async MLaunch(X) {
    await launchParts(X, {
      fixed() { head("Launch", ""); tile(24, 58, 790, 322); tile(826, 58, 430, 154); tile(826, 224, 430, 156); t(716, 306, "s", 60, C.label); t(850, 104, "Speed", 34, C.label); t(850, 270, "Your best", 34, C.label); bg(R(48, 332, 742, 10, C.off, 'rx="5"')); },
      lights: { box: [44, 74, 160, 70], draw(i, s, on) { if (!on) return; st(R(48, 78, 150, 62, [C.amber, C.text, C.green, C.red][i], 'rx="31"')); L(123, 121, s, { w: 600, z: 36, c: "#00131F", a: "m" }); } },
      bar: { box: [48, 332, 742, 10], colours: [C.cyan, C.green, C.amber, C.red], draw: (f, c) => st(R(48, 332, Math.max(10, Math.round(742 * f)), 10, c, 'rx="5"')) },
      unit: wordAt(1144, 188, 36, 104, "l", C.label), word: wordAt(790, 121, 40, 240, "r", null, 600),
      time: at(700, 306, 178, 644, "r", { w: 600 }), speed: at(1130, 188, 104, 230, "r", { w: 600 }),
      run: () => at(1232, 354, 78, 390, "r", { w: 600, c: C.amber }), runs: 1,
      split: at(48, 370, 26, 260, "l", { c: C.label }), peak: at(420, 370, 26, 260, "m", { c: C.label }), gap: at(790, 370, 26, 200, "r"), tiles: [24, 396, 1232, 68],
    });
  },
  async MShift(X) {
    await shiftParts(X, {
      fixed() { head("Shift", ""); for (let i = 0; i < 12; i++) bg(R(24 + i * 103.2, 58, 96, 58, C.off, 'rx="12"')); tile(24, 130, 440, 336); tile(476, 130, 780, 336); t(506, 180, "Speed", 36, C.label); bg(R(501, 446, 730, 8, C.off)); },
      half: { box: h => [476 + 390 * h, 440, 390, 18], draw(h, n) { const w = 730 / 32; st(R(h ? 866 : 501, 446, Math.round(w * n), 8, h && n > 10 ? C.red : h && n > 4 ? C.amber : C.cyan)); } },
      lights: { box: [24, 58, 1232, 58], draw(n) { for (let i = 0; i < Math.min(n, 12); i++) st(R(24 + i * 103.2, 58, 96, 58, n > 12 ? C.red : i < 5 ? C.green : i < 9 ? C.amber : C.red, 'rx="12"')); } },
      mark: markAt(1230, 180, 30, 300, "r", C.label),
      word: { box: [24, 130, 440, 336], draw(k) { t(244, 180, { gear: "Gear", nodata: "No data", shift: "Shift up" }[k], k === "shift" ? 46 : 36, C.text, 600, "m"); } },
      gear: { box: [24, 130, 440, 336], draw(g, bad) { if (bad) st(R(24, 130, 440, 336, C.red, 'rx="18"')); L(244, 430, g, { w: 600, z: 300, c: C.text, a: "m" }); } },
      number: { speed: 816, y: 420, z: 270, w: 600, c: C.text },
      legend: wordAt(1106, 420, 50, 146, "l", C.label),
    });
  },
};
