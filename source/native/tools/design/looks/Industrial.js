// Industrial (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22/07_Industrial.jpg; drawing: design kit
// looks5.js + looks6.js): pit-lane utility. Grey plates with a yellow top edge, big digits, stepped bars, hazard stripes.
// Differences from the drawing, because of what the apps send: MShift's speed stands beside the engine speed (same
// digit pictures: one size, one line) and the rev slab below is 32 steps; MBoost's small units are part of the values;
// the big Boost reading and the Launch time get a thin step bar (the apps send one, the drawing had none).
const DESIGN_LOOK = (() => {
  const K = LOOKS.Industrial, YEL = "#FFC400", OFF = "#3A3D42";
  return {
    async MTemps(X) {   // three plates, each with a column of 12 blocks; hazard stripes under a cold reading
      const x = i => 24 + i * 415, Y = 58, W = 402;
      const frac = s => s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6);
      const column = (i, lit, c) => vsteps(x(i) + W - 84, Y + 66, 60, 280, 12, lit, () => c, OFF, 5);
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { K.tile(x(i), Y, W, 380); column(i, 0); bg(R(x(i) + W - 92, Y + 346 - 280 * WARM - 2, 76, 4, C.text)); }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 20, Y + 46, s, 26, C.label)),
        step: { box: i => [x(i), Y + 60, W, 320], draw(s, f, word) {
          if (!s) return;
          const c = heat(s, C.cold);
          column(0, Math.max(1, Math.round(12 * frac(s))), c);
          if (s <= 6) st(R(x(0), Y + 362, W, 18, hazard()));
          L(x(0) + 20, Y + 336, word, { w: 500, z: 28, c });
        } },
        number: { x: i => x(i) + 250 - widest(140, weight(500)), y: Y + 230, z: 140, w: 500, c: C.text, uz: 30, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 18, Y + 268, 140, 30], draw: v => L(x(0) + 20, Y + 290, v + "° WARM", { w: 500, z: 20, c: C.dim }) },
        guide: guideAt(1256, 462, 22, 480), status: at(24, 462, 22, 560),
      });
    },
    async MBoost(X) {   // the big reading on a wide plate, eight plates round it in a grid of four by three
      const CELL = [[2, 0], [3, 0], [2, 1], [3, 1], [0, 2], [1, 2], [2, 2], [3, 2]], pos = i => [24 + CELL[i][0] * 311, 58 + CELL[i][1] * 140];
      const bar = (i, f, c) => steps(pos(i)[0] + 16, pos(i)[1] + 112, 267, 8, 10, Math.round(10 * f), () => c, OFF, 4);
      const big = (f, c) => steps(48, 310, 562, 8, 16, Math.round(16 * f), () => c, OFF, 4);
      await boostParts(X, {
        palette: { 0: YEL, 1: C.cold, 3: YEL, 7: C.red, 8: YEL },
        fixed() { head("Boost", ""); K.tile(24, 58, 610, 268); big(0); for (let i = 0; i < 8; i++) { K.tile(...pos(i), 299, 128); bar(i, 0); } },
        strip: { box: [36, 286, 8, 8], draw() {}, text: at(48, 298, 20, 400, "l", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 16, pos(i)[1] + 112, 267, 8], draw: (f, c) => bar(0, f, c),
          name: i => at(pos(i)[0] + 16, pos(i)[1] + 40, 22, 267, "l", { c: C.label }), value: i => at(pos(i)[0] + 283, pos(i)[1] + 98, 48, 267, "r") },
        hero: { bar: [48, 310, 562, 8], draw: big,
          name: at(48, 102, 26, 300, "l", { c: C.label }), value: at(600, 258, 170, 540, "r"), unit: wordAt(600, 298, 30, 110, "r", YEL) },
      });
    },
    async MShift(X) {   // a giant gear plate; engine speed and speed side by side; a slab of 32 rev blocks below
      const cell = i => { const sw = (760 - 31 * 4) / 32, x0 = Math.round(476 + i * (sw + 4)); return [x0, 336, Math.round(476 + i * (sw + 4) + sw) - x0, 72]; };
      const blocks = (from, to, col) => { for (let i = from; i < to; i++) st(R(...cell(i), col(i))); };
      const cw = widest(150, weight(500));
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          K.tile(24, 58, 420, 408);
          K.tile(456, 58, 450, 210); t(476, 100, "ENGINE", 26, C.label, 600); t(848, 250, "RPM", 24, C.dim, 500);
          K.tile(918, 58, 338, 210); t(938, 100, "SPEED", 26, C.label, 600);
          K.tile(456, 280, 800, 186); t(476, 318, "REVS", 24, C.label, 600);
          for (let i = 0; i < 32; i++) bg(R(...cell(i), OFF));
          for (let i = 0; i <= NK; i++) t(476 + 760 * i / NK, 446, i, 20, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
        },
        half: { box: h => [cell(16 * h)[0], 336, cell(16 * h + 15)[0] + cell(16 * h + 15)[2] - cell(16 * h)[0], 72],
          draw: (h, n) => blocks(16 * h, 16 * h + n, i => i * STEP >= RED ? C.red : YEL) },
        lights: { box: [24, 336, 1212, 130], draw(n) { if (n > 12) { blocks(0, 32, () => C.red); st(R(24, 440, 420, 26, hazard())); } } },
        mark: { box: [1016, 294, 222, 32], draw: rpm => L(1236, 318, "SHIFT " + rpm, { w: 500, z: 22, c: C.dim, a: "r" }) },
        word: { box: [40, 72, 300, 40], draw: w => t(44, 100, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 26, w === "shift" ? C.red : C.label, 600) },
        gear: { box: [64, 150, 340, 270], draw: (g, bad) => L(234, 410, g, { w: 600, z: 300, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 1180 - 1.5 * cw, rpm: 836 - 2 * cw, y: 250, z: 150, w: 500, c: C.text },
        legend: { box: [1188, 224, 60, 34], draw: s => L(1190, 250, s, { w: 500, z: 22, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // a signal tower of four keys, the time on the middle plate with its step bar, the runs on the right
  const K = LOOKS.Industrial, S = h.S;
  K.tile(24, 58, 200, 322);
  h.lights((s, i, on, c) => { const x = 40, y = 78 + i * 74; (on ? st : bg)(R(x, y, 168, 58, on ? (i === 3 ? c : "#FFC400") : "#2A2C2F") + (on ? "" : R(x + 1, y + 1, 166, 56, "none", 'stroke="#55595F" stroke-width="2"'))); t(x + 84, y + 37, s.toUpperCase(), 24, on ? "#141414" : C.btn, 600, "m"); });
  K.tile(236, 58, 620, 322); h.mode(256, 100, 24, 260); h.word(836, 100, 22, 200, { a: "r" }); h.time(780, 276, 170, 500, { a: "r" }); t(790, 276, "S", 34, C.dim, 500);
  steps(256, 298, 580, 10, 20, Math.round(20 * (S.f || 0)), () => h.barOf("#FFC400"), "#3A3D42", 4);
  h.split(256, 356, 22, 170); h.peak(546, 356, 22, 190, { a: "m" }); h.gap(836, 356, 22, 130, { a: "r" });
  K.tile(868, 58, 388, 322); h.speed(1160, 134, 72, 200, { a: "r" }); h.mph(1170, 134, 22, 70);
  h.RUNS.forEach((s, i) => { const y = 196 + i * 46; t(888, y, s.toUpperCase(), 22, C.label, 600); h.run(i, 1236, y, 26, 150, { a: "r" }); }); h.keys(396, 62);
};
