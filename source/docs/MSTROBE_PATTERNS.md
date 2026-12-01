# MStrobe patterns

These are the four patterns in MStrobe today, taken from `native/src/mstrobe_worker.c` (`patterns[]`). They
are the four built in. There are no others yet.

## How a step works

- **What a step is:** one beat of the pattern. It names the lamps to flash: **Fog**, **High** (high
  beam), **Position** (parking lights) or **Reverse** (reversing lights). A step with no lamp (—) is a
  pause.
- **Pulse:** each lamp in a step gets one pulse of **160 ms**. The lighting module (FEM) times the pulse
  itself and switches the lamp off on its own.
- **Step length:** a normal step lasts **500 ms** from its start. A step marked *quick* lasts **250 ms**.
- **Order within a step:** lamps in the same step are sent one after another (fog, high beam, position,
  reverse), so they start a few tens of milliseconds apart.
- **Checks:** none. Since 2026-11-18 MStrobe has no Park or speed check (`MSTROBE_GATES=0`). The lighting
  module's identity is still checked before every run, and every run ends by returning the module to its
  default diagnostic session.

## Front (button 1): 6 steps, 3.0 s

| Step | Lamps | Length |
| --- | --- | --- |
| 1 | Fog | 500 ms |
| 2 | High | 500 ms |
| 3 | — | 500 ms |
| 4 | Fog | 500 ms |
| 5 | High | 500 ms |
| 6 | — | 500 ms |

## Rear (button 2): 6 steps, 3.0 s

| Step | Lamps | Length |
| --- | --- | --- |
| 1 | Position | 500 ms |
| 2 | Reverse | 500 ms |
| 3 | — | 500 ms |
| 4 | Position | 500 ms |
| 5 | Reverse | 500 ms |
| 6 | — | 500 ms |

## Both (button 3): 6 steps, 3.0 s

| Step | Lamps | Length |
| --- | --- | --- |
| 1 | Fog + Position | 500 ms |
| 2 | High + Reverse | 500 ms |
| 3 | — | 500 ms |
| 4 | Fog + Reverse | 500 ms |
| 5 | High + Position | 500 ms |
| 6 | — | 500 ms |

## Insane (button 4): 22 steps, 10.0 s

| Step | Lamps | Length |
| --- | --- | --- |
| 1 | Fog | 500 ms |
| 2 | Reverse | 500 ms |
| 3 | High + Position | 500 ms |
| 4 | — | 500 ms |
| 5 | Fog + Reverse | 500 ms |
| 6 | High | 250 ms (quick) |
| 7 | High | 250 ms (quick) |
| 8 | Position | 500 ms |
| 9 | Fog + Position | 500 ms |
| 10 | High + Reverse | 500 ms |
| 11 | — | 500 ms |
| 12 | Reverse | 500 ms |
| 13 | Fog | 500 ms |
| 14 | Position + Reverse | 500 ms |
| 15 | High | 250 ms (quick) |
| 16 | High | 250 ms (quick) |
| 17 | Fog + Position | 500 ms |
| 18 | Reverse | 500 ms |
| 19 | — | 500 ms |
| 20 | High + Position | 500 ms |
| 21 | Fog + Reverse | 500 ms |
| 22 | — | 500 ms |

**Stop** (button 5) ends any pattern at the next step and returns the lighting module to its default
session.

## What a new pattern can use

- **The same four lamps** (lighting-module codes: fog `0x08`, high beam `0x05`, position `0x01`,
  reverse `0x0F`).
- **Pulse length:** any value from 10 ms to 2.55 s, in 10 ms steps. Today every pulse is 160 ms.
- **Step length:** any value. Steps much shorter than about 250 ms are untested, because each lamp in a
  step is a separate request to the car.

Other lamps (turn signals, brake lights, angel eyes) are not known to be reachable. Finding them would
mean testing other lamp codes, carefully, while parked.
