// Comic (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22/01_Comic.jpg; drawing: design kit looks5.js +
// looks6.js): cream panels with ink outlines and offset shadows, halftone for everything unlit, Bangers lettering.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Comic, INK = 'stroke="#111111" stroke-width="2"';
  // n blocks side by side in a w x h strip: [x, y, w, h] each (the kit's steps(), which cannot draw only the lit ones)
  const row = (x, y, w, h, n, gap) => [...Array(n).keys()].map(i => { const sw = (w - (n - 1) * gap) / n, X = Math.round(x + i * (sw + gap)); return [X, y, Math.round(x + i * (sw + gap) + sw) - X, h]; });
  const unlit = cells => cells.forEach(c => bg(R(...c, halftone(), INK)));
  const lit = (cells, n, c) => cells.slice(0, n).forEach(q => st(R(...q, c, INK)));
  return {
    async MTemps(X) {   // three thermometers of ten blocks; the app's 20 steps fill them half a block at a time
      const x = i => 24 + i * 415, W = 402, Y = 58, cw = widest(130, weight(500));
      // the kit's vsteps(), bottom block first
      const block = (i, k) => { const sh = (290 - 9 * 4) / 10, y = Math.round(Y + 360 - (k + 1) * sh - k * 4); return [x(i) + 24, y, 52, Math.round(Y + 360 - k * (sh + 4)) - y]; };
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) {
            K.tile(x(i), Y, W, 380);
            for (let k = 0; k < 10; k++) bg(R(...block(i, k), halftone(), INK));
            bg(R(x(i) + 16, block(i, 6)[1] - 4, 68, 4, C.text));   // warm from here: over the seventh block (step 14 of 20)
          }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 20, Y + 44, s, 28, C.label)),
        step: { box: i => [x(i) + 20, Y + 66, 370, 300], draw(s, f, word) {
          if (!s) return;
          const c = heat(s, C.cold);
          for (let k = 0; k < s >> 1; k++) st(R(...block(0, k), c, INK));
          if (s % 2) { const [bx, by, bw, bh] = block(0, s >> 1); st(R(bx, by + Math.round(bh / 2), bw, bh - Math.round(bh / 2), c, INK)); }
          L(x(0) + 110, Y + 336, word, { w: 500, z: 26, c });
        } },
        // 10 px left of the drawing: the third reading's unit cell would leave the screen
        number: { x: i => x(i) + W - 80 - cw, y: Y + 220, z: 130, w: 500, c: C.text, uz: 30, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 108, Y + 268, 150, 30], draw: v => L(x(0) + 110, Y + 290, v + "° WARM", { w: 500, z: 20, c: C.dim }) },
        guide: guideAt(1256, 462, 22, 480), status: at(24, 462, 22, 560),
      });
    },
    async MBoost(X) {   // score card: the big reading across the top, eight small panels in two rows under it
      const pos = i => [24 + i % 4 * 311, 268 + (i >> 2) * 104];   // the app's order reads across, as in the drawing
      const hero = row(860, 130, 372, 44, 16, 4), small = i => row(pos(i)[0] + 16, pos(i)[1] + 64, 84, 16, 5, 3);
      await boostParts(X, {
        palette: { 0: C.amber, 1: "#5FA8E8", 3: C.cyan, 7: C.red, 8: C.cyan },
        fixed() {
          head("Boost", ""); K.tile(24, 58, 1232, 194); unlit(hero);
          for (let i = 0; i < 8; i++) { K.tile(...pos(i), 299, 94); unlit(small(i)); }
        },
        strip: { box: [856, 204, 4, 4], draw() {}, text: at(860, 226, 20, 372, "l", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 14, pos(i)[1] + 62, 88, 20], draw: (f, c) => lit(small(0), Math.max(1, Math.round(5 * f)), c),
          name: i => at(pos(i)[0] + 16, pos(i)[1] + 34, 20, 180, "l", { c: C.label }), value: i => at(pos(i)[0] + 283, pos(i)[1] + 78, 36, 176, "r") },
        hero: { bar: [858, 128, 376, 48], draw: (f, c) => lit(hero, Math.round(16 * f), c),
          name: at(48, 102, 28, 260, "l", { c: C.label }), value: at(690, 228, 150, 400, "r"),
          unit: { box: around(706, 228, 36, 110, "l"), draw: s => L(706, 228, s.toUpperCase(), { w: 500, z: 36, c: C.cyan }) } },
      });
    },
    async MShift(X) {   // tall gear panel, speed and engine speed stacked beside it, 16 rising rev blocks (each lights in two halves)
      const cw = widest(112, weight(500));
      // block i whole, or only its left half (k = 1): the app's rev steps are half a block
      const blk = (i, k) => { const x = 428 + i * 51, top = 410 - (26 + i * 3.4), r = k ? 19 : 38; return [[x + 8, top], [x + 8 + r, top], [x + r, 410], [x, 410]]; };
      const col = (i, go) => go || i * 2 * STEP >= RED ? "#C81E17" : "#111111";
      const revs = (from, to, go) => { for (let j = from; j < to; j += 2) st(shape(blk(j >> 1, j + 1 < to ? 0 : 1), col(j >> 1, go), INK)); };
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          K.tile(24, 58, 372, 408);
          K.tile(408, 58, 416, 196); t(428, 98, "SPEED", 22, C.label, 600);
          K.tile(836, 58, 420, 196); t(856, 98, "ENGINE", 22, C.label, 600); t(856, 222, "RPM", 22, C.dim, 500);
          K.tile(408, 270, 848, 196); t(428, 306, "REVS", 22, C.label, 600);
          for (let i = 0; i < 16; i++) bg(shape(blk(i, 0), halftone(), INK));
          for (let i = 0; i <= NK; i++) t(428 + 808 * i / NK, 446, i, 20, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
        },
        half: { box: h => [h ? 834 : 426, 330, h ? 412 : 408, 82], draw: (h, n) => revs(16 * h, 16 * h + n) },
        lights: { box: [426, 330, 820, 82], draw(n) { if (n > 12) revs(0, 32, true); } },
        mark: markAt(1236, 306, 22, 200, "r", C.dim, "SHIFT AT "),
        word: { box: [42, 78, 180, 30], draw: w => t(44, 100, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.label, 600) },
        // shift now: the yellow burst comes with the gear's red pictures
        gear: { box: [48, 128, 324, 324], draw(g, bad) {
          if (bad) st(shape([...Array(24).keys()].map(i => pt(210, 290, i % 2 ? 105 : 160, i * 15)), "#FFD400", 'stroke="#111" stroke-width="4"'));
          L(210, 392, g, { w: 600, z: 250, c: bad ? C.red : C.text, a: "m" });
        } },
        number: { speed: 804 - 1.5 * cw, rpm: 1236 - 2 * cw, y: 222, z: 112, w: 500, c: C.text },
        legend: { box: [426, 198, 90, 32], draw: s => L(428, 222, s.toUpperCase(), { w: 500, z: 22, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the four lights as ink buttons over the time panel; speed and the runs in the tall panel
  const K = LOOKS.Comic;
  h.lights((s, i, on) => { const x = 24 + i * 160, y = 58, w = 148, hh = 56;
    bg(R(x + 5, y + 5, w, hh, "#111111") + R(x, y, w, hh, "#FBF6EA") + R(x + 1.5, y + 1.5, w - 3, hh - 3, "none", 'stroke="#111111" stroke-width="3"'));
    if (on) st(R(x, y, w, hh, "#111111"));
    t(x + w / 2, y + hh / 2 + 8, s.toUpperCase(), 24, on ? "#FFFFFF" : "#111111", 600, "m"); });
  K.tile(24, 128, 620, 252); h.mode(44, 166, 22, 260); h.word(624, 166, 22, 200, { a: "r" }); h.time(560, 316, 140, 440, { a: "r" }); t(572, 316, "S", 34, C.dim, 500);
  h.split(44, 362, 22, 170); h.peak(334, 362, 22, 190, { a: "m" }); h.gap(624, 362, 22, 130, { a: "r" });
  K.tile(656, 58, 600, 322); h.speed(1060, 140, 80, 220, { a: "r" }); h.mph(1072, 140, 22, 70);
  h.RUNS.forEach((s, i) => { const y = 204 + i * 46; t(680, y, s.toUpperCase(), 22, C.label, 600); h.run(i, 1236, y, 26, 160, { a: "r" }); }); h.keys(396, 62);
};
