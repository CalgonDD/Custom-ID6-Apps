// Carbon Wheel (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks7.js): a race
// steering-wheel display. Carbon weave tiles, an arc of 15 lamps over the page, orange needles and bars.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Carbon, OR = "#FF6A00", OFF = "#24262B";
  const lamp = i => pt(640, 620, 560, 235 + 70 * i / 14), LAMPS = [296, 40, 688, 144];
  const lamps = () => { for (let i = 0; i < 15; i++) bg(circ(...lamp(i), 16, OFF, 'stroke="#3A3D44" stroke-width="2"')); };
  const lampsLit = (from, to, col) => { for (let i = from; i < to; i++) st(circ(...lamp(i), 13, col(i))); };
  return {
    async MTemps(X) {   // three dials with a needle; the ticks light up to the reading
      const x = i => 24 + i * 415, W = 402, Y = 58, cx = i => x(i) + W / 2, CY = Y + 160, a = f => 135 + 270 * f;
      const frac = s => s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6);
      const cw = widest(72, weight(500));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) {
            K.tile(x(i), Y, W, 380);
            bg(circ(cx(i), CY, 78, "#1D1F23", 'stroke="#3A3D44" stroke-width="2"') + circ(cx(i), CY, 60, "none", 'stroke="#2C2E33" stroke-width="1"'));
            for (let k = 0; k <= 15; k++) bg(seg(cx(i), CY, 90, 104, a(k / 15), 3, "#3A3D44"));
            bg(seg(cx(i), CY, 86, 110, a(WARM), 3, C.text));
          }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 20, Y + 40, s, 26, C.label)),
        step: { own(i, s, word) {
          if (!s) return;
          const c = heat(s, C.cold), f = frac(s);
          for (let k = 0; k <= 15; k++) if (k / 15 <= f) st(seg(cx(i), CY, 90, 104, a(k / 15), 6, c));
          st(seg(cx(i), CY, 0, 64, a(f), 6, OR, 'stroke-linecap="round"') + circ(cx(i), CY, 10, OR));
          L(x(i) + 20, Y + 360, word, { w: 500, z: 24, c });
        } },
        number: { x: i => cx(i) + 40 - cw, y: Y + 312, z: 72, w: 500, c: C.text, uz: 26, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + W - 150, Y + 18, 132, 30], draw: v => L(x(0) + W - 20, Y + 40, v + "° WARM", { w: 600, z: 20, c: C.dim, a: "r" }) },
        guide: guideAt(1256, 462, 22, 480), status: at(24, 462, 22, 560),
      });
    },
    async MBoost(X) {   // the lamps follow the big reading; eight carbon tiles beside it
      const pos = i => [i % 2 ? 872 : 24, 190 + (i >> 1) * 71];
      await boostParts(X, {
        palette: { 0: OR, 1: C.cold, 3: OR, 7: C.red, 8: C.amber },
        fixed() {
          head("Boost", ""); lamps(); K.tile(420, 190, 440, 276);
          for (let i = 0; i < 8; i++) { K.tile(...pos(i), 384, 62); bg(R(pos(i)[0] + 16, pos(i)[1] + 52, 352, 3, OFF)); }
          t(44, 100, "LIVE", 22, C.label, 600);
        },
        strip: { box: [436, 436, 8, 8], draw() {}, text: at(640, 450, 20, 400, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 16, pos(i)[1] + 51, 352, 5], draw: (f, c) => st(R(40, 242, Math.round(352 * f), 3, c)),
          name: i => at(pos(i)[0] + 16, pos(i)[1] + 38, 20, 170, "l", { c: C.label }), value: i => at(pos(i)[0] + 368, pos(i)[1] + 42, 30, 176, "r") },
        hero: { bar: LAMPS, draw: (f, c) => lampsLit(0, Math.round(15 * f), () => c),
          name: at(640, 232, 24, 240, "m", { c: C.label }), value: at(640, 372, 120, 400, "m"), unit: wordAt(640, 410, 26, 110, "m", C.cyan) },
      });
    },
    async MShift(X) {   // lamps and a 20-step bar for the revs; speed, gear and engine speed in three tiles
      const lampOf = i => i < 5 ? "#36E07A" : i < 10 ? C.red : "#4DA3FF", barOf = i => i >= 16 ? C.red : i >= 12 ? C.amber : "#36E07A";
      const cell = i => { const sw = (424 - 19 * 3) / 20, x0 = Math.round(812 + i * (sw + 3)); return [x0, 414, Math.round(812 + i * (sw + 3) + sw) - x0, 30]; };
      const revs = (from, to, lampCol, barCol) => { lampsLit(Math.round(15 * from), Math.round(15 * to), lampCol); for (let i = Math.round(20 * from); i < Math.round(20 * to); i++) st(R(...cell(i), barCol(i), 'rx="2"')); };
      const BOX = [296, 40, 944, 408];
      await shiftParts(X, {
        fixed() {
          head("Shift", ""); lamps();
          K.tile(24, 190, 464, 276); t(44, 230, "SPEED", 24, C.label, 600);
          K.tile(500, 190, 280, 276); bg(R(500, 190, 280, 6, OR, 'rx="3"'));
          K.tile(792, 190, 464, 276); t(812, 230, "ENGINE", 24, C.label, 600); t(1236, 394, "RPM", 20, C.dim, 600, "r");
          for (let i = 0; i < 20; i++) bg(R(...cell(i), OFF, 'rx="2"'));
        },
        half: { box: () => BOX, draw: (h, n) => revs(h / 2, (16 * h + n) / 32, lampOf, barOf) },
        lights: { box: BOX, draw(n) { if (n > 12) revs(0, 1, () => "#4DA3FF", () => C.red); } },
        mark: { box: [1016, 208, 222, 30], draw: rpm => L(1236, 230, "SHIFT " + rpm, { w: 600, z: 22, c: C.dim, a: "r" }) },
        word: { box: [530, 208, 220, 34], draw: w => t(640, 234, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT" }[w], 24, w === "shift" ? C.red : C.label, 600, "m") },
        gear: { box: [520, 262, 240, 190], draw: (g, bad) => L(640, 436, g, { w: 600, z: 210, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 468 - 1.5 * widest(110, weight(500)), rpm: 1236 - 2 * widest(110, weight(500)), y: 364, z: 110, w: 500, c: C.text },
        legend: { box: [42, 422, 100, 32], draw: s => L(44, 446, s.toUpperCase(), { w: 500, z: 24, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the lamps fill as the run goes; the lights as four keys, the time in the middle tile
  const K = LOOKS.Carbon, lamp = i => pt(640, 620, 560, 235 + 70 * i / 14), S = h.S;
  for (let i = 0; i < 15; i++) { bg(circ(...lamp(i), 16, "#24262B", 'stroke="#3A3D44" stroke-width="2"')); if (i < Math.round(15 * (S.f || 0))) st(circ(...lamp(i), 13, h.barOf("#36E07A"))); }
  t(44, 100, "SPEED", 20, C.label, 600); h.speed(200, 160, 60, 150, { a: "r" }); h.mph(210, 160, 20, 70);
  K.tile(24, 190, 300, 190); h.lights((s, i, on, c) => { const x = 40 + (i % 2) * 138, y = 206 + (i >> 1) * 84; (on ? st : bg)(R(x, y, 126, 68, on ? (i === 3 ? c : "#FF6A00") : "#1D1F23", 'rx="8"') + (on ? "" : R(x + .5, y + .5, 125, 67, "none", 'rx="8" stroke="#3A3D44"'))); t(x + 63, y + 42, s.toUpperCase(), 24, on ? "#0E0F11" : C.btn, 600, "m"); });
  K.tile(336, 190, 560, 190); h.mode(356, 226, 22, 260); h.word(876, 226, 20, 200, { a: "r" }); h.time(800, 326, 100, 420, { a: "r" }); t(812, 326, "S", 28, C.dim, 600);
  h.split(356, 366, 20, 170); h.peak(616, 366, 20, 190, { a: "m" }); h.gap(876, 366, 20, 130, { a: "r" });
  K.tile(908, 190, 348, 190); h.RUNS.forEach((s, i) => { const y = 230 + i * 44; t(928, y, s.toUpperCase(), 22, C.label, 600); h.run(i, 1236, y, 24, 140, { a: "r" }); }); h.keys(396, 62);
};
