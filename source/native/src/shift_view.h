/* shift_view.h: which picture each MShift page model shows, for the full-screen program (2026-11-26). The same
 * rules as src/mshift.cpp's draw() for the iDrive page - tachometer halves, shift lights, SHIFT flag with
 * hysteresis, target label / marker / status, speed digits and scale in the chosen unit - except that the RPM
 * readout moves in 10 RPM steps (full-screen has no write budget). Plain C; host-tested in tests/test_shift_view.c.
 *
 * Full-screen only (owner approved 2026-11-29): the gear readout in the centre (model kGearModel), and at the shift
 * point "S H I F T" in the status line instead of the centre SHIFT flag, which stays off. */
#ifndef SHIFT_VIEW_H
#define SHIFT_VIEW_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "screen_control.h"
#include "shift_assets.h"

enum { SV_TACH_LOW = 55800, SV_TACH_HIGH = 55833, SV_TACH_HALF = 16, SV_SPEED_SCALE = 55951, SV_SPEED_TICKS = 45,
       SV_HYSTERESIS = 100, SV_MODELS = 128 };

typedef struct {
    int shift_on;           /* SHIFT with hysteresis: on at the target, off below target - 100 */
    unsigned speed_lit;     /* speed scale ticks shown (3/4-tick hysteresis, as the page) */
} sv_state;

static unsigned sv_target_rpm(unsigned target) {
    if (target >= kShiftTargetCount) target = kDefaultTarget;
    return kShiftTargetMin + target * kShiftTargetStep;
}

/* The gear picture for the head unit's CDS driving.gear value (owner's drives, 2026-11-29: 1 N, 2 R, 3 P, 5-12 =
 * 1st-8th, in D, manual and Sport). 4 was never seen: it shows "-" like no value (-1), as does anything else.
 * Returns g for kGearBase + g: 0-7 = 1st-8th, 8 P, 9 R, 10 N, 11 "-". */
static unsigned sv_gear(int raw) {
    if (raw >= 5 && raw <= 12) return (unsigned)(raw - 5);
    return raw == 3 ? 8u : raw == 2 ? 9u : raw == 1 ? 10u : 11u;
}

/* rpm and kph: -1 = no reading; gear: the raw driving.gear value, -1 = none. image[model] is filled for every model
 * the page has (models below SV_MODELS). */
/* Centred (2026-12-09, as src/mshift.cpp): an odd number of free slots uses the half-slot-shifted set (kDigitHalf). */
static void sv_digits(uint32_t *image, unsigned model, unsigned width, const char *text, unsigned base) {
    unsigned length = (unsigned)strlen(text), offset = length >= width ? 0 : (width - length) / 2;
    unsigned i;
    if (length < width && (width - length) % 2u) base = kDigitHalf;
    for (i = 0; i < width; ++i) {
        char c = i >= offset && i - offset < length ? text[i - offset] : ' ';
        image[model + i] = base + (c == ' ' ? 11u : c == '-' ? 10u : (unsigned)(c - '0'));
    }
}

static void sv_models(uint32_t *image, sv_state *st, int rpm, int kph, int gear, unsigned target, unsigned unit) {
    const int target_rpm = (int)sv_target_rpm(target);
    const int live = rpm >= 0 || kph >= 0;
    unsigned bars, lights;
    int approach, speed;
    char text[16];
    if (target >= kShiftTargetCount) target = kDefaultTarget;
    st->shift_on = rpm >= 0 && (rpm >= target_rpm || (st->shift_on && rpm >= target_rpm - SV_HYSTERESIS));
    image[57] = kShiftOff;   /* SHIFT is in the status line now: the centre holds the gear */
    image[56] = kTargetBase + target;
    image[68] = kMarkBase + target;
    bars = rpm > 0 ? (unsigned)(rpm + 125) / 250u : 0u;
    if (bars > 32u) bars = 32u;
    image[54] = SV_TACH_LOW + (bars < SV_TACH_HALF ? bars : SV_TACH_HALF);
    image[59] = SV_TACH_HIGH + (bars > SV_TACH_HALF ? bars - SV_TACH_HALF : 0u);
    approach = rpm - (target_rpm - 2000);
    lights = st->shift_on ? 13u : approach > 0 ? (unsigned)approach * 12u / 2000u : 0u;
    if (lights > 13u) lights = 13u;
    image[55] = kLightBase + lights;
    if (rpm < 0) strcpy(text, "--");
    else snprintf(text, sizeof text, "%d", (rpm + 5) / 10 * 10 > 9999 ? 9999 : (rpm + 5) / 10 * 10);
    sv_digits(image, 60, 4, text, st->shift_on ? kDigitWarn : kDigitBase);
    speed = kph < 0 ? -1 : unit == SPEED_KMH ? kph : (kph * 621371 + 500000) / 1000000;
    if (speed < 0) strcpy(text, "--");
    else snprintf(text, sizeof text, "%d", speed > 999 ? 999 : speed);
    sv_digits(image, 70, 3, text, kDigitBase);
    {   /* the speed scale: 0-160 mph or 0-260 km/h over 45 ticks; moves only 3/4 of a tick past what is shown */
        const unsigned top = unit == SPEED_KMH ? 260u : 160u;
        unsigned lit = 0;
        if (speed > 0) {
            const unsigned exact4 = (unsigned)speed * SV_SPEED_TICKS * 4u / top, shown4 = st->speed_lit * 4u;
            lit = (exact4 + 2u) / 4u;
            if (exact4 + 3u > shown4 && exact4 < shown4 + 3u) lit = st->speed_lit;
            if (lit > SV_SPEED_TICKS) lit = SV_SPEED_TICKS;
        }
        st->speed_lit = lit;
        image[58] = SV_SPEED_SCALE + lit;
    }
    image[69] = st->shift_on ? kStatusShift : live ? kStatusTarget : kStatusNoData;
    image[74] = live && !st->shift_on ? kStatusNumberBase + target : kStatusNumberNone;
    image[73] = unit == SPEED_KMH ? kLegendKmh : kLegendMph;
    image[kGearModel] = (st->shift_on ? kGearWarn : kGearBase) + sv_gear(gear);
}

#endif
