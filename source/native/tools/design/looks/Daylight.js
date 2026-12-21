// Daylight: white cards for bright cabins. MLaunch's runs are numbers only: the app sends no lengths for bars.
const ORANGE = "#F29A2E", BLUE = "#2F8BEA", HEAT = s => s <= 6 ? BLUE : s <= 14 ? ORANGE : s <= 19 ? "#1FA35E" : "#E23A31", WORDS = s => s <= 6 ? C.cyan : s <= 14 ? C.amber : s <= 19 ? C.green : C.red;
const DESIGN_LOOK = {
  async MTemps(X) {
    const x = i => 24 + i * 416, w = 400, y = f => 310 - 226 * f, m = y(WARM);
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { const q = x(i) + 70; tile(x(i), 58, w, 344); bg(R(q - 20, 76, 40, 266, C.off, 'rx="20"') + circ(q, 348, 36, C.off) + circ(q, 348, 26, "#AEBBCB") + R(q + 24, m - 1, 18, 3, C.text)); } tile(24, 416, 1232, 50); },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + w - 24, 108, s, 30, C.text, 600, "r")),
      step: { box: i => [x(i) + 30, 70, 360, 320], draw(s, f, word) { if (!s) return; const q = x(0) + 70; st(R(q - 10, y(s / 20), 20, 340 - y(s / 20), HEAT(s), 'rx="10"') + circ(q, 348, 26, HEAT(s))); L(x(0) + w - 24, 366, word, { w: 600, z: 28, c: WORDS(s), a: "r" }); } },
      number: { x: i => x(i) + 266, y: 270, z: 92, w: 600, c: C.text, uz: 30, uc: C.dim },
      warm: { box: i => [x(i) + 114, Math.round(m - 18), 80, 34], draw: v => L(x(0) + 118, m + 7, v + "°", { w: 500, z: 22, c: C.dim }) },
      guide: guideAt(1228, 450, 26, 440), status: at(52, 450, 26, 700),
    });
  },
  async MBoost(X) {
    const c = i => [476 + (i % 2) * 394, 58 + (i >> 1) * 88], pas = [["#FFE3DA"], ["#E0ECFF"], ["#DDF5E6"], ["#EFE4FF"]];
    await boostParts(X, {
      palette: { 0: "#C2410C", 1: C.cyan, 3: "#137A46", 7: "#E23A31", 8: BLUE },
      fixed() { head("Boost", ""); tile(24, 58, 440, 350); bg(arc(244, 274, 150, 180, 360, 40, C.off, 'stroke-linecap="round"')); for (let i = 0; i < 8; i++) { tile(...c(i), 386, 80); bg(R(c(i)[0] + 12, c(i)[1] + 12, 56, 56, pas[i >> 1][0], 'rx="14"')); } tile(24, 420, 1232, 46); },
      strip: { box: [40, 428, 30, 30], draw: bad => st(circ(54, 443, 8, bad ? "#E23A31" : "#9AA5B4")), text: at(76, 452, 26, 1150) },
      small: { bar: i => [c(i)[0] + 26, c(i)[1] + 16, 28, 48], draw: (f, k) => st(R(502, 118 - Math.round(44 * f), 28, Math.round(44 * f), k, 'rx="5"')),
        name: i => at(c(i)[0] + 82, c(i)[1] + 49, 23, 172, "l", { c: C.label }), value: i => at(c(i)[0] + 374, c(i)[1] + 51, 28, 180, "r", { w: 600 }) },
      hero: { bar: [66, 96, 356, 206], draw: (f, k) => st(arc(244, 274, 150, 180, 180 + 180 * f, 40, k, 'stroke-linecap="round"')),
        name: at(244, 222, 28, 200, "m", { c: C.label }), value: at(244, 302, 72, 244, "m", { w: 600 }), unit: wordAt(244, 368, 34, 130, "m", C.dim) },
    });
  },
  async MLaunch(X) {
    await launchParts(X, {
      fixed() { head("Launch", ""); bg(R(24, 58, 176, 322, "#16202B", 'rx="24"')); for (let i = 0; i < 4; i++) bg(circ(62, 100 + i * 80, 22, "#33414F")); tile(212, 58, 560, 322); t(702, 256, "s", 38, C.dim); bg(R(240, 286, 504, 16, C.off, 'rx="8"')); tile(784, 58, 472, 322); runNames(808, 212, 47, 26); },
      lights: { box: [30, 66, 164, 306], draw(i, s, on) { const y = 100 + i * 80; if (on) st(circ(62, y, 22, [ORANGE, "#FFFFFF", "#35D07F", "#FF5A50"][i])); t(96, y + 9, s, 26, on ? "#FFFFFF" : "#AEBBCB", 600); } },
      bar: { box: [240, 286, 504, 16], colours: [BLUE, "#1FA35E", ORANGE, "#E23A31"], draw: (f, c) => st(R(240, 286, Math.max(16, Math.round(504 * f)), 16, c, 'rx="8"')) },
      mode: wordAt(240, 102, 26, 260, "l", C.label), word: wordAt(744, 102, 26, 200, "r", null, 600), unit: wordAt(1144, 146, 28, 96, "l", C.dim),
      time: at(690, 256, 142, 474, "r", { w: 600 }), speed: at(1130, 146, 84, 230, "r", { w: 600 }), run: runs(1236, 212, 47, 28, 190),
      split: at(240, 350, 24, 200), peak: at(496, 350, 24, 200, "m"), gap: at(744, 350, 24, 140, "r", { w: 600 }), tiles: [24, 396, 1232, 62],
    });
  },
  async MShift(X) {
    const X0 = 52, W = 1176, s = W / 32;
    await shiftParts(X, {
      fixed() { head("Shift", ""); tile(24, 58, 1232, 112); bg(R(X0, 84, W, 36, C.off, 'rx="18"')); for (let i = 0; i <= 8; i++) t(i === 0 ? X0 + 4 : i === 8 ? X0 + W - 4 : X0 + W * i / 8, 156, i, 22, i > 6 ? C.red : C.dim, 600, i === 0 ? "l" : i === 8 ? "r" : "m");
        tile(24, 184, 458, 282); tile(494, 184, 292, 282); tile(798, 184, 458, 282); t(52, 230, "Speed", 28, C.label); t(826, 230, "Engine speed", 28, C.label); t(1228, 230, "rpm", 28, C.dim, 500, "r"); },
      // drawn wider than its box, so only the bar's outer ends are round
      half: { box: h => [X0 + W / 2 * h, 84, W / 2, 36], draw(h, n) { if (!h) return st(R(X0, 84, Math.max(36, s * n) + (n > 15 ? 30 : 0), 36, BLUE, 'rx="18"')); const e = 16 + n, to = X0 + s * e; for (const [k, c] of [[32, "#E23A31"], [26, ORANGE], [20, BLUE]]) if (e > (k === 32 ? 26 : k === 26 ? 20 : 0)) { const end = Math.min(to, X0 + s * k); st(R(X0 + 300, 84, end - X0 - 300, 36, c, end === to ? 'rx="18"' : "")); } } },
      mark: { box: [900, 60, 300, 80], draw: v => st(R(X0 + W * v / 8000 - 2, 74, 4, 56, C.text)) },
      word: { box: [500, 188, 280, 36], draw: k => t(640, 216, { gear: "Gear", nodata: "No data", shift: "Shift now" }[k], 26, k === "shift" ? C.red : C.label, 600, "m") },
      gear: { box: [524, 222, 232, 232], draw(g, bad) { st(circ(640, 338, 112, bad ? "#E23A31" : "#0A62C4")); L(640, 396, g, { w: 600, z: 160, c: "#FFFFFF", a: "m" }); } },
      number: { speed: 253, rpm: 1027, y: 400, z: 146, w: 600, c: C.text }, legend: wordAt(454, 230, 28, 110, "r", C.dim),
    });
  },
};
