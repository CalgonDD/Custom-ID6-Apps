# MHDLive V2 look — design (owner approved 2026-12-11)

Approved preview: `D:\BMW APP DEV\Previews\MHDLive_V2_2026-12-11\3_v2_active.png` (made by `mhd_v2_preview.py` there).

## Intent
Owners pick in the installer how MHDLive's full-screen page looks: **Classic** (today's tiles, the default) or **V2**
(the owner's three-column mock-up). One app, same worker, same buttons and files; only the pictures differ (owner
chose "option B").

## V2 page (1280x480)
- Top bar (line at y 52): left "works with" + the MHD Tuning logo (see-through) in private builds, plain "MHD LIVE" in
  the public build; centre the status line (rests on "VEHICLE CONTROLS"; messages and "Accepted by DME: ..." show there
  for 6 s as on Classic); right the live readings "14.2 V     OIL: 92°C     COOLANT: 88°C" (`--` when unread).
- Three cards: ENGINE MAPS (MAP 1-4), EXHAUST FLAP (OEM / FORCE OPEN / FORCE CLOSED), MAX COOLING (OFF / ON), each with
  the owner's illustration, no subtitles, no extra lines. The active option: orange outline, filled dot and an orange
  "ACTIVE" tag. The knob's highlight is Classic's blue ring, around the button.
- Public copy: the BMW roundel on the engine illustration is blurred; the MHD logo is never published.

## How
- `tools/make_mhd_v2.py` writes `plugin/mhdlive-v2/MHDLive.xml` (page 100's see-through knob buttons where the V2
  buttons are, in on-screen order) and `MHDLive_screen.pak` (private copy with the logo in `private/plugin/mhdlive-v2/`).
  Same model numbers as Classic (`src/mhd_view.h`); the pack is version 2 so the plugin can tell V2 apart.
- `src/mhd_view.h` / `mhd_screen.c`: text positions come from the pack when it has them (else Classic's); a second
  text (after a tab in "show") is drawn right-aligned for the readings; per-button rings (58140 + k) when the pack has
  them; `°` (0xB0) has a glyph.
- Worker `--status` also reads OBD 01 42 (12 V), 01 05 (coolant), 01 5C (oil) from the DME and prints
  `LIVE <mV> <coolant °C> <oil °C>` (-999 = unread). Read-only, standard OBD.
- Plugin: parses LIVE; sends the readings; with the V2 pack it re-reads every 10 s while full-screen is up and a press
  that lands during that read waits for it instead of "Busy". Classic behaves as today.
- Installer: "MHDLive look" dropdown (Classic / V2), shown when MHDLive is ticked; V2 swaps the two files from
  `payload/mhdlive-v2/` (as MStrobe's car pictures), before the layout is scaled.

## Approaches
- A: a second app "MHDLive V2" — rejected by the owner (two apps doing the same thing).
- B: one app, look chosen in the installer — **chosen**.

## Non-goals / calls I made
- Fahrenheit for the readings (MHDLive has no unit option) — °C only.
- One font for the status line and the readings (the program draws one glyph set).
- Not car-tested; nothing pushed.
