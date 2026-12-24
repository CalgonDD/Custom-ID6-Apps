// Cyber (owner approved 2026-12-22, Previews/Five_reference_looks_2026-12-22/05_Cyber.jpg; drawing: design kit
// looks10.js): dark purple, neon cut-corner frames with a glow, one colour per tile, 8-second graphs, a status bar.
// The glow is a blur filter: only in what is drawn behind (bg), never in a lit part.
const CYBER = {
  BG: "#0C0A18", PINK: "#FF5FD2", CYAN: "#3CE0FF", OK: "#3CF0A0",
  lite: c => mix(c, "#FFFFFF", .25), fill: c => c + "2E",
  status() { const p = LOOKS.Cyber.frame(24, 434, 1232, 40); bg(shape(p, "#120E24") + line(p, "#3A2E66", 1.5) + R(40, 451, 12, 4, "#3FA9E8") + R(54, 451, 12, 4, "#1C4FA0") + R(68, 451, 12, 4, "#E8302A")); },
  // a graph's lines and time words; the car draws the line and its fill
  graph(x, y, w, h, c, words) {
    bg(R(x, y + h, w, 1, mix(c, CYBER.BG, .5)) + R(x, y + h / 2, w, 1, "#2A1F4A"));
    if (words) { t(x + 2, words, "-8s", 18, C.dim, 500); t(x + w / 2, words, "-4s", 18, C.dim, 500, "m"); t(x + w - 2, words, "NOW", 18, C.dim, 500, "r"); }
  },
};
const DESIGN_LOOK = (() => {
  const K = LOOKS.Cyber, { BG, PINK, CYAN, OK, lite, fill, status, graph } = CYBER, Y = 58;
  return {
    async MTemps(X) {   // three tiles: name, number, state word, "warm at", the last 8 seconds
      const x = i => 24 + i * 415, W = 402, COL = [RC[4], RC[7], RC[3]], cw = widest(72, weight(600));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { K.tile(x(i), Y, W, 368, COL[i]); graph(x(i) + 12, Y + 236, W - 24, 96, COL[i], Y + 358); }
          status();
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 14, Y + 34, s, 22, C.text, 600)),
        step: { box: i => [x(i) + 16, Y + 164, 260, 36], draw(s, f, word) { if (s) L(x(0) + 20, Y + 190, word, { w: 600, z: 24, c: heat(s, C.cold) }); } },
        number: { x: i => x(i) + W - 84 - cw, y: Y + 132, z: 72, w: 600, c: C.text, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 18, Y + 202, 170, 26], draw: v => L(x(0) + 20, Y + 220, v + "° WARM", { w: 500, z: 18, c: C.dim }) },
        guide: guideAt(1236, 461, 20, 480), status: at(86, 461, 20, 560),
        graph: { box: i => [x(i) + 12, Y + 236, W - 24, 96], line: i => COL[i], fill: i => fill(COL[i]) },
      });
    },
    async MBoost(X) {   // the big reading in a tall tile on the left, the eight others as the drawing's 4 x 2 tiles
      // the app's left column is the top row, its right column the bottom row
      const HX = 24, HW = 248, W = 236, g = i => (i & 1) * 4 + (i >> 1), pos = i => [282 + (i >> 1) * 246, Y + (i & 1) * 188];
      const NORM = "#E4DEFF", TAG = { [NORM]: "OK", [C.cold]: "COLD", [C.amber]: "HIGH", [C.red]: "ALERT" };
      const plate = (x, y, c) => bg(R(x, y, 64, 22, mix(c, BG, .7), `rx="3" stroke="${mix(c, BG, .3)}"`));
      // the tag's word says the zone the app colours the reading with; a warning also colours its plate
      const tag = (x, y, c, own) => { const s = TAG[c]; if (!s) return; if (c !== NORM || own) st(R(x, y, 64, 22, mix(own || c, BG, .7), `rx="3" stroke="${mix(own || c, BG, .3)}"`)); if (c !== NORM) st(R(x, y, 64, 22, mix(c, BG, .7), `rx="3" stroke="${c}"`)); L(x + 32, y + 17, s, { w: 600, z: 18, c: c === NORM ? "#FFFFFF" : c, a: "m" }); };
      const seg = i => { const x0 = Math.round(HX + 14 + i * 13.75); return [x0, Y + 142, Math.round(HX + 14 + (i + 1) * 13.75) - x0 - 3, 10]; };
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: NORM, 7: C.red, 8: null },
        fixed() {
          head("Boost", "");
          const p = K.frame(HX, Y, HW, 368);   // the tall tile: the drawing's chosen frame, blue to pink
          bg(shape(p, mix(PINK, BG, .88)) + line(p, PINK, 6, `opacity=".55" filter="${BLUR(5)}"`) + line(p, LG(0, 0, 1, 0, [[0, CYAN], [1, PINK]]), 2)
            + [0, 1, 2, 3, 4].map(i => shape(para(HX + HW - 90 + i * 12, Y + 4, 9, 6, 3), PINK, `opacity="${.35 + i * .13}"`)).join(""));
          for (let i = 0; i < 16; i++) bg(R(...seg(i), "#1E1838"));
          graph(HX + 12, Y + 170, HW - 24, 162, PINK, Y + 358);
          for (let i = 0; i < 8; i++) { const [x, y] = pos(i), c = RC[g(i)]; K.tile(x, y, W, 180, c); plate(x + 14, y + 48, c); graph(x + 12, y + 110, W - 24, 42, c, y + 172); }
          status();
        },
        strip: { box: [22, 432, 1236, 44], draw(alert) { if (alert) st(line(K.frame(24, 434, 1232, 40), C.red, 2)); }, text: at(380, 461, 20, 760, "l", { c: OK }) },
        small: { bar: i => [pos(i)[0] + 12, pos(i)[1] + 46, 68, 26], draw: (f, c) => tag(pos(0)[0] + 14, pos(0)[1] + 48, c),
          name: i => at(pos(i)[0] + 14, pos(i)[1] + 34, 22, 170, "l", { w: 600 }), value: i => at(pos(i)[0] + W - 18, pos(i)[1] + 100, 38, 204, "r", { w: 600, c: lite(RC[g(i)]) }) },
        // its tag's plate is in the picture: the app often has no zone for this reading, and then shows none
        // its 16 steps as a thin row under the number: blue to pink, or the warning's colour
        hero: { bar: [HX + 12, Y + 46, 226, 108], draw(f, c) { const own = !c || c === NORM; tag(HX + 14, Y + 48, c, PINK); for (let i = 0; i < Math.round(16 * f); i++) st(R(...seg(i), own ? mix(CYAN, PINK, i / 15) : c)); },
          name: at(HX + 14, Y + 34, 22, 170, "l", { w: 600 }), value: at(HX + HW - 18, Y + 128, 68, 216, "r", { w: 600, c: lite(PINK) }), unit: wordAt(HX + 90, Y + 66, 20, 70, "l", C.dim) },
        graph: { small: i => [pos(i)[0] + 12, pos(i)[1] + 110, W - 24, 42], hero: [HX + 12, Y + 170, HW - 24, 162], line: i => i === 8 ? PINK : RC[g(i)], fill: i => fill(i === 8 ? PINK : RC[g(i)]) },
      });
    },
    async MShift(X) {   // speed, gear and engine speed in three tiles; the revs as 32 blocks from blue to pink
      const Z = 104, cw = widest(Z, weight(600));
      const blk = i => { const x0 = Math.round(40 + i * 37.5); return [x0, Math.round(40 + (i + 1) * 37.5) - x0 - 5]; };
      // lit: the block and a soft edge over and under it (no blur: the two halves are separate pictures)
      const lit = (i, c) => st(R(blk(i)[0], 344, blk(i)[1], 48, c, 'opacity=".3"') + R(blk(i)[0], 348, blk(i)[1], 40, c));
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          K.tile(24, Y, 402, 236, RC[1]); t(38, Y + 34, "SPEED", 22, C.text, 600);
          K.tile(438, Y, 280, 236, RC[0]);
          K.tile(730, Y, 526, 236, RC[4]); t(744, Y + 34, "ENGINE", 22, C.text, 600); t(750, 282, "RPM", 20, C.dim, 500);
          K.tile(24, 304, 1232, 122, "#7A8494"); t(38, 338, "REVS", 22, C.text, 600);
          for (let i = 0; i < 32; i++) bg(R(blk(i)[0], 348, blk(i)[1], 40, "#1E1838"));
          for (let i = 0; i <= NK; i++) t(42 + 1196 * i / NK, 416, i, 18, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
          status();
        },
        half: { box: h => [40 + 600 * h, 342, 600, 52], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) lit(i, mix(CYAN, PINK, i / 31)); } },
        lights: { box: [40, 342, 1200, 52], draw(n) { if (n > 12) for (let i = 0; i < 32; i++) lit(i, C.red); } },   // shift now: all red
        mark: { box: around(640, 461, 20, 320, "m"), draw: rpm => L(640, 461, `SHIFT LIGHT AT ${rpm} RPM`, { w: 500, z: 20, c: OK, a: "m" }) },
        word: { box: [450, Y + 12, 180, 30], draw: w => t(452, Y + 34, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.text, 600) },
        gear: { box: [468, 136, 220, 148], draw: (s, bad) => L(578, 262, s, { w: 600, z: 160, c: bad ? C.red : lite(RC[0]), a: "m" }) },
        number: { speed: 392 - 1.5 * cw, rpm: 1222 - 2 * cw, y: 226, z: Z, w: 600, c: C.text },
        legend: { box: around(44, 282, 20, 80, "l"), draw: s => L(44, 282, s.toUpperCase(), { w: 500, z: 20, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // lights, time and runs in three tiles; the four runs' keys; the live speed's last 8 seconds
  const K = LOOKS.Cyber, { PINK, OK, lite, fill, status } = CYBER, S = h.S, up = l => l.map(s => s.toUpperCase());
  K.tile(24, 58, 280, 236, RC[4]); t(38, 92, "LIGHTS", 22, C.text, 600);
  h.lights((s, i, on) => {
    const y = 104 + i * 46, p = K.frame(40, y, 248, 40), c = i === 3 ? C.red : PINK;
    bg(shape(p, "#14102A") + line(p, "#3A2E66", 1.5)); if (on) st(shape(p, c) + line(p, mix(c, "#FFFFFF", .5), 1.5));
    t(164, y + 28, s.toUpperCase(), 24, on ? "#0C0A18" : C.btn, 600, "m");
  });
  K.tile(314, 58, 582, 236, RC[1]); h.says(up(h.NAMED), S.mode, 328, 92, 22, 240, C.text, {}, 600); h.word(876, 96, 20, 180, { a: "r" });
  h.time(816, 196, 90, 430, { a: "r", w: 600, c: lite(RC[1]) }); t(826, 196, "s", 26, C.dim, 500);
  h.split(334, 270, 20, 180); h.peak(605, 270, 20, 210, { a: "m" }); h.gap(876, 270, 20, 130, { a: "r" });
  K.tile(906, 58, 350, 236, RC[0]); t(920, 92, "RUNS", 22, C.text, 600); h.speed(1176, 96, 30, 80, { a: "r", w: 600 }); h.says(["MPH", "KM/H"], S.unit, 1184, 96, 18, 56, C.dim);
  h.RUNS.forEach((s, i) => { const y = 150 + i * 38; t(922, y, s.toUpperCase(), 20, C.label, 500); h.run(i, 1238, y, 22, 130, { a: "r", w: 600 }); });
  h.keys(304, 56);
  K.tile(24, 370, 1232, 56, RC[1]); h.graph(36, 380, 1208, 40, RC[1], fill(RC[1]));
  status(); t(640, 461, "TURN TO CHOOSE \u2022 PUSH TO START", 20, OK, 500, "m");
};
