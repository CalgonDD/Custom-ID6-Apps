// Light Grid: light trails on a dark grid. MBoost's trails run straight, because all eight share their pictures.
const DX = 422, part = (p, a, b) => along([...along(p, b)].reverse(), (b - a) / b);   // the piece of a path from a to b (0..1)
const DESIGN_LOOK = {
  async MTemps(X) {
    const X0 = 218, Y = 206, h = i => hexp(X0 + i * DX, Y, 142), m = along(h(0), WARM).pop(), A = Math.atan2(m[1] - Y, m[0] - X0) * 180 / Math.PI, q = Math.hypot(m[0] - X0, m[1] - Y);
    const mark = i => seg(X0 + i * DX, Y, q - 14, q + 14, A, 4, "#FFFFFF"), l = pt(X0, Y, q + 46, A);
    await tempsParts(X, {
      fixed() { head("Temps", ""); for (let i = 0; i < 3; i++) bg(shape(h(i), "#020C10") + line(h(i), "#07242C", 16) + mark(i)); },
      names: s3 => ["Engine oil", "Coolant", s3].forEach((s, i) => t(X0 + i * DX, 388, s, 30, C.text, 600, "m")),
      step: { box: i => [X0 - 160 + i * DX, 40, 320, 394], draw(s, f, word) { const c = s <= 6 ? C.cyan : s <= 14 ? C.amber : s <= 19 ? C.green : "#FF3B30"; if (s) st(lit(along(h(0), s / 20), c, 9)); st(mark(0)); L(X0, 422, word, { w: 500, z: 26, c, a: "m" }); } },
      number: { x: i => X0 + i * DX, y: Y + 30, z: 84, w: 600, c: C.text, uz: 26, uc: C.dim },
      warm: { box: i => [Math.round(l[0]) - 36 + i * DX, Math.round(l[1]) - 16, 72, 36], draw: v => L(l[0], l[1] + 8, v + "°", { w: 500, z: 22, c: C.label, a: "m" }) },
      guide: guideAt(1256, 462, 24, 440), status: at(24, 462, 24, 640),
    });
  },
  async MBoost(X) {
    const c = i => [i % 2 ? 876 : 24, 112 + (i >> 1) * 88], H = hexp(640, 238, 166), row = ([x, y]) => [[x, y], [x + 380, y]];
    await boostParts(X, {
      palette: { 0: C.amber, 1: "#5B9BFF", 3: C.cyan, 7: "#FF3B30", 8: C.cyan },
      fixed() { head("Boost", ""); bg(shape(H, "#020C10") + line(H, "#07242C", 16)); for (let i = 0; i < 8; i++) { const [x, y] = c(i); bg(line(i % 2 ? [[x + 380, y], [x, y], [x - 40, y + (238 - y) * .3], [x - 60, y + (238 - y) * .3]] : [[x, y], [x + 380, y], [x + 420, y + (238 - y) * .3], [x + 440, y + (238 - y) * .3]], "#0B3540", 5)); } },
      strip: { ...dot(340, 447, 6), text: at(640, 455, 22, 560, "m") },
      small: { bar: i => [c(i)[0] - 10, c(i)[1] - 12, 400, 24], draw(f, k) { const p = along(row(c(0)), f), e = p[p.length - 1]; st(lit(p, k, 3) + circ(e[0], e[1], 6, "#FFFFFF")); },
        name: i => at(c(i)[0], c(i)[1] - 18, 25, 176, "l", { c: C.label }), value: i => at(c(i)[0] + 380, c(i)[1] - 16, 39, 224, "r", { w: 600 }) },
      hero: { bar: [460, 40, 360, 396], draw: (f, k) => st(lit(along(H, f), k, 9)),
        name: at(640, 172, 28, 210, "m", { c: C.label }), value: at(640, 268, 74, 264, "m", { w: 600 }), unit: wordAt(640, 322, 32, 110, "m", C.cyan) },
    });
  },
  async MLaunch(X) {
    const chev = (i, c, o) => line([[24 + i * 26.4, 306], [36 + i * 26.4, 317], [24 + i * 26.4, 328]], c, 4, `stroke-opacity="${o}"`);
    const flag = (i, on, c) => { const p = cut(24 + i * 208, 58, 196, 50, 14); return shape(p, on ? mix("#03161C", c, .3) : "#03161C") + (on ? line(p, c, 8, 'stroke-opacity=".24"') : "") + line(p, on ? c : "#0F5566", on ? 2.5 : 1.5); };
    await launchParts(X, {
      fixed() { head("Launch", ""); for (let i = 0; i < 4; i++) bg(flag(i)); t(774, 280, "s", 42, C.dim); for (let i = 0; i < 31; i++) bg(chev(i, C.cyan, .16)); tile(864, 58, 392, 322); runNames(888, 208, 47, 26); },
      lights: { box: [16, 50, 836, 66], draw(i, s, on) { if (on) st(flag(i, 1, [C.amber, C.cyan, C.green, "#FF3B30"][i])); t(122 + i * 208, 93, s, 28, on ? "#FFFFFF" : C.dim, 600, "m"); } },
      bar: { box: [20, 300, 830, 34], colours: [C.cyan, C.green, C.amber, "#FF3B30"], draw: (f, c) => { const n = Math.round(31 * f); for (let i = 0; i < n; i++) st(chev(i, c, (.4 + .6 * i / 30).toFixed(2))); } },
      mode: wordAt(24, 150, 28, 290, "l", C.label), word: wordAt(842, 150, 28, 220, "r", null, 600), unit: wordAt(1150, 148, 26, 92, "l", C.dim),
      time: at(760, 280, 158, 640, "r", { w: 600 }), speed: at(1136, 148, 84, 240, "r", { w: 600 }), run: runs(1234, 208, 47, 28, 180),
      split: at(24, 370, 26, 260), peak: at(430, 370, 26, 260, "m"), gap: at(842, 370, 26, 170, "r"), tiles: [24, 396, 1232, 60],
    });
  },
  async MShift(X) {
    const p = [[26, 454], [26, 116], [78, 64], [1202, 64], [1254, 116], [1254, 454]], h = hexp(640, 286, 150);
    await shiftParts(X, {
      fixed() { head("Shift", ""); bg(line(p, "#07242C", 16)); for (let i = 1; i < 8; i++) { const [x, y] = along(p, i / 8).pop(); t(...(x < 60 ? [x + 34, y + 8] : x > 1220 ? [x - 34, y + 8] : [x, y + 42]), i, 24, i > 6 ? C.red : C.label, 600, "m"); }
        bg(shape(h, "#020C10") + line(h, "#0F5566", 2)); t(280, 208, "Speed", 28, C.label, 500, "m"); t(1000, 208, "Engine", 28, C.label, 500, "m"); t(1000, 376, "rpm", 30, C.dim, 500, "m"); },
      half: { box: i => [640 * i, 36, 640, 444], draw: (i, n) => st(lit(i ? part(p, .48, .5 + n / 32) : along(p, n / 32), C.cyan, 11)) },
      mark: { box: [900, 40, 380, 260], draw(v) { const f = v / 8000, m = along(p, f).pop(), b = along(p, f - .002).pop(), k = 20 / Math.hypot(m[0] - b[0], m[1] - b[1]), dx = -(m[1] - b[1]) * k, dy = (m[0] - b[0]) * k; st(line([[m[0] - dx, m[1] - dy], [m[0] + dx, m[1] + dy]], "#FFFFFF", 4)); L(1140, 146, "Shift " + v, { w: 500, z: 22, c: C.label, a: "r" }); } },
      gear: { box: [490, 116, 300, 340], draw(g, bad) { const c = bad ? C.red : C.cyan; st(lit(h, c, 4)); L(640, 366, g, { w: 600, z: 176, c: bad ? C.red : C.text, a: "m" }); } },
      word: { box: [560, 184, 160, 40], draw: k => t(640, 212, { gear: "Gear", nodata: "No data", shift: "SHIFT" }[k], 26, k === "shift" ? C.red : C.label, 600, "m") },
      number: { speed: 280, rpm: 1000, y: 326, z: 124, w: 600, c: C.text }, legend: wordAt(280, 376, 30, 120, "m", C.dim),
    });
  },
};
