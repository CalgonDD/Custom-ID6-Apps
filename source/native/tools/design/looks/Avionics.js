// Avionics (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks5.js): cockpit
// tapes, a gear reticle, bracketed readouts. A tape's scale moves and its value stands in the middle box. Only the
// engine-speed tape has printed numbers: the other tapes' pictures cannot know the unit or the reading.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Avionics, GRN = "#3CFF8F";
  // The moving part of a tape (the frame and the box: K.tape, behind): a tick every `step`, a long one every `major`,
  // v in the middle. o.nums: numbers at the long ticks, o.line: an amber line at that value, o.top: where the scale ends.
  const scale = (x, y, w, h, v, span, step, major, o = {}) => {
    const cy = y + h / 2, k = h / span, c = o.c || GRN, boxed = Y => Math.abs(Y - cy) < 34;
    const lineY = o.line === undefined ? -99 : cy - (o.line - v) * k;
    let s = "";
    for (let m = Math.ceil((v - span / 2) / step) * step; m <= v + span / 2; m += step) {
      const Y = cy - (m - v) * k, big = m % major === 0;
      if (Y < y + 8 || Y > y + h - 8 || m < 0 || m > (o.top ?? m)) continue;
      s += R(x + 2, Y - 1, big && !boxed(Y) ? 26 : 14, 2, c);
      if (o.nums && big && Math.abs(Y - cy) > 38 && Math.abs(Y - lineY) > 16) s += stx(x + 34, Y + 7, m, 20, "#7CE6A4");
    }
    if (lineY > y + 8 && lineY < y + h - 8) s += R(x + 2, lineY - 2, boxed(lineY) ? 26 : w - 4, 4, C.amber);   // short beside the number
    st(s);
  };
  return {
    async MTemps(X) {   // three tapes: the amber "warm" line comes down to the box as the reading warms (11 px a step)
      const x = i => 40 + i * 420, cw = widest(40, weight(600));
      await tempsParts(X, {
        fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) behind(() => K.tape(x(i), 86, 160, 330, 0, 60, 5, 20)); },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i), 74, s, 22, C.label, 600)),
        step: { box: i => [x(i), 86, 340, 330], draw(s, f, word) {
          if (!s) return;
          scale(40, 86, 160, 330, 11 * s, 330, 22, 110, { line: 154, c: s > 19 ? C.red : GRN });
          L(216, 330, word, { w: 600, z: 24, c: heat(s, C.cold) });
        } },
        number: { x: i => x(i) + 118 - cw, y: 265, z: 40, w: 600, c: C.text, uz: 20, uc: C.dim, ub: 1, ux: 5, uw: 500 },
        warm: { box: i => [x(i) + 174, 346, 124, 30], draw: v => L(216, 368, v + "° WARM", { w: 500, z: 20, c: C.amber }) },
        guide: guideAt(1240, 462, 20, 320), status: at(40, 462, 20, 600),
      });
    },
    async MBoost(X) {   // the big reading on a tape (32 ticks for its 16 steps); eight bracketed readouts with a thin level line
      const pos = i => [i % 2 ? 816 : 40, 92 + (i >> 1) * 92];
      await boostParts(X, {
        palette: { 0: GRN, 1: C.cold, 3: C.text, 7: C.red, 8: GRN },
        fixed() {
          head("Boost", ""); behind(() => K.tape(560, 82, 160, 360, 0, 20, 1, 5));
          for (let i = 0; i < 8; i++) { const [x, y] = pos(i); bg(K.brk(x, y + 12, 250, 56, "#2E8A55") + R(x + 14, y + 63, 222, 3, C.off)); }
        },
        strip: { box: [636, 470, 8, 8], draw() {}, text: at(640, 462, 20, 460, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 14, pos(i)[1] + 62, 222, 5], draw: (f, c) => st(R(54, 155, Math.round(222 * f), 3, c)),
          name: i => at(pos(i)[0], pos(i)[1], 22, 250, "l", { c: C.label }), value: i => at(pos(i)[0] + 238, pos(i)[1] + 50, 36, 226, "r", { w: 600 }) },
        hero: { bar: [560, 82, 160, 360], draw: (f, c) => scale(560, 82, 160, 360, 32 * f, 20, 1, 5, { top: 32, c }),
          name: at(640, 72, 20, 200, "m", { c: C.label }), value: at(708, 277, 40, 124, "r", { w: 600 }), unit: wordAt(726, 270, 20, 64, "l", C.cyan) },
      });
    },
    async MShift(X) {   // speed tape, gear in the reticle with the rev arc round it, engine-speed tape with the red line marked
      const cw = widest(44, weight(600)), ring = c => st(arc(640, 262, 138, 135, 405, 6, c));
      await shiftParts(X, {
        moves: true,   // the engine-speed tape: its upper half's pictures hide the lower half's
        fixed() {
          head("Shift", "");
          t(40, 76, "SPD", 20, C.label, 600); behind(() => K.tape(40, 86, 180, 360, 0, 60, 5, 20));
          t(1240, 76, "RPM", 20, C.label, 600, "r"); behind(() => K.tape(1060, 86, 180, 360, 0, 3000, 250, 1000));
          let d = ""; for (const dy of [-120, -60, 60, 120]) d += `M330 ${262 + dy}H${dy % 120 ? 400 : 440}M950 ${262 + dy}H${dy % 120 ? 880 : 840}`;
          bg(`<path d="${d}" stroke="#1F5C38" stroke-width="2"/>` + circ(640, 262, 150, "none", 'stroke="#1F5C38" stroke-width="2"') + [270, 90, 180, 0].map(a => seg(640, 262, 150, 170, a, 3, GRN)).join(""));
        },
        half: { box: () => [496, 86, 746, 362], draw(h, n) {
          const v = (16 * h + n) * STEP;
          if (v) st(arc(640, 262, 138, 135, 135 + 270 * v / TOP, 6, C.green));
          scale(1060, 86, 180, 360, v, 3000, 250, 1000, { nums: 1, line: RED, top: TOP });
        } },
        scale: { box: [40, 86, 180, 360], draw: f => scale(40, 86, 180, 360, 160 * f, 60, 5, 20) },   // no numbers: mph or km/h
        lights: { box: [496, 118, 288, 288], draw(n) { if (n > 12) ring(C.red); } },
        mark: markAt(1240, 466, 20, 150, "r", C.dim, "SHIFT "),
        word: { box: [570, 168, 140, 30], draw: w => t(640, 190, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT" }[w], 22, w === "shift" ? C.red : C.label, 600, "m") },
        gear: { box: [580, 200, 120, 134], draw: (g, bad) => L(640, 320, g, { w: 600, z: 150, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 208 - 1.5 * cw, rpm: 1228 - 2 * cw, y: 284, z: 44, w: 600, c: C.text },
        legend: { box: [38, 448, 80, 26], draw: s => L(40, 466, s, { w: 500, z: 20, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the lights as four brackets, the time in a wide bracket over a 40-step bar
  const K = LOOKS.Avionics, S = h.S;
  h.lights((s, i, on, c) => { const x = 40 + i * 202; bg(K.brk(x, 64, 186, 44, "#1F5C38")); if (on) st(K.brk(x, 64, 186, 44, c) + R(x + 4, 68, 178, 36, c, 'fill-opacity=".18"')); t(x + 93, 94, s.toUpperCase(), 22, on ? C.text : C.dim, 600, "m"); });
  h.says(h.NAMED, S.mode, 40, 150, 22, 260, C.label, {}, 600); h.word(840, 150, 20, 200, { a: "r" });
  bg(K.brk(40, 166, 800, 128)); h.time(760, 270, 100, 560, { a: "r", w: 600 }); t(772, 270, "s", 30, C.dim);
  steps(40, 306, 800, 14, 40, Math.round(40 * (S.f || 0)), () => h.barOf("#3CFF8F"), "#0E2A1A", 3);
  h.split(40, 356, 20, 240); h.peak(440, 356, 20, 240, { a: "m" }); h.gap(840, 356, 20, 160, { a: "r" });
  K.tile(872, 64, 384, 316); h.speed(1170, 138, 64, 200, { a: "r", w: 600 }); h.mph(1180, 138, 20, 70);
  h.RUNS.forEach((s, i) => { const y = 200 + i * 46; t(892, y, s.toUpperCase(), 20, C.label, 600); h.run(i, 1236, y, 24, 160, { a: "r", w: 600 }); });
  h.keys(396, 62);
};
