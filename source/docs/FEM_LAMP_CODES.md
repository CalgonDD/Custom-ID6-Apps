# Lighting module (FEM) lamp codes

## Source

BMW's own EDIABAS description of the F-series lighting module, `fem_20.prg`, on this PC under
`F:\BMW\BMW-master-tool\EDIABAS\Ecu\fem_20.prg` (2022-12-02, 3,130,488 bytes). A 2018 copy also exists in
ISTA 4.10 Rheingold. The file's text tables are XOR `0xF7`; they were decoded read-only on 2026-11-18.

The car's lighting module identity is F150 `0F16B0`, read 2026-11-18. That is the profile MStrobe was
written for.

The head unit (reachable over SSH) holds no lighting-module diagnostic description. PSdZData is
programming and coding data. `fem_20.prg` is the source.

## Job 0xD542 `LEUCHTEN_FUNKTION`: what MStrobe uses today

- **Description:** "Steuern der Lampenfunktion" (control a lamp *function*).
- **Services:** `2E` (write) and `22` (read).
- **Arguments:** `ELEMENT` (signed int, 2 bytes, from `TAB_LAMPEN_FUNKTION`), then `ZEIT` (signed int,
  2 bytes, in 10 ms units: 0 = off, up to 32767 = 327 s, "if allowed for the lamp").
- **Request:** `2E D5 42 <element hi> <element lo> <time hi> <time lo>`. The FEM switches the lamp off
  itself when the time runs out.

`TAB_LAMPEN_FUNKTION`:

| Code | German name | Lamp | In MStrobe |
| --- | --- | --- | --- |
| 0x00 | Keine Leuchte | none | |
| 0x01 | Standlicht | position light | yes (POSITION) |
| 0x02 | Standlicht ES | position light ES | |
| 0x03 | Abblendlicht | dipped beam | |
| 0x04 | Tagfahrlicht | daytime running lights | |
| 0x05 | Fernlicht | high beam | yes (HIGH) |
| 0x06 | Blinker links | indicator left | |
| 0x07 | Blinker rechts | indicator right | |
| 0x08 | Nebellicht vorne | front fog | yes (FOG) |
| 0x09 | Abbiegelicht vorne links | cornering light front left | |
| 0x0A | Abbiegelicht vorne rechts | cornering light front right | |
| 0x0C | Bremslicht | brake lights | |
| 0x0D | BFD / ESS | adaptive brake light / emergency stop signal | |
| 0x0E | Nebelschlusslicht | rear fog | |
| 0x0F | Rückfahrlicht | reversing lights | yes (REVERSE) |
| 0x10 | Parklicht links | parking light left | |
| 0x11 | Parklicht rechts | parking light right | |
| 0x12 | Warnblinken | hazard lights | |
| 0x13 | Innenbeleuchtung | interior lights | |

The car's own `22 D5 42` read on 2026-11-18 returned `62 D5 42 0001 0001 0000 ...`. Which function those
two non-zero words stand for is not decoded yet.

## Job 0x4501 `_STEUERN_LEUCHTENAUSGANG_DIGITAL`: one physical output, per side

- **Description:** "Ansteuerung eines spezifischen Lampenausgangs (ein/aus)" (switch one specific lamp
  output on or off).
- **Arguments:** `ELEMENT` (unsigned char, from `TAB_AUSGANG_LEUCHTEN`), then `AKTION` (unsigned char,
  0 = off, 1 = on).
- **Not timed.** A lamp stays on until it is switched off.
- **A development job:** the leading `_` and the `TAB_DEV_` table mark it so. It may need a development
  or extended session, and production software may refuse it.
- **Service: `2F` (input/output control), read from the file's own service column.** The first test build
  guessed `2E` (the decoder had dropped strings under 4 characters). The car answered NRC `0x31`
  (request out of range) on 2026-11-18, which matches: `45 01` isn't writable, only controllable.
- **Request:** `2F 45 01 03 <element> <0|1>` (`03` = short-term adjustment, the same pattern as the exhaust
  flap `2F 60 FD 03`). Control is handed back with `2F 45 01 00`.
- **Not yet confirmed on the car:** the `2F` form.

`TAB_AUSGANG_LEUCHTEN` (front outputs only; rear lamps are not in this table):

| Code | Name | Output | Code | Name | Output |
| --- | --- | --- | --- | --- | --- |
| 0x01 | AL_L | dipped beam left | 0x02 | AL_R | dipped beam right |
| 0x03 | TFL_L | daytime running left | 0x04 | TFL_R | daytime running right |
| 0x05 | SML_L | side marker left | 0x06 | SML_R | side marker right |
| 0x07 | FL_L | high beam left | 0x08 | FL_R | high beam right |
| 0x09 | POL_L | position light left | 0x0A | POL_R | position light right |
| 0x0B | NSW_L | front fog left | 0x0C | NSW_R | front fog right |
| 0x0D | FRA_V_L | front indicator left | 0x0E | FRA_V_R | front indicator right |
| 0x10 | FRA_Z_L | side repeater left | 0x11 | FRA_Z_R | side repeater right |
| 0x12 | BIX_L | bi-xenon shutter left | 0x13 | BIX_R | bi-xenon shutter right |
| 0x30 | TMS_LEUCHTRING_L | angel-eye ring left | 0x31 | TMS_LEUCHTRING_R | angel-eye ring right |
| 0x32 | TMS_SML_L | headlight-driver side marker left | 0x33 | TMS_SML_R | headlight-driver side marker right |
| 0x34 | TMS_DESIGN_L | headlight design light left | 0x35 | TMS_DESIGN_R | headlight design light right |
| 0x26 | WBL_LED | hazard switch LED | 0x27-0x2F | LCI_0-8 | (meaning unknown) |
| 0xFE | ALLE | all | | | |

The file also has a job that takes `TAB_SCHEINWERFER_AUSWAHL` (0x00 left headlight, 0x01 right, 0x02
both). Which job that is has not been identified yet.

## More from the job descriptions (2026-11-18)

- **`STEUERN_LEUCHTENAUSGANG_DIGITAL (0x4501)`:** takes ELEMENT (from `TAB_AUSGANG_LEUCHTEN`) and AKTION:
  - `0` = lamp off (short-term adjustment)
  - `1` = lamp on (short-term adjustment)
  - `0x40` = return control to the ECU
  - `0x80` = freeze the current state

  The exact byte order the compiled job sends is not visible in the strings.
- **First car test of `2F 45 01 03 07 01` / `… 08 01`:** every request was accepted (positive response),
  but no lamp lit. One explanation: the FEM read the `03` as the ELEMENT, which is `TFL_L`, the
  daytime-running light, probably already on.
- **`STATUS_LEUCHTENAUSGANG_DIGITAL (0x4500)`:** read `22 45 00`. It returns one byte per output (0 off,
  1 on, `0xFF` not fitted or faulty), in this order:
  `AL_L AL_R TFL_L TFL_R SML_L SML_R FL_L FL_R POL_L POL_R NSW_L NSW_R FRA_V_L FRA_V_R FRA_Z_L FRA_Z_R BIX_L
  BIX_R WBL_LED LCI_0…LCI_8 TMS_LEUCHTRING_L TMS_LEUCHTRING_R TMS_SML_L TMS_SML_R TMS_DESIGN_L TMS_DESIGN_R`.
  - MStrobe's identity pull prints it (OBD and MOST).
  - The high beam test logs it after each "on" (MOST-events.txt: `hb after FL_x on: … 4500=<hex>`).
- **The headlight driver modules (TMS) have their own jobs:**
  - `STEUERN_LED_AUSGAENGE_TMS`: IO control (`2F`); arguments TMS from `TAB_TMS_AUSWAHL`, LED from
    `TAB_TMS_LED_FUNCTIONS`.
  - `STATUS_LED_AUSGAENGE_TMS`: LED channels 0–7.
  - If this car's high beams are driven by the TMS, per-side control goes through these. Their DID and
    table contents are still to be decoded.

## Car results (2026-11-18): the element IS the table id; status byte N = output N

- **An earlier version of this section said the element was 0-based. That was wrong.** It had labelled
  the `22 45 00` bytes in the job's RESULT order, which is one position off.
- **How the status reply is indexed:** by output id. Byte N = output N; bytes 0 and 15 are `FF`
  because there is no id `0x00` or `0x0F`.
- **Proof (each step watched on the car):**
  - Element `0x10` lit the **left mirror indicator** and `0x11` the **right** one, which are
    `FRA_Z_L` / `FRA_Z_R` in the table above.
  - In every run, the status byte that went to 1 equals the element sent.
- **What this means:**
  - **`0x07`/`0x08` are the high beams `FL_L`/`FL_R`.** The module reports them on, but no light came
    on, even with the headlights on.
  - **`0x06` is `SML_R`,** the right side marker. Nothing visible, probably not fitted.
  - **No dipped-beam fault:** the earlier "`AL_L` = `FF`" was byte 0.
  - **Per-side outputs confirmed visible:** `FRA_Z_L` `0x10` and `FRA_Z_R` `0x11`.
  - **Still to try:** `BIX_L/R` `0x12`/`0x13` (bi-xenon flaps) and `FRA_V_L/R` `0x0D`/`0x0E`
    (front indicators).

## Car-confirmed per-side map for this F22 M240i (2026-11-18)

The six-step test was watched on the car. All of these work over OBD and over MOST, with `2F 45 01 03 <id> <0|1>`.

| Light | Left | Right |
| --- | --- | --- |
| High beam (bi-xenon flap) | `0x12` BIX_L | `0x13` BIX_R |
| Front indicator | `0x0D` FRA_V_L | `0x0E` FRA_V_R |
| Mirror indicator | `0x10` FRA_Z_L | `0x11` FRA_Z_R |

- **No visible effect:** `0x07`/`0x08` (FL_L/FL_R: a separate high-beam bulb, which this car doesn't have)
  and `0x06` (SML_R).
- **Timing:** 0x4501 is not timed by the FEM. Every "on" needs its "off", and control goes back with
  `2F 45 01 00`.

## Rear module (REM): per-side rear lamps (from `rem_20.prg`; brake, rear indicator and reverse L/R car-confirmed 2026-11-18)

- **The job:** the same `STEUERN_LEUCHTENAUSGANG_DIGITAL`, but on the rear module. Its own comment gives
  `2E 45 01 <id> 00/01` (write, not the FEM's `2F`).

| Rear light | Left | Right |
| --- | --- | --- |
| Tail light (wing) | `0x14` | `0x15` |
| Tail light (boot lid) | `0x16` | `0x17` |
| **Brake light** | **`0x18`** | **`0x19`** |
| Brake Force Display | `0x1A` | `0x1B` |
| Rear fog | `0x1C` | `0x1D` |
| Reversing light | `0x1E` | `0x1F` |
| Rear indicator | `0x20` | `0x21` |
| Plate light / centre brake light | `0x22` / `0x23` | |

- **Address: `0x72`.** It was found by the module scan (pull 2026-11-18 22:14). The REM's `22 F150` is
  `0F16C0`.
- **Status reply:** its `22 45 00` reply is 16 bytes in this order:
  - tail 1 L/R, tail 2 L/R
  - brake L/R, BFD L/R
  - rear fog L/R, reverse L/R
  - rear indicator L/R
  - plate light, centre brake light
- **What the car read:** `01 01 00 … 01 00`, which means tail 1 L/R on and the plate light on (the
  lights were on).
- **Control service (car-confirmed 2026-11-18):** `2E 45 01 <id> <0|1>`. The REM refuses `2F`
  (NRC 31), the opposite of the FEM. It works over MOST too.
- **Readback:** the REM's `22 45 00` doesn't show a lamp switched on this way. It stayed all `00`.
