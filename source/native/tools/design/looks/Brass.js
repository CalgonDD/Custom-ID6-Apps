// Brass (owner approved 2026-12-22, Previews/Five_reference_looks_2026-12-22/03_Brass.jpg; drawing: design kit
// looks10.js): old-school instruments. Racing-green tiles with brass screws, brass-rimmed dials, cream numbers in
// framed value boxes, an 8-second graph per reading, a brass-framed status bar. One theme colour (brass); the side
// list of the drawing is the M Apps menu's, so the tiles use the full width.
const BRASS = (() => {
  const K = LOOKS.Brass, BR = "#D8B46A", FILL = "#D8B46A4D", CREAM = "#E6DCC0";
  const m3 = (x, y) => window.NOM ? "" : R(x, y, 10, 3, "#3FA9E8") + R(x + 12, y, 10, 3, "#1C4FA0") + R(x + 24, y, 10, 3, "#E8302A");
  // K.tile, without the three M colours in the version without M branding
  const tile = (x, y, w, h) => bg(R(x, y, w, h, LG(0, 0, 0, 1, [[0, "#17302A"], [1, "#0F1F1A"]]), 'rx="10"') + R(x + .5, y + .5, w - 1, h - 1, "none", 'rx="10" stroke="#4A5A4C" stroke-width="1.5"')
    + R(x + 2, y + 2, w - 4, 24, LG(0, 0, 0, 1, [[0, "#FFFFFF", .05], [1, "#FFFFFF", 0]]), 'rx="9"') + K.screw(x + w - 12, y + 12) + (h > 100 ? K.screw(x + w - 12, y + h - 12) : "") + m3(x + 14, y + 10));
  const vbox = (x, y, w, h) => bg(R(x, y, w, h, "#0A110E", 'rx="8"') + R(x + .5, y + .5, w - 1, h - 1, "none", 'rx="8" stroke="#D8C896" stroke-width="1.5"') + R(x + 4, y + 4, w - 8, h - 8, "none", 'rx="5" stroke="#3A4A40"'));
  // A graph's frame and axis words (ay: their baseline, now: where NOW ends); the car draws the line in the box it returns.
  const frame = (x, y, w, h, ay, now = x + w - 2) => {
    bg(R(x, y, w, h, "#0C1814") + `<path d="M${x} ${y + h / 2}H${x + w}M${x + w / 3} ${y}V${y + h}M${x + 2 * w / 3} ${y}V${y + h}" stroke="#22382F"/>`);
    if (ay) { t(x + 2, ay, "-8s", 18, C.dim); if (w > 200) t(x + w / 2, ay, "-4s", 18, C.dim, 500, "m"); t(now, ay, "NOW", 18, C.dim, 500, "r"); }
    return [x, y, w, h];
  };
  const status = (x = 24, y = 434, w = 1232, h = 40) => bg(R(x, y, w, h, LG(0, 0, 0, 1, [[0, "#1A2C26"], [1, "#0E1A16"]]), 'rx="8"') + R(x + .5, y + .5, w - 1, h - 1, "none", `rx="8" stroke="${K.brassG()}" stroke-width="2.5"`)
    + K.screw(x + 14, y + h / 2) + K.screw(x + w - 14, y + h / 2) + m3(x + 34, y + 10));
  const dial = (cx, cy, r) => { const k = r / 42; bg(circ(cx, cy + 3, r + 6 * k, "#000", `opacity=".6" filter="${BLUR(4)}"`) + circ(cx, cy, r + 5 * k, K.brassG()) + circ(cx, cy, r, RG(.5, .4, .7, [[0, "#1E2A26"], [1, "#080E0C"]]))
    + ticks(cx, cy, r - 3 * k, r - 9 * k, 135, 405, 6, 1.5 * k, CREAM) + arc(cx, cy, r - 6 * k, 360, 405, 3 * k, "#B0402E")); };
  // The needle; a reading outside its normal zone (cold, high, too high) also sweeps the dial in its warning colour.
  const needle = (cx, cy, r, f, c) => { const k = r / 42, a = 135 + 270 * f; st((c === BR ? "" : arc(cx, cy, r - 6 * k, 135, a, 4 * k, c)) + seg(cx, cy, -6 * k, r - 8 * k, a, 2.5 * k, c === BR ? "#E4C27A" : c, 'stroke-linecap="round"') + circ(cx, cy, 4 * k, K.brassG())); };
  return { K, BR, FILL, CREAM, tile, vbox, frame, status, dial, needle };
})();

const DESIGN_LOOK = (() => {
  const { K, BR, FILL, CREAM, tile, vbox, frame, status, dial, needle } = BRASS;
  return {
    async MTemps(X) {   // three tiles: number in a framed box, the state word as its tag, the reading's last 8 seconds
      const x = i => 24 + i * 414, W = 404, Y = 58, cw = widest(72, weight(600)), G = i => [x(i) + 12, Y + 236, W - 24, 96];
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { tile(x(i), Y, W, 368); vbox(x(i) + 20, Y + 56, W - 40, 96); frame(...G(i), Y + 358, x(i) + W - 26); }
          status();
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 14, Y + 32, s, 22, C.text, 600)),
        step: { box: i => [x(i) + 18, Y + 164, 240, 36], draw(s, f, word) { if (s) L(x(0) + 20, Y + 190, word, { w: 600, z: 24, c: heat(s, C.cold) }); } },
        number: { x: i => x(i) + W - 84 - cw, y: Y + 132, z: 72, w: 600, c: C.text, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 18, Y + 202, 160, 26], draw: v => L(x(0) + 20, Y + 220, v + "° WARM", { w: 500, z: 18, c: C.dim }) },
        guide: guideAt(1226, 461, 20, 480), status: at(100, 461, 20, 560),
        graph: { box: G, line: BR, fill: FILL },
      });
    },
    // Nine readings: the big one in a tall tile on the left, the eight small ones as a 4 x 2 grid of the drawing's tiles
    // (the app's left column is the top row, its right column the bottom row). The small values come with their unit.
    async MBoost(X) {
      const pos = i => [254 + (i >> 1) * 253, 58 + (i & 1) * 189], W = 243;
      const G = i => [pos(i)[0] + 106, pos(i)[1] + 104, 125, 40], HG = [38, 334, 192, 56];
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: BR, 7: C.red, 8: BR },
        fixed() {
          head("Boost", "");
          tile(24, 58, 220, 368); dial(134, 176, 66); vbox(40, 262, 188, 60); frame(...HG, 414, 220);
          for (let i = 0; i < 8; i++) { const [px, py] = pos(i); tile(px, py, W, 179); dial(px + 54, py + 96, 38); vbox(px + 106, py + 44, 125, 48); frame(...G(i), py + 168, px + W - 24); }
          status();
        },
        strip: { box: [80, 450, 8, 8], draw() {}, text: at(335, 461, 20, 700, "l", { c: CREAM }) },
        small: { bar: i => [pos(i)[0] + 11, pos(i)[1] + 53, 86, 86], draw: (f, c) => needle(pos(0)[0] + 54, pos(0)[1] + 96, 38, f, c),
          name: i => at(pos(i)[0] + 14, pos(i)[1] + 32, 22, 196, "l", { w: 600 }), value: i => at(pos(i)[0] + W - 22, pos(i)[1] + 77, 24, 110, "r", { w: 600 }) },
        hero: { bar: [58, 100, 152, 152], draw: (f, c) => needle(134, 176, 66, f, c),
          name: at(38, 90, 22, 180, "l", { w: 600 }), value: at(216, 308, 46, 170, "r", { w: 600 }), unit: wordAt(134, 228, 18, 70, "m", C.dim) },
        graph: { small: G, hero: HG, line: () => BR, fill: () => FILL },
      });
    },
    // Speed and engine speed in framed boxes, the gear between them, 32 cream rev steps in a brass frame. The app has one
    // shift mark: it stands in the status bar as drawn there ("SHIFT AT ..." in the Engine tile said the same).
    async MShift(X) {
      const Z = 104, cw = widest(Z, weight(600)), sw = (1176 - 31 * 4) / 32;
      const cell = i => { const x0 = Math.round(52 + i * (sw + 4)); return [x0, 348, Math.round(52 + i * (sw + 4) + sw) - x0, 40]; };
      const col = i => i * STEP >= RED ? C.red : i * STEP >= AMB ? C.amber : CREAM;
      const lit = (from, to, c) => { for (let i = from; i < to; i++) st(R(...cell(i), c(i), 'rx="3"')); };
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          tile(24, 58, 402, 236); t(38, 90, "SPEED", 22, C.text, 600); vbox(44, 128, 362, 120);
          tile(436, 58, 280, 236);
          tile(726, 58, 530, 236); t(740, 90, "ENGINE", 22, C.text, 600); vbox(746, 128, 490, 120); t(746, 282, "RPM", 20, C.dim);
          tile(24, 304, 1232, 122); t(38, 336, "REVS", 22, C.text, 600);
          bg(R(48, 344, 1184, 48, "none", `rx="8" stroke="${K.brassG()}" stroke-width="2"`));
          for (let i = 0; i < 32; i++) bg(R(...cell(i), "#1A2C26", 'rx="3"'));
          for (let i = 0; i <= NK; i++) t(54 + 1172 * i / NK, 416, i, 18, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
          status();
        },
        half: { box: h => [52 + 588 * h, 348, 588, 40], draw: (h, n) => lit(16 * h, 16 * h + n, col) },
        lights: { box: [52, 348, 1176, 40], draw(n) { if (n > 12) lit(0, 32, () => C.red); } },   // shift now: every step red
        mark: { box: around(335, 461, 20, 420, "l"), draw: rpm => L(335, 461, `SHIFT LIGHT AT ${rpm} RPM`, { w: 500, z: 20, c: CREAM }) },
        word: { box: [446, 68, 220, 30], draw: w => t(450, 90, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.text, 600) },
        gear: { box: [456, 104, 240, 180], draw: (g, bad) => L(576, 262, g, { w: 600, z: 160, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 386 - 1.5 * cw, rpm: 1220 - 2 * cw, y: 226, z: Z, w: 600, c: C.text },
        legend: { box: around(44, 282, 20, 80, "l"), draw: s => L(44, 282, s.toUpperCase(), { w: 500, z: 20, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the four lights as keys (the lit one brass, Abort red), the time in a framed box, the speed's last 8 seconds
  const { K, BR, FILL, CREAM, tile, vbox, frame, status } = BRASS, S = h.S, up = l => l.map(s => s.toUpperCase());
  tile(24, 58, 280, 236); t(38, 90, "LIGHTS", 22, C.text, 600);
  h.lights((s, i, on, c) => {
    const x = 40, y = 104 + i * 46, w = 242;
    (on ? st : bg)(R(x, y, w, 40, on ? (i === 3 ? c : K.brassG()) : LG(0, 0, 0, 1, [[0, "#1A2E28"], [1, "#101C18"]]), 'rx="8"') + R(x + .5, y + .5, w - 1, 39, "none", `rx="8" stroke="${on ? (i === 3 ? "#F2A69C" : "#F1DCA0") : "#5A6A5C"}" stroke-width="1.5"`));
    t(x + w / 2, y + 28, s.toUpperCase(), 24, on ? "#1A1208" : C.btn, 600, "m");
  });
  tile(314, 58, 582, 236); h.says(up(h.NAMED), S.mode, 328, 90, 22, 260, C.text, {}, 600); h.word(876, 96, 20, 200, { a: "r" });
  vbox(334, 108, 542, 104); h.time(816, 196, 90, 420, { a: "r", w: 600 }); t(826, 196, "s", 26, C.dim);
  h.split(334, 270, 20, 170); h.peak(605, 270, 20, 190, { a: "m" }); h.gap(876, 270, 20, 130, { a: "r" });
  tile(906, 58, 350, 236); t(920, 90, "RUNS", 22, C.text, 600); h.speed(1178, 96, 30, 80, { a: "r", w: 600 }); h.says(["MPH", "KM/H"], S.unit, 1186, 96, 18, 50, C.dim);
  h.RUNS.forEach((s, i) => { const y = 150 + i * 38; t(922, y, s.toUpperCase(), 20, C.label); h.run(i, 1240, y, 22, 130, { a: "r", w: 600 }); });
  h.keys(304, 56);
  tile(24, 370, 1232, 56); h.graph(...frame(36, 376, 1196, 44), BR, FILL);
  status(); t(335, 461, "TURN TO CHOOSE \u2022 PUSH TO START", 20, CREAM);
};
