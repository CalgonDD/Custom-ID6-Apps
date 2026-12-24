// Telemetry (owner approved 2026-12-22, Previews/Look_Telemetry_2026-12-22; drawing: design kit looks4.js): race-engineer
// data tiles. Dark blue tiles, a boxed value with a coloured edge, and the car's own "last 8 seconds" graph in each.
// Differences from the drawing, because of what the apps send: see each page.
const DESIGN_LOOK = (() => {
  const K = LOOKS.Telemetry, DIMBAR = "#1F3A5E", soft = c => c + "38";
  // a graph's fixed part: two dotted lines, the base line and the time words; the car draws the line and fill in [x, y, w, h]
  const grid = (x, y, w, h, axis = 22) => { bg(`<path d="M${x} ${y + h / 3 | 0}H${x + w}M${x} ${y + 2 * h / 3 | 0}H${x + w}" stroke="#2A4A72" stroke-dasharray="2 4"/>` + R(x, y + h, w, 1, "#2A4A72")); if (axis) K.axis(x, y + h + axis, w); };
  const edge = (x, y, h, c) => R(x + 1.5, y + 7, 3, h - 14, c, 'rx="1.5"');   // the coloured edge of K.vbox at (x, y), h high
  // the app tells a reading's zone only by its colour: normal (none), cold, high, too high
  const tag = c => c === C.cold ? "COLD" : c === C.amber ? "HIGH" : c === C.red ? "ALERT" : "OK";
  return {
    // The drawing's "90-120°" is the app's "warm at" mark here; the unit stands beside the number (it is one of its
    // pictures); the car draws all three graphs in one colour, so each box's edge and state word show the state's colour.
    async MTemps(X) {
      const x = i => 24 + i * 415, W = 402, Y = 58, cw = widest(64, weight(600));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { K.tile(x(i), Y, W, 350); K.vbox(x(i) + W - 186, Y + 22, 170, 76, DIMBAR); grid(x(i) + 16, Y + 120, W - 32, 164); }
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 16, Y + 44, s, 26, C.label, 600)),
        step: { box: i => [x(i) + 16, Y + 24, W - 32, 322], draw(s, f, word) {
          if (!s) return;
          const c = heat(s, C.cold);
          st(edge(x(0) + W - 186, Y + 22, 76, c));
          L(x(0) + W / 2, Y + 340, word, { w: 600, z: 24, c, a: "m" });
        } },
        number: { x: i => x(i) + W - 24 - 2.5 * cw, y: Y + 84, z: 64, w: 600, c: C.text, uz: 20, uc: C.dim, ub: 1, ux: 4, uw: 500 },
        warm: { box: i => [x(i) + 14, Y + 56, 170, 28], draw: v => L(x(0) + 16, Y + 76, "warm at " + v + "°", { w: 500, z: 20, c: C.dim }) },
        guide: guideAt(1256, 462, 22, 480), status: at(24, 462, 22, 560),
        graph: { box: i => [x(i) + 16, Y + 120, W - 32, 164], line: C.cyan, fill: soft(C.cyan) },
      });
    },
    // Nine readings: the big one in a tall tile on the left, the eight small ones as the drawing's 4 x 2 tiles beside it
    // (the app's left column is the top row, its right column the bottom row). A small value carries its unit and the
    // tiles are narrower, so the box stands under the name, not beside it, with the tag in the name's row. The edge of a box is the tile's colour; cold / high / too high recolour it.
    async MBoost(X) {
      const pos = i => [272 + (i >> 1) * 248, 58 + (i & 1) * 194], TW = 240, HX = 24, HY = 58;
      const blk = k => { const sw = (212 - 15 * 3) / 16, a = Math.round(HX + 14 + k * (sw + 3)); return [a, HY + 174, Math.round(HX + 14 + k * (sw + 3) + sw) - a, 20, undefined, 'rx="2"']; };
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: null, 7: C.red, 8: null },
        fixed() {
          head("Boost", "");
          K.tile(HX, HY, TW, 380); K.vbox(HX + 14, HY + 78, 212, 84, C.cyan); grid(HX + 14, HY + 210, 212, 140);
          for (let k = 0; k < 16; k++) { const b = blk(k); bg(R(b[0], b[1], b[2], b[3], "#13213A", b[5])); }
          for (let i = 0; i < 8; i++) { const [x, y] = pos(i); K.tile(x, y, TW, 186); K.vbox(x + 14, y + 48, 212, 46, TCOL[i]); grid(x + 14, y + 104, 212, 50); }
        },
        strip: { box: [24, 446, 8, 8], draw() {}, text: at(640, 466, 20, 600, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0] + 12, pos(i)[1] + 20, 216, 72],
          draw(f, c) { const [x, y] = pos(0); if (c) st(edge(x + 14, y + 48, 46, c)); L(x + 226, y + 40, tag(c), { w: 600, z: 18, c: c || C.green, a: "r" }); },
          name: i => at(pos(i)[0] + 14, pos(i)[1] + 40, 22, 160, "l", { w: 600, c: C.label }), value: i => at(pos(i)[0] + 218, pos(i)[1] + 83, 34, 190, "r", { w: 600 }) },
        hero: { bar: [HX + 12, HY + 50, 216, 146],
          draw(f, c) {
            if (c) st(edge(HX + 14, HY + 78, 84, c));
            L(HX + 226, HY + 68, tag(c), { w: 600, z: 18, c: c || C.green, a: "r" });
            for (let k = 0; k < Math.round(16 * f); k++) { const b = blk(k); st(R(b[0], b[1], b[2], b[3], c || C.cyan, b[5]) + R(b[0], b[1], b[2], 3, "#FFFFFF", 'rx="1.5" fill-opacity=".35"')); }
          },
          name: at(HX + 14, HY + 42, 24, 200, "l", { w: 600, c: C.label }), value: at(HX + 216, HY + 146, 64, 186, "r", { w: 600 }), unit: wordAt(HX + 14, HY + 68, 20, 90, "l", C.dim) },
        graph: { small: i => [pos(i)[0] + 14, pos(i)[1] + 104, 212, 50], hero: [HX + 14, HY + 210, 212, 140], line: i => i < 8 ? TCOL[i] : C.cyan, fill: i => soft(i < 8 ? TCOL[i] : C.cyan) },
      });
    },
    // Speed and engine speed are the same digit pictures, so both stand at the speed's size in equal boxes; the app has
    // no engine-speed history, so that tile has no graph. The rev row has the app's 32 steps (drawn: 40).
    async MShift(X) {
      const blk = i => { const sw = (1200 - 31 * 4) / 32, a = Math.round(40 + i * (sw + 4)); return [a, 374, Math.round(40 + i * (sw + 4) + sw) - a, 46]; };
      const col = i => i * STEP >= RED ? C.red : i * STEP >= AMB ? C.amber : C.cyan;
      const lit = (i, c) => st(R(...blk(i), c, 'rx="2"') + R(blk(i)[0], 374, blk(i)[2], 3, "#FFFFFF", 'rx="1.5" fill-opacity=".35"'));
      const Z = 110, cw = widest(Z, weight(600));
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          K.tile(24, 58, 380, 250); t(40, 98, "SPEED", 24, C.label, 600); K.vbox(40, 120, 348, 130, C.cyan);
          K.tile(416, 58, 448, 250); K.vbox(432, 112, 416, 180, C.cyan);
          K.tile(876, 58, 380, 250); t(892, 98, "ENGINE", 24, C.label, 600); t(1240, 98, "rpm", 22, C.dim, 500, "r"); K.vbox(892, 120, 348, 130, C.cyan);
          K.tile(24, 320, 1232, 146); t(40, 358, "REVS", 22, C.label, 600);
          for (let i = 0; i < 32; i++) bg(R(...blk(i), "#13213A", 'rx="2"'));
          for (let i = 0; i <= NK; i++) t(40 + 1200 * i / NK, 452, i, 20, i * 1000 > RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
        },
        half: { box: h => [40 + 600 * h, 374, 600, 46], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) lit(i, col(i)); } },
        // shift now: the gear tile's frame, the three boxes' edges and every rev step go red
        lights: { box: [24, 58, 1232, 408], draw(n) {
          if (n <= 12) return;
          st(R(416.5, 58.5, 447, 249, "none", `rx="8" stroke="${C.red}" stroke-width="3"`) + edge(40, 120, 130, C.red) + edge(432, 112, 180, C.red) + edge(892, 120, 130, C.red));
          for (let i = 0; i < 32; i++) lit(i, C.red);
        } },
        mark: markAt(1240, 358, 22, 220, "r", C.dim),
        word: { box: [430, 74, 220, 32], draw: w => t(432, 98, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 24, w === "shift" ? C.red : C.label, 600) },
        gear: { box: [460, 118, 360, 168], draw: (g, bad) => L(640, 270, g, { w: 600, z: 190, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 370 - 1.5 * cw, rpm: 1222 - 2 * cw, y: 228, z: Z, w: 600, c: C.text },
        legend: { box: around(40, 290, 22, 90, "l"), draw: s => L(40, 290, s, { w: 500, z: 22, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // as drawn; the graph is the live speed's last 8 seconds, the time box's edge fills as the run goes
  const K = LOOKS.Telemetry, S = h.S;
  const grid = (x, y, w, hh) => bg(`<path d="M${x} ${y + hh / 3 | 0}H${x + w}M${x} ${y + 2 * hh / 3 | 0}H${x + w}" stroke="#2A4A72" stroke-dasharray="2 4"/>` + R(x, y + hh, w, 1, "#2A4A72"));
  K.tile(24, 58, 220, 322);
  h.lights((s, i, on, c) => { const y = 82 + i * 72;
    bg(R(40, y, 188, 46, "#050A12", 'rx="4"') + R(40.5, y + .5, 187, 45, "none", 'rx="4" stroke="#2E5C92" stroke-width="1.5"'));
    if (on) st(R(40, y, 188, 46, c, 'rx="4" fill-opacity=".18"') + R(41, y + 1, 186, 44, "none", `rx="4" stroke="${c}" stroke-width="2"`));
    t(134, y + 32, s.toUpperCase(), 24, on ? C.text : C.dim, 600, "m"); });
  K.tile(256, 58, 580, 322); h.says(h.NAMED, S.mode, 272, 98, 24, 220, C.label, {}, 600); h.word(820, 98, 22, 200, { a: "r" });
  K.vbox(272, 116, 548, 120, "#1F3A5E"); const f = S.f || 0; if (f) st(R(273.5, 123 + Math.round(106 * (1 - f)), 3, 106 - Math.round(106 * (1 - f)), h.barOf(C.cyan), 'rx="1.5"'));
  h.time(760, 212, 100, 440, { a: "r", w: 600 }); t(772, 212, "s", 32, C.dim, 500);
  grid(272, 248, 548, 64); h.graph(272, 248, 548, 64, C.cyan, C.cyan + "38");
  h.split(272, 340, 22, 170); h.peak(546, 340, 22, 190, { a: "m" }); h.gap(820, 340, 22, 130, { a: "r" }); t(272, 368, "speed, last 8 seconds", 18, C.dim, 500);
  K.tile(848, 58, 408, 322); h.speed(1160, 134, 70, 200, { a: "r", w: 600 }); h.mph(1172, 134, 22, 70);
  h.RUNS.forEach((s, i) => { const y = 196 + i * 46; t(866, y, s.toUpperCase(), 22, C.label, 600); h.run(i, 1238, y, 26, 160, { a: "r", w: 600 }); });
  h.keys(396, 62);
};
