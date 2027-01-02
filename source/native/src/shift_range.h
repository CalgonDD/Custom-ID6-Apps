/* shift_range.h: MShift's rev range (2026-12-22: cars have different RPM ranges; chosen in the installer).
 * The installer writes the top of the dial (5000 / 6000 / 7000; nothing or 8000 = as before) into MShift-rev-range
 * beside the screen pack it installed for that range, so the dial drawn and the numbers here always belong together.
 * The dial keeps its 32 steps, 16 shift points 100 RPM apart and the lights' approach of a quarter of the dial; only
 * what one step is worth changes. Same table: tools/make_mshift_art.py RANGES, tools/design/looks/parts.js T0.
 * Plain C: src/mshift.cpp (iDrive page) and src/shift_view.h (full screen) must agree. */
#ifndef SHIFT_RANGE_H
#define SHIFT_RANGE_H

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static unsigned shift_top = 8000u;
static int shift_extended;

enum { SHIFT_REDLINE_MIN=7000, SHIFT_REDLINE_MAX=8000, SHIFT_REDLINE_STEP=100,
       SHIFT_REDLINE_MODEL=77, SHIFT_REDLINE_BASE=56030 };

__attribute__((unused)) static int shift_redline_valid(unsigned rpm) {
    return rpm >= SHIFT_REDLINE_MIN && rpm <= SHIFT_REDLINE_MAX && rpm % SHIFT_REDLINE_STEP == 0;
}

__attribute__((unused)) static void shift_redline_model(uint32_t *images, unsigned rpm) {
    if (images[SHIFT_REDLINE_MODEL] && shift_redline_valid(rpm))
        images[SHIFT_REDLINE_MODEL]=SHIFT_REDLINE_BASE+(rpm-SHIFT_REDLINE_MIN)/SHIFT_REDLINE_STEP;
}


__attribute__((unused)) static unsigned shift_target_min(void) {
    return shift_top == 5000u ? 3000u : shift_top == 6000u ? 4000u : shift_top == 7000u ? 5000u : 5500u;
}

/* The extended 8,000 dial carries ten extra target pictures.
 * Its original 16 indices stay intact, including the default and legacy migration. */
__attribute__((unused)) static unsigned shift_target_count(unsigned original) {
    if (shift_top == 8000u && shift_extended) return original + 10u;
    return original;
}

__attribute__((unused)) static unsigned shift_target_picture(unsigned index, unsigned original_base,
                                                              unsigned extended_base) {
    return index < 16u ? original_base + index : extended_base + index - 16u;
}

/* Rev steps lit, 0-32. 8000: (rpm + 125) / 250, as it always was. */
__attribute__((unused)) static unsigned shift_bars(int rpm) {
    unsigned bars = rpm > 0 ? ((unsigned)rpm * 32u + shift_top / 2u) / shift_top : 0u;
    return bars > 32u ? 32u : bars;
}

/* Shift lights lit, 0-13: they fill over the last quarter of the dial before the shift point (8000: 2000 RPM). */
__attribute__((unused)) static unsigned shift_lights(int rpm, int target_rpm, int shift_on) {
    const int window = (int)(shift_top / 4u), approach = rpm - (target_rpm - window);
    unsigned lights = shift_on ? 13u : approach > 0 ? (unsigned)approach * 12u / (unsigned)window : 0u;
    return lights > 13u ? 13u : lights;
}

/* Reads the rev range and the installer’s extended-picture flag next to the screen pack. */
__attribute__((unused)) static void shift_range_load(const char *pack) {
    char path[300], text[16] = {0};
    const char *slash = strrchr(pack, '/');
    FILE *f;
    unsigned top;
    shift_top=8000u;
    shift_extended=0;
    if (!slash || (size_t)(slash - pack) > sizeof path - 20u) return;
    snprintf(path, sizeof path, "%.*s/MShift-extended", (int)(slash - pack), pack);
    f = fopen(path, "r");
    if (f) {
        shift_extended=fgets(text,sizeof text,f) && strcmp(text,"1\n")==0;
        fclose(f);
    }
    snprintf(path, sizeof path, "%.*s/MShift-rev-range", (int)(slash - pack), pack);
    f = fopen(path, "r");
    if (!f) return;
    if (fgets(text, sizeof text, f)) {
        top = (unsigned)strtoul(text, 0, 10);
        if (top == 5000u || top == 6000u || top == 7000u || top == 8000u) shift_top = top;
    }
    fclose(f);
}

#endif
