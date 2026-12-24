// Pop (owner approved 2026-12-22, Previews/Five_reference_looks_2026-12-22/01_Pop.jpg; drawing: design kit looks10.js):
// comic panels in eight colours with halftone and ink outlines, white label plates, slanted value boxes, plate tags,
// "last 8 seconds" graphs the car draws itself. No side list (that is M Apps' menu): the tiles use the full width.
// The kit keeps Pop's plate, value box, tag, graph and status shapes inside refLook(), so they are drawn again here.
const POP = (() => {
  const INK = 'stroke="#000" stroke-width="3"', CY = "#2ED0F5";
  const m3 = (x, y) => window.NOM ? "" : R(x, y, 12, 4, "#3FA9E8") + R(x + 14, y, 12, 4, "#1C4FA0") + R(x + 28, y, 12, 4, "#E8302A");   // the three small stripes: M colours
  const dots = (id, c, a) => pat(id, `<circle cx="3" cy="3" r="1.3" fill="${c}" fill-opacity="${a}"/>`, 6, 6);
  const tile = (x, y, w, h, col) => bg(R(x + 5, y + 5, w, h, "#000") + R(x, y, w, h, mix(col, "#0B0B0B", .6)) + R(x, y, w, h, dots("ht" + col.slice(1), mix(col, "#FFFFFF", .2), .35))
    + R(x + 2, y + 2, w - 4, h - 4, "none", 'stroke="#000" stroke-width="4"') + R(x + 6, y + 6, w - 12, h - 12, "none", `stroke="${mix(col, "#FFFFFF", .15)}" stroke-width="1.5"`) + m3(x + 14, y + 8));
  const plate = (x, y, w, s) => { bg(shape(para(x + 10, y + 12, w, 30, 6), "#FFFFFF", INK)); if (s) t(x + 17, y + 34, s, 22, "#000000", 600); };
  const vbox = (x, y, w, h, col) => bg(shape(para(x, y, w, h, 8), mix(col, "#000000", .35), INK) + shape(para(x + 5, y + 4, w - 10, h - 8, 6), "none", `stroke="${mix(col, "#FFFFFF", .35)}" stroke-width="1.5"`));
  // a graph's frame and time axis (the words' baseline at ay); the car draws the line and fill in the same box
  const frame = (x, y, w, h, col, ay) => {
    bg(R(x, y, w, h, mix(col, "#000000", .35), 'fill-opacity=".6"') + `<path d="M${x} ${y + h / 2}H${x + w}" stroke="#000" stroke-opacity=".35" stroke-dasharray="4 4"/>`);
    if (ay) { t(x + 2, ay, "-8S", 18, C.dim); t(x + w / 2, ay, "-4S", 18, C.dim, 500, "m"); t(x + w - 2, ay, "NOW", 18, C.dim, 500, "r"); }
  };
  const status = () => bg(R(28, 438, 1232, 40, "#000") + R(24, 434, 1232, 40, "#20252C") + R(25.5, 435.5, 1229, 37, "none", INK) + m3(40, 442)
    + R(874, 442, 120, 24, pat("hz2", '<rect width="5" height="10" fill="#5A6070"/>', 10, 10, 'patternTransform="rotate(45)"')));
  const tag = (right, y, s, c) => { const w = s.length * 10 + 16; st(R(right - w, y, w, 26, c, 'stroke="#000" stroke-width="2"')); L(right - w / 2, y + 20, s, { w: 500, z: 18, c: "#000000", a: "m" }); };
  // n blocks side by side in a w x h strip: [x, y, w, h] each
  const row = (x, y, w, h, n, gap) => [...Array(n).keys()].map(i => { const sw = (w - (n - 1) * gap) / n, X = Math.round(x + i * (sw + gap)); return [X, y, Math.round(x + i * (sw + gap) + sw) - X, h]; });
  const INK2 = 'stroke="#000" stroke-width="2"';
  const unlit = cells => cells.forEach(c => bg(R(...c, dots("htg", "#FFFFFF", .25), INK2)));
  const block = (c, col) => st(R(...c, col, INK2));
  return { CY, tile, plate, vbox, frame, status, tag, row, unlit, block };
})();

const DESIGN_LOOK = (() => {
  const { CY, tile, plate, vbox, frame, status, tag, row, unlit, block } = POP;
  return {
    async MTemps(X) {   // three panels: number in its box, the state word as the tag, the reading's last 8 seconds
      const x = i => 24 + i * 414, W = 404, Y = 58, col = [RC[4], RC[7], RC[3]], cw = widest(72, weight(600));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { tile(x(i), Y, W, 368, col[i]); plate(x(i), Y, 176); vbox(x(i) + 20, Y + 56, W - 40, 96, col[i]); frame(x(i) + 12, Y + 236, W - 24, 96, col[i], Y + 358); }
          status();
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 17, Y + 34, s.toUpperCase(), 22, "#000000", 600)),
        step: { box: i => around(x(i) + 20, Y + 190, 24, 250, "l"), draw(s, f, word) { if (s) L(x(0) + 20, Y + 190, word.toUpperCase(), { w: 600, z: 24, c: heat(s, C.cold) }); } },
        number: { x: i => x(i) + W - 84 - cw, y: Y + 132, z: 72, w: 600, c: C.text, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => around(x(i) + 20, Y + 220, 18, 150, "l"), draw: v => L(x(0) + 20, Y + 220, v + "° WARM", { w: 500, z: 18, c: C.dim }) },
        guide: guideAt(1236, 461, 20, 260), status: at(72, 461, 20, 600),
        graph: { box: i => [x(i) + 12, Y + 236, W - 24, 96], line: i => col[i], fill: i => col[i] + "40" },
      });
    },
    async MBoost(X) {   // the big reading in a tall panel on the left, the eight others as the drawing's 4 x 2 panels
      const W = 232, pos = i => [304 + (i >> 1) * 240, 58 + (i & 1) * 188];   // the app's two columns are the two rows here
      const col = i => i === 8 ? RC[0] : RC[((i & 1) * 4 + (i >> 1) + 1) % 8], bar = row(40, 226, 240, 28, 16, 4);
      // the app's zone colours: [bar colour, tag, tag colour]. 8: no zone known, so no tag
      const ZONE = { 0: [C.amber, "HIGH"], 1: [C.cold, "COLD"], 3: [CY, "OK", C.green], 7: [C.red, "ALERT"], 8: [CY] };
      const tagAt = (right, y, z) => { if (z[1]) tag(right, y, z[1], z[2] || z[0]); };
      await boostParts(X, {
        palette: ZONE,
        fixed() {
          head("Boost", "");
          tile(24, 58, 272, 368, col(8)); plate(24, 58, 176); vbox(44, 114, 232, 96, col(8)); unlit(bar); frame(36, 266, 248, 130, col(8), 416);
          for (let i = 0; i < 8; i++) { const [x, y] = pos(i); tile(x, y, W, 180, col(i)); plate(x, y, 136); vbox(x + W - 178, y + 46, 166, 46, col(i)); frame(x + 12, y + 100, W - 24, 50, col(i), y + 172); }
          status();
        },
        strip: { box: [24, 434, 1232, 40], draw(alert) { if (alert) st(R(25.5, 435.5, 1229, 37, "none", `stroke="${C.red}" stroke-width="3"`)); }, text: at(72, 461, 20, 760) },
        small: { bar: i => [pos(i)[0] + W - 84, pos(i)[1] + 8, 76, 30], draw: (f, z) => tagAt(pos(0)[0] + W - 10, pos(0)[1] + 10, z),
          name: i => at(pos(i)[0] + 17, pos(i)[1] + 34, 22, 124, "l", { c: "#000000", w: 600 }), value: i => at(pos(i)[0] + W - 26, pos(i)[1] + 80, 30, 144, "r", { w: 600 }) },
        hero: { bar: [36, 66, 252, 190], draw(f, z) { bar.slice(0, Math.round(16 * f)).forEach(c => block(c, z[0])); tagAt(286, 68, z); },
          name: at(41, 92, 22, 160, "l", { c: "#000000", w: 600 }), value: at(212, 190, 72, 160, "r", { w: 600 }), unit: wordAt(220, 190, 24, 52, "l", C.dim) },
        graph: { small: i => [pos(i)[0] + 12, pos(i)[1] + 100, W - 24, 50], hero: [36, 266, 248, 130], line: i => mix(col(i), "#FFFFFF", .3), fill: i => col(i) + "8C" },
      });
    },
    async MShift(X) {   // speed, gear and engine speed panels over the rev panel: 32 ink blocks, red from the red line
      const cw = widest(104, weight(600)), cells = row(40, 348, 1200, 40, 32, 6);
      const span = (a, b) => [cells[a][0] - 2, 346, cells[b][0] + cells[b][2] - cells[a][0] + 4, 44];
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          tile(24, 58, 402, 236, RC[1]); plate(24, 58, 176, "SPEED"); vbox(44, 128, 362, 120, RC[1]);
          tile(436, 58, 280, 236, RC[0]); plate(436, 58, 176);
          tile(726, 58, 530, 236, RC[4]); plate(726, 58, 176, "ENGINE"); vbox(746, 128, 490, 120, RC[4]); t(746, 282, "RPM", 20, C.dim);
          tile(24, 304, 1232, 122, "#7A8494"); plate(24, 304, 176, "REVS"); unlit(cells);
          for (let i = 0; i <= NK; i++) t(42 + 1196 * i / NK, 416, i, 18, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
          status();
        },
        half: { box: h => span(16 * h, 16 * h + 15), draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) block(cells[i], i * STEP >= RED ? C.red : CY); } },
        lights: { box: span(0, 31), draw(n) { if (n > 12) cells.forEach(c => block(c, C.red)); } },   // shift now: every block red
        mark: { box: around(72, 461, 20, 320, "l"), draw: rpm => L(72, 461, `SHIFT LIGHT AT ${rpm} RPM`, { w: 500, z: 20, c: C.text }) },
        word: { box: [450, 72, 166, 26], draw: w => t(453, 92, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? "#D0201A" : "#000000", 600) },
        gear: { box: [466, 124, 220, 156], draw: (g, bad) => L(576, 266, g, { w: 600, z: 160, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 392 - 1.5 * cw, rpm: 1222 - 2 * cw, y: 226, z: 104, w: 600, c: C.text },
        legend: { box: around(44, 282, 20, 80, "l"), draw: s => L(44, 282, s.toUpperCase(), { w: 500, z: 20, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // lights, time and runs panels; the four runs to choose; the live speed's last 8 seconds
  const { tile, plate, vbox, frame, status } = POP, K = LOOKS.Pop;
  tile(24, 58, 280, 236, RC[4]); plate(24, 58, 176, "LIGHTS");
  h.lights((s, i, on, c) => { const y = 104 + i * 46; bg(R(46, y + 4, 244, 40, "#000") + R(42, y, 244, 40, "#2A2F37") + R(43.5, y + 1.5, 241, 37, "none", 'stroke="#000" stroke-width="3"'));
    if (on) st(R(42, y, 244, 40, i === 3 ? c : "#2ED0F5") + R(43.5, y + 1.5, 241, 37, "none", 'stroke="#000" stroke-width="3"')); t(164, y + 28, s.toUpperCase(), 24, on ? "#000000" : "#FFFFFF", 600, "m"); });
  tile(314, 58, 582, 236, RC[1]); plate(314, 58, 176); h.mode(331, 92, 22, 156, { c: "#000000" }); h.word(876, 96, 20, 160, { a: "r" });
  vbox(334, 108, 542, 104, RC[1]); h.time(816, 196, 90, 380, { a: "r", w: 600 }); t(826, 196, "S", 26, C.dim);
  h.split(334, 270, 20, 170); h.peak(605, 270, 20, 190, { a: "m" }); h.gap(876, 270, 20, 130, { a: "r" });
  tile(906, 58, 350, 236, RC[0]); plate(906, 58, 176, "RUNS"); h.speed(1180, 96, 30, 70, { a: "r", w: 600 }); h.mph(1188, 96, 18, 52);
  h.RUNS.forEach((s, i) => { const y = 150 + i * 38; t(924, y, s.toUpperCase(), 20, C.label); h.run(i, 1238, y, 22, 120, { a: "r", w: 600 }); });
  h.keys(304, 56);
  tile(24, 370, 1232, 56, RC[1]); frame(36, 376, 1208, 44, RC[1]); h.graph(36, 376, 1208, 44, mix(RC[1], "#FFFFFF", .3), RC[1] + "8C");
  status(); t(72, 461, "TURN TO CHOOSE \u2022 PUSH TO START", 20, C.text);
};
