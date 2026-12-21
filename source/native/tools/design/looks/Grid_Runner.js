// Grid Runner: light bikes, glowing discs, the grid floor. Own drawings: no film name, logo or artwork anywhere.
// MLaunch shows one bike, yours: the app does not send how far your best run was.
const K = LOOKS.Grid_Runner, DX = 422, HOTC = "#FF3B30";
const shade = (i, on, c) => { const p = cut(24 + i * 208, 58, 196, 46, 14); return (on ? line(p, c, 9, 'stroke-opacity=".25"') : "") + shape(p, on ? mix(c, "#FFFFFF", .2) : "#020C10") + line(p, on ? "#FFFFFF" : "#1A5866", on ? 2 : 1.5); };
const DESIGN_LOOK = {
  async MTemps(X) {
    const X0 = 218, Y = 206, r = 140, a = 90 + 359 * WARM, l = pt(X0, Y, r + 44, a);
    const mark = i => seg(X0 + i * DX, Y, r - 22, r + 12, a, 4, "#FFFFFF");
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { behind(() => K.disc(X0 + i * DX, Y, r, .5, C.cyan)); bg(mark(i)); } },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(X0 + i * DX, 386, s, 26, C.text, 600, "m")),
      step: { box: i => [X0 - 170 + i * DX, 40, 340, 390], draw(s, f, word) { const c = s <= 6 ? C.cyan : s <= 14 ? C.amber : s <= 19 ? "#54F0A0" : HOTC; if (s) { lit_(() => K.disc(X0, Y, r, s / 20, c)); st(mark(0)); } L(X0, 418, word, { w: 500, z: 22, c, a: "m" }); } },
      number: { x: i => X0 + i * DX, y: Y + 26, z: 62, w: 600, c: C.text, uz: 22, uc: C.dim },
      warm: { box: i => [Math.round(l[0]) - 40 + i * DX, Math.round(l[1]) - 18, 80, 36], draw: v => L(l[0], l[1] + 8, v + "°", { w: 600, z: 20, c: C.label, a: "m" }) },
      guide: guideAt(1256, 462, 22, 520), status: at(24, 462, 22, 680),
    });
  },
  async MBoost(X) {
    const c = i => [432 + (i % 2) * 418, 60 + (i >> 1) * 88];
    await boostParts(X, {
      palette: { 0: C.amber, 1: "#5B9BFF", 3: "#BDF9FF", 7: HOTC, 8: C.cyan },
      // the disc stands 12 lower than in the drawing: beside the M Apps strip its top was cut
      fixed() { head("Boost", ""); behind(() => K.disc(222, 238, 170, .5, C.cyan)); for (let i = 0; i < 8; i++) { const p = cut(...c(i), 406, 76, 16); bg(shape(p, "#01070A", 'fill-opacity=".9"') + line(p, "#1A5866", 1.5) + R(c(i)[0] + 20, c(i)[1] + 62, 366, 4, C.off)); } },
      strip: { ...dot(440, 444, 6), text: at(462, 452, 22, 790) },
      small: { bar: i => [c(i)[0] + 20, c(i)[1] + 58, 366, 12], draw: (f, k) => st(R(452, 118, Math.round(366 * f), 12, k, 'fill-opacity=".2"') + R(452, 122, Math.round(366 * f), 4, k)),
        name: i => at(c(i)[0] + 20, c(i)[1] + 42, 20, 172, "l", { c: C.label }), value: i => at(c(i)[0] + 392, c(i)[1] + 46, 30, 218, "r", { w: 600 }) },
      hero: { bar: [22, 38, 400, 400], draw: (f, k) => lit_(() => K.disc(222, 238, 170, f, k)),
        name: at(222, 178, 24, 210, "m", { c: C.label }), value: at(222, 266, 59, 268, "m", { w: 600 }), unit: wordAt(222, 314, 28, 130, "m", C.cyan) },
    });
  },
  async MLaunch(X) {
    await launchParts(X, {
      fixed() { head("Launch", ""); for (let i = 0; i < 4; i++) bg(shade(i)); t(744, 252, "s", 36, C.dim); bg(R(24, 342, 818, 2, "#2B8595")); tile(864, 58, 392, 324); runNames(888, 204, 48, 22); },
      lights: { box: [14, 50, 840, 62], draw(i, s, on) { if (on) st(shade(i, 1, [C.amber, C.cyan, "#54F0A0", HOTC][i])); t(122 + i * 208, 90, s, 24, on ? C.on : C.dim, 600, "m"); } },
      bar: { box: [0, 262, 856, 100], colours: [C.cyan, "#54F0A0", C.amber, HOTC], draw(f, c) { const x = 134 + 700 * f; st(K.wall(24, x - 100, 340, 34, c) + K.bike(x, 341, c, .85)); } },
      mode: wordAt(24, 142, 24, 300, "l", C.label), word: wordAt(842, 142, 24, 240, "r", null, 600), unit: wordAt(1144, 140, 24, 100, "l", C.dim),
      time: at(730, 252, 112, 640, "r", { w: 600 }), speed: at(1130, 140, 70, 240, "r", { w: 600 }), run: runs(1234, 204, 48, 24, 200),
      split: at(24, 382, 22, 280), peak: at(440, 382, 22, 270, "m"), gap: at(842, 382, 22, 180, "r"), tiles: [24, 400, 1232, 58],
    });
  },
  async MShift(X) {
    const at_ = v => 134 + 1106 * v / 8000;
    await shiftParts(X, {
      moves: true,
      fixed() { head("Shift", ""); behind(() => K.disc(640, 196, 148, 1, C.cyan)); t(240, 118, "SPEED", 26, C.label, 500, "m"); t(1040, 118, "ENGINE", 26, C.label, 500, "m"); t(1040, 282, "rpm", 28, C.dim, 500, "m");
        for (let i = 0; i <= 8; i++) t(at_(i * 1000), 470, i, 22, i > 6 ? C.red : C.label, 600, "m"); },
      half: { box: () => [0, 354, 1280, 96], draw(h, n) { const x = at_((16 * h + n) * 250), c = 16 * h + n >= 26 ? C.red : C.cyan; st(K.wall(24, x - 112, 436, 44, c) + K.bike(x, 438, c)); } },
      mark: { box: [780, 370, 500, 82], draw(v) { const x = at_(v); st(R(x - 2, 376, 4, 72, C.red) + R(x - 8, 376, 16, 72, C.red, 'fill-opacity=".2"')); L(x + 14, 394, "Shift " + v, { w: 500, z: 20, c: C.amber, a: "l" }); } },
      gear: { box: [456, 12, 368, 368], draw(g, bad) { lit_(() => K.disc(640, 196, 148, 1, bad ? C.red : C.cyan)); L(640, 258, g, { w: 600, z: 132, c: bad ? C.red : C.text, a: "m" }); } },
      word: { box: [560, 100, 160, 40], draw: k => t(640, 128, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT" }[k], 24, k === "shift" ? C.red : C.label, 600, "m") },
      number: { speed: 240, rpm: 1040, y: 230, z: 94, w: 600, c: C.text }, legend: wordAt(240, 282, 28, 130, "m", C.dim),
    });
  },
};
