// Amber (owner approved 2026-12-22, Previews/Amber_orange_dials_2026-12-22; drawing: design kit looks11.js): classic
// BMW orange dial lighting. Black faces, orange ticks and numerals, glowing needles, orange-red panels. The kit's own
// amberDial / amberPanel draw what stays; a dial carries numerals only where the app's scale is known (MShift).
const DESIGN_LOOK = (() => {
  const ang = f => 135 + 270 * f, blank = n => Array(n + 1).fill("");   // blank: ticks without numerals
  const face = (cx, cy, r, lab, red, o) => { behind(() => amberDial(cx, cy, r, 0, lab, red, o)); bg(AMBER.hub(cx, cy, r)); };
  const square = (cx, cy, r) => [cx - r - 14, cy - r - 14, 2 * r + 28, 2 * r + 28];
  const frac = s => s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6);
  return {
    async MTemps(X) {   // three dials: the needle runs to the white mark as the reading warms up (the app sends steps, not degrees)
      const cx = i => 224 + i * 416, cy = 210, r = 140, cw = widest(56, weight(600)), [wx, wy] = pt(0, cy, r + 36, ang(WARM));
      await tempsParts(X, {
        fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) face(cx(i), cy, r, blank(3), HOT, { mark: WARM }); bg(AMBER.line(24, 418, 1232)); },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(cx(i), cy + r + 42, s, 22, AO, 600, "m")),
        step: { box: i => square(cx(i), cy, r), draw(s, f, word) {
          if (!s) return;
          st(AMBER.needle(cx(0), cy, r, frac(s), s > 19 ? AR : ""));
          L(cx(0), cy + 118, word, { w: 600, z: 20, c: heat(s, C.cold), a: "m" });
        } },
        number: { x: i => cx(i) + 30 - cw, y: cy + 88, z: 56, w: 600, c: AH, uz: 22, uc: AO, ub: 1, ux: 6, uw: 500 },
        warm: { box: i => [Math.round(cx(i) + wx - 32), Math.round(wy - 16), 64, 32], draw: v => L(cx(0) + wx, wy + 7, v + "°", { w: 600, z: 20, c: AO, a: "m" }) },
        guide: guideAt(1256, 456, 20, 480), status: at(24, 456, 20, 560),
      });
    },
    async MBoost(X) {   // the needle follows the big reading (16 places); eight panels, a thin level line in each
      const cx = 224, cy = 262, r = 190, W = 386, H = 78, pos = i => [i % 2 ? 870 : 460, 70 + (i >> 1) * 92];
      await boostParts(X, {
        palette: { 0: AO, 1: C.cold, 3: AH, 7: AR, 8: AO },
        fixed() { head("Boost", ""); face(cx, cy, r, blank(8)); for (let i = 0; i < 8; i++) amberPanel(...pos(i), W, H); },
        strip: { box: [456, 430, 800, 20], draw: bad => st(AMBER.line(460, 440, 796, bad ? AR : AO)), text: at(460, 464, 20, 760, "l", { c: AO }), alert: AR },
        small: { bar: i => [pos(i)[0] + 16, pos(i)[1] + H - 8, W - 32, 5], draw: (f, c) => st(R(476, 71 + H - 8 + 1, Math.round((W - 32) * f), 3, c, 'rx="1.5"')),
          name: i => at(pos(i)[0] + 16, pos(i)[1] + 27, 20, 180, "l", { c: AO, w: 600 }), value: i => at(pos(i)[0] + W - 16, pos(i)[1] + 63, 38, 260, "r", { c: AH, w: 600 }) },
        hero: { bar: square(cx, cy, r), draw: (f, c) => st(AMBER.needle(cx, cy, r, f, c === AO ? "" : c)),
          // name and unit under the number: the needle never points down, so it cannot cross them
          name: at(cx, cy + 164, 22, 130, "m", { c: AO, w: 600 }), value: at(cx, cy + 104, 64, 230, "m", { c: AH, w: 600 }), unit: wordAt(cx, cy + 134, 22, 90, "m", AO) },
      });
    },
    async MShift(X) {   // two dials with a needle, the gear panel between them; the speed dial's numerals come with its unit
      const xs = 236, xr = 1044, cy = 262, r = 190, px = 540, pw = 200, mid = px + pw / 2;
      await shiftParts(X, {
        moves: true,
        fixed() {
          head("Shift", ""); face(xs, cy, r, []); face(xr, cy, r, [...Array(NK + 1).keys()], RED / TOP); t(xr, cy + 142, "rpm x1000", 22, AO, 600, "m");
          amberPanel(px, 96, pw, 220); amberPanel(px, 336, pw, 64);
        },
        half: { box: () => square(xr, cy, r), draw: (h, n) => st(AMBER.needle(xr, cy, r, (16 * h + n) / 32)) },
        scale: { box: square(xs, cy, r), draw: f => st(AMBER.needle(xs, cy, r, f)) },   // the app's speed scale: 0-160 mph or 0-260 km/h
        legend: { box: square(xs, cy, r), draw(s) { const top = s === "mph" ? 160 : 260, n = top / 20;
          st(ticks(xs, cy, r - 6, r - 13, 135, 405, s === "mph" ? 40 : 26, 1.4, mix(AO, "#000000", .25)) + ticks(xs, cy, r - 6, r - 24, 135, 405, n, 4, AH));
          for (let i = 0; i <= n; i++) { const [x, y] = pt(xs, cy, r - 48, ang(i / n)); L(x, y + 8, 20 * i, { w: 600, z: 22, c: AO, a: "m" }); }
          L(xs, cy + 142, s, { w: 600, z: 22, c: AO, a: "m" }); } },
        // shift now: a red glow round the gear panel (the word and the gear turn white, the engine speed red)
        lights: { box: [px - 12, 84, pw + 24, 244], draw(n) { if (n > 12) st(R(px - 4, 92, pw + 8, 228, "none", `rx="10" stroke="${AR}" stroke-width="4" filter="${BLUR(3)}"`)); } },
        mark: { box: [px + 10, 352, pw - 20, 36], draw: rpm => L(mid, 377, "Shift " + rpm, { w: 600, z: 22, c: AO, a: "m" }) },
        word: { box: [px + 10, 112, pw - 20, 34], draw: w => t(mid, 136, { gear: "Gear", nodata: "No data", shift: "Shift" }[w], 22, w === "shift" ? "#FFFFFF" : AH, 600, "m") },
        gear: { box: [px + 10, 156, pw - 20, 150], draw: (g, bad) => L(mid, 286, g, { w: 600, z: 140, c: bad ? "#FFFFFF" : AH, a: "m" }) },
        number: { speed: xs, rpm: xr, y: cy + 110, z: 64, w: 600, c: AH },
      });
    },
  };
})();

// The needle and its hub (kit amberDial's lit part): c "" = the kit's own orange; glow: a blurred copy behind (not in
// MLaunch, where a lit part cannot carry a filter).
globalThis.AMBER = {
  hub: (cx, cy, r, glow = 1) => circ(cx, cy, r * .14, "#0B0705", `stroke="${LG(0, 0, 0, 1, [[0, "#6A5A50"], [1, "#1A1410"]])}" stroke-width="3"`) + circ(cx, cy, r * .14 + (glow ? 6 : 0), AO, glow ? `opacity=".25" filter="${BLUR(6)}"` : 'opacity=".2"'),
  needle(cx, cy, r, f, c, glow = 1) {
    const a = 135 + 270 * Math.max(0, Math.min(1, f)), p = [pt(cx, cy, r - 10, a), pt(cx, cy, 6, a + 90), pt(cx, cy, -r * .18, a), pt(cx, cy, 6, a - 90)];
    return (glow ? shape(p, c || "#FFC060", `opacity=".7" filter="${BLUR(5)}"`) : shape(p, "none", `stroke="${c || "#FFC060"}" stroke-opacity=".3" stroke-width="7" stroke-linejoin="round"`)) + shape(p, LG(0, 0, 1, 1, [[0, c ? mix(c, "#FFFFFF", .55) : "#FFE2A0"], [1, c || AO]])) + AMBER.hub(cx, cy, r, glow);
  },
  line: (x, y, w, c = AO) => R(x, y, w, 2, LG(0, 0, 1, 0, [[0, c, .9], [.7, c, .6], [1, c, 0]])) + R(x, y - 3, w, 8, LG(0, 0, 1, 0, [[0, c, .35], [1, c, 0]]), `filter="${BLUR(3)}"`),
};

globalThis.LAUNCH_LOOK = h => () => {   // the needle sweeps as the run goes (the app sends no speed place): speed inside the dial
  const cx = 200, cy = 244, r = 160, S = h.S, x0 = 400, bw = 205, bx = i => x0 + i * 217;
  behind(() => amberDial(cx, cy, r, 0, Array(7).fill(""))); st(AMBER.needle(cx, cy, r, S.f || 0, h.barOf(""), 0));
  h.speed(cx, cy + 100, 48, 140, { a: "m", w: 600, c: AH }); h.mph(cx, cy + 136, 22, 70, { a: "m", c: AO });
  amberPanel(x0, 72, 488, 180); h.says(h.NAMED, S.mode, x0 + 20, 108, 22, 240, AH, {}, 600); h.word(x0 + 468, 108, 20, 200, { a: "r" });
  h.time(x0 + 400, 206, 90, 300, { a: "r", w: 600, c: AH }); t(x0 + 410, 206, "s", 26, AO, 500);
  h.split(x0 + 20, 240, 20, 160); h.peak(x0 + 258, 240, 20, 160, { a: "m" }); h.gap(x0 + 468, 240, 20, 100, { a: "r" });
  amberPanel(908, 72, 348, 180); h.RUNS.forEach((s, i) => { const y = 108 + i * 38; t(928, y, s, 20, AO, 600); h.run(i, 1236, y, 22, 130, { a: "r", w: 600 }); });
  h.lights((s, i, on, c) => { const x = bx(i); (on ? st : bg)(R(x, 268, bw, 44, on ? (i === 3 ? c : AO) : "#140803", 'rx="6"') + R(x + .5, 268.5, bw - 1, 43, "none", `rx="6" stroke="${on ? AH : AD}"`)); t(x + bw / 2, 298, s, 24, on ? "#120804" : C.btn, 600, "m"); });
  h.keysAt([0, 1, 2, 3].map(i => [bx(i), 326, bw, 52])); bg(AMBER.line(24, 418, 1232)); t(24, 456, "Turn to choose \u2022 push to start", 20, AO, 500);
};
