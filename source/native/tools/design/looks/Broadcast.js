// Broadcast (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks5.js): a TV timing
// graphic. Red bands over dark tiles, a numbered timing tower, a bottom pill with the gear, white / red blocks.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Broadcast, RB = "#E10600", OFF = "#1E2330", FILL = "#151922";
  const band = (x, y, w, c = RB) => bg(R(x, y, w, 36, c));   // K.band without its words: the app's own go there
  return {
    async MTemps(X) {   // three tiles under a band; 15 blocks fill to the reading (the warm mark is at block 10.5)
      const x = i => 24 + i * 415, W = 402, cw = widest(150, weight(600));
      const lit = s => Math.max(1, Math.round(15 * (s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6))));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { K.tile(x(i), 58, W, 350); band(x(i), 58, W, i === 2 ? "#1F6FD6" : RB); for (let j = 0; j < 15; j++) bg(R(x(i) + 20 + j * 24.4, 290, 20, 20, OFF)); }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 14, 85, s, 24, "#FFFFFF", 600)),
        step: { box: i => [x(i) + 16, 286, W - 32, 112], draw(s, f, word) {
          if (!s) return;
          const c = heat(s, C.cold);
          for (let j = 0; j < lit(s); j++) st(R(x(0) + 20 + j * 24.4, 290, 20, 20, c));
          L(x(0) + 20, 384, word, { w: 600, z: 28, c });
        } },
        number: { x: i => x(i) + W - 92 - cw, y: 260, z: 150, w: 600, c: C.text, uz: 30, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 18, 318, 160, 30], draw: v => L(x(0) + 20, 340, v + "° WARM", { w: 600, z: 22, c: C.dim }) },
        guide: guideAt(1256, 462, 24, 480), status: at(24, 462, 24, 600),
      });
    },
    async MBoost(X) {   // the timing tower: eight numbered rows in the app's order (its left column, then its right)
      const y = i => 100 + ((i & 1) * 4 + (i >> 1)) * 46;
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: RB, 7: C.red, 8: null },
        fixed() {
          head("Boost", ""); K.band(24, 58, 560, "LIVE DATA");
          for (let r = 0; r < 8; r++) { const Y = 100 + r * 46; bg(R(24, Y, 560, 42, r % 2 ? FILL : "#11141B") + R(24, Y, 42, 42, "#FFFFFF") + R(270, Y + 17, 130, 8, OFF)); t(45, Y + 31, r + 1, 24, "#0B0D12", 600, "m"); }
          K.tile(600, 58, 656, 408); for (let i = 0; i < 20; i++) bg(R(628 + i * 30, 340, 24, 22, OFF));
        },
        strip: { box: [612, 414, 8, 8], draw() {}, text: at(628, 440, 24, 600, "l", { c: C.label }) },
        small: { bar: i => [270, y(i) + 17, 130, 8], draw: (f, c) => st(R(270, 117, Math.round(130 * f), 8, c)),
          name: i => at(80, y(i) + 30, 24, 184, "l", { w: 600 }), value: i => at(574, y(i) + 32, 30, 166, "r", { w: 600 }) },
        // the look's own blocks are white with a red end; the app's zone colours (cold, high, too high) fill them all
        hero: { bar: [628, 340, 594, 22], draw(f, c) { const own = !c || c === RB; for (let i = 0; i < Math.round(20 * f); i++) st(R(628 + i * 30, 340, 24, 22, own ? (i < 15 ? "#FFFFFF" : C.red) : c)); },
          name: at(628, 110, 30, 260, "l", { w: 600, c: C.label }), value: at(1100, 300, 170, 460, "r", { w: 600 }), unit: wordAt(1112, 300, 34, 110, "l", C.red) },
      });
    },
    async MShift(X) {   // 32 slanted rev blocks over the pill: gear on its red end, speed and engine speed inside
      const blk = i => { const x = 40 + i * 37.5; return [[x + 8, 70], [x + 33, 70], [x + 25, 150], [x, 150]]; };
      const col = i => i * STEP >= RED ? C.red : i * STEP >= AMB ? C.amber : "#FFFFFF";
      const end = c => R(40, 248, 300, 200, c, 'rx="100"') + R(240, 248, 100, 200, c);
      const Z = 130, cw = widest(Z, weight(600));
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          for (let i = 0; i < 32; i++) bg(shape(blk(i), OFF));
          for (let i = 0; i <= NK; i++) t(44 + 1180 * i / NK, 184, i, 22, i * 1000 >= RED ? C.red : C.dim, 600, i === 0 ? "l" : i === NK ? "r" : "m");
          bg(pill(40, 248, 1200, 200, FILL) + end(RB));
          t(380, 296, "SPEED", 24, C.label, 600); t(850, 296, "RPM", 24, C.label, 600);
        },
        half: { box: h => [40 + 600 * h, 70, 600, 80], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) st(shape(blk(i), col(i))); } },
        // shift now: every block and the pill's end go bright red (drawn before the gear and its word)
        lights: { box: [40, 70, 1200, 378], draw(n) { if (n > 12) { for (let i = 0; i < 32; i++) st(shape(blk(i), C.red)); st(end(C.red)); } } },
        mark: { box: around(1240, 220, 24, 210, "r"), draw: rpm => L(1240, 220, "SHIFT AT " + rpm, { w: 600, z: 24, c: C.label, a: "r" }) },
        word: { box: [100, 266, 180, 34], draw: w => t(190, 290, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT" }[w], 24, "#FFFFFF", 600, "m") },
        gear: { box: [110, 300, 160, 136], draw: g => L(190, 420, g, { w: 600, z: 150, c: "#FFFFFF", a: "m" }) },
        number: { speed: 740 - 1.5 * cw, rpm: 1200 - 2 * cw, y: 420, z: Z, w: 600, c: C.text },
        legend: { box: around(752, 420, 26, 80, "l"), draw: s => L(752, 420, s.toUpperCase(), { w: 500, z: 26, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the four lights as a row of flags; the run fills three sector bars under the time
  const K = LOOKS.Broadcast, S = h.S, up = l => l.map(s => s.toUpperCase());
  h.lights((s, i, on, c) => { const x = 24 + i * 206; bg(R(x, 58, 196, 44, "#151922")); if (on) st(R(x, 58, 196, 44, c)); t(x + 98, 89, s.toUpperCase(), 24, on ? "#0B0D12" : C.dim, 600, "m"); });
  K.tile(24, 114, 812, 172); h.says(up(h.NAMED), S.mode, 44, 150, 24, 260, C.label, {}, 600); h.word(816, 150, 24, 200, { a: "r" });
  h.time(760, 270, 130, 560, { a: "r", w: 600 }); t(772, 270, "S", 34, C.dim, 600);
  // purple, green and gold sectors while it runs; the app's own colour (green, gold, red) when it says one
  const lit = 24 + Math.round(812 * (S.f || 0));
  [["SPLIT", C.purple, 24, 240], ["PEAK", C.green, 274, 340], ["DELTA", C.amber, 624, 212]].forEach(([s, c, x, w]) => {
    bg(R(x, 300, w, 12, "#1E2330")); if (lit > x) st(R(x, 300, Math.min(w, lit - x), 12, S.colour ? h.barOf(c) : c)); t(x, 340, s, 20, C.dim, 600); });
  h.split(24, 372, 24, 230, { w: 600 }); h.peak(274, 372, 24, 300, { w: 600 }); h.gap(836, 372, 24, 200, { a: "r", w: 600 });
  K.band(848, 58, 408, "RUNS"); K.tile(848, 94, 408, 286); h.speed(1170, 166, 70, 200, { a: "r", w: 600 }); h.says(["MPH", "KM/H"], S.unit, 1180, 166, 22, 64, C.dim);
  h.RUNS.forEach((s, i) => { const y = 222 + i * 44; t(872, y, s.toUpperCase(), 24, C.label, 600); h.run(i, 1236, y, 28, 170, { a: "r", w: 600 }); }); h.keys(396, 62);
};
