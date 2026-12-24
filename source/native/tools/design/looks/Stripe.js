// Stripe (owner approved 2026-12-22, Previews/Five_reference_looks_2026-12-22/04_Stripe.jpg; drawing: design kit
// looks10.js): clean motorsport tiles. Dark grey tiles with a header band and a blue top stripe, big numerals, an
// 8-second graph in every data tile, a status bar. One theme colour; amber / red / cold blue only as warnings.
// No side list (that is M Apps' menu): the tiles use the full width.
const STRIPE = (() => {
  const BL = "#2D8CF0", FILL = BL + "40";
  // the three slanted colour marks: M branding, so not in the version without it
  const m3 = (x, y, h, s) => window.NOM ? "" : [0, 1, 2].map(i => shape(para(x + i * 12, y, 10, h, s), ["#3FA9E8", "#1C4FA0", "#E8302A"][i])).join("");
  const icon = (x, y, col) => circ(x + 22, y + 27, 8, "none", `stroke="${col}" stroke-width="2"`) + circ(x + 22, y + 27, 2.5, col);
  const tile = (x, y, w, h, col = BL) => bg(R(x, y, w, h, "#1A1E24", 'rx="6"') + R(x + .5, y + .5, w - 1, h - 1, "none", 'rx="6" stroke="#2A3039"') + R(x + 1, y + 1, w - 2, 44, "#20252C", 'rx="5"') + R(x, y, w, 4, col, 'rx="2"') + m3(x + 6, y, 4, 3) + (h > 100 ? icon(x, y, col) : ""));
  const name = (x, y, s) => t(x + 38, y + 34, s, 22, C.text, 600);
  const status = () => bg(R(24, 434, 1232, 40, "#1A1E24", 'rx="6"') + R(24.5, 434.5, 1231, 39, "none", 'rx="6" stroke="#2A3039"') + m3(38, 447, 14, 4));
  // the graph's frame and time axis; the car draws the line and fill in [x, y, w, h]
  const frame = (x, y, w, h, ay) => { bg(R(x, y - 6, w, 1, "#262B33") + R(x, y + h, w, 1, "#262B33")); t(x + 2, ay, "-8s", 18, C.dim, 500); t(x + w / 2, ay, "-4s", 18, C.dim, 500, "m"); t(x + w - 2, ay, "NOW", 18, C.dim, 500, "r"); };
  const tag = (x, y, s, col) => { st(R(x, y, 62, 28, mix(col, "#000000", .75), `rx="4" stroke="${col}" stroke-width="1.5"`)); t(x + 31, y + 20, s, 18, col, 600, "m"); };
  return { BL, FILL, tile, name, status, frame, tag, icon };
})();

const DESIGN_LOOK = (() => {
  const { BL, FILL, tile, name, status, frame, tag, icon } = STRIPE;
  return {
    async MTemps(X) {   // three tiles: number, state word in its colour, "warm at", the reading's last 8 seconds
      const x = i => 24 + i * 415, W = 402, Y = 58, cw = widest(72, weight(600));
      const graph = i => [x(i) + 12, Y + 236, W - 24, 96];
      await tempsParts(X, {
        fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) { tile(x(i), Y, W, 368); frame(...graph(i), Y + 358); } status(); },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => name(x(i), Y, s)),
        step: { box: i => [x(i) + 18, Y + 164, 260, 36], draw(s, f, word) { if (s) L(x(0) + 20, Y + 190, word, { w: 600, z: 24, c: heat(s, C.cold) }); } },
        number: { x: i => x(i) + W - 84 - cw, y: Y + 132, z: 72, w: 600, c: C.text, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 18, Y + 204, 160, 24], draw: v => L(x(0) + 20, Y + 220, v + "° WARM", { w: 500, z: 18, c: C.dim }) },
        guide: guideAt(1236, 461, 20, 480), status: at(86, 461, 20, 600),
        graph: { box: graph, line: BL, fill: FILL },
      });
    },
    // The big reading in a tall tile on the left, the eight others as a 4x2 grid of equal tiles: the app's left column
    // is the top row, its right column the bottom row. The tag is the bar's picture: the zone's word in its colour.
    async MBoost(X) {
      const W = 240, pos = i => [272 + (i >> 1) * 248, 58 + (i & 1) * 188], small = i => [pos(i)[0] + 12, pos(i)[1] + 122, W - 24, 34], HERO = [36, 186, W - 24, 208];
      const zone = c => tag(pos(0)[0] + W - 70, 67, c === C.amber ? "HIGH" : c === C.cold ? "COLD" : c === C.red ? "ALERT" : "OK", c);
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: BL, 7: C.red, 8: null },   // 8: the big reading with no range, so no tag
        fixed() {
          head("Boost", ""); tile(24, 58, W, 368); frame(...HERO, 416);
          for (let i = 0; i < 8; i++) { tile(...pos(i), W, 180); frame(...small(i), pos(i)[1] + 172); }
          status();
        },
        strip: { box: [28, 438, 8, 8], draw() {}, text: at(86, 461, 20, 900, "l") },
        small: { bar: i => [pos(i)[0] + W - 72, pos(i)[1] + 7, 66, 32], draw: (f, c) => zone(c),
          name: i => at(pos(i)[0] + 38, pos(i)[1] + 34, 20, 130, "l", { w: 600 }), value: i => at(pos(i)[0] + 14, pos(i)[1] + 106, 42, 216, "l", { w: 600 }) },
        hero: { bar: [24 + W - 72, 65, 66, 32], draw(f, c) { if (c) tag(24 + W - 70, 67, c === C.amber ? "HIGH" : c === C.cold ? "COLD" : c === C.red ? "ALERT" : "OK", c); },
          name: at(62, 92, 20, 130, "l", { w: 600 }), value: at(38, 166, 54, 144, "l", { w: 600 }), unit: wordAt(190, 166, 22, 66, "l", C.dim) },
        graph: { small, hero: HERO, line: () => BL, fill: () => FILL },
      });
    },
    async MShift(X) {   // speed, gear and engine speed in three tiles; 32 slanted rev blocks in the wide tile under them
      const blk = i => para(40 + i * 37.5, 348, 32.5, 40, 8), cw = widest(104, weight(600)), GO = "#FF4A3D";
      const col = i => i * STEP >= RED ? GO : i * STEP >= AMB ? C.amber : "#FFFFFF";
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          tile(24, 58, 404, 236); name(24, 58, "SPEED"); tile(438, 58, 278, 236); tile(726, 58, 530, 236); name(726, 58, "ENGINE"); t(746, 282, "RPM", 20, C.dim, 500);
          tile(24, 304, 1232, 122, "#7A8494"); name(24, 304, "REVS");
          for (let i = 0; i < 32; i++) bg(shape(blk(i), "#262B33"));
          for (let i = 0; i <= NK; i++) t(42 + 1196 * i / NK, 416, i, 18, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
          status();
        },
        half: { box: h => [40 + 600 * h, 348, 600, 40], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) st(shape(blk(i), col(i))); } },
        // shift now: every block red, and the gear tile's stripe and mark
        lights: { box: [438, 58, 802, 330], draw(n) { if (n > 12) { for (let i = 0; i < 32; i++) st(shape(blk(i), GO)); st(R(482, 58, 234, 4, GO, 'rx="2"') + icon(438, 58, GO)); } } },
        mark: { box: around(86, 461, 20, 420, "l"), draw: rpm => L(86, 461, `SHIFT LIGHT AT ${rpm} RPM`, { w: 500, z: 20, c: C.text }) },
        word: { box: [474, 70, 200, 30], draw: w => t(476, 92, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.text, 600) },
        gear: { box: [487, 112, 180, 172], draw: (g, bad) => L(577, 262, g, { w: 600, z: 160, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 394 - 1.5 * cw, rpm: 1222 - 2 * cw, y: 226, z: 104, w: 600, c: C.text },
        legend: { box: around(44, 282, 20, 80, "l"), draw: s => L(44, 282, s.toUpperCase(), { w: 500, z: 20, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // lights, time and runs in three tiles; the four keys; the speed's last 8 seconds in the low tile
  const { BL, FILL, tile, name, status } = STRIPE, S = h.S;
  tile(24, 58, 280, 236); name(24, 58, "LIGHTS");
  h.lights((s, i, on, c) => { const y = 104 + i * 46; (on ? st : bg)(R(40, y, 248, 40, on ? (i === 3 ? c : BL) : "#20252C", 'rx="5"')); t(164, y + 28, s.toUpperCase(), 24, on ? "#FFFFFF" : "#FDFDFD", 600, "m"); });   // two whites: the lit word must be in the light's picture, over its colour
  tile(314, 58, 580, 236); h.says(h.NAMED.map(s => s.toUpperCase()), S.mode, 352, 92, 22, 220, C.text, {}, 600); h.word(874, 96, 20, 180, { a: "r" });
  h.time(814, 196, 90, 380, { a: "r", w: 600 }); t(824, 196, "s", 26, C.dim, 500);
  h.split(334, 270, 20, 170); h.peak(604, 270, 20, 190, { a: "m" }); h.gap(874, 270, 20, 130, { a: "r" });
  tile(904, 58, 352, 236); name(904, 58, "RUNS"); h.speed(1178, 96, 30, 80, { a: "r", w: 600 }); h.says(["MPH", "KM/H"], S.unit, 1186, 96, 18, 56, C.dim);
  h.RUNS.forEach((s, i) => { const y = 150 + i * 38; t(920, y, s.toUpperCase(), 20, C.label, 500); h.run(i, 1240, y, 22, 120, { a: "r", w: 600 }); });
  h.keys(304, 56);
  // the low tile's top stripe fills as the run goes, in the app's own colour when it says one
  tile(24, 370, 1232, 56, "#343A44"); st(R(24, 370, Math.round(1232 * (S.f || 0)), 4, h.barOf(BL), 'rx="2"')); h.graph(36, 380, 1208, 40, BL, FILL);
  status(); t(86, 461, "TURN TO CHOOSE \u2022 PUSH TO START", 20, C.text, 500);
};
