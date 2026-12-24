// Arcade (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks5.js + looks6.js): a
// 16-bit game screen. Pixel-cornered bays, LED steps, a hi-score table. Differences from the drawing, because of what
// the apps send: MShift's towers flash all red at "shift now" and its shift point stays dim; MBoost's leader dots light
// up as each reading's level and its values carry their unit; MTemps has 20 blocks (one per step) and one warm mark.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Arcade, OFF = "#241E5C", GOLD = "#FFD23C";
  return {
    async MTemps(X) {   // three health bars
      const y = i => 58 + i * 124, BX = 380, BW = 620, N = 20, mx = Math.round(BX + 14 * ((BW - (N - 1) * 3) / N + 3) - 1.5);
      const mark = Y => R(mx - 2, Y + 20, 4, 64, C.ring), cw = widest(72, weight(500));
      await tempsParts(X, {
        fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { K.tile(24, y(i), 1232, 112); steps(BX, y(i) + 28, BW, 48, N, 0, null, OFF, 3); bg(mark(y(i))); } },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(48, y(i) + 44, s, 28, C.label)),
        step: { box: i => [44, y(i) + 18, 962, 82], draw(s, f, word) {
          steps(BX, y(0) + 28, BW, 48, N, s, () => s <= 6 ? C.cold : s > 19 ? C.red : C.green, OFF, 3); st(mark(y(0)));
          L(48, y(0) + 92, word, { w: 500, z: 24, c: heat(s, C.cold) });
        } },
        number: { x: () => 1170 - cw, y: y(0) + 84, dy: 124, z: 72, w: 500, c: C.text, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [BX - 2, y(i) + 87, 150, 23], draw: v => L(BX, y(0) + 104, v + "° WARM", { w: 500, z: 20, c: C.dim }) },
        guide: guideAt(1256, 460, 22, 480), status: at(24, 460, 22, 560),
      });
    },
    async MBoost(X) {   // the hi-score table: eight rows, the dots between name and value light up with the reading
      const y = i => 136 + ((i % 2) * 4 + (i >> 1)) * 42;   // the app's left column, then its right one, as one list
      const dots = (Y, n, c) => { let s = ""; for (let k = 0; k < n; k++) s += R(372 + 12 * k, Y - 6, 4, 4, c); return s; };
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: C.green, 7: C.red, 8: C.cyan },
        fixed() {
          head("Boost", ""); K.tile(24, 58, 760, 408); t(48, 98, "HI-SCORE TABLE", 24, C.amber, 600);
          for (let r = 0; r < 8; r++) { t(48, 136 + r * 42, `${r + 1}.`, 24, C.dim, 500); bg(dots(136 + r * 42, 16, "#4A42A8")); }
          K.tile(796, 58, 460, 408); steps(820, 350, 412, 30, 16, 0, null, OFF, 3);
        },
        strip: { box: [820, 396, 8, 8], draw() {}, text: at(820, 440, 20, 412, "l", { c: C.label }) },
        small: { bar: i => [372, y(i) - 6, 184, 4], draw: (f, c) => st(dots(y(0), Math.round(16 * f), c)),
          name: i => at(96, y(i), 24, 260, "l", { c: C.label }), value: i => at(764, y(i), 32, 196, "r") },
        hero: { bar: [820, 350, 412, 30], draw: (f, c) => steps(820, 350, 412, 30, 16, Math.round(16 * f), () => c, OFF, 3),
          name: at(820, 104, 26, 260, "l", { c: C.label }), value: at(1180, 272, 140, 340, "r"), unit: wordAt(1236, 320, 28, 110, "r", C.cyan) },
      });
    },
    async MShift(X) {   // score strip on top, the gear on its stage, twin power towers (16 steps each for the whole range)
      const col = i => i * 2 * STEP >= RED ? C.red : i >= 8 ? GOLD : C.green, cw = widest(72, weight(500));
      const towers = (lit, c) => [24, 892].forEach(x => vsteps(x + 28, 210, 308, 236, 16, lit, c, OFF, 3));
      await shiftParts(X, {
        fixed() {
          head("Shift", ""); K.tile(24, 58, 1232, 84); t(48, 114, "SPEED", 28, C.label, 600); t(760, 114, "RPM", 28, C.label, 600); t(1160, 120, "x1", 24, C.dim, 500);
          K.tile(400, 154, 480, 312); [24, 892].forEach(x => { K.tile(x, 154, 364, 312); t(x + 24, 194, "POWER", 24, C.label, 600); }); towers(0);
        },
        half: { box: h => [52, 328 - 118 * h, 1176, 118], draw: (h, n) => towers(Math.round((16 * h + n) / 2), col) },   // each box: eight tower steps
        lights: { box: [52, 210, 1176, 236], draw(n) { if (n > 12) towers(16, () => C.red); } },
        mark: { box: [240, 174, 996, 28], draw: rpm => [364, 1232].forEach(x => L(x, 194, "SHIFT " + rpm, { w: 500, z: 22, c: C.dim, a: "r" })) },
        word: { box: [540, 170, 200, 38], draw: w => t(640, 198, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT!" }[w], 30, w === "shift" ? C.red : C.amber, 600, "m") },
        gear: { box: [520, 232, 240, 224], draw: (g, bad) => L(640, 438, g, { w: 600, z: 240, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 400 - 1.5 * cw, rpm: 1150 - 2 * cw, y: 120, z: 72, w: 500, c: C.text },
        legend: { box: [410, 96, 84, 34], draw: s => L(412, 120, s.toUpperCase(), { w: 500, z: 24, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the lights as four keys over the time; the runs as the hi-score list
  const K = LOOKS.Arcade, S = h.S, up = a => a.map(s => s.toUpperCase());
  K.tile(24, 58, 620, 90);
  h.lights((s, i, on, c) => { const x = 40 + i * 150, p = K.px(x, 72, 138, 62, 4);
    (on ? st : bg)(shape(p, on ? (i === 3 ? c : "#FFD23C") : "#1C1750") + line([...p, p[0]], on ? "#FFF3B0" : "#4A42A8", 3)); t(x + 69, 111, s.toUpperCase(), 24, on ? "#14103A" : "#FFFFFF", 600, "m"); });
  K.tile(24, 160, 620, 220); h.says(up(h.NAMED), S.mode, 44, 200, 24, 260, C.label); h.word(624, 200, 22, 200, { a: "r" }); h.time(560, 316, 130, 420, { a: "r" }); t(572, 316, "S", 34, C.dim);
  h.split(44, 362, 22, 170); h.peak(334, 362, 22, 190, { a: "m" }); h.gap(624, 362, 22, 130, { a: "r" });
  K.tile(656, 58, 600, 322); t(680, 104, "HI-SCORES", 28, C.amber, 600); h.speed(1150, 104, 44, 140, { a: "r" }); h.says(["MPH", "KM/H"], S.unit, 1160, 104, 22, 70, C.dim);
  h.RUNS.forEach((s, i) => { const y = 170 + i * 54; t(680, y, `${i + 1}UP`, 22, C.dim); t(760, y, (i ? s : "Hi-score").toUpperCase(), 26, C.label, 600); h.run(i, 1236, y, 30, 170, { a: "r" }); });
  h.keys(396, 62);
};
