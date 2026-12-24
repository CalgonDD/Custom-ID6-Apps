// Synthwave (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks5.js + looks6.js):
// warm sunset bands on plum. Speed over a perspective rev road between two round "suns", mirrored Boost, half-sun Temps.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Synthwave, OFF = "#3A1C5E", SUNSET = (i, n) => mix("#FFA06A", "#FF4F8B", i / (n - 1));
  // the kit's stepped bar with the app's 16 steps; colour none: the sunset run from orange to pink
  const bar16 = (x, y, w, h, f, c) => steps(x, y, w, h, 16, Math.round(16 * f), i => c || SUNSET(i, 16), OFF, 3, 'rx="2"');
  return {
    async MTemps(X) {   // half suns of 20 blocks, one per step the app sends; the white line is "warm"
      const cx = i => 230 + i * 410, cy = 286, R0 = 160, N = 20, ends = k => [180 + 180 * k / N + .9, 180 + 180 * (k + 1) / N - .9];
      const mark = i => seg(cx(i), cy, R0 - 22, R0 + 22, 180 + 180 * WARM, 3, C.text);
      const cw = widest(62, weight(500));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) {
            for (let k = 0; k < N; k++) bg(arc(cx(i), cy, R0, ...ends(k), 30, OFF));
            bg(mark(i) + R(cx(i) - R0 - 16, cy + 2, 2 * R0 + 32, 2, "#5A2E86"));
          }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(cx(i), cy + 46, s, 26, C.label, 500, "m")),
        step: { box: i => [cx(i) - 190, cy - 190, 380, 290], draw(s, f, word) {
          if (!s) return;
          for (let k = 0; k < s; k++) st(arc(cx(0), cy, R0, ...ends(k), 30, s <= 6 ? C.cold : s <= 14 ? SUNSET(k, N) : s <= 19 ? C.green : C.red));
          st(mark(0)); L(cx(0), cy + 84, word, { w: 500, z: 24, c: heat(s, C.cold), a: "m" });
        } },
        // 62, not the drawing's 76: three digits (102 C, 212 F) must stay inside the arc
        number: { x: i => cx(i) + 44 - cw, y: cy - 16, z: 62, w: 500, c: C.text, uz: 26, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => around(cx(i), cy + 118, 20, 170, "m"), draw: v => L(cx(0), cy + 118, v + "° warm", { w: 500, z: 20, c: C.dim, a: "m" }) },
        guide: guideAt(1256, 462, 20, 480), status: at(24, 462, 20, 560),
      });
    },
    async MBoost(X) {   // the big reading in the middle, four tiles each side
      const pos = i => [i % 2 ? 856 : 24, 58 + (i >> 1) * 104];
      await boostParts(X, {
        palette: { 0: null, 1: C.cold, 3: C.label, 7: C.red, 8: null },
        fixed() {
          head("Boost", ""); K.tile(436, 58, 408, 408); bar16(468, 352, 344, 26, 0);
          for (let i = 0; i < 8; i++) { K.tile(...pos(i), 400, 94); bar16(pos(i)[0] + 18, pos(i)[1] + 58, 150, 14, 0); }
        },
        strip: { box: [452, 456, 8, 8], draw() {}, text: at(640, 446, 20, 370, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 18, pos(i)[1] + 58, 150, 14], draw: (f, c) => bar16(42, 116, 150, 14, f, c),
          name: i => at(pos(i)[0] + 18, pos(i)[1] + 36, 22, 364, "l", { c: C.label }), value: i => at(pos(i)[0] + 382, pos(i)[1] + 78, 26, 206, "r") },
        hero: { bar: [468, 352, 344, 26], draw: (f, c) => bar16(468, 352, 344, 26, f, c),
          name: at(640, 106, 26, 370, "m", { c: C.label }), value: at(640, 276, 100, 370, "m"), unit: wordAt(640, 322, 30, 110, "m", C.cyan) },
      });
    },
    async MShift(X) {   // the road: 32 blocks, one per rev step; gear and engine speed in the two suns
      const n = 32, edge = (i, low) => low ? 24 + 1232 * i / n : 380 + 520 * i / n, ROAD = [24, 318, 1232, 114];
      const block = i => [[edge(i, 0) + 1.5, 318], [edge(i + 1, 0) - 1.5, 318], [edge(i + 1, 1) - 3, 432], [edge(i, 1) + 3, 432]];
      const bands = put => put([340, 360, 390].map(y => R(24, y, 1232, 3, C.bg)).join(""));
      const lit = (from, to, col) => { for (let i = from; i < to; i++) st(shape(block(i), col(i))); if (to > from) bands(st); };
      const revCol = i => i * STEP >= RED ? C.red : i * STEP >= TOP * 3 / 8 ? C.amber : C.cyan;
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          for (const x of [190, 1090]) bg(circ(x, 200, 120, "#24103F") + circ(x, 200, 120, "none", 'stroke="#3DE8D8" stroke-width="2"') + circ(x, 200, 108, "none", 'stroke="#5A2E86" stroke-width="1"'));
          t(640, 130, "Speed", 24, C.label, 500, "m"); t(1090, 130, "Engine", 22, C.label, 500, "m"); t(1090, 266, "rpm", 22, C.dim, 500, "m");
          for (let i = 0; i < n; i++) bg(shape(block(i), OFF)); bands(bg);
          for (let i = 0; i <= NK; i++) t(24 + 1232 * i / NK, 460, i, 20, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
        },
        half: { box: h => [24 + 616 * h, 318, 616, 114], draw: (h, k) => lit(16 * h, 16 * h + k, revCol) },
        lights: { box: ROAD, draw(k) { if (k > 12) lit(0, n, () => C.red); } },
        mark: markAt(640, 300, 20, 240, "m", C.dim),
        word: { box: around(190, 130, 22, 170, "m"), draw: w => t(190, 130, { gear: "Gear", nodata: "No data", shift: "Shift" }[w], 22, w === "shift" ? C.red : C.label, 500, "m") },
        gear: { box: [100, 158, 180, 130], draw: (g, bad) => L(190, 278, g, { w: 600, z: 150, c: bad ? C.red : C.text, a: "m" }) },
        // one size for both numbers (the app's limit): the largest that fits four digits in the sun
        number: { speed: 640, rpm: 1090, y: 226, z: 54, w: 500, c: C.text },
        legend: wordAt(640, 266, 24, 100, "m", C.dim),
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the lights as four cut-corner keys, the time in the wide tile, the runs beside it
  const K = LOOKS.Synthwave;
  h.lights((s, i, on, c) => { const x = 24 + i * 202, p = cut(x, 58, 190, 56, 10);
    (on ? st : bg)(shape(p, on ? c : "#24103F") + line(p, on ? mix(c, "#FFFFFF", .6) : "#5A2E86", 2)); t(x + 95, 94, s, 24, on ? C.on : C.btn, 600, "m"); });
  K.tile(24, 128, 800, 252); h.mode(48, 168, 22, 260); h.word(800, 168, 20, 200, { a: "r" }); h.time(620, 306, 120, 480, { a: "r" }); t(632, 306, "s", 32, C.dim);
  h.split(48, 362, 20, 220); h.peak(424, 362, 20, 240, { a: "m" }); h.gap(800, 362, 20, 160, { a: "r" });
  K.tile(836, 58, 420, 322); h.speed(1150, 134, 64, 200, { a: "r" }); h.mph(1160, 134, 22, 70);
  h.RUNS.forEach((s, i) => { const y = 196 + i * 46; t(856, y, s, 22, C.label); h.run(i, 1236, y, 24, 160, { a: "r" }); }); h.keys(396, 62);
};
