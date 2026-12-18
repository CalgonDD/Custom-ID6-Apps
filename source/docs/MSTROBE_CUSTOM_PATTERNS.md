# MStrobe: making your own pattern

This guide covers everything that can go into an MStrobe pattern today (2026-11-18). It says what each
lamp is, how timing works, how to write a pattern down, and the dos and don'ts. The code it describes
is in `native/src/mstrobe_worker.c`.

## The short version

- **Two kinds of pattern.** MStrobe can drive lamps in two ways, and one pattern uses one of them.
  - **Lamp functions:** both sides together, and the lighting module switches the lamp off itself.
  - **Single outputs:** one side at a time, and MStrobe has to switch the lamp off again.
- **How to make one:** write it as a table using the template at the bottom of this guide and send it
  to me. I add it to the app as a new OPTION button. A new pattern can't be loaded into the car without
  a rebuild yet.
- **Track or private ground only.** Flashing lights like these aren't road legal.

---

## Engine A: lamp functions (both sides together)

The patterns that use this are Front, Rear, Both and Insane (buttons 1–4).

- **How it works:** MStrobe asks the front lighting module (FEM) to run a lamp *function* for a set
  time. The request is `2E D5 42 00 <function> 00 <time in 10 ms>`. The FEM switches the lamp on, then
  off by itself when the time runs out. If MStrobe stops halfway, the lamp still goes off on its own.
  That makes this the safer engine.
- **Pulse:** how long the lamp stays lit. It is 160 ms today. Any value from 10 ms to 2.55 s works, in
  10 ms steps.
- **Step:** one beat of the pattern. It lasts 500 ms from its start, or 250 ms if marked *quick*. A
  step can name several lamps, or none for a pause.
- **Lamps in the same step:** they are sent one after another, so they start a few tens of
  milliseconds apart.

### Functions you can use

| Code | Lamp | Sides | Status on your car |
| --- | --- | --- | --- |
| `0x01` | Position / parking lights (front and tail) | both | **working** (Position) |
| `0x05` | High beam | both | **working** (High) |
| `0x08` | Front fog | both | **working** (Fog) |
| `0x0F` | Reversing lights | both | **working** (Reverse) |
| `0x0C` | Brake lights | both | listed by the FEM, not tried by MStrobe yet |
| `0x0D` | Brake force display / emergency stop flash | both | listed, not tried |
| `0x0E` | Rear fog | one lamp on most cars | listed, not tried |
| `0x04` | Daytime running lights (angel eyes) | both | listed, not tried |
| `0x06` / `0x07` | Indicator left / right | **per side** | listed, not tried |
| `0x10` / `0x11` | Parking light left / right | **per side** | listed, not tried |
| `0x09` / `0x0A` | Cornering light left / right | per side | listed, not tried; may not be fitted |
| `0x12` | Hazard lights | both | listed, not tried |
| `0x03` | Dipped beam | both | wears xenon bulbs, see the don'ts |
| `0x13` | Interior lights | — | listed, not tried |

- **"Listed, not tried":** the FEM's own description file (`fem_20.prg`) names these functions, but
  none of them has been run on your car.
- **How a new one gets tried:** the first time we use one, we test it parked, on its own, before it
  goes into a pattern. If the car refuses one, the app says "not supported" and skips that lamp for the
  rest of the run.

---

## Engine B: single outputs (one side at a time)

The patterns that use this are Wig-wag, Side chase, Police, UK Covert X and Rear wig-wag (OPTION menu).

- **How it works:** MStrobe switches one physical lamp output on, with `2F 45 01 03 <output> 01`. It
  waits, switches it off with `2F 45 01 03 <output> 00`, then waits again before the next step. At the
  end it switches every output off and hands control back to the car (`2F 45 01 00`).
- **The key difference from Engine A: the car does not time these.** An output stays on until MStrobe
  switches it off. That's why every pattern ends with an "all off".
- **A step:** up to **2 outputs** lit together, for an **on time**, followed by a **gap** with
  everything off. The whole list of steps repeats a set number of times.

### Outputs you can use (car-confirmed on 2026-11-18)

| Output | Lamp |
| --- | --- |
| `0x12` | High beam **left** (the bi-xenon flap) |
| `0x13` | High beam **right** |
| `0x0D` | Front indicator **left** |
| `0x0E` | Front indicator **right** |
| `0x10` | Mirror indicator **left** |
| `0x11` | Mirror indicator **right** |

These outputs did nothing visible on your car: `0x07` and `0x08` (high beam lamp outputs) and `0x06`.

### Rear outputs (rear module, car-confirmed 2026-11-18)

These belong to the rear lighting module at address `0x72`, not the front one. They can go in the
same pattern as front outputs, in the same step or in different steps. MStrobe sends each lamp to the
right module itself.

| Output | Lamp |
| --- | --- |
| `0x18` | Brake light **left** |
| `0x19` | Brake light **right** |
| `0x20` | Rear indicator **left** |
| `0x21` | Rear indicator **right** |
| `0x1E` | Reversing light **left** |
| `0x1F` | Reversing light **right** |

- **How you write them:** in the template, use the name ("Brake light left") or the code. The rear
  codes don't clash with the front ones.
- **Command format:** the rear module takes a different one from the front: `2E 45 01 <output> <0|1>`
  instead of `2F 45 01 03 <output> <0|1>`. MStrobe handles that for you.
- **Proven so far:** the rear lamps have only run in the 1-second rear lamp test and in the Rear
  wig-wag pattern. How fast they can flash is still unproven.
- **Listed but not tried:** the rear module also has tail lights (`0x14`–`0x17`), brake force
  display (`0x1A`/`0x1B`), rear fog (`0x1C`/`0x1D`), the plate light (`0x22`) and the centre brake
  light (`0x23`). None of these has been run on the car.

### Timings that are proven to work

| Pattern | On | Gap | Repeats |
| --- | --- | --- | --- |
| Wig-wag | 250 ms | 80 ms | 8 |
| Side chase | 400 ms | 150 ms | 6 |
| Police | 150 ms | 60 ms | 10 |
| UK Covert X (yours) | 120 ms | 50 / 60 ms | 10 |
| Rear wig-wag (brake lights L/R, not run on the car yet) | 250 ms | 80 ms | 8 |
| Custom: Wig-wag + Side chase, front and rear together (not run on the car yet) | each part keeps its own timing | | |

- **UK Covert X is the fastest tested so far:** 120 ms on, 50 ms off.
- **Each switch is one request to the car.** It takes a few tens of milliseconds, a bit more over MOST
  (no OBD plugged in). Much shorter times than Police's may blur together or come out uneven.

---

## Dos

- **Do** try a new pattern parked first, and watch it from outside the car.
- **Do** keep each run short, around 5–15 seconds. The existing patterns run 3–10 s.
- **Do** use the high beam flap, indicators, fog, position and reversing lights freely. They're made to
  switch often.
- **Do** keep the engine running, or at least the ignition on with a healthy battery, for longer
  sessions.
- **Do** use Stop if anything looks wrong. With single outputs, Stop still switches everything off.
- **Do** say which engine you want if a pattern mixes "both sides" lamps with "one side" lamps. A
  pattern runs on one engine at the moment.

## Don'ts

- **Flashing the dipped beam (`0x03`, or outputs `0x01`/`0x02`) is allowed, but a bad idea on xenons.** Xenon bulbs are damaged by
  rapid on/off, and they take seconds to come back to full brightness. The high beam on your car is a
  flap in front of the same bulb, so flashing *that* is fine.
- **Don't use outputs not in the confirmed table.** An unknown output can be something other than a
  lamp, or a lamp with nothing fitted, and we can't see what it does from the app.
- **Don't** go below about 100 ms on or 50 ms gap for single outputs until a test shows it stays even.
- **Don't** put more than 2 outputs in one step. The engine allows 2 at the moment. More is possible,
  but each extra one adds delay.
- **Don't** run patterns for minutes at a time. Nothing has shown a problem, but it hasn't been tested.
  The lighting module may log a fault if it decides a lamp is being controlled oddly. If a warning shows
  on the dash, stop and send me a pull.
- **Don't** use it on public roads. Reversing lights or flashing high beams while driving can dazzle
  or confuse other drivers.

---

## Template: write your pattern like this

Send me the filled-in table. One row is one step.

```
Name:            (what the OPTION button should say)
Engine:          A (both sides, functions)  or  B (one side, outputs)
Repeats:         (B only: how many times the whole list runs)

Step | Lamps (codes or names)          | On / pulse ms | Gap / step ms
-----+---------------------------------+---------------+--------------
1    | High beam left                  | 200           | 80
2    | High beam right                 | 200           | 80
3    | Indicator front left + mirror L | 300           | 100
...
```

- **For Engine A, the columns mean:** the pulse (how long each lamp stays lit) and the step length
  (when the next step starts). A step with no lamps is a pause.
- **For Engine B, they mean:** how long the lamps stay on, and the gap with everything off before the
  next step.
- **Names are fine.** "High beam left" or `0x12` both work.

### Example: "Double tap" (Engine B)

Each high beam flashes twice quickly, then the other side does the same.

```
Step | Lamps            | On  | Gap
1    | High beam left   | 120 | 60
2    | High beam left   | 120 | 250
3    | High beam right  | 120 | 60
4    | High beam right  | 120 | 250
Repeats: 6
```

## What I do with it

- **Engine B:** the pattern becomes one line in `side_patterns[]` in `mstrobe_worker.c`.
- **Engine A:** it becomes a row in `patterns[]`.
- **The button:** it gets a new OPTION button in `MStrobe.xml` and `mstrobe.cpp`.
- **Tests:** a host test checks that every lamp the pattern switches on is switched off again,
  including after Stop.
- **Delivery:** a new installer.
