// Chronograph (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks5.js + looks6.js):
// watch dials with a hand, champagne on navy. The dials carry numbers only where the app's scale is known (MShift).
const DESIGN_LOOK = (() => {
  const K = LOOKS.Chronograph, GOLD = "#E8D29C", CREAM = "#F6EEDC", RUST = "#E26A55", ang = f => 135 + 270 * f;
  return {
    async MTemps(X) {   // one dial, three hands: each runs to the warm mark (the readings warm up at different degrees)
      const cx = 300, cy = 250, r = 180, col = [GOLD, "#9FD0A0", "#9EC3E0"], y = i => 66 + i * 124;
      const frac = s => s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6);
      const hub = () => circ(cx, cy, 10, CREAM) + circ(cx, cy, 4, C.bg), cw = widest(72, weight(500));
      await tempsParts(X, {
        fixed() {
          head("Temps", ""); K.dial(cx, cy, r, 10, [], HOT);
          bg(tri([pt(cx, cy, r + 10, ang(WARM)), pt(cx, cy, r + 24, ang(WARM) - 3), pt(cx, cy, r + 24, ang(WARM) + 3)], GOLD) + hub());
          t(cx, cy + 66, "warm at the mark", 18, C.dim, 500, "m");
          for (let i = 0; i < 3; i++) { K.tile(620, y(i), 636, 112); bg(circ(648, y(i) + 32, 8, col[i])); }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(668, y(i) + 40, s, 26, C.label)),
        step: { own(i, s, word) {
          if (!s) return;
          st(seg(cx, cy, -20, r - 30 - i * 24, ang(frac(s)), 4 - i * .5, col[i], 'stroke-linecap="round"') + hub());
          L(668, y(i) + 74, word, { w: 500, z: 22, c: heat(s, C.cold) });
        } },
        number: { x: () => 1150 - cw, y: y(0) + 84, dy: 124, z: 72, w: 500, c: C.text, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [666, y(i) + 84, 130, 26], draw: v => L(668, y(0) + 102, v + "° warm", { w: 500, z: 18, c: C.dim }) },
        guide: guideAt(1256, 466, 22, 480), status: at(24, 466, 22, 520),
      });
    },
    async MBoost(X) {   // the hand follows the big reading; eight register lines beside the dial
      const cx = 260, cy = 250, r = 180, pos = i => [520 + (i % 2) * 380, 66 + (i >> 1) * 100];
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: CREAM, 7: C.red, 8: GOLD },
        fixed() { head("Boost", ""); K.dial(cx, cy, r, 10, []); for (let i = 0; i < 8; i++) bg(R(pos(i)[0], pos(i)[1] + 92, 356, 1, "#3A4E6C")); },
        strip: { box: [cx - 4, 470, 8, 8], draw() {}, text: at(cx, 470, 20, 480, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0], pos(i)[1] + 89, 356, 5], draw: (f, c) => st(R(520, 156.5, Math.round(356 * f), 2.5, c)),
          name: i => at(pos(i)[0], pos(i)[1] + 30, 20, 220, "l", { c: C.label }), value: i => at(pos(i)[0] + 356, pos(i)[1] + 78, 40, 300, "r") },
        hero: { bar: [cx - r - 16, cy - r - 16, 2 * r + 32, 2 * r + 32], draw: (f, c) => st(hand(cx, cy, r - 26, ang(f), c)),
          name: at(cx, cy + 46, 22, 200, "m", { c: C.label }), value: at(cx, cy + 112, 60, 220, "m"), unit: wordAt(cx, cy + 146, 22, 90, "m", C.cyan) },
      });
    },
    async MShift(X) {   // the rev dial with the gear in its date window; speed and engine speed side by side (one baseline)
      const cx = 260, cy = 262, r = 188, DIAL = [cx - r - 16, cy - r - 16, 2 * r + 32, 2 * r + 32], Y = 167, cw = widest(110, weight(500));
      await shiftParts(X, {
        moves: true,
        fixed() {
          head("Shift", ""); K.dial(cx, cy, r, NK, [...Array(NK + 1).keys()], RED / TOP); t(cx, cy - 66, "RPM x1000", 18, C.dim, 500, "m");
          bg(R(cx - 56, cy + 54, 112, 92, "#0A1524") + R(cx - 56.5, cy + 53.5, 113, 93, "none", 'stroke="#D8C9A2" stroke-width="1.5"'));
          K.tile(500, Y, 330, 190); K.tile(842, Y, 414, 190); t(866, Y + 42, "Engine", 22, C.label); t(1192, Y + 158, "rpm", 22, C.dim);
        },
        half: { box: () => DIAL, draw(h, n) { const k = 16 * h + n, red = k * STEP >= RED;
          if (k) st(arc(cx, cy, r - 7, 135, ang(k / 32), 6, red ? RUST : GOLD)); st(hand(cx, cy, r - 26, ang(k / 32), red ? RUST : CREAM)); } },
        lights: { box: DIAL, draw(n) { if (n > 12) st(arc(cx, cy, r - 7, ang(RED / TOP), 405, 6, RUST)); } },   // shift now: the red end lights up
        mark: markAt(1232, Y + 42, 20, 180, "r", C.dim),
        word: { box: [522, Y + 18, 220, 34], draw: w => t(524, Y + 42, { gear: "Speed", nodata: "No data", shift: "Shift now" }[w], 22, w === "shift" ? C.red : C.label) },
        gear: { box: [cx - 54, cy + 56, 108, 88], draw: (g, bad) => L(cx, cy + 134, g, { w: 600, z: 80, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 739 - 1.5 * cw, rpm: 1180 - 2 * cw, y: Y + 158, z: 110, w: 500, c: C.text },
        legend: wordAt(751, Y + 158, 22, 70, "l", C.dim),
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // a stopwatch: the hand sweeps as the run goes, speed and time inside the dial
  const K = LOOKS.Chronograph, cx = 220, cy = 218, r = 146, S = h.S;
  K.dial(cx, cy, r, 10, []); st(hand(cx, cy, r - 22, 135 + 270 * (S.f || 0), h.barOf("#E26A55"), 3));
  h.speed(cx + 6, cy - 50, 36, 100, { a: "r" }); h.mph(cx + 14, cy - 50, 18, 60); h.time(cx + 60, cy + 52, 52, 190, { a: "r" }); t(cx + 68, cy + 52, "s", 22, C.dim);
  h.lights((s, i, on, c) => { const x = 436 + i * 206; (on ? st : bg)(R(x, 58, 194, 52, on ? (i === 3 ? c : "#E8D29C") : "#12223A", 'rx="10"') + R(x + .5, 58.5, 193, 51, "none", `rx="10" stroke="${on ? "#F6EEDC" : "#8C7C58"}"`)); t(x + 97, 92, s, 24, on ? "#0D1A2C" : C.btn, 600, "m"); });
  h.mode(436, 150, 24, 260); h.word(1236, 150, 22, 200, { a: "r" });
  h.split(436, 196, 22, 240); h.peak(846, 196, 22, 240, { a: "m" }); h.gap(1236, 196, 22, 160, { a: "r" });
  K.tile(436, 224, 820, 156); h.RUNS.forEach((s, i) => { const x = 460 + (i >> 1) * 410, y = 278 + (i % 2) * 56; t(x, y, s, 24, C.label); h.run(i, x + 370, y, 28, 170, { a: "r" }); }); h.keys(396, 62);
};
