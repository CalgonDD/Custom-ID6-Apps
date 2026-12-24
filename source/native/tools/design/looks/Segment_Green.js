const SEG_A = "#2FE08A";
// Segment (owner approved 2026-12-22, Previews/Segment_colour_options_2026-12-22; drawing: design kit looks12.js segLook):
// segmented arc gauges, plain dark boxes, a coloured line above the status text. One design in five colours: the five
// Segment_*.js files differ only in their first line. Without the drawing's side list (that is the M Apps menu).
const SEG_KIT = (() => {
  const K = LOOKS[LOOK], A = SEG_A, H = mix(A, "#FFFFFF", .35), D = "#3A3D42", ang = f => 135 + 270 * f;
  // The warning colour is the kit's red; in the red theme that is the theme colour itself, so warnings are white there.
  const far = (a, b) => [1, 3, 5].reduce((s, i) => s + Math.abs(parseInt(a.substr(i, 2), 16) - parseInt(b.substr(i, 2), 16)), 0);
  const WARN = far(A, K.c.red) < 60 ? "#FFFFFF" : K.c.red;
  const at_ = (cx, cy, r, w, n, i, c) => seg(cx, cy, r - w, r, ang((i + .5) / n), 3.2, c);
  // the unlit segments, behind (red: where the red zone starts, 0 to 1)
  const face = (cx, cy, r, w, n, red) => { for (let i = 0; i < n; i++) bg(at_(cx, cy, r, w, n, i, i / n >= (red ?? 2) ? "#4A2422" : D)); };
  // segments i0 to i1 lit in colour c (the red zone's in the warning colour), with the drawing's soft glow
  const lit = (cx, cy, r, w, n, i0, i1, c, red, glow = true) => {
    if (i1 <= i0) return;
    let s = "";
    for (let i = i0; i < i1; i++) s += at_(cx, cy, r, w, n, i, i / n >= (red ?? 2) ? WARN : c);
    st(s + (glow ? arc(cx, cy, r - w / 2, ang(i0 / n), ang(i1 / n), w, c, `opacity=".22" filter="${BLUR(6)}"`) : ""));
  };
  const line = () => bg(R(24, 410, 1232, 2, A));
  const around_ = (cx, cy, r) => [cx - r - 16, cy - r - 16, 2 * r + 32, 2 * r + 32];
  // the parts tools colour warnings with C.red
  const warn = () => { C.red = WARN; };
  return { K, A, H, D, WARN, ang, face, lit, line, around_, warn };
})();

const DESIGN_LOOK = (() => {
  const { K, A, H, D, WARN, ang, face, lit, line, around_, warn } = SEG_KIT;
  return {
    async MTemps(X) {   // three arcs: each fills to the white mark as its reading warms up (the app sends no degrees scale)
      warn();
      const cx = i => 222 + i * 418, CY = 236, r = 156, w = 38, n = 46, cw = widest(80, weight(500));
      const frac = s => s <= 14 ? WARM * s / 14 : Math.min(1, WARM + (1 - WARM) * (s - 14) / 6);
      const [mx, my] = pt(cx(0), CY, r + 22, ang(WARM));
      await tempsParts(X, {
        fixed() {
          head("Temps", "");
          for (let i = 0; i < 3; i++) { face(cx(i), CY, r, w, n); bg(seg(cx(i), CY, r - w - 4, r + 6, ang(WARM), 3, "#FFFFFF")); }
          line();
        },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(cx(i), CY - 46, s, 22, H, 500, "m")),
        step: { box: i => around_(cx(i), CY, r), draw(s, f, word) {
          if (!s) return;
          lit(cx(0), CY, r, w, n, 0, Math.round(n * frac(s)), s > 19 ? WARN : A);
          L(cx(0), CY + 106, word, { w: 500, z: 22, c: s > 19 ? WARN : H, a: "m" });
        } },
        number: { x: i => cx(i) + 26 - cw, y: CY + 44, z: 80, w: 500, c: A, uz: 28, uc: A, ux: 6, uw: 500 },
        warm: { box: i => [Math.round(mx - 30) + i * 418, Math.round(my - 14), 60, 28], draw: v => L(mx, my + 6, v + "°", { w: 500, z: 18, c: H, a: "m" }) },
        guide: { box: around(1256, 450, 20, 470, "r"), draw: rpm => L(1256, 450, `Warm-up guide  ${rpm} RPM`, { w: 500, z: 20, c: H, a: "r" }) },
        status: at(34, 450, 22, 560, "l", { c: A }),
      });
    },
    async MBoost(X) {   // the arc follows the big reading; eight boxes, each with a short row of 16 segments for its level
      warn();
      const cx = 224, cy = 240, r = 180, w = 40, n = 52, pos = i => [446 + (i % 2) * 410, 66 + (i >> 1) * 84];
      const cells = (x, y, k, c) => { let s = ""; for (let j = 0; j < k; j++) s += R(x + 14 + j * 8, y + 46, 4, 14, c); return s; };
      await boostParts(X, {
        palette: { 0: A, 1: H, 3: A, 7: WARN, 8: A },
        fixed() {
          head("Boost", ""); face(cx, cy, r, w, n);
          for (let i = 0; i < 8; i++) { K.tile(...pos(i), 400, 72); bg(cells(...pos(i), 16, D)); }
          line();
        },
        strip: { box: [24, 410, 1232, 2], draw: bad => st(R(24, 410, 1232, 2, bad ? WARN : A)), text: at(34, 450, 22, 700, "l", { c: A }), alert: WARN },
        small: { bar: i => [pos(i)[0] + 14, pos(i)[1] + 46, 124, 14], draw: (f, c) => st(cells(...pos(0), Math.round(16 * f), c)),
          name: i => at(pos(i)[0] + 14, pos(i)[1] + 30, 20, 220, "l", { c: H }), value: i => at(pos(i)[0] + 386, pos(i)[1] + 60, 38, 240, "r", { c: A }) },
        hero: { bar: around_(cx, cy, r), draw: (f, c) => lit(cx, cy, r, w, n, 0, Math.round(n * f), c),
          name: at(cx, cy - 60, 20, 200, "m", { c: H }), value: at(cx, cy + 44, 96, 240, "m", { c: A }), unit: wordAt(cx, cy + 82, 22, 90, "m", H) },
      });
    },
    async MShift(X) {   // speed arc, the gear in its box, engine-speed arc with the red zone; both numbers one size on one line
      warn();
      const c1 = 226, c2 = 1054, cy = 250, r = 190, w = 40, n = 56, red = RED / TOP;
      await shiftParts(X, {
        fixed() {
          head("Shift", "");
          face(c1, cy, r, w, n); t(c1, cy - 60, "Speed", 20, H, 500, "m");
          face(c2, cy, r, w, n, red); t(c2, cy - 60, "Engine", 20, H, 500, "m"); t(c2, cy + 80, "rpm", 22, H, 500, "m");
          K.tile(570, 100, 140, 210); line();
        },
        half: { box: () => around_(c2, cy, r), draw: (h, k) => lit(c2, cy, r, w, n, n / 2 * h, Math.round(n * (16 * h + k) / 32), A, red) },
        scale: { box: around_(c1, cy, r), draw: f => lit(c1, cy, r, w, n, 0, Math.round(n * f), A) },
        lights: { box: [566, 96, 148, 218], draw(k) { if (k > 12) st(R(568, 98, 144, 214, "none", `rx="5" stroke="${WARN}" stroke-width="3"`)); } },   // shift now
        mark: { box: around(34, 450, 22, 360, "l"), draw: rpm => L(34, 450, `Shift light at ${rpm} rpm`, { w: 500, z: 22, c: A }) },
        word: { box: [574, 116, 132, 30], draw: s => t(640, 138, { gear: "Gear", nodata: "No data", shift: "Shift" }[s], 20, s === "shift" ? WARN : H, 500, "m") },
        gear: { box: [578, 160, 124, 140], draw: (g, bad) => L(640, 280, g, { w: 600, z: 130, c: bad ? WARN : A, a: "m" }) },
        number: { speed: c1, rpm: c2, y: cy + 40, z: 96, w: 500, c: A },
        legend: wordAt(c1, cy + 80, 22, 80, "m", H),
      });
    },
  };
})();

globalThis.LAUNCH_LOOK = h => () => {   // the arc fills as the run goes, the speed inside it; time and runs in two boxes, the four lights as keys
  const { K, A, H, D, face, lit, line, warn } = SEG_KIT, S = h.S, cx = 200, cy = 236, r = 160, w = 34, n = 46;
  warn();
  face(cx, cy, r, w, n); lit(cx, cy, r, w, n, 0, Math.round(n * (S.f || 0)), h.barOf(A), undefined, false);   // no glow: a lit Launch part cannot carry a filter
  h.speed(cx, cy + 32, 76, 180, { a: "m", c: A }); h.mph(cx, cy + 68, 22, 70, { a: "m", c: H });
  K.tile(400, 66, 470, 186); h.mode(420, 102, 22, 220, { c: H }); h.word(850, 102, 20, 180, { a: "r" });
  h.time(740, 204, 90, 300, { a: "r", c: A }); t(750, 204, "s", 26, H);
  h.split(420, 238, 20, 150); h.peak(640, 238, 20, 150, { a: "m" }); h.gap(850, 238, 20, 110, { a: "r" });
  K.tile(884, 66, 372, 186); h.RUNS.forEach((s, i) => { const y = 104 + i * 38; t(904, y, s, 20, H); h.run(i, 1236, y, 22, 130, { a: "r" }); });
  h.lights((s, i, on, c) => { const x = 400 + i * 216;
    (on ? st : bg)(R(x, 266, 208, 44, on ? (i === 3 ? c : A) : "#0A0B0C", 'rx="4"') + R(x + .5, 266.5, 207, 43, "none", `rx="4" stroke="${on ? H : D}"`));
    t(x + 104, 296, s, 24, on ? "#020203" : C.btn, 600, "m"); });
  h.keysAt([0, 1, 2, 3].map(i => [400 + i * 217, 322, 205, 52]));
  line(); t(34, 450, "Turn to choose \u2022 push to start", 22, A);
};
