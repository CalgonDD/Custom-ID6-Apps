// Classic: round dials with needles. The dials have no printed numbers where the car's reading or unit can be another
// one (Boost, Temps); MShift's speed numbers come with the unit's picture (mph 0-160, km/h 0-260).
const K = LOOKS.Classic, DX = 422;
const hub = (cx, cy, r) => bg(circ(cx, cy, r, grad(0, cy - r, 0, cy + r, [[0, "#4A4A50"], [.5, "#1C1C1F"], [1, "#3A3A40"]])) + circ(cx, cy, r - 4, "#0E0E10"));
const DESIGN_LOOK = {
  async MTemps(X) {
    const X0 = 218, Y = 226, o = { n: 6, zone: WARM, red: HOT };
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) behind(() => K.dial(X0 + i * DX, Y, 170, { ...o, v: 0 })); },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(X0 + i * DX, Y + 62, s, 24, C.label, 500, "m")),
      step: { box: i => [43 + i * DX, 52, 350, 388], draw(s, f, word) {
        lit_(() => K.dial(X0, Y, 170, { ...o, v: s / 20 })); if (word) L(X0, Y + 204, word, { w: 600, z: 28, c: heat(s, C.cold), a: "m" }); } },
      number: { x: i => X0 + i * DX, y: Y + 122, z: 60, w: 500, c: C.text, uz: 22, uc: C.dim },
      warm: { box: i => [X0 + 45 + i * DX, 130, 76, 40], draw: v => { const [x, y] = pt(X0, Y, 112, 150 + 240 * WARM); L(x, y + 8, v + "°", { w: 500, z: 22, c: C.text, a: "m" }); } },
      guide: guideAt(1256, 466, 24, 330), status: at(24, 466, 24, 480),
    });
  },
  async MBoost(X) {
    const c = i => [[116, 318, 962, 1164][i % 4], [134, 334][i >> 2]];
    await boostParts(X, {
      palette: { 0: "#FF5A1F", 1: C.cold, 3: "#FF5A1F", 7: C.red, 8: "#FF5A1F" },
      fixed() { head("Boost", ""); behind(() => K.dial(640, 250, 192, { n: 8, v: 0 })); for (let i = 0; i < 8; i++) behind(() => K.dial(...c(i), 80, { n: 8, sub: 1, v: 0 })); },
      strip: { ...dot(388, 457, 5), text: at(640, 465, 22, 484, "m") },
      small: { bar: i => [c(i)[0] - 80, c(i)[1] - 80, 160, 160], draw: (f, k) => { const s = P.st; lit_(() => K.dial(...c(0), 80, { n: 8, sub: 1, v: f })); P.st = s + P.st.slice(s.length).replaceAll("#FF5A1F", k); },
        name: i => at(c(i)[0], c(i)[1] + 105, 24, 196, "m", { c: C.label }), value: i => at(c(i)[0], c(i)[1] + 58, 26, 130, "m") },
      hero: { bar: [448, 58, 384, 384], draw: (f, k) => { lit_(() => K.dial(640, 250, 192, { n: 8, v: f })); P.st = P.st.replaceAll("#FF5A1F", k); },
        name: at(640, 316, 24, 180, "m", { c: C.label }), value: at(640, 372, 62, 200, "m"), unit: wordAt(640, 402, 24, 90, "m", C.dim) },
    });
  },
  async MLaunch(X) {
    const cx = 640, cy = 218, r = 164;
    await launchParts(X, {
      fixed() { head("Launch", ""); hub(cx, cy, r); for (let i = 0; i < 60; i++) bg(seg(cx, cy, r - (i % 5 ? 20 : 30), r - 9, -90 + i * 6, i % 5 ? 1.5 : 3, i % 5 ? "#8E8A83" : "#F6F3EE"));
        t(cx, cy + 58, "seconds", 22, C.dim, 500, "m"); tile(24, 58, 200, 320); tile(836, 58, 420, 320); runNames(864, 212, 46, 26);
        LIGHTS.forEach((s, i) => bg(circ(66, 100 + i * 78, 21, "#232327", 'stroke="#38383D" stroke-width="2"'))); },
      lights: { box: [24, 58, 200, 320], draw(i, s, on) { const y = 100 + i * 78; if (on) st(circ(66, y, 21, [C.amber, C.text, C.green, C.red][i])); t(104, y + 9, s, 28, on ? C.text : C.dim, 600); } },
      bar: { box: [cx - r, cy - r, 2 * r, 2 * r], colours: [C.text, C.green, C.amber, C.red], draw: (f, c) => st(f > .99 ? circ(cx, cy, r - 12, "none", `stroke="${c}" stroke-width="6"`) : arc(cx, cy, r - 12, -90, -90 + 360 * f, 6, c) + seg(cx, cy, r - 38, r - 6, -90 + 360 * f, 6, "#FF5A1F")) },
      unit: wordAt(1136, 150, 28, 90, "l", C.dim), word: wordAt(864, 146, 26, 120, "l", null, 600),
      time: at(cx, cy + 22, 66, 210, "m"), speed: at(1120, 150, 90, 170, "r"), run: runs(1230, 212, 46, 28, 180),
      split: at(350, 146, 28, 236, "m"), peak: at(350, 224, 28, 236, "m"), gap: at(350, 302, 34, 220, "m"), tiles: [24, 394, 1232, 62],
    });
  },
  async MShift(X) {
    const D = K.dial.bind(K), S0 = { n: 1, sub: 1 }, E0 = { n: 8, red: 6500 / 8000, short: 1 }, cx = 1068, cy = 262;
    await shiftParts(X, {
      moves: true,
      fixed() { head("Shift", ""); behind(() => D(212, 262, 172, { ...S0, v: 0 })); behind(() => D(640, 258, 208, { ...E0, v: 0, lab: [0, 1, 2, 3, 4, 5, 6, 7, 8], lz: 32 }));
        t(640, 424, "rpm", 22, C.dim, 500, "m"); hub(cx, cy, 172); for (let i = 0; i < 10; i++) bg(circ(...pt(cx, cy, 140, 162 + i * 24), 13, "#232327", 'stroke="#38383D"')); t(cx, 334, "rpm", 24, C.dim, 500, "m"); },
      half: { box: () => [430, 48, 420, 420], draw: (h, n) => lit_(() => D(640, 258, 208, { ...E0, v: (16 * h + n) / 32 })) },
      scale: { box: [38, 88, 348, 348], draw: f => lit_(() => D(212, 262, 172, { ...S0, v: f })) },
      lights: { box: [cx - 160, cy - 160, 320, 320], draw(n) { for (let i = 0; i < 10; i++) if (n > 12 || i < Math.round(n * 10 / 12)) st(circ(...pt(cx, cy, 140, 162 + i * 24), 13, n > 12 ? C.red : i < 4 ? C.green : i < 7 ? C.amber : C.red)); } },
      mark: { box: [cx - 95, 238, 190, 72], draw: rpm => L(cx, 296, rpm, { w: 500, z: 66, c: C.text, a: "m" }) },
      word: { box: [cx - 95, 184, 190, 54], draw: k => t(cx, 226, { gear: "Shift at", nodata: "No data", shift: "Shift" }[k], k === "shift" ? 44 : 28, k === "shift" ? C.red : C.label, 600, "m") },
      gear: { box: [570, 180, 140, 144], draw: (s, bad) => L(640, 304, s, { w: 600, z: 150, c: bad ? C.red : C.text, a: "m" }) },
      number: { speed: 212, rpm: 640, y: 394, z: 50, w: 600, c: C.text },
      legend: { box: [38, 88, 348, 348], draw(u) { const top = u === "mph" ? 160 : 260, big = u === "mph" ? 20 : 40;
        for (let v = 0; v <= top; v += 10) { const a = 150 + 240 * v / top, b = v % big === 0; st(seg(212, 262, b ? 136 : 150, 163, a, b ? 3 : 1.5, b ? "#F6F3EE" : "#8E8A83")); if (b) { const [x, y] = pt(212, 262, 114, a); t(x, y + 7, v, 20, C.text, 500, "m"); } }
        t(212, 422, u, 22, C.dim, 500, "m"); } },
    });
  },
};
