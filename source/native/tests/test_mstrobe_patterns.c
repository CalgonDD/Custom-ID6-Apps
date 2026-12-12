/* MStrobe patterns 10-39 (src/mstrobe_patterns.h): timing floor, length, roles, tabs, seeding and Morse Badge. */
#include "mstrobe_patterns.h"
#include "dash_models_MStrobe.h"   /* the page's copy of the names and tabs (tools/make_mstrobe_fullscreen.py) */
#include <assert.h>
#include <stdio.h>

static unsigned steps_of(unsigned id, uint32_t seed, const char *badge, struct role_step *out, unsigned max) {
    unsigned n = 0;
    while (n < max && pattern_step(id, n, &seed, badge, &out[n])) ++n;
    return n;
}

int main(void) {
    static struct role_step a[PATTERN_MAX_STEPS], b[PATTERN_MAX_STEPS];
    unsigned id, tabs[6] = {0}, i, n, m;
    for (id = 10; id < 40; ++id) {
        uint32_t rng = 1;
        struct role_step s;
        unsigned total = 0;
        i = 0;
        while (pattern_step(id, i, &rng, "M240I", &s)) {
            assert(s.on_ms >= 50 && s.gap_ms >= 40);
            assert(s.on && s.on >> R_COUNT == 0);
            total += s.on_ms + s.gap_ms;
            ++i;
        }
        if (!(i > 0 && total >= 6000 && total <= 20000)) { fprintf(stderr, "pattern %u: %u steps, %u ms\n", id, i, total); assert(0); }
        assert(pattern_name(id) && pattern_tab(id) <= 5);
    }
    for (id = 0; id < 40; ++id) ++tabs[pattern_tab(id)];
    assert(tabs[TAB_CLASSIC] == 5 && tabs[TAB_EMERGENCY] == 5 && tabs[TAB_QUICK] == 8 && tabs[TAB_MOVING] == 7 &&
           tabs[TAB_CALM] == 8 && tabs[TAB_PLAY] == 7);
    assert(!pattern_name(40) && !pattern_step(9, 0, &(uint32_t){1}, "M", &a[0]) && !pattern_step(40, 0, &(uint32_t){1}, "M", &a[0]));
    /* deterministic with a fixed seed, different with another (Flashbulb, Disco Ball) */
    n = steps_of(13, 7, "M", a, PATTERN_MAX_STEPS);
    m = steps_of(13, 7, "M", b, PATTERN_MAX_STEPS);
    assert(n == m && !memcmp(a, b, n * sizeof a[0]));
    m = steps_of(39, 7, "M", b, PATTERN_MAX_STEPS);
    n = steps_of(39, 8, "M", a, PATTERN_MAX_STEPS);
    assert(n != m || memcmp(a, b, n * sizeof a[0]));
    /* Morse Badge "M2": dash dash (450 on), a letter gap of 450, then ..--- */
    n = steps_of(37, 1, "M2", a, PATTERN_MAX_STEPS);
    assert(a[0].on_ms == 450 && a[0].gap_ms == 150 && a[1].on_ms == 450 && a[1].gap_ms == 450);
    assert(a[2].on_ms == 150 && a[3].on_ms == 150 && a[4].on_ms == 450 && a[5].on_ms == 450 && a[6].on_ms == 450);
    assert(a[6].gap_ms == 7 * MORSE_UNIT_MS && a[0].on == (RB(R_HB_L) | RB(R_HB_R) | RB(R_BRAKE_L) | RB(R_BRAKE_R)));
    { /* badge file contents */
        char out[7];
        badge_clean("m2\n", out); assert(!strcmp(out, "M2"));
        badge_clean("M2", out); assert(!strcmp(out, "M2"));
        badge_clean("M 2", out); assert(!strcmp(out, "M2"));
        badge_clean("TOOLONG7", out); assert(!strcmp(out, "M"));
        badge_clean("", out); assert(!strcmp(out, "M"));
        badge_clean("M240I\r\n", out); assert(!strcmp(out, "M240I"));
        badge_clean("M-3", out); assert(!strcmp(out, "M"));
    }
    /* names_match_worker: the page's tiles and tabs are the worker's */
    assert((unsigned)kPatternCount == (unsigned)PATTERN_COUNT);
    for (id = 0; id < PATTERN_COUNT; ++id) assert(!strcmp(kPatternName[id], pattern_name(id)) && kPatternTab[id] == pattern_tab(id));
    printf("mstrobe patterns: ok (30 new patterns, 6-20 s, floor 50/40 ms)\n");
    return 0;
}
