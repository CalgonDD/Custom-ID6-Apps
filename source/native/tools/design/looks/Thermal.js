// Thermal (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22/09_Thermal.jpg; drawing: design kit looks5.js
// and looks6.js): a heat camera. Black frames with corner marks, a reticle on the main reading, bars in the camera's
// palette from deep blue to white. Differences from the drawing, because of what the apps send: see each page.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Thermal, OFF = "#1A1A1A", PINK = "#FF3D8A", MARK = "#BDBDBD";
  // n blocks from (x, y) across w: the lit ones, in the palette or in colour c
  const blocks = (x, y, w, h, n, lit, c) => { const sw = (w - (n - 1) * 2) / n; for (let i = 0; i < lit; i++) { const X0 = Math.round(x + i * (sw + 2)); st(R(X0, y, Math.round(x + i * (sw + 2) + sw) - X0, h, c || K.heat(i / n))); } };
  const unlit = (x, y, w, h, n) => steps(x, y, w, h, n, 0, null, OFF, 2);
  return {
    // The warm mark stands at one height for all three (the app's steps: 14 of 20 blocks reach it), not at each
    // reading's own temperature; the blocks are the app's 20 steps.
    async MTemps(X) {
      const x = i => 24 + i * 415, Y = 58, W = 402, cw = widest(120, weight(500));
      const cell = k => { const sh = (290 - 19 * 2) / 20, y0 = Math.round(Y + 354 - (k + 1) * sh - k * 2); return [y0, Math.round(Y + 354 - k * (sh + 2)) - y0]; };
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) {
            K.tile(x(i), Y, W, 380);
            for (let k = 0; k < 20; k++) bg(R(x(i) + 24, cell(k)[0], 44, cell(k)[1], OFF));
            bg(R(x(i) + 18, cell(13)[0] - 3, 56, 3, "#FFFFFF"));
          }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 20, Y + 44, s, 26, C.label)),
        step: { box: i => [x(i) + 20, Y + 60, 372, 306], draw(s, f, word) {
          if (!s) return;
          for (let k = 0; k < s; k++) st(R(x(0) + 24, cell(k)[0], 44, cell(k)[1], K.heat(k / 20)));
          const top = cell(s - 1)[0];
          st(tri([[x(0) + 72, top], [x(0) + 86, top - 8], [x(0) + 86, top + 8]], "#FFFFFF"));
          L(x(0) + 100, Y + 306, word, { w: 500, z: 26, c: heat(s, C.cold) });
        } },
        number: { x: i => x(i) + W - 78 - cw, y: Y + 200, z: 120, w: 500, c: C.text, uz: 30, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 98, Y + 238, 150, 30], draw: v => L(x(0) + 100, Y + 260, v + "° WARM", { w: 500, z: 20, c: C.dim }) },
        guide: guideAt(1256, 462, 22, 480), status: at(24, 462, 22, 560),
      });
    },
    // The small values come with their unit in one text, so they are a size smaller than drawn; the names are as the
    // app writes them. A bar is in the palette, or all blue (cold) or all pink (too high) when the app says so.
    async MBoost(X) {
      const pos = i => [i % 2 ? 870 : 48, 100 + (i >> 1) * 90];
      await boostParts(X, {
        palette: { 0: null, 1: C.cold, 3: null, 7: C.red, 8: null },
        fixed() {
          head("Boost", ""); K.tile(24, 58, 1232, 408); bg(cornersAt(440, 96, 400, 304, 26, "#FFFFFF", 3)); unlit(480, 364, 320, 18, 16);
          for (let i = 0; i < 8; i++) { const [px, py] = pos(i); bg(cornersAt(px, py - 20, 20, 20, 7, MARK, 1.5)); unlit(px + 32, py + 14, 120, 10, 10); }
        },
        strip: { box: [456, 420, 8, 8], draw() {}, text: at(640, 446, 20, 440, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 32, pos(i)[1] + 14, 120, 10], draw: (f, c) => blocks(pos(0)[0] + 32, pos(0)[1] + 14, 120, 10, 10, Math.max(1, Math.round(10 * f)), c),
          name: i => at(pos(i)[0] + 32, pos(i)[1], 20, 200, "l", { c: C.label }), value: i => at(pos(i)[0] + 362, pos(i)[1] + 46, 34, 200, "r") },
        hero: { bar: [480, 364, 320, 18], draw: (f, c) => blocks(480, 364, 320, 18, 16, Math.round(16 * f), c),
          name: at(640, 140, 24, 240, "m", { c: C.label }), value: at(640, 298, 130, 360, "m"), unit: wordAt(640, 340, 28, 100, "m", C.cyan) },
      });
    },
    // The app draws speed and engine speed with the same digits on one line, so the engine speed stands right of the
    // reticle instead of under the speed. The palette scale has the app's 32 steps (drawn: 40).
    async MShift(X) {
      const Z = 100, cw = widest(Z, weight(500)), NY = 300, EX = 866;
      const cell = i => { const sh = (336 - 31 * 2) / 32, y0 = Math.round(440 - (i + 1) * sh - i * 2); return [1130, y0, 54, Math.round(440 - i * (sh + 2)) - y0]; };
      const lit = (from, to, col) => { for (let i = from; i < to; i++) st(R(...cell(i), col(i))); };
      await shiftParts(X, {
        fixed() {
          head("Shift", ""); K.tile(24, 58, 1232, 408);
          bg(`<path d="M680 106V122M680 400V416M526 261H542M818 261H834" stroke="${MARK}" stroke-width="2"/>`);
          t(48, NY - 104, "SPEED", 22, C.label, 600); t(EX, NY - 104, "ENGINE", 22, C.label, 600); t(EX, NY + 36, "rpm", 22, C.dim, 500);
          t(1236, 92, "RPM x1000", 20, C.dim, 500, "r"); for (let i = 0; i < 32; i++) bg(R(...cell(i), OFF));
          for (let i = 0; i <= NK; i++) t(1112, 446 - 336 * i / NK, i, 20, i * 1000 >= RED ? C.red : C.dim, 500, "r");
        },
        half: { box: h => [1130, h ? 104 : 272, 54, 168], draw: (h, n) => lit(16 * h, 16 * h + n, i => K.heat(i / 32)) },
        lights: { box: [1130, 104, 54, 336], draw(n) { if (n > 12) lit(0, 32, () => PINK); } },   // shift now: the whole scale pink
        mark: { box: [1122, 100, 106, 344], draw: rpm => st(R(1122, Math.round(440 - 336 * rpm / TOP) - 1, 106, 3, PINK)) },
        word: { box: [580, 124, 200, 32], draw: w => t(680, 146, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.label, 600, "m") },
        // the reticle comes with the gear: white, pink to shift
        gear: { box: [516, 96, 328, 330], draw(g, bad) { st(cornersAt(520, 100, 320, 322, 28, bad ? PINK : "#FFFFFF", 3)); L(680, 384, g, { w: 600, z: 230, c: bad ? C.red : C.text, a: "m" }); } },
        number: { speed: 48 + 1.5 * cw, rpm: EX + 2 * cw, y: NY, z: Z, w: 500, c: C.text },
        legend: { box: [46, NY + 12, 90, 32], draw: s => L(48, NY + 36, s, { w: 500, z: 22, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the lights as four keys on top, the run's bar in the palette under the time
  const K = LOOKS.Thermal, S = h.S, up = a => a.map(s => s.toUpperCase());
  h.lights((s, i, on, c) => { const x = 24 + i * 158; st(on ? R(x, 58, 146, 54, i === 0 || i === 3 ? c : "#FFFFFF") : R(x, 58, 146, 54, "#0B0B0B") + R(x + .5, 58.5, 145, 53, "none", 'stroke="#3A3A3A" stroke-width="1.5"')); t(x + 73, 93, s.toUpperCase(), 24, on ? "#000000" : C.btn, 600, "m"); });
  K.tile(24, 124, 640, 256); h.says(up(h.NAMED), S.mode, 44, 162, 22, 260, C.label); h.word(644, 162, 20, 200, { a: "r" }); h.time(580, 290, 120, 460, { a: "r" }); t(592, 290, "S", 32, C.dim, 500);
  steps(44, 306, 600, 14, 30, Math.round(30 * (S.f || 0)), k => S.colour ? h.barOf() : K.heat(k / 30), "#1A1A1A", 2);
  h.split(44, 360, 20, 200); h.peak(344, 360, 20, 200, { a: "m" }); h.gap(644, 360, 20, 150, { a: "r" });
  K.tile(676, 58, 580, 322); h.speed(1150, 134, 64, 200, { a: "r" }); h.says(["MPH", "KM/H"], S.unit, 1160, 134, 22, 70, C.dim);
  h.RUNS.forEach((s, i) => { const y = 196 + i * 46; t(700, y, s.toUpperCase(), 22, C.label, 600); h.run(i, 1236, y, 24, 160, { a: "r" }); }); h.keys(396, 62);
};
