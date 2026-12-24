// Studio and Chrome (owner approved 2026-12-22, Previews/Looks_Studio_Chrome_2026-12-22): one layout of rings for both.
// The design's own ring parts (looks3.js RING: k = the look's colours and shapes, dial = a ring with marks, ring = a
// plain one) draw what stays; ringLit draws the lit part alone, from f0 to f1 of the sweep, for the app's pictures.
function ringDesign(look) {
  const { k, dial, ring } = LOOKS[look].RING;
  const ringLit = (cx, cy, r, f0, f1, o, c) => {
    for (let i = 0; i <= o.n; i++) { const v = i / o.n, big = i % o.m === 0; if (v > f1 || v < f0 || !f1 || (f0 && v === f0)) continue;
      st(seg(cx, cy, r - (big ? 24 : 13), r - 7, ang(v), big ? 3 : 2, v >= (o.red ?? 2) ? C.red : c || k.tickOn)); }
    if (f1 > f0) st(k.arc(cx, cy, r - 1, ang(f0), ang(f1), c || k.lit));
  };
  return {
    async MTemps(X) {
      const XS = [222, 640, 1058], Y = 226;
      await tempsParts(X, {
        fixed() { head("Temps", ""); XS.forEach(x => behind(() => ring(x, Y, 142, 0, undefined, WARM))); },
        names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(XS[i], Y + 66, s, 20, C.label, 500, "m")),
        step: { box: i => [XS[i] - 160, Y - 160, 320, 360], draw(s, f, word) { if (!s) return; const c = s <= 6 ? k.cold : s >= 20 ? C.red : k.lit;
          st(k.arc(XS[0], Y, 141, ang(0), ang(s / 20), c)); L(XS[0], 414, word, { w: 500, z: 24, c, a: "m" }); } },
        number: { x: i => XS[i], y: Y + 22, z: 84, w: 500, c: C.text, uz: 22, uc: C.dim },
        warm: { box: i => [XS[i] + 103, Y - 123, 72, 32], draw: v => { const [x, y] = pt(XS[0], Y, 172, ang(WARM)); L(x, y + 7, v + "°", { w: 500, z: 20, c: C.dim, a: "m" }); } },
        guide: guideAt(1240, 462, 22, 420), status: at(40, 462, 22, 520),
      });
    },
    async MBoost(X) {
      const pos = i => [i % 2 ? 900 : 40, 96 + (i >> 1) * 92], D = { n: 35, m: 5 };
      await boostParts(X, {
        palette: { 0: k.lit, 1: k.cold, 3: k.lit, 7: C.red, 8: C.amber },
        fixed() { head("Boost", ""); behind(() => dial(640, 248, 178, 0, D)); for (let i = 0; i < 8; i++) bg(R(pos(i)[0], pos(i)[1] + 58, 340, 2, C.line2)); },
        strip: { ...dot(392, 455, 5), text: at(640, 462, 22, 480, "m", { c: C.label }) },
        small: { bar: i => [pos(i)[0], pos(i)[1] + 57, 340, 4], draw: (f, c) => st(R(40, 154, Math.round(340 * f), 2, c)),
          name: i => at(pos(i)[0], pos(i)[1], 20, 230, "l", { c: C.label }), value: i => at(pos(i)[0], pos(i)[1] + 44, 40, 340) },
        hero: { bar: [444, 52, 392, 392], draw: (f, c) => ringLit(640, 248, 178, 0, f, D, c),
          name: at(640, 160, 22, 200, "m", { c: C.label }), value: at(640, 290, 100, 290, "m"), unit: wordAt(640, 338, 28, 100, "m", C.cyan) },
      });
    },
    async MShift(X) {   // speed ring, rev dial with the gear inside, engine ring with the shift point marked on it
      const D = { n: NK * 6, m: 6, red: RED / TOP };
      await shiftParts(X, {
        fixed() { head("Shift", ""); behind(() => ring(222, 236, 132, 0)); t(222, 172, "SPEED", 20, C.label, 500, "m");
          behind(() => dial(640, 240, 178, 0, D)); behind(() => ring(1058, 236, 132, 0)); t(1058, 172, "ENGINE", 20, C.label, 500, "m"); t(1058, 312, "rpm", 24, C.dim, 500, "m");
          for (let i = 0; i <= NK; i++) { const [x, y] = pt(640, 240, 218, ang(i / NK)); if (y < 440) t(x, y + 8, i, 20, i * 1000 >= RED ? C.red : C.dim, 500, "m"); } },
        half: { box: () => [444, 44, 764, 392], draw(h, n) { const f0 = h / 2, f1 = (16 * h + n) / 32; ringLit(640, 240, 178, f0, f1, D); if (f1 > f0) st(k.arc(1058, 236, 131, ang(f0), ang(f1), k.lit)); } },
        scale: { box: [72, 86, 300, 300], draw: f => { if (f) st(k.arc(222, 236, 131, ang(0), ang(f), k.lit)); } },
        // shift now: the red end of the dial lights up (the word, the gear and the engine speed turn red by themselves)
        lights: { box: [444, 44, 392, 392], draw(n) { if (n > 12) ringLit(640, 240, 178, D.red, 1, { ...D, red: 0 }, C.red); } },
        mark: { box: [540, 96, 670, 270], draw(rpm) { L(640, 352, "SHIFT AT " + rpm, { w: 500, z: 20, c: C.dim, a: "m" }); st(seg(1058, 236, 118, 142, ang(rpm / TOP), 3, k.tickOn)); } },
        word: { box: [540, 118, 200, 34], draw: w => t(640, 142, { gear: "GEAR", nodata: "NO DATA", shift: "SHIFT NOW" }[w], 22, w === "shift" ? C.red : C.label, 500, "m") },
        gear: { box: [565, 186, 150, 132], draw: (g, bad) => L(640, 302, g, { w: 500, z: 150, c: bad ? C.red : C.text, a: "m" }) },
        number: { speed: 222, rpm: 1058, y: 266, z: 74, w: 500, c: C.text }, legend: wordAt(222, 312, 24, 90, "m", C.dim),
      });
    },
  };
}
