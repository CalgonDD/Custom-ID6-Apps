// Blueprint (owner approved 2026-12-22, Previews/Ten_look_ideas_2026-12-22; drawing: design kit looks5.js + looks6.js):
// a drafting sheet. Outlined tiles with crop marks, bars with a dimension line under them, a drafted rev circle.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Blueprint, INK = "#EEF6FF", RULE = "#6E9ACB", THIN = "#9CC0E8";
  const outline = (...a) => behind(() => K.bar(...a, 0, INK));   // a bar's empty frame; K.bar's lit part goes in the pictures
  return {
    async MTemps(X) {   // three ruled rows: a bar to the dashed warm mark, the number at the right
      const y = i => 58 + i * 128, BX = 360, BW = 640, mark = BX + BW * WARM, cw = widest(72, weight(500));
      const frac = s => s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6);
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) {
            K.tile(24, y(i), 1232, 116); outline(BX, y(i) + 24, BW, 30);
            let s = ""; for (let k = 0; k <= 15; k++) s += `M${BX + BW * k / 15} ${y(i) + 66}V${y(i) + (k % 5 ? 72 : 78)}`;
            bg(`<path d="${s}" stroke="${THIN}" stroke-width="1.5"/>` + `<path d="M${mark} ${y(i) + 16}V${y(i) + 66}" stroke="#FFD27A" stroke-width="2" stroke-dasharray="4 3"/>`);
          }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(48, y(i) + 42, s, 26, C.label)),
        step: { box: i => [44, y(i) + 22, 960, 82], draw(s, f, word) {
          if (!s) return;
          const c = heat(s, C.cold); K.bar(BX, y(0) + 24, BW, 30, frac(s), c); L(48, y(0) + 92, word, { w: 500, z: 22, c });
        } },
        number: { x: () => 1170 - cw, y: y(0) + 80, dy: 128, z: 72, w: 500, c: C.text, uz: 22, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [mark - 60, y(i) + 84, 120, 24], draw: v => L(mark, y(0) + 102, `WARM ${v}°`, { w: 500, z: 18, c: C.dim, a: "m" }) },
        guide: guideAt(1256, 462, 22, 480), status: at(24, 462, 22, 560),
      });
    },
    async MBoost(X) {   // one ruled table: the big reading in the first column, eight cells beside it
      const pos = i => [456 + (i % 2) * 408, 58 + (i >> 1) * 102];
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: INK, 7: C.red, 8: INK },
        fixed() {
          head("Boost", ""); K.tile(24, 58, 1232, 408);
          let g = "M440 58V466M848 58V466"; for (let j = 1; j < 4; j++) g += `M440 ${58 + j * 102}H1256`;
          bg(`<path d="${g}" stroke="${RULE}" stroke-width="1"/>`);
          outline(48, 352, 362, 24); for (let i = 0; i < 8; i++) outline(pos(i)[0], pos(i)[1] + 58, 140, 14);
        },
        strip: { box: [48, 424, 8, 8], draw() {}, text: at(48, 446, 20, 380, "l", { c: C.label }) },
        small: { bar: i => [pos(i)[0] - 2, pos(i)[1] + 58, 146, 26], draw: (f, c) => K.bar(456, 116, 140, 14, f, c),
          name: i => at(pos(i)[0], pos(i)[1] + 36, 20, 220, "l", { c: C.label }), value: i => at(pos(i)[0] + 376, pos(i)[1] + 88, 34, 222, "r") },
        hero: { bar: [46, 352, 366, 36], draw: (f, c) => K.bar(48, 352, 362, 24, f, c),
          name: at(48, 104, 26, 260, "l", { c: C.label }), value: at(410, 282, 110, 350, "r"), unit: wordAt(410, 326, 28, 100, "r", INK) },
      });
    },
    async MShift(X) {   // the drafted rev circle in the middle, with a leader to the speed and the engine speed tile
      const cx = 640, cy = 276, r = 166, a = v => 135 + 270 * v, TY = 191, LX = 24, RX = 880, W = 376;
      const part = (i, c) => arc(cx, cy, r - 10, a(i / 32) + .9, a((i + 1) / 32) - .9, 18, c);
      const cw = widest(110, weight(500)), NY = TY + 150;
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          bg(circ(cx, cy, r + 22, "none", 'stroke="#3E6FA6" stroke-width="1" stroke-dasharray="6 6"') + `<path d="M${cx - r - 34} ${cy}H${cx + r + 34}M${cx} ${cy - r - 34}V${cy + r + 34}" stroke="#3E6FA6" stroke-width="1" stroke-dasharray="14 5 3 5"/>` + ticks(cx, cy, r + 8, r + 20, 135, 405, NK, 2, INK));
          for (let i = 0; i < 32; i++) bg(part(i, "#163A63"));
          for (let i = 0; i <= NK; i++) { const [x, y] = pt(cx, cy, r + 40, a(i / NK)); t(x, y + 7, i, 20, i * 1000 >= RED ? C.red : C.dim, 500, "m"); }
          // the leaders leave the circle where no number of any rev range stands
          bg(line([[cx - 175, 350], [LX + W + 30, 336], [LX + W, 336]], THIN, 1.5) + line([[cx + 175, 350], [RX - 30, 336], [RX, 336]], THIN, 1.5) + circ(cx - 175, 350, 4, INK) + circ(cx + 175, 350, 4, INK));
          K.tile(LX, TY, W, 170); t(LX + 24, TY + 40, "SPEED", 22, C.label, 600);
          K.tile(RX, TY, W, 170); t(RX + 24, TY + 40, "ENGINE", 22, C.label, 600); t(RX + 308, NY, "rpm", 22, C.dim, 500);
        },
        half: { box: h => [cx - 170 + 170 * h, cy - 170, 170, 300], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) st(part(i, i * STEP >= RED ? C.red : INK)); } },
        lights: { box: [cx - 170, cy - 170, 340, 300], draw(n) { if (n > 12) for (let i = 0; i < 32; i++) st(part(i, C.red)); } },
        mark: { box: [cx - 110, cy + 96, 220, 28], draw: rpm => L(cx, cy + 116, "SHIFT AT " + rpm, { w: 500, z: 20, c: C.dim, a: "m" }) },
        word: { box: [cx - 90, cy - 88, 180, 32], draw: w => t(cx, cy - 64, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.label, 600, "m") },
        gear: { box: [cx - 80, cy - 62, 160, 140], draw: (g, bad) => L(cx, cy + 66, g, { w: 600, z: 170, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: LX + 296 - 1.5 * cw, rpm: RX + 296 - 2 * cw, y: NY, z: 110, w: 500, c: C.text },
        legend: wordAt(LX + 308, NY, 22, 60, "l", C.dim),
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // one sheet: lights, time and a dimension line that fills as the run goes; the runs in a ruled column
  const K = LOOKS.Blueprint, INK = "#EEF6FF", S = h.S;
  K.tile(24, 58, 1232, 322); bg('<path d="M744 58V380" stroke="#6E9ACB" stroke-width="1"/>');
  h.mode(48, 98, 22, 260); h.word(720, 98, 20, 200, { a: "r" });
  h.lights((s, i, on, c) => { const x = 48 + i * 168; (on ? st : bg)(R(x, 116, 156, 40, on ? (i === 3 ? c : INK) : "#0C2A4E") + R(x + .5, 116.5, 155, 39, "none", `stroke="${on ? INK : "#6E9ACB"}" stroke-width="1.5"`)); t(x + 78, 144, s.toUpperCase(), 24, on ? "#0A2444" : C.btn, 600, "m"); });
  h.time(600, 262, 104, 400, { a: "r" }); t(612, 262, "s", 30, C.dim, 500);
  bg(line([[48, 290], [720, 290]], INK, 1.5) + tri([[48, 290], [60, 284], [60, 296]], INK) + tri([[720, 290], [708, 284], [708, 296]], INK) + '<path d="M48 280V300M300 280V300M720 280V300" stroke="#EEF6FF" stroke-width="1.5"/>');
  if (S.f) { const x = Math.round(48 + 672 * S.f), c = h.barOf(INK); st(R(48, 287, x - 48, 6, c) + R(x - 2, 278, 4, 24, c)); }
  h.split(48, 340, 20, 200); h.peak(384, 340, 20, 200, { a: "m" }); h.gap(720, 340, 20, 150, { a: "r" });
  h.speed(1150, 140, 56, 180, { a: "r" }); h.mph(1160, 140, 22, 70);
  h.RUNS.forEach((s, i) => { const y = 210 + i * 42; t(768, y, s.toUpperCase(), 20, C.label, 600); h.run(i, 1236, y, 24, 150, { a: "r" }); });
  h.keys(396, 62);
};
