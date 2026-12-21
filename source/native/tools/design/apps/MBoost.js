// MBoost in a design kit's look (the Clean design: pages.js MBoost). What the app sends (src/mboost.cpp):
//   69        the page (56300)            68   status strip: 55500 normal, 58399 alert (the status text turns red)
//   370-377 / 300-307   the eight small tiles' names and values (value text includes its unit: "102 °C")
//   320-327   their bars: 55000 + palette * 16 + step 1-16 (55000 = none); Range palettes 0 orange, 1 blue,
//             3 silver, 7 red         330-337 / 338   round dials: not offered any more, always 58400 (nothing)
//   378 / 308 the tall tile's name and number     362  its unit: 55450 + k (psi bar kPa deg °C °F % V rpm km/h mph
//             g/s L/h), 58400 none    328  its bar: 56100 + palette * 16 + step (palette 8: the blue-to-red
//             gradient)               361  its arc beside the number: not in this look (always drawn as nothing)
//   119       the status line
//   400-447   "Last 20 seconds" of the tall tile, oldest first: 57000 nothing, 57001-57020 the column's height
// Slots 0-3 are the left column, 4-7 the right (the app's top / bottom rows).
DESIGN_APPS.MBoost = async X => {
  const PAL = { 0: C.amber, 1: C.cyan, 3: "#C3CCD8", 7: C.red };
  const GRAD = ["#2F6FD6", "#2F6FD6", "#3D8BFF", "#3D8BFF", "#3D8BFF", "#AFC3D6", "#AFC3D6", "#C3CCD8", "#C3CCD8",
    "#C3CCD8", "#FFB25C", "#FFB25C", "#F28C00", "#F28C00", "#E4002B", "#E4002B"].map(c =>
    ({ "#2F6FD6": C.cyan, "#3D8BFF": C.cyan, "#AFC3D6": "#AFC3D6", "#C3CCD8": "#C3CCD8", "#FFB25C": "#FFB25C",
       "#F28C00": C.amber, "#E4002B": C.red })[c]);
  const slotTile = s => { const i = s < 4 ? s * 2 : (s - 4) * 2 + 1; return [i % 2 ? 890 : 516, 58 + (i >> 1) * 88]; };
  const SB = (x, y) => [x + 20, y + 68, 326, 6];           // small tile bar
  const HB = [48, 366, 432, 14];                          // the tall tile's bar
  const TR = [48, 268, 432, 78], COLS = 48, HIGH = 20;    // its last 20 seconds
  const graph = vals => trace(...TR, vals, HIGH, C.cyan);
  const backdrop = () => {
    head("Boost", "");
    tile(24, 58, 480, 346);
    L(48, 254, "Last 20 seconds", { w: 500, z: 20, c: C.label });
    graph(Array(COLS));                                   // no readings: only its lines
    bar(...HB, 44, 0, C.cyan, 3);
    for (let s = 0; s < 8; s++) { const [x, y] = slotTile(s); tile(x, y, 366, 82); bar(...SB(x, y), 16, 0, C.cyan, 2); }
  };
  const full = [0, 0, 1280, 480];
  await X.picture(56300, full, backdrop, "page");
  X.comp(69, full, 56300);

  // Status strip: green dot normally, red outline and dot on an alert.
  const stripBox = [24, 414, 1232, 48];
  await X.picture(55500, stripBox, () => { foot(414); st(`<circle cx="54" cy="438" r="6" fill="${C.green}"/>`); }, "page");
  await X.picture(58399, stripBox, () => {
    foot(414);
    st(R(24.5, 414.5, 1231, 47, "none", `rx="6" stroke="${C.red}" stroke-width="2"`) + `<circle cx="54" cy="438" r="6" fill="${C.red}"/>`);
  }, "page");
  X.comp(68, stripBox, 55500);
  X.text(119, { x: 72, y: 446, w: 500, z: 24, c: C.text, a: "l" }, 1150, { c: "#FF9C9A", model: 68, image: 58399 });

  // Small tiles: name, value (with its unit) and a thin bar along the bottom.
  const [x0, y0] = slotTile(0);
  X.blank(55000);
  X.blank(58400);
  for (const p of [0, 1, 3, 7])
    for (let step = 1; step <= 16; step++)
      await X.picture(55000 + p * 16 + step, SB(x0, y0), () => bar(...SB(x0, y0), 16, step, PAL[p], 2));
  for (let s = 0; s < 8; s++) {
    const [x, y] = slotTile(s);
    X.text(370 + s, { x: x + 20, y: y + 48, w: 500, z: 24, c: C.label, a: "l" }, 150);
    X.text(300 + s, { x: x + 346, y: y + 52, w: 500, z: 40, c: C.text, a: "r" }, 190);
    X.comp(320 + s, SB(x, y), 55000);
    X.comp(330 + s, [x, y, 1, 1], 58400);
  }

  // The tall tile: name, big number, unit picture and its bar.
  X.text(378, { x: 48, y: 94, w: 600, z: 28, c: C.text, a: "l" }, 430);
  X.text(308, { x: 330, y: 208, w: 500, z: 118, c: C.text, a: "r" }, 290);
  const units = ["psi", "bar", "kPa", "deg", "°C", "°F", "%", "V", "rpm", "km/h", "mph", "g/s", "L/h"];
  const unitBox = [344, 170, 150, 50];
  for (let k = 0; k < units.length; k++)
    await X.picture(55450 + k, unitBox, () => L(346, 208, units[k], { w: 500, z: 36, c: C.dim }));
  X.comp(362, unitBox, 58400);
  X.blank(56100);
  for (const p of [0, 1, 3, 7, 8])
    for (let step = 1; step <= 16; step++)
      await X.picture(56100 + p * 16 + step, HB, () => bar(...HB, 44, Math.round(step * 44 / 16),
        p === 8 ? i => GRAD[Math.min(15, Math.floor(i * 16 / 44))] : PAL[p], 3));
  X.comp(328, HB, 56100);
  X.blank(57000);
  for (let high = 1; high <= HIGH; high++)
    await X.picture(57000 + high, [TR[0], TR[1], 7, TR[3]], () => { const v = Array(COLS); v[0] = high / HIGH; graph(v); });
  for (let c = 0; c < COLS; c++) X.comp(400 + c, [Math.round(TR[0] + c * (TR[2] + 2) / COLS), TR[1], 7, TR[3]], 57000);
  X.blank(55300);
  for (const p of [0, 1, 3, 7, 8]) for (let step = 1; step <= 16; step++) X.blank(55300 + p * 16 + step);
  X.comp(361, [48, 112, 1, 1], 55300);
  X.comp(338, [48, 112, 1, 1], 58400);
};
