// Tactical (owner approved 2026-12-22, Previews/Five_reference_looks_2026-12-22/02_Tactical.jpg; drawing: design kit
// looks10.js): a night-vision display. Dark green tiles with corner brackets, monospace letters, bracketed value boxes,
// a ladder beside each value, 8-second history graphs; ONE theme colour, warnings keep their own colours.
const TAC = (() => {
  const G = "#3CE07A", FILL = "#3CE07A29";   // the graph's fill: the theme colour at 16 %
  return {
    G, FILL,
    // LOOKS.Tactical.tile; its three small M-colour dashes are left out of the version without M branding
    tile: (x, y, w, h) => bg(R(x, y, w, h, "#0B120E") + cornersAt(x + 1, y + 1, w - 2, h - 2, 16, G, 2) + (window.NOM ? "" : R(x + 14, y + 10, 10, 3, "#3FA9E8") + R(x + 26, y + 10, 10, 3, "#1C4FA0") + R(x + 38, y + 10, 10, 3, "#E8302A"))),
    vbox: (x, y, w, h) => bg(R(x, y, w, h, "#0E1A14") + `<path d="M${x + 10} ${y}H${x}V${y + h}H${x + 10}M${x + w - 10} ${y}H${x + w}V${y + h}H${x + w - 10}" fill="none" stroke="${G}" stroke-width="2"/>`),
    // a history graph's grid and axis words (the car draws the line and fill in the same box)
    frame(x, y, w, h, ay) {
      bg(`<path d="M${x} ${y}H${x + w}M${x} ${y + h / 2}H${x + w}M${x + w / 4} ${y}V${y + h}M${x + w / 2} ${y}V${y + h}M${x + 3 * w / 4} ${y}V${y + h}" stroke="#1C3A2A" stroke-dasharray="3 3"/>` + R(x, y + h, w, 1, "#2A5A40"));
      if (ay) { t(x + 2, ay, "-8s", 18, C.dim); t(x + w / 2, ay, "-4s", 18, C.dim, 500, "m"); t(x + w - 2, ay, "NOW", 18, C.dim, 500, "r"); }
    },
    ladder(x, y, h, n) { let s = ""; for (let i = 0; i <= n; i++) s += R(x, y + i * h / n, i % 4 ? 8 : 14, 2, "#3A6A50"); bg(s); },
    pointer(x, y, h, f, c) { const Y = Math.round(y + h - f * h); st(R(x, Y, 14, 3, c) + tri([[x + 18, Y + 1], [x + 26, Y - 4], [x + 26, Y + 6]], c)); },
    status: () => bg(R(24, 434, 1232, 1, "#1C3A2A")),
  };
})();

const DESIGN_LOOK = (() => {
  const { G, FILL, tile, vbox, frame, ladder, pointer, status } = TAC, Y = 58;
  return {
    async MTemps(X) {   // three tiles: boxed number, the state word in its colour, the last 8 seconds under it
      const x = i => 24 + i * 415, W = 402, cw = widest(72, weight(600));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { tile(x(i), Y, W, 368); vbox(x(i) + 20, Y + 56, W - 40, 96); frame(x(i) + 12, Y + 236, W - 24, 96, Y + 358); }
          status();
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(x(i) + 14, Y + 34, s, 22, C.text, 600)),
        step: { box: i => [x(i) + 16, Y + 164, 240, 36], draw(s, f, word) { if (s) L(x(0) + 20, Y + 190, word, { w: 600, z: 24, c: heat(s, C.cold) }); } },
        number: { x: i => x(i) + W - 84 - cw, y: Y + 132, z: 72, w: 600, c: G, uz: 24, uc: C.dim, ub: 1, ux: 8, uw: 500 },
        warm: { box: i => [x(i) + 18, Y + 202, 160, 26], draw: v => L(x(0) + 20, Y + 220, v + "° WARM", { w: 500, z: 18, c: C.dim }) },
        guide: guideAt(1236, 461, 20, 480), status: at(44, 461, 20, 600),
        graph: { box: i => [x(i) + 12, Y + 236, W - 24, 96], line: G, fill: FILL },
      });
    },
    async MBoost(X) {   // the big reading in a tall tile on the left; the eight others 4 x 2: the app's left column is the top row
      const HX = 24, HW = 256, W = 236, pos = i => [288 + (i >> 1) * 244, Y + (i & 1) * 188];
      // the app says a reading's zone only with its colour: the tag is part of the same picture (no zone known: no tag)
      const tag = (x, y, w, c) => {
        const s = c === G ? "OK" : c === C.cold ? "COLD" : c === C.amber ? "HIGH" : c === C.red ? "ALERT" : "";
        if (!s) return;
        st(R(x + .5, y + .5, w - 1, 23, mix(c, "#080C0A", .82), `stroke="${mix(c, "#080C0A", .6)}"`)); L(x + w / 2, y + 18, s, { w: 500, z: 18, c, a: "m" });
      };
      await boostParts(X, {
        palette: { 0: C.amber, 1: C.cold, 3: G, 7: C.red, 8: null },
        fixed() {
          head("Boost", "");
          tile(HX, Y, HW, 368); ladder(HX + 14, Y + 76, 80, 16); vbox(HX + 48, Y + 76, HW - 62, 80); frame(HX + 12, Y + 176, HW - 24, 160, Y + 358);
          for (let i = 0; i < 8; i++) { const [x, y] = pos(i); tile(x, y, W, 180); ladder(x + 14, y + 48, 48, 8); vbox(x + 46, y + 46, W - 58, 48); frame(x + 12, y + 106, W - 24, 48, y + 172); }
          status();
        },
        strip: { box: [24, 438, 1232, 36], draw(bad) { if (bad) st(cornersAt(25, 439, 1230, 34, 10, C.red, 2)); }, text: at(44, 461, 20, 700, "l", { c: G }) },
        small: { bar: i => [pos(i)[0] + 12, pos(i)[1] + 8, W - 24, 98], draw(f, c) { const [x, y] = pos(0); tag(x + W - 80, y + 10, 68, c); pointer(x + 14, y + 48, 48, f, c); },
          name: i => at(pos(i)[0] + 14, pos(i)[1] + 34, 20, 140, "l", { w: 600 }), value: i => at(pos(i)[0] + W - 20, pos(i)[1] + 80, 28, 164, "r", { w: 600, c: G }) },
        hero: { bar: [HX + 12, Y + 8, HW - 24, 158], draw(f, c) { if (c) tag(HX + HW - 84, Y + 10, 72, c); pointer(HX + 14, Y + 76, 80, f, c || G); },
          name: at(HX + 14, Y + 34, 22, 150, "l", { w: 600 }), value: at(HX + HW - 26, Y + 135, 54, 174, "r", { w: 600, c: G }), unit: wordAt(HX + 14, Y + 62, 20, 80, "l", C.dim) },
        graph: { small: i => [pos(i)[0] + 12, pos(i)[1] + 106, W - 24, 48], hero: [HX + 12, Y + 176, HW - 24, 160], line: () => G, fill: () => FILL },
      });
    },
    async MShift(X) {   // speed, gear and engine speed in three tiles; the revs as 32 steps in a wide tile under them
      const Z = 104, cw = widest(Z, weight(600)), sw = (1200 - 31 * 3) / 32;
      const cell = i => { const x0 = Math.round(40 + i * (sw + 3)); return [x0, 348, Math.round(40 + i * (sw + 3) + sw) - x0, 40]; };
      const col = i => i * STEP >= RED ? C.red : i * STEP >= AMB ? C.amber : G;
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          tile(24, Y, 402, 236); t(38, Y + 34, "SPEED", 22, C.text, 600); vbox(44, 128, 362, 120);
          tile(436, Y, 280, 236);
          tile(726, Y, 530, 236); t(740, Y + 34, "ENGINE", 22, C.text, 600); vbox(746, 128, 490, 120); t(746, 282, "RPM", 20, C.dim);
          tile(24, 304, 1232, 122); t(38, 338, "REVS", 22, C.text, 600);
          for (let i = 0; i < 32; i++) bg(R(...cell(i), "#13201A"));
          for (let i = 0; i <= NK; i++) t(42 + 1196 * i / NK, 416, i, 18, i * 1000 >= RED ? C.red : C.dim, 500, i === 0 ? "l" : i === NK ? "r" : "m");
          status();
        },
        half: { box: h => [cell(16 * h)[0], 348, cell(16 * h + 15)[0] + cell(16 * h + 15)[2] - cell(16 * h)[0], 40], draw(h, n) { for (let i = 16 * h; i < 16 * h + n; i++) st(R(...cell(i), col(i))); } },
        // shift now: every step red (the app also turns the gear, its word and the digits red)
        lights: { box: [40, 348, 1200, 40], draw(n) { if (n > 12) for (let i = 0; i < 32; i++) st(R(...cell(i), C.red)); } },
        mark: { box: around(44, 461, 20, 420, "l"), draw: rpm => L(44, 461, `SHIFT LIGHT AT ${rpm} RPM`, { w: 500, z: 20, c: G }) },
        word: { box: [448, Y + 14, 200, 30], draw: w => t(450, Y + 34, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.text, 600) },
        gear: { box: [496, 126, 160, 150], draw: (g, bad) => L(576, 262, g, { w: 600, z: 160, c: bad ? C.red : G, a: "m" }) },
        number: { speed: 392 - 1.5 * cw, rpm: 1222 - 2 * cw, y: 226, z: Z, w: 600, c: G },
        legend: { box: around(44, 282, 20, 80, "l"), draw: s => L(44, 282, s.toUpperCase(), { w: 500, z: 20, c: C.dim }) },
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // lights as four keys, the boxed time, the runs; under the mode keys the speed's last 8 seconds
  const { G, FILL, tile, vbox, status } = TAC, S = h.S, up = l => l.map(s => s.toUpperCase());
  tile(24, 58, 280, 236); t(38, 92, "LIGHTS", 22, C.text, 600);
  h.lights((s, i, on) => { const y = 104 + i * 46, c = [C.amber, G, G, C.red][i];
    (on ? st : bg)(R(40, y, 248, 40, on ? mix(c, "#080C0A", .78) : "#0B120E") + R(40.5, y + .5, 247, 39, "none", `stroke="${on ? c : "#2A4A3A"}" stroke-width="1.5"`));
    t(164, y + 28, s.toUpperCase(), 24, on ? c : C.btn, 600, "m"); });
  tile(314, 58, 582, 236); h.says(up(h.NAMED), S.mode, 328, 92, 22, 220, C.text, {}, 600); h.word(876, 96, 20, 160, { a: "r" });
  vbox(334, 108, 542, 104); h.time(816, 196, 90, 380, { a: "r", w: 600, c: G }); t(826, 196, "s", 26, C.dim);
  h.split(334, 270, 20, 170); h.peak(605, 270, 20, 180, { a: "m" }); h.gap(876, 270, 20, 120, { a: "r" });
  tile(906, 58, 350, 236); t(920, 92, "RUNS", 22, C.text, 600); h.speed(1178, 96, 30, 80, { a: "r", w: 600 }); h.says(["MPH", "KM/H"], S.unit, 1186, 96, 18, 56, C.dim);
  h.RUNS.forEach((s, i) => { const y = 150 + i * 38; t(922, y, s.toUpperCase(), 20, C.label); h.run(i, 1240, y, 22, 130, { a: "r", w: 600 }); });
  h.keys(304, 56);
  tile(24, 370, 1232, 56); h.graph(36, 376, 1208, 44, G, FILL);
  status(); t(44, 461, "TURN TO CHOOSE \u2022 PUSH TO START", 20, G);
};
