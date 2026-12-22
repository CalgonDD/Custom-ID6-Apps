// MLaunch in a design kit's look (the Clean design: pages2.js MLaunch). What the app sends (src/mlaunch.cpp,
// src/dash_models_MLaunch.h from tools/make_mlaunch_fullscreen.py):
//   760 page 58700        761 state bar 58702 + colour (not in this look: all blank)
//   762 start lights 58710 + off / waiting / ready / go / abort
//   763 progress bar 58800 + 32 * colour (white, green, gold, red) + steps 0-31
//   764 unit 58720 mph / 58721 km/h      765 mode name 58730 + mode      766 state word 58740 + word
//   767 grey "0.00" after an abort 58750      770-773 mode tiles 58760 + 8 * set + 2 * place + chosen
//   780-783 knob ring 58780 (58701 none)
//   texts 790 time, 791 time gold, 792 speed, 793-796 best / last / previous / third ("4.62 s" or "--"),
//         797 split ("0-30 1.92 s"), 798 peak ("PEAK 63 MPH"), 799 / 800 gap green / red ("-0.12 s")
DESIGN_APPS.MLaunch = async X => {
  const MODES = ["0-60 mph", "60-130 mph", "0-100 km/h", "100-200 km/h", "0-100 mph", "100-200 mph", "0-60 km/h", "0-200 km/h"];
  const SETS = [[0, 4, 1, 5], [6, 2, 7, 3]];
  const WORDS = [["Waiting", C.amber], ["Ready", C.text], ["Running", C.green], ["Done", C.text], ["New best", C.amber],
    ["Aborted", C.red], ["No data", C.dim]];
  const BARC = ["#C3CCD8", C.green, C.amber, C.red];
  const STEPS = 31, BAR = [260, 270, 572, 14];
  const TW = Math.round((1232 - 36) / 4), tileBox = k => [24 + k * (TW + 12), 390, TW, 66];
  const full = [0, 0, 1280, 480];

  await X.picture(58700, full, () => {
    head("Launch", "");
    tile(24, 58, 200, 316); tile(236, 58, 620, 316); tile(868, 58, 388, 316);
    t(774, 236, "s", 36, C.dim);
    bg(R(892, 176, 340, 1, C.line2));
    ["Best", "Last", "Previous", "Third"].forEach((s, i) => t(892, 216 + i * 44, s, 24, C.label));
  }, "page");
  X.comp(760, full, 58700);
  X.blank(58701);
  for (let i = 0; i < 5; i++) X.blank(58702 + i);
  X.comp(761, [0, 44, 1280, 3], 58701);

  const treeBox = [24, 58, 200, 316];
  const lights = [["Wait", C.amber], ["Ready", C.text], ["Go", C.green], ["Abort", C.red]];
  const lit = [-1, 0, 1, 2, 3];
  for (let n = 0; n < 5; n++)
    await X.picture(58710 + n, treeBox, () => lights.forEach(([s, c], i) => {
      const y = 100 + i * 77, on = i === lit[n];
      st(`<circle cx="64" cy="${y}" r="18" fill="${on ? c : C.off}" stroke="${on ? c : C.line2}"/>`);
      t(98, y + 9, s, 26, on ? C.text : C.dim, 600);
    }));
  X.comp(762, treeBox, 58710);

  for (let c = 0; c < 4; c++)
    for (let s = 0; s <= STEPS; s++)
      await X.picture(58800 + 32 * c + s, BAR, () => bar(...BAR, STEPS, s, BARC[c], 4));
  X.comp(763, BAR, 58800);

  const unitBox = [1160, 124, 90, 36];
  await X.picture(58720, unitBox, () => t(1164, 152, "mph", 28, C.dim));
  await X.picture(58721, unitBox, () => t(1164, 152, "km/h", 28, C.dim));
  X.comp(764, unitBox, 58720);
  const modeBox = [258, 70, 300, 32];
  for (let m = 0; m < 8; m++) await X.picture(58730 + m, modeBox, () => t(260, 94, MODES[m], 24, C.label));
  X.comp(765, modeBox, 58730);
  const wordBox = [600, 70, 234, 32];
  for (let w = 0; w < WORDS.length; w++) await X.picture(58740 + w, wordBox, () => t(832, 94, WORDS[w][0], 24, WORDS[w][1], 600, "r"));
  X.comp(766, wordBox, 58746);
  const timeBox = [300, 110, 462, 134];
  await X.picture(58750, timeBox, () => t(760, 236, "0.00", 150, C.dim, 500, "r"));
  X.comp(767, timeBox, 58701);

  for (let set = 0; set < 2; set++)
    for (let k = 0; k < 4; k++)
      for (const on of [0, 1])
        await X.picture(58760 + 8 * set + 2 * k + on, tileBox(k), () => B(...tileBox(k), MODES[SETS[set][k]], { on: !!on, z: 24 }), "page");
  const pad = 12, ringBox = k => { const [x, y, w, h] = tileBox(k); return [x - pad, y - pad, w + 2 * pad, h + 2 * pad]; };
  await X.picture(58780, ringBox(0), () => ring(...tileBox(0)));
  for (let k = 0; k < 4; k++) { X.comp(770 + k, tileBox(k), 58760 + 2 * k); X.comp(780 + k, ringBox(k), 58701); }

  X.text(790, { x: 760, y: 236, w: 500, z: 150, c: C.text, a: "r" }, 462);
  X.text(791, { x: 760, y: 236, w: 500, z: 150, c: C.amber, a: "r" }, 462);
  X.text(792, { x: 1150, y: 152, w: 500, z: 92, c: C.text, a: "r" }, 252);
  for (let i = 0; i < 4; i++)
    X.text(793 + i, { x: 1232, y: 216 + i * 44, w: 600, z: 26, c: i ? C.text : C.amber, a: "r" }, 154);
  X.text(797, { x: 260, y: 342, w: 500, z: 26, c: C.text, a: "l" }, 190);
  X.text(798, { x: 546, y: 342, w: 500, z: 26, c: C.text, a: "m" }, 200);
  X.text(799, { x: 832, y: 342, w: 500, z: 26, c: C.green, a: "r" }, 174);
  X.text(800, { x: 832, y: 342, w: 500, z: 26, c: C.red, a: "r" }, 174);
};
