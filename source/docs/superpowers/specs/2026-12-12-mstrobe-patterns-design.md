# MStrobe: 40 patterns, more lamps and cars, and the M2 Competition picture (design, 2026-12-12)

## Intent

MStrobe plays exterior light patterns on the car. The owner wants it to do much more: as many patterns as possible
(our own ideas, not anyone else's), more of each car's lamps, more cars, and the M2 Competition as a car picture
choice. Everything must work over the cable (HSFZ) and over MOST.

## Goals

- **40 patterns:** the 10 MStrobe has today, kept, plus 30 new ones approved on 2026-12-12 (list below).
- **A patterns page** (layout A, approved with previews in `D:\BMW APP DEV\Previews\MStrobe_patterns_2026-12-12`).
- **More lamps:** DRLs, angel eyes, side markers, design lights, parking lights, fogs per side, the rear module's
  lamps, and the LED headlight modules.
- **More cars:** FRM3 cars (F10/F11/F07, F06/F12/F13, F25/F26) per the owner's answer below, the BDC G11 family
  (G11/G12, G30/G31/G32, G01/G02) handled safely as a BDC, and LED-headlight cars detected and logged.
- **M2 Competition** as an installer car-picture choice.

## Non-goals

- A speed setting. Each pattern has its own timing. Offered as a later idea, not asked for.
- The car's own built-in welcome/goodbye animations.
- Interior, roof and 2021+ rear-module lamps (ID7+ cars only).
- Non-BMW cars and E-series cars.
- An engine-running (13.5 V) check. MStrobe's Park/speed gates are off by the owner's choice (2026-11-18) and stay
  off.

## Anti-goals

- **Copying a third-party app.** `Boring_Lights_Shows.md` and `New Lights_Command_Reference.md` were read for
  general ideas and command bytes only. None of their show names, sequences, timings or code goes into MStrobe. The
  30 new patterns are our own, as approved.
- **Dipped beam pulsed or switched on, on any car** (owner rule, 2026-12-09, xenon ballasts):
  - FEM/BDC: D542 code 0x03 and outputs 0x01/0x02.
  - FRM3: D542 code 0x01, and its dipped-beam per-side outputs.
  - The all-outputs id 0xFE is never used to switch on.
  - The reference's "hand all back" (`2F 45 01 00 FE`) is **not** used; outputs are handed back one by one (BDC G11:
    `2F 45 01 00 <id> 00`).
- **Leaving a lamp on.** Every "on" is followed by its "off", even on Stop, SIGTERM, a refused request or a lost link,
  and control is always handed back. This is the existing rule.
- **A pattern that stalls the page or iDrive.** All car work stays in `mstrobe-qnx`; the page uses the existing
  full-screen program.
- **Breaking the 10 existing patterns or the car-tested F22 behaviour:**
  - high beam on the bi-xenon flaps 0x12/0x13;
  - REM rear with `2E 45 01`;
  - the issue 20 BDC high-beam handling.

## Constraints learnt from earlier work

- **Proven on the owner's F22 (family A):**
  - FEM `2F 45 01 03 <id> <0|1>` and the hand-back `2F 45 01 00`.
  - REM `2E 45 01 <id> <0|1>`; the REM refuses `2F` with NRC 31.
  - D542 timed functions.
  - 120 ms on / 50 ms off is the fastest timing proven.
- **Families** are found by reads every run, as now: A FEM+REM, B BDC, D FRM3, U none.
  - This design adds **C: BDC G11**. It is told apart from B by its `22 F1 50` index (`bdc_g11`) or by answering a
    G-only id.
- **Fitted lamps:** `22 4500` reports them. FF means not fitted or faulty, and that lamp is skipped. No answer
  means "try it", as now.
- **MOST:** every lamp switch is one request through the MOST tunnel. Proven over MOST so far: FEM 0x40, REM 0x72
  and the patterns. Not proven over MOST: the LED modules 0x41-0x44, and timings below 120/50.
- **The freeze rule:** only the worker talks to the car, and the plugin only draws.

## Approaches considered

- **A. Patterns page (chosen).** The main page keeps the car and five tiles: FRONT, UK COVERT, CUSTOM, PATTERNS,
  STOP. PATTERNS opens a page with 6 category tabs down the left, a 3x3 grid of that tab's patterns, and Back and
  STOP. Picking a pattern returns to the car page and plays it there.
- B. A paged row under the car (Previous/Next through 40 patterns). Not chosen: too many knob turns.

REAR leaves the main page and lives in the Classic tab (shown in the approved preview).

## The patterns

Ids keep 0-9 as today. The new ones are 10-39, in this table's order. The Category column is the tab.

| Id | Name | Category | What it does (approved descriptions) |
|---|---|---|---|
| 0 | Front | Classic | as today |
| 1 | Rear | Classic | as today |
| 2 | Both | Classic | as today (no button until now) |
| 3 | Insane | Classic | as today (no button until now) |
| 9 | Custom | Classic | as today |
| 4 | Wig-wag | Emergency | as today |
| 5 | Side chase | Emergency | as today |
| 6 | Police | Emergency | as today |
| 7 | UK Covert X | Emergency | as today |
| 8 | Rear wig-wag | Emergency | as today |
| 10 | Four Four Two | Quick | Left side ×4 fast, right side ×4, both ×2 |
| 11 | SOS | Quick | ··· ——— ··· in Morse on high beams and brakes |
| 12 | Countdown | Quick | 3 flashes, 2, 1, then everything held on |
| 13 | Flashbulb | Quick | Single lamps pop at random places with random gaps |
| 14 | Storm Front | Quick | Long dark, a burst of 1–3 whole-car flashes, then the fogs "rumble" |
| 15 | Shift Lights | Quick | Lamps build outside-in like a rev bar, flash at redline; four gears, each faster |
| 16 | Overrun | Quick | A long brake "lift", then random short crackles on the rear lamps |
| 17 | Turbo Spool | Quick | Angel eyes pulse slow to fast, then all off and one sharp high-beam "blow-off" |
| 18 | Grid Walk | Moving | One lamp walks once round the car and back, each held long enough to see |
| 19 | Pendulum | Moving | A pair swings left to right, slowing at each end |
| 20 | Ripple | Moving | From the angel eyes outward to the mirrors, then the rear corners; each stays lit, then all off at once |
| 21 | Bounce | Moving | A high beam "drops" with shorter and shorter gaps, rolls to the other side, bounces again |
| 22 | Typewriter | Moving | Rear lamps tick across one at a time, a "ding" on the third brake light, a fast sweep back |
| 23 | Racing Line | Moving | Left indicator (turn-in), left cornering (apex), right high beam (exit); then mirrored |
| 24 | Lighthouse | Moving | One light circles the car slowly, a bright high-beam flash each time it passes the front |
| 25 | Firefly | Calm | Soft random single blinks on side markers, angel eyes and tails, never two at once |
| 26 | Candlelight | Calm | The tails flicker unevenly like candles |
| 27 | Rolling Thunder | Calm | Front and rear fogs pulse in slow-fast-slow waves |
| 28 | Lights Out | Calm | Five lamp groups come on one per second, hold, then all out together |
| 29 | Pit Lane | Calm | A slow, steady indicator walk, then an all-on burst for the "pit exit" |
| 30 | Paddock Wink | Calm | Angel eyes up, DRLs on, then one left high-beam wink |
| 31 | Good Morning | Calm | Lamps wake from the back to the front, then a "stretch" on both high beams |
| 32 | Goodnight | Calm | Lamps go out one by one front to back until the last tail goes out |
| 33 | Copycat | Play | The front plays a random 3–5 beat rhythm; the rear copies it exactly |
| 34 | Tennis Rally | Play | A "ball" between diagonal corners, speeding up until a "miss" (long dark) |
| 35 | Park Sonar | Play | The brake lights "beep" like parking sensors: slow, faster, solid |
| 36 | Sector Splits | Play | Front, sides and rear blink once each, then a double flash for "fastest lap" |
| 37 | Morse Badge | Play | The car's badge in Morse on high beams and brakes, from the installer car choice |
| 38 | Birthday | Play | The rhythm of "Happy Birthday" (public-domain song; rhythm only) |
| 39 | Disco Ball | Play | Random pairs of lamps flicker all round the car |

Rules for every pattern:
- **Length:** a pattern plays for about 6–20 s and then ends. Stop ends any pattern at once.
- **Random patterns** (Flashbulb, Storm Front, Overrun, Firefly, Candlelight, Copycat, Disco Ball) use a new seed on
  every play.
- **Morse Badge** reads the installer car choice from a file the installer writes (see "Left to the builder"). If
  there's no file, it uses "M".
- **Timing floor:** no step shorter than 50 ms on and 40 ms dark. The proven fastest is 120/50, and the speed of
  MOST is not yet measured.
- **Unknown lamp:** a pattern using a lamp the car doesn't have uses that role's fallback (below). If a role has no
  lamp at all, the step is skipped. A pattern left with nothing to show plays anyway, with what the car has.
- **FRM3 per-side:** patterns that need left/right separately run on FRM3 only through its per-side outputs (below).
  Until those are confirmed on a car, MStrobe marks them "not car-tested" in its log but still plays them.

## Lamp roles (the new pattern engine)

Patterns are written with **roles**, not module ids. Each family maps a role to its outputs, with a fallback chain.
The existing patterns 4-9 are rewritten in roles and must send **exactly the same requests** as today on family A.
That is a test.

| Role (L/R where marked) | Family A/B front (2F 45 01) | Family A rear (REM 2E 45 01) / B, C rear (2F 45 01) | Fallback |
|---|---|---|---|
| High beam L/R | BIX 12/13; FL 07/08 when no flap (LED) | — | LED module (below), then angel eyes |
| Front indicator L/R | 0D/0E | — | mirror indicator |
| Mirror indicator L/R | 10/11 | — | front indicator |
| DRL L/R | 03/04 | — | angel eyes, then side light |
| Angel eyes L/R | 30/31 | — | DRL |
| Front side light L/R | 05/06 | — | DRL |
| Side marker L/R | 32/33 | — | side light |
| Design light L/R | 34/35 | — | DRL |
| Front parking light L/R | 09/0A | — | side light |
| Front fog L/R | 0B/0C | — | D542 fog (both) |
| Tail L/R | — | 14/15 | boot-lid tail |
| Boot-lid tail L/R | — | 16/17 | tail |
| Brake L/R | — | 18/19 | brake-force light |
| Brake-force light L/R | — | 1A/1B | brake |
| Rear fog L/R | — | 1C/1D | — |
| Reverse L/R | — | 1E/1F | — |
| Rear indicator L/R | — | 20/21 | — |
| Number plate | — | 22 | — |
| Third brake light | — | 23 | brake L+R |
| Cornering L/R | D542 09/0A (timed) | — | front fog L/R |
| Whole-car group functions | D542 01 position, 04 DRL, 05 high, 08 fog, 0C brake, 0E rear fog, 0F reverse, 12 hazards (timed by the module, 10 ms steps) | | |

Sources:
- Family A ids are car-proven for 0D/0E/10/11/12/13 and the REM 18/19/20/21/1E/1F. The rest come from BMW's
  `fem_20`/`rem_20` tables (`lighting_control_ids/LIGHTING_CONTROL_IDS.md`) and the command reference. Not
  car-tested.
- **Family C (BDC G11):** the same `2F 45 01 03` form at 0x40 and the same rear ids. Its hand-back is
  `2F 45 01 00 <id> 00` per output. It also has LED headlight channels 0x27–0x2F: these are not used as roles in
  v1, but they are logged by the fitted-lamp read.
- **Family D (FRM3, 0x72):** on `2F 01 <id> 03 64`, off `2F 01 <id> 03 00`, hand-back `2F 01 <id> 00`. Its ids come
  from the research's FRM3 table (`frm3_tables.txt`). High beam per side is 0x0B/0x0C, which are the cornering lamps
  on xenon cars.
  - **Trap from the research:** FRM3 0x01 is **dipped beam** and FEM 0x03 is dipped beam. Each family has its own
    forbidden list.
  - Not car-tested.

### LED headlight modules (new; not car-tested; see "Calls made after the builder check")

- Detected per run with reads only: FLM02 `22 D7 A7` at 0x43/0x44, TMS `22 DF 0B` at 0x41/0x42.
- **FLM02:** on `2E D6 DC 00 <fn> 01`, off `2E D6 DC 00 <fn> 00`. Functions: 0F high, 33 DRL, 35 side light,
  34 cornering, 49 front indicator. **Never 05 (low).**
  - The module times "on" in whole seconds, so every "on" is ended early by its "off". The worker treats it like an
    untimed output: on → off, always.
- **TMS:** `2E DF 0B <channel> 01` / `00` for channels 06 side marker, 07 accent, 09/0A DRL parts.
- They're used only as the fallback for high beam / DRL / side marker when the FEM/BDC output is missing or reads
  FF in `22 4500`.
  - **Why only a fallback:** the reference notes FEM outputs often do nothing visible on factory-LED cars, but there
    is no read that says "did nothing".
  - **Car-test follow-up:** if a tester reports dark LED high beams, a per-car switch "use LED modules" can follow.
    That's not in v1.
- FLE02 (`31 01 30 00` routine) is not used in v1: it's a routine with currents, too risky without a car.

## Pages

- **Main page (100):** car picture and lamp layers as today. Tiles FRONT (0), UK COVERT (7), CUSTOM (9),
  PATTERNS, STOP. The OPTION menu is unchanged (Track mode, high beam test, rear test).
- **Patterns page (new):** as the approved preview.
  - 6 tabs: CLASSIC, EMERGENCY, QUICK, MOVING, CALM, PLAY. The open tab has an orange outline and the knob has the
    blue ring.
  - A 3×3 grid of that tab's patterns, then Back and STOP.
  - Picking a pattern starts it and returns to page 100 so the lamp layers show it.
  - The page opens on the last tab used.
- **Lamp layers:** each pattern drives the 16 car-picture layers for the lamps it lights.
  - Today's layers: high beam L/R, front indicators, mirror indicators, fog, angel eyes, brake L/R, rear indicators,
    reverse L/R, tail, reverse both.
  - Roles with no layer of their own light the nearest one: DRL/side/marker/design → angel eyes; plate/third brake →
    tail; rear fog → brake.

## M2 Competition picture

- The owner's drawing is saved as `native/art/mstrobe_cars/M2_Competition.webp`, 1344×756, laid out like the other
  six.
- Add it to `tools/mstrobe_cars.py` `CHOICES` and `CARS`, with the lamp coordinates measured as for the others.
- Add it to `web/app.js` `MSTROBE_CARS`.
- The installer's picture choice and its tests cover it.
- Its previews go to the owner before release, as for the other six on 2026-12-09.

## Tests (host)

- **Every pattern, for each family:** A, B, C, D, A with LED modules, and a car missing most optional lamps.
  - Run over the HSFZ fake **and** the fake MOST tunnel.
  - Checks:
    - the requests stay within that family's allowed ids;
    - no dipped-beam id or code, and no 0xFE "on";
    - every "on" has its "off";
    - control is handed back the family's way;
    - the pattern ends within its length.
- **Existing patterns 0-9:** the request sequence on family A is byte-identical to today's build.
- **Stop and SIGTERM:** both in the middle of a pattern turn everything off and hand back.
- **A refused request** ends the pattern cleanly, as today.
- **Random patterns** are deterministic with a fixed seed in tests.
- **Page test:**
  - the main page's tiles;
  - the patterns page tabs, grid and knob order;
  - picking a pattern returns to page 100 and starts it;
  - presses while a pattern starts are handled as today.
- **Generator asserts:** no two screen items on one model (the issue 13 lesson).

## Car test (owner, before release)

- On the F22, cable and then no cable (MOST):
  - each tab's patterns;
  - Stop in the middle of one;
  - a pull diagnostics afterwards.
- Watch for lamps that stay on or patterns that look smeared over MOST.
- Families B, C and D, and the LED modules, are first tested by GitHub users. MStrobe's log records the family and
  every refusal.

## Calls made after the builder check (2026-12-12)

- **Follow the working app's commands (owner, 2026-12-12: "Can we not follow what the lighting info I attached is
  like? as thats from a working app").** `New Lights_Command_Reference.md` comes from an app that works on cars, so its
  command bytes are used where BMW's files were unclear. Its show designs are still not copied.
- **FRM3 per-side: enabled, using BMW's `ID` column.** Every FRM3 id the working app uses matches the `ID` column of
  BMW's `LAMPEN_AUSGANG` table (`frm3_tables.txt`): dipped left `04`, the F12/F13 second indicator outputs `36`/`37`,
  puddle lights `22`. So that column is the one. In it, dipped beam is **0x04/0x05**, and both are forbidden to switch
  on. The DIAINDEX column, where 0x02/0x03 would be dipped, is not used. Bytes as the working app: on
  `2F 01 <id> 03 64`, off `2F 01 <id> 03 00`, hand back `2F 01 <id> 00`, each with the `10 03` / tester present /
  `10 01` session the reference describes. FRM3 role ids: high beam L/R (halogen) or cornering (xenon) 0B/0C, both
  bi-xenon flaps 0D, front indicators 1C/1D (+36/37 on F12/F13), DRL/position 13/14, side markers 17/18, front fogs
  11/12, tails inner 00/01 and outer 02/03, brakes 06/08, centre brake 07, rear fogs 0F/10, reverse 15/16, rear
  indicators 1A/1B, plate 0E. Not car-tested on an FRM3 car by us.
- **LED headlight modules: switched as the working app does.** FLM02 (detect `22 D7 A7` at 0x43/0x44): on
  `2E D6 DC 00 <fn> 01`, off `2E D6 DC 00 <fn> 00`; functions 0F high, 33 DRL, 35 side light, 34 cornering, 49 front
  indicator; **never 05 (low)**. TMS (detect `22 DF 0B` at 0x41/0x42): `2E DF 0B <channel> 01` / `00`, channels 06
  side marker, 07 accent, 09/0A DRL parts. Both get `10 03` first and `10 01` at the end. Every "on" is followed by its
  "off" (both modules also time themselves out within seconds). They stay the **fallback** for high beam / DRL / side
  marker, as in the role table. Not car-tested by us.
- **A refused optional lamp falls back, it does not end the pattern.** A `7F .. 31` (not supported) or `7F .. 12`
  on a role's output marks that output "not fitted" for the rest of the run, and the role's fallback is used.
  Any other refusal, or a lost link, still ends the pattern cleanly (everything off, hand back). This is how the
  timed D542 path already behaves.
- **No separate family C.** No `22 F1 50` index for the G11 body module is known, and detection stays reads-only.
  BDC cars (B, including G11/G30/G01) keep today's family B handling, including the issue 20 high-beam fix. At the end
  of a pattern a BDC car gets **both** hand-back forms: the per-output `2F 45 01 00 <id> 00` for each output used,
  then today's `2F 45 01 00`. The form a module doesn't use is refused as a wrong length and does no harm. On BDC cars
  a `22 4500` byte is only trusted for ids below 0x10, because the G11 order differs from there up. Above that,
  "try it" plus the fallback rule above applies.
- **The patterns page is its own iDrive page.** Opening it stops a running pattern, as leaving page 100 does today.
  Picking a pattern goes back to page 100 and starts it there.

## Left to the builder

- Each new pattern's exact steps and timings, within its approved description and the rules above.
- Tile artwork for the patterns page, in the approved style, and its model, action and place numbers.
  - The existing ids stay the same.
  - Use the generator's guards.
- How the installer records the car choice for Morse Badge: a one-line file next to MStrobe's other data that
  survives a reinstall, like MService's settings.
- Worker argument for pattern ids 10-39. Today it takes one digit, so it needs a two-digit form; 0-9 keep their
  meaning.
