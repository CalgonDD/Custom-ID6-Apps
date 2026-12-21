// Track: solid colour blocks (Previews/Looks_for_everyone_2026-12-21). Differences from the drawing, because of what
// the apps send: MTemps' unit stands beside the number, MBoost's units are part of the small values, the line on top
// of each Boost block is its bar, MLaunch's progress bar is the line on top of the time, and MShift's rev bars are
// 32 steps of 250 RPM.
const BLACK = "#000000", WHITE = "#FFFFFF";
const DESIGN_LOOK = {
  async MTemps(X) {
    const x = i => 24 + i * 416, w = 400;
    await tempsParts(X, {
      fixed: () => head("Temps", ""),
      names: third => ["Engine oil", "Coolant", third].forEach((s, i) => L(x(i) + 20, 102, s, { w: 600, z: 42, c: BLACK })),
      step: {
        box: i => [x(i), 54, w, 356],
        draw(s, f, word) {
          st(R(x(0), 54, w, 356, !s ? "#8E939C" : s <= 6 ? C.cold : s <= 14 ? C.amber : s <= 19 ? C.green : C.red));
          st(R(x(0) + 20, 362, w - 40, 30, BLACK, 'opacity=".25"') + (s ? R(x(0) + 20, 362, Math.round((w - 40) * f), 30, BLACK) : ""));
          if (word) L(x(0) + 20, 342, word, { w: 600, z: 38, c: BLACK });
        },
      },
      number: { x: i => x(i) + w / 2, y: 284, z: 180, w: 600, c: BLACK, uz: 44, uc: BLACK },
      warm: { box: i => [x(i) + 180, 312, 202, 38], draw: t => L(x(0) + w - 18, 342, `warm at ${t}°`, { w: 600, z: 28, c: BLACK, a: "r" }) },
      guide: { box: [760, 420, 500, 48], draw: rpm => L(1256, 456, `Warm-up guide  ${rpm} RPM`, { w: 600, z: 32, c: C.amber, a: "r" }) },
      status: { x: 24, y: 456, w: 600, z: 32, c: C.text, a: "l", width: 720 },
    });
  },

  async MBoost(X) {
    const cell = i => i < 4 ? [652 + (i % 2) * 308, 54 + (i >> 1) * 124, 296, 116] : [24 + (i - 4) * 311, 306, 299, 108];
    const line = (x, y, w, f, c) => st(R(x, y, Math.round(w * f), 7, c));
    await boostParts(X, {
      palette: { 0: C.amber, 1: C.cold, 3: WHITE, 7: C.red, 8: C.amber },
      fixed() {
        head("Boost", "");
        tile(24, 54, 616, 240); bg(R(24, 54, 616, 7, "#3A3D42"));
        for (let i = 0; i < 8; i++) { const [x, y, w, h] = cell(i); tile(x, y, w, h); bg(R(x, y, w, 7, "#3A3D42")); }
      },
      strip: { box: [24, 424, 1232, 44], draw: bad => st(R(24, 424, 1232, 44, bad ? C.red : "#16191D")),
        text: { x: 640, y: 456, w: 600, z: 32, c: C.green, a: "m", width: 1200 }, alert: WHITE },
      small: {
        bar: i => [cell(i)[0], cell(i)[1], 296, 7],
        draw: (f, c) => line(cell(0)[0], cell(0)[1], 296, f, c),
        name: i => ({ x: cell(i)[0] + 14, y: cell(i)[1] + 38, w: 600, z: 28, c: C.label, a: "l", width: 270 }),
        value: i => ({ x: cell(i)[0] + cell(i)[2] - 12, y: cell(i)[1] + cell(i)[3] - 13, w: 600, z: 64, c: C.text, a: "r", width: 282 }),
      },
      hero: {
        bar: [24, 54, 616, 7], draw: (f, c) => line(24, 54, 616, f, c),
        name: { x: 44, y: 104, w: 600, z: 38, c: C.text, a: "l", width: 440 },
        value: { x: 620, y: 268, w: 600, z: 210, c: C.text, a: "r", width: 590 },
        unit: { box: [500, 66, 126, 50], draw: s => L(620, 104, s, { w: 500, z: 34, c: C.dim, a: "r" }) },
      },
    });
  },

  async MLaunch(X) {
    await launchParts(X, {
      fixed() {
        head("Launch", "");
        for (let i = 0; i < 4; i++) bg(R(24 + i * 187, 54, 175, 48, "#1E2023"));
        tile(24, 114, 736, 264); bg(R(24, 114, 736, 8, "#3A3D42"));
        t(712, 304, "s", 44, C.dim);
        tile(772, 54, 484, 150); t(792, 94, "Speed", 32, C.label, 600);
        ["Best", "Last", "Previous", "Third"].forEach((s, i) => { const y = 216 + i * 41; bg(R(772, y, 484, 38, i % 2 ? "#101113" : "#1E2023")); t(792, y + 29, s, 28, C.label, 600); });
      },
      lights: { box: [24, 54, 736, 48], draw(i, s, on) {
        const x = 24 + i * 187;
        if (on) st(R(x, 54, 175, 48, [C.amber, WHITE, C.green, C.red][i]));
        t(x + 87, 90, s, 34, on ? BLACK : C.dim, 600, "m");
      } },
      bar: { box: [24, 114, 736, 8], colours: [WHITE, C.green, C.amber, C.red], draw: (f, c) => st(R(24, 114, Math.round(736 * f), 8, c)) },
      unit: { box: [1166, 150, 88, 48], draw: s => t(1170, 186, s, 32, C.dim) },
      word: { box: [790, 140, 150, 52], draw: (s, c) => t(792, 180, s, 34, c, 600) },
      time: { x: 700, y: 304, z: 240, w: 600, a: "r", width: 660 },
      speed: { x: 1158, y: 184, z: 138, w: 600, c: C.text, a: "r", width: 240 },
      run: i => ({ x: 1236, y: 246 + i * 41, z: 32, w: 600, c: i ? C.text : C.amber, a: "r", width: 200 }),
      split: { x: 44, y: 358, z: 32, w: 600, c: C.text, a: "l", width: 230 },
      peak: { x: 400, y: 358, z: 32, w: 600, c: C.text, a: "m", width: 240 },
      gap: { x: 740, y: 358, z: 32, w: 600, a: "r", width: 200 },
      tiles: [24, 394, 1232, 66],
    });
  },

  async MShift(X) {
    const N = 32, sw = 1237 / N, bx = i => Math.round(24 + i * sw), H = i => Math.round(26 + 84 * Math.pow(i / (N - 1), 1.6));
    const rev = (i, c, put) => put(R(bx(i), 172 - H(i), bx(i + 1) - bx(i) - 5, H(i), c));
    await shiftParts(X, {
      fixed() {
        head("Shift", "");
        for (let i = 0; i < N; i++) rev(i, C.off, bg);
        tile(24, 184, 464, 282); tile(792, 184, 464, 282);
        t(44, 226, "Speed", 32, C.label, 600); t(812, 226, "Engine", 32, C.label, 600); t(1236, 226, "rpm", 32, C.dim, 500, "r");
      },
      half: { box: h => [bx(16 * h), 60, bx(16 * h + 16) - bx(16 * h), 112], draw(h, n) {
        for (let i = 16 * h; i < 16 * h + n; i++) rev(i, i * 250 >= 6500 ? C.red : i * 250 >= 5000 ? C.amber : WHITE, st);
      } },
      mark: { box: [760, 28, 400, 148], draw(rpm) {
        const x = 24 + rpm / 250 * sw;
        st(R(Math.round(x) - 4, 60, 3, 116, WHITE)); t(x - 2, 54, `Shift ${rpm}`, 24, C.text, 600, "m");
      } },
      gear: { box: [500, 184, 280, 282], draw(s, warn) {
        st(R(500, 184, 280, 282, warn ? C.red : C.amber)); L(640, 446, s, { w: 600, z: 270, c: warn ? WHITE : BLACK, a: "m" });
      } },
      word: { box: [500, 188, 280, 50], draw: k => t(640, 228, { gear: "Gear", nodata: "No data", shift: "SHIFT" }[k], 40, k === "shift" ? WHITE : BLACK, 600, "m") },
      number: { speed: 256, rpm: 1024, y: 432, z: 206, w: 600, c: C.text },
      legend: { box: [370, 190, 104, 48], draw: s => t(468, 226, s, 32, C.dim, 500, "r") },
    });
  },
};
