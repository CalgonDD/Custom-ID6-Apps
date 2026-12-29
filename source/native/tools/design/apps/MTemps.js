// MTemps in a design kit's look (the Clean design: pages.js MTemps). What the app sends (src/mtemps.cpp):
//   65        the page: 58150 °C, 58151 °F (the same: the unit is in the reading), 58152 third row "Differential"
//   60-62     each row's bar, 58100 + step 0-20: 0-14 up to the target, 15-19 warm, 20 too hot (shared by the rows)
//   70-72 79 / 73-75 82 / 76-78 85   the reading's four cells: 58700 + g whole, 58720 + g half a cell right;
//             g 0-9, 10 '-', 11 blank, 12 °C, 13 °F (centred as one group by the app)
//   88-90     the target next to each row's mark: 58740 + (t - 30) / 5 in °C, 58760 + ... in °F, t = 30-120
//   54        rev guide: 58160 none, 58161 2500 RPM, 58162 3500 RPM
//   53        the status line (text)
// The app sends progress steps, not degrees, so the target mark sits at a fixed place on the bar (35 of 50 steps)
// and the steps fill toward it; the design drew the mark at the target's place on a 0-150° scale.
DESIGN_APPS.MTemps = async X => {
  const Y = [58, 174, 290], BX = 300, BW = 680, N = 50, MARK = 35, WARN = 45;
  const sx = s => BX + BW * s / N;
  const backdrop = third => {
    head("Temps", "");
    Y.forEach((y, i) => {
      tile(24, y, 1232, 106);
      L(48, y + 46, ["Engine oil", "Coolant", third][i], { w: 600, z: 30, c: C.text });
      bar(BX, y + 45, BW, 16, N, 0, C.cyan, 4);
      bg(R(Math.round(sx(MARK)) - 1, y + 35, 2, 36, C.text) + R(sx(MARK), y + 69, sx(WARN) - sx(MARK), 2, C.green) +
         R(sx(WARN), y + 69, BX + BW - sx(WARN), 2, C.red));
    });
    foot(410);
  };
  const full = [0, 0, 1280, 480];
  await X.picture(58150, full, () => backdrop("Gearbox"), "page");
  await X.picture(58151, full, () => backdrop("Gearbox"), "page");
  await X.picture(58152, full, () => backdrop("Differential"), "page");
  X.comp(65, full, 58150);

  // Bars: the word under the name and the lit steps, drawn on the first row and shown on all three.
  const barBox = y => [46, y + 38, 934, 50];
  for (let s = 0; s <= 20; s++) {
    const [lit, c, word] = s === 0 ? [0, C.cyan, ""] : s <= 6 ? [Math.round(s * MARK / 14), C.cyan, "Cold"]
      : s <= 14 ? [Math.round(s * MARK / 14), C.amber, "Warming up"] : s <= 19 ? [MARK + (s - 15) * 2 + 1, C.green, "Warm"]
      : [N, C.red, "Too hot"];
    if (!lit && !word) { X.blank(58100 + s); continue; }
    await X.picture(58100 + s, barBox(Y[0]), () => {
      bar(BX, Y[0] + 45, BW, 16, N, lit, c, 4);
      if (word) L(48, Y[0] + 78, word, { w: 500, z: 22, c });
    });
  }
  Y.forEach((y, i) => X.comp(60 + i, barBox(y), 58100));

  // The reading: four overlapping cells two wide, the value in the design's big figures and the unit small and raised.
  const CW = 44, X0 = 1056, cellBox = (y, k) => [X0 + k * CW, y + 14, 2 * CW, 80];
  const glyphText = ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "-", "", "°C", "°F"];
  for (const [base, shift] of [[58700, 0], [58720, CW / 2]]) {
    for (let g = 0; g < glyphText.length; g++) {
      if (!glyphText[g]) { X.blank(base + g); continue; }
      const [x0, y0] = cellBox(Y[0], 0);
      await X.picture(base + g, cellBox(Y[0], 0), () => g >= 12
        ? L(x0 + shift + 4, y0 + 36, glyphText[g], { w: 500, z: 28, c: C.dim })
        : L(x0 + shift + CW / 2, y0 + 63, glyphText[g], { w: 500, z: 72, c: C.text, a: "m" }));
    }
  }
  const cells = [[70, 71, 72, 79], [73, 74, 75, 82], [76, 77, 78, 85]], cellDefaults = [58730, 58730, 58732, 58731];
  Y.forEach((y, i) => cells[i].forEach((m, k) => X.comp(m, cellBox(y, k), cellDefaults[k])));

  // The target over each row's mark: "Warm from 85°" (°F: "Warm from 185°").
  const targetBox = y => [Math.round(sx(MARK)) - 130, y + 8, 260, 26];
  for (let k = 0; k <= 18; k++) {
    const c = 30 + 5 * k, f = Math.floor((c * 9 + 2) / 5) + 32;
    for (const [id, t] of [[58740 + k, c], [58760 + k, f]])
      await X.picture(id, targetBox(Y[0]), () => L(sx(MARK), Y[0] + 27, `Warm from ${t}°`, { w: 500, z: 18, c: C.label, a: "m" }));
  }
  [58751, 58749, 58742].forEach((d, i) => X.comp(88 + i, targetBox(Y[i]), d));

  // Rev guide on the right of the status line, and the status line itself.
  const guideBox = [880, 418, 356, 32];
  X.blank(58160);
  for (const [id, rpm] of [[58161, 2500], [58162, 3500]])
    await X.picture(id, guideBox, () => L(1232, 442, `Warm-up guide  ${rpm} RPM`, { w: 500, z: 24, c: C.amber, a: "r" }));
  X.comp(54, guideBox, 58160);
  X.text(53, { x: 48, y: 442, w: 500, z: 24, c: C.text, a: "l" }, 820);
};
