/* MTyres: the tyre frame mtyres-qnx (src/mtyres_worker.c) sends to the plugin (src/mtyres.cpp) on loopback UDP.
 * Values come from the head unit's own vehicle data on MOST: 05.00.C01 status, C02 pressure, C09 temperature.
 * Only plain Gets, never a Notification Set (issue 24). */
#ifndef TYRE_FRAME_H
#define TYRE_FRAME_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* MDrive's Tyres view listens on TYRE_FRAME_PORT; the MTyres app (2026-12-25) on its own port, so both can be installed. */
enum { TYRE_FRAME_PORT = 42931, MTYRES_FRAME_PORT = 42938, TYRE_PERIOD_MS = 3000, TYRE_NO_FRAME_MS = 10000 };
#define TYRE_FRAME_MAGIC 0x54595231u   /* "TYR1" */

struct tyre_frame {
    uint32_t magic, seq;
    int32_t have_status, have_press, have_temp;   /* 1 Status this period, 2 Error only, 0 nothing */
    uint16_t press[4], temp[4];                   /* raw big-endian words as sent (C02, C09) */
    uint8_t status[5];                            /* C01: overall + one byte per wheel (raw) */
    uint8_t pad[3];
};

/* iDrive's own rules (emulator test with the real HmiMain3D, 2026-12-16; not yet checked on a car):
   pressure raw / 10 = bar, temperature raw - 40 = deg C, words in the order FL FR RL RR. */
static const double kTyrePressBarPerRaw = 0.1;    /* raw * 0.1 = bar */
/* Some cars are reported to hand the pressure over in kPa (240) instead of tenths of a bar (24). No tyre is at
   10 bar, so a word of 100 or more is kPa (Supra reports, 2026-12-25; not confirmed on a car). */
static inline int tyre_press_tenths(uint16_t raw) { return raw >= 100 ? (raw + 5) / 10 : raw; }
/* A car set to psi hands over tenths of a psi instead (a 2019 750i's diagnostics, 2026-12-24: 380 380 400 400 with
   its tyres at 37 psi; v2.1.2 showed 55 psi). The words alone cannot tell 380 kPa from 38.0 psi, so the app passes
   the car's own unit (vehicle.units airPressure: 3 = psi; which of the others is bar and kPa is not known). */
static inline double tyre_press_bar(uint16_t raw, int car_psi)
{
    return car_psi ? raw * 0.1 * 0.0689475729 : tyre_press_tenths(raw) * kTyrePressBarPerRaw;
}
static const double kTyreTempOffsetC = 40.0;      /* raw - 40 = deg C */
enum { TYRE_FL = 0, TYRE_FR = 1, TYRE_RL = 2, TYRE_RR = 3 };   /* word order in C02/C09 */

/* FFFF = no new value (iDrive keeps the last one); FFFE = not valid; FFFC = not valid for pressure only. */
static inline int tyre_word_ok(uint16_t v, int pressure)
{
    return v != 0xFFFF && v != 0xFFFE && !(pressure && v == 0xFFFC);
}

/* A word as text for a log: bar with one decimal or whole deg C, "--" for a word with no value. */
static inline const char *tyre_word_text(char *buf, size_t n, uint16_t v, int pressure)
{
    if (!tyre_word_ok(v, pressure)) snprintf(buf, n, "--");
    else if (pressure) snprintf(buf, n, "%.1f", tyre_press_tenths(v) * kTyrePressBarPerRaw);
    else snprintf(buf, n, "%.0f", v - kTyreTempOffsetC);
    return buf;
}

/* C01 byte 2 A0 = a warning (20 = all fine), byte 3 says which wheel. Its bits run FR 01, FL 02, RR 04, RL 08.
   Other byte 2 values iDrive knows (60 80 A8 B0 B8 E0 E8) are not understood; the 80 bit is taken as "warning". */
static inline int tyre_wheel_low(const uint8_t status[5], unsigned wheel)
{
    static const uint8_t bit[4] = {0x02, 0x01, 0x08, 0x04};
    return wheel < 4u && (status[2] & 0x80) && (status[3] & bit[wheel]);
}

/* What iDrive does with a new frame: an FFFF word keeps the last value, and a status with byte 2 or 3 at FF is
   ignored (the old one stays). */
static inline void tyre_keep_last(struct tyre_frame *in, const struct tyre_frame *last)
{
    unsigned w;
    for (w = 0; w < 4u; ++w) {
        if (in->have_press == 1 && in->press[w] == 0xFFFF && last->have_press == 1) in->press[w] = last->press[w];
        if (in->have_temp == 1 && in->temp[w] == 0xFFFF && last->have_temp == 1) in->temp[w] = last->temp[w];
    }
    if (in->have_status == 1 && (in->status[2] == 0xFF || in->status[3] == 0xFF)) {
        memcpy(in->status, last->status, sizeof in->status);
        in->have_status = last->have_status;
    }
}

#endif
