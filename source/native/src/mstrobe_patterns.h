/* MStrobe patterns 10-39 (spec docs/superpowers/specs/2026-12-12-mstrobe-patterns-design.md, "The patterns"): each
 * written in lamp roles from its approved one-line description. Steps and timings are MStrobe's own (no third-party
 * show is copied). Every step is at least 50 ms on and 40 ms dark; every pattern lasts 6-20 s. Random patterns draw
 * only from the caller's xorshift state. */
#ifndef MSTROBE_PATTERNS_H
#define MSTROBE_PATTERNS_H

#include "mstrobe_roles.h"
#include <ctype.h>
#include <string.h>

enum { PATTERN_COUNT = 40, PATTERN_MAX_STEPS = 400, MORSE_UNIT_MS = 150 };
enum { TAB_CLASSIC, TAB_EMERGENCY, TAB_QUICK, TAB_MOVING, TAB_CALM, TAB_PLAY };

static __attribute__((unused)) const char *pattern_name(unsigned id) {
    static const char *const names[PATTERN_COUNT] = {
        "Front", "Rear", "Both", "Insane", "Wig-wag", "Side chase", "Police", "UK Covert X", "Rear wig-wag", "Custom",
        "Four Four Two", "SOS", "Countdown", "Flashbulb", "Storm Front", "Shift Lights", "Overrun", "Turbo Spool",
        "Grid Walk", "Pendulum", "Ripple", "Bounce", "Typewriter", "Racing Line", "Lighthouse",
        "Firefly", "Candlelight", "Rolling Thunder", "Lights Out", "Pit Lane", "Paddock Wink", "Good Morning",
        "Goodnight", "Copycat", "Tennis Rally", "Park Sonar", "Sector Splits", "Morse Badge", "Birthday", "Disco Ball"};
    return id < PATTERN_COUNT ? names[id] : 0;
}

static __attribute__((unused)) unsigned pattern_tab(unsigned id) {
    if (id <= 3 || id == 9) return TAB_CLASSIC;
    if (id <= 8) return TAB_EMERGENCY;
    if (id <= 17) return TAB_QUICK;
    if (id <= 24) return TAB_MOVING;
    if (id <= 32) return TAB_CALM;
    return TAB_PLAY;
}

/* The installer's badge (MStrobe-badge): letters and digits only, uppercased, spaces dropped; 1-6 of them, else "M". */
static __attribute__((unused)) void badge_clean(const char *in, char out[7]) {
    unsigned n = 0, bad = 0;
    for (; in && *in && *in != '\n' && *in != '\r'; ++in) {
        unsigned char c = (unsigned char)*in;
        if (c == ' ') continue;
        if (!isalnum(c) || n == 6) { bad = 1; break; }
        out[n++] = (char)toupper(c);
    }
    out[n] = 0;
    if (bad || !n) strcpy(out, "M");
}

static uint32_t pattern_rand(uint32_t *s) {   /* xorshift32 */
    uint32_t x = *s ? *s : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *s = x;
}
static unsigned pattern_between(uint32_t *s, unsigned lo, unsigned hi) { return lo + pattern_rand(s) % (hi - lo + 1); }

#define P2(a, b) (RB(a) | RB(b))
#define HB P2(R_HB_L, R_HB_R)
#define ANGEL P2(R_ANGEL_L, R_ANGEL_R)
#define DRL P2(R_DRL_L, R_DRL_R)
#define IND_F P2(R_IND_FL, R_IND_FR)
#define MIR P2(R_MIR_L, R_MIR_R)
#define FOG P2(R_FOG_L, R_FOG_R)
#define RFOG P2(R_RFOG_L, R_RFOG_R)
#define TAIL P2(R_TAIL_L, R_TAIL_R)
#define BRAKE P2(R_BRAKE_L, R_BRAKE_R)
#define IND_R P2(R_IND_RL, R_IND_RR)
#define LEFT (RB(R_HB_L) | RB(R_IND_FL) | RB(R_MIR_L) | RB(R_IND_RL) | RB(R_BRAKE_L))
#define RIGHT (RB(R_HB_R) | RB(R_IND_FR) | RB(R_MIR_R) | RB(R_IND_RR) | RB(R_BRAKE_R))
#define WHOLE (HB | ANGEL | FOG | BRAKE | TAIL)

struct pattern_build { struct role_step *s; unsigned n; };
static void pb_add(struct pattern_build *b, uint64_t on, unsigned on_ms, unsigned gap_ms) {
    if (b->n >= PATTERN_MAX_STEPS) return;
    b->s[b->n].on = on;
    b->s[b->n].on_ms = (unsigned short)(on_ms < 50 ? 50 : on_ms);
    b->s[b->n].gap_ms = (unsigned short)(gap_ms < 40 ? 40 : gap_ms);
    ++b->n;
}
static void pb_gap(struct pattern_build *b, unsigned gap_ms) {   /* a longer dark after the last step */
    if (b->n) b->s[b->n - 1].gap_ms = (unsigned short)gap_ms;
}
static unsigned pb_total(const struct pattern_build *b, unsigned from) {
    unsigned t = 0;
    for (; from < b->n; ++from) t += b->s[from].on_ms + b->s[from].gap_ms;
    return t;
}

static void pattern_morse(struct pattern_build *b, const char *text, uint64_t lamps) {
    static const char *const letters[26] = {".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---",
        "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};
    static const char *const digits[10] = {"-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...",
                                           "---..", "----."};
    for (; *text; ++text) {
        const char *code = *text >= 'A' && *text <= 'Z' ? letters[*text - 'A']
                         : *text >= '0' && *text <= '9' ? digits[*text - '0'] : "";
        for (; *code; ++code) pb_add(b, lamps, (*code == '-' ? 3u : 1u) * MORSE_UNIT_MS, MORSE_UNIT_MS);
        pb_gap(b, 3 * MORSE_UNIT_MS);   /* between letters */
    }
    pb_gap(b, 7 * MORSE_UNIT_MS);       /* between words */
}

/* One play of pattern id into b (before the length rule below). */
static void pattern_build(unsigned id, uint32_t *rng, const char *badge, struct pattern_build *b) {
    unsigned i, k;
    switch (id) {
    case 10:   /* Four Four Two */
        for (i = 0; i < 4; ++i) pb_add(b, LEFT, 80, 60);
        for (i = 0; i < 4; ++i) pb_add(b, RIGHT, 80, 60);
        for (i = 0; i < 2; ++i) pb_add(b, LEFT | RIGHT, 150, 100);
        pb_gap(b, 400);
        break;
    case 11:   /* SOS */
        pattern_morse(b, "SOS", HB | BRAKE);
        break;
    case 12:   /* Countdown: 3, 2, 1, then everything held on */
        for (k = 3; k >= 1; --k) {
            for (i = 0; i < k; ++i) pb_add(b, WHOLE, 200, 300);
            pb_gap(b, 1000);
        }
        pb_add(b, WHOLE | IND_F | MIR | IND_R, 3000, 1000);
        break;
    case 13: {   /* Flashbulb */
        static const unsigned char spots[] = {R_HB_L, R_HB_R, R_ANGEL_L, R_ANGEL_R, R_IND_FL, R_IND_FR, R_MIR_L, R_MIR_R,
                                              R_FOG_L, R_FOG_R, R_BRAKE_L, R_BRAKE_R, R_TAIL_L, R_TAIL_R};
        for (i = 0; i < 40; ++i)
            pb_add(b, RB(spots[pattern_rand(rng) % sizeof spots]), pattern_between(rng, 60, 100),
                   pattern_between(rng, 80, 400));
        break;
    }
    case 14:   /* Storm Front: long dark, a burst of 1-3 whole-car flashes, the fogs rumble */
        for (k = 0; k < 4; ++k) {
            unsigned flashes = pattern_between(rng, 1, 3);
            for (i = 0; i < flashes; ++i) pb_add(b, WHOLE, 70, 90);
            pb_add(b, FOG | RFOG, 300, 150);
            pb_add(b, FOG | RFOG, 300, pattern_between(rng, 1200, 2000));
        }
        break;
    case 15: {   /* Shift Lights: outside-in, flash at redline; four gears, each faster */
        static const unsigned short hold[] = {400, 300, 220, 150};
        const uint64_t bar[] = {MIR, MIR | IND_F, MIR | IND_F | ANGEL, MIR | IND_F | ANGEL | HB};
        for (k = 0; k < 4; ++k) {
            for (i = 0; i < 4; ++i) pb_add(b, bar[i], hold[k], 40);
            for (i = 0; i < 3; ++i) pb_add(b, bar[3], 80, 60);
            pb_gap(b, 400);
        }
        break;
    }
    case 16: {   /* Overrun: a long brake "lift", then random short crackles on the rear lamps */
        static const unsigned char rear[] = {R_TAIL_L, R_TAIL_R, R_BRAKE_L, R_BRAKE_R, R_RFOG_L, R_RFOG_R, R_IND_RL,
                                             R_IND_RR};
        pb_add(b, BRAKE, 1500, 300);
        for (i = 0; i < 30; ++i)
            pb_add(b, RB(rear[pattern_rand(rng) % sizeof rear]), pattern_between(rng, 50, 90), pattern_between(rng, 40, 250));
        break;
    }
    case 17:   /* Turbo Spool: angel eyes slow to fast, then one sharp high-beam blow-off */
        for (i = 0; i < 10; ++i) pb_add(b, ANGEL, 400 - i * 36, 400 - i * 38);
        pb_gap(b, 600);
        pb_add(b, HB, 120, 800);
        break;
    case 18: {   /* Grid Walk: once round the car and back */
        static const unsigned char walk[] = {R_HB_L, R_IND_FL, R_MIR_L, R_IND_RL, R_BRAKE_L, R_TAIL_L, R_CHMSL, R_TAIL_R,
                                             R_BRAKE_R, R_IND_RR, R_MIR_R, R_IND_FR, R_HB_R};
        for (i = 0; i < sizeof walk; ++i) pb_add(b, RB(walk[i]), 300, 60);
        for (i = sizeof walk - 1; i-- > 0;) pb_add(b, RB(walk[i]), 300, 60);
        break;
    }
    case 19: {   /* Pendulum: a pair swings left to right, slowing at each end */
        const uint64_t pos[] = {RB(R_MIR_L) | RB(R_IND_RL), RB(R_HB_L) | RB(R_BRAKE_L), ANGEL,
                                RB(R_HB_R) | RB(R_BRAKE_R), RB(R_MIR_R) | RB(R_IND_RR)};
        static const unsigned short hold[] = {400, 200, 150, 200, 400};
        for (i = 0; i < 5; ++i) pb_add(b, pos[i], hold[i], 40);
        for (i = 3; i >= 1; --i) pb_add(b, pos[i], hold[i], 40);
        break;
    }
    case 20: {   /* Ripple: angel eyes outward to the mirrors, then the rear corners; then all off at once */
        const uint64_t ring[] = {ANGEL, ANGEL | IND_F, ANGEL | IND_F | MIR, ANGEL | IND_F | MIR | TAIL,
                                 ANGEL | IND_F | MIR | TAIL | IND_R};
        for (i = 0; i < 5; ++i) pb_add(b, ring[i], 300, 40);
        pb_add(b, ring[4], 600, 800);
        break;
    }
    case 21: {   /* Bounce: a high beam drops with shorter gaps, rolls across, bounces again */
        static const unsigned short gaps[] = {600, 400, 250, 150, 90, 60, 40};
        for (k = 0; k < 2; ++k) {
            for (i = 0; i < 7; ++i) pb_add(b, RB(k ? R_HB_R : R_HB_L), 120, gaps[i]);
            pb_add(b, RB(k ? R_ANGEL_R : R_ANGEL_L), 150, 40);
            pb_add(b, RB(k ? R_ANGEL_L : R_ANGEL_R), 150, 300);
        }
        break;
    }
    case 22: {   /* Typewriter: rear lamps tick across, a ding on the third brake light, a fast sweep back */
        static const unsigned char keys[] = {R_IND_RL, R_BRAKE_L, R_TAIL_L, R_TAIL_R, R_BRAKE_R, R_IND_RR};
        for (i = 0; i < sizeof keys; ++i) pb_add(b, RB(keys[i]), 120, 200);
        pb_add(b, RB(R_CHMSL), 400, 300);
        for (i = sizeof keys; i-- > 0;) pb_add(b, RB(keys[i]), 60, 40);
        pb_gap(b, 500);
        break;
    }
    case 23:   /* Racing Line: turn-in, apex, exit; then mirrored */
        for (k = 0; k < 2; ++k) {
            pb_add(b, RB(k ? R_IND_FR : R_IND_FL), 400, 100);
            pb_add(b, RB(k ? R_CORNER_R : R_CORNER_L), 400, 100);
            pb_add(b, RB(k ? R_HB_L : R_HB_R), 300, 600);
        }
        break;
    case 24: {   /* Lighthouse: one light circles, a high-beam flash each time it passes the front */
        static const unsigned char lap[] = {R_IND_FL, R_MIR_L, R_IND_RL, R_TAIL_L, R_TAIL_R, R_IND_RR, R_MIR_R, R_IND_FR};
        for (k = 0; k < 2; ++k) {
            pb_add(b, HB, 150, 150);
            for (i = 0; i < sizeof lap; ++i) pb_add(b, RB(lap[i]), 350, 40);
        }
        break;
    }
    case 25: {   /* Firefly: soft random single blinks, never two at once */
        static const unsigned char flies[] = {R_MARK_L, R_MARK_R, R_ANGEL_L, R_ANGEL_R, R_TAIL_L, R_TAIL_R};
        for (i = 0; i < 14; ++i)
            pb_add(b, RB(flies[pattern_rand(rng) % sizeof flies]), pattern_between(rng, 120, 250), pattern_between(rng, 300, 700));
        break;
    }
    case 26:   /* Candlelight: the tails flicker unevenly */
        for (i = 0; i < 50; ++i) {
            static const uint64_t flame[] = {RB(R_TAIL_L), RB(R_TAIL_R), TAIL};
            pb_add(b, flame[pattern_rand(rng) % 3], pattern_between(rng, 60, 200), pattern_between(rng, 40, 150));
        }
        break;
    case 27: {   /* Rolling Thunder: fogs in slow-fast-slow waves */
        static const unsigned short wave[] = {600, 450, 300, 180, 100, 100, 180, 300, 450, 600};
        for (i = 0; i < 10; ++i) pb_add(b, FOG | RFOG, wave[i], wave[i] / 2);
        break;
    }
    case 28: {   /* Lights Out: five groups, one per second, then all out together */
        const uint64_t group[] = {TAIL, TAIL | BRAKE, TAIL | BRAKE | IND_R, TAIL | BRAKE | IND_R | ANGEL,
                                  TAIL | BRAKE | IND_R | ANGEL | HB};
        for (i = 0; i < 5; ++i) pb_add(b, group[i], 960, 40);
        pb_add(b, group[4], 2000, 1500);
        break;
    }
    case 29: {   /* Pit Lane: a slow indicator walk, then an all-on burst */
        static const unsigned char walk[] = {R_IND_FL, R_MIR_L, R_IND_RL, R_IND_RR, R_MIR_R, R_IND_FR};
        for (k = 0; k < 2; ++k)
            for (i = 0; i < sizeof walk; ++i) pb_add(b, RB(walk[i]), 500, 150);
        for (i = 0; i < 4; ++i) pb_add(b, WHOLE | IND_F | IND_R, 150, 100);
        pb_gap(b, 600);
        break;
    }
    case 30:   /* Paddock Wink: angel eyes up, DRLs on, one left high-beam wink */
        pb_add(b, ANGEL, 1200, 40);
        pb_add(b, ANGEL | DRL, 1500, 40);
        pb_add(b, ANGEL | DRL | RB(R_HB_L), 300, 40);
        pb_add(b, ANGEL | DRL, 1500, 800);
        break;
    case 31: {   /* Good Morning: back to front, then a stretch on both high beams */
        const uint64_t wake[] = {TAIL, TAIL | BRAKE, TAIL | BRAKE | IND_R, TAIL | BRAKE | IND_R | MIR,
                                 TAIL | BRAKE | IND_R | MIR | ANGEL, TAIL | BRAKE | IND_R | MIR | ANGEL | DRL};
        for (i = 0; i < 6; ++i) pb_add(b, wake[i], 600, 40);
        pb_add(b, wake[5] | HB, 2000, 600);
        break;
    }
    case 32: {   /* Goodnight: out one by one, front to back, until the last tail */
        static const unsigned char order[] = {R_HB_L, R_HB_R, R_ANGEL_L, R_ANGEL_R, R_DRL_L, R_DRL_R, R_IND_FL, R_IND_FR,
                                              R_MIR_L, R_MIR_R, R_IND_RL, R_IND_RR, R_BRAKE_L, R_BRAKE_R, R_TAIL_R, R_TAIL_L};
        uint64_t lit = 0;
        for (i = 0; i < sizeof order; ++i) lit |= RB(order[i]);
        for (i = 0; i < sizeof order; i += 2) {
            pb_add(b, lit, 700, 40);
            lit &= ~(RB(order[i]) | (i + 1 < sizeof order - 1 ? RB(order[i + 1]) : 0));
        }
        pb_add(b, RB(R_TAIL_L), 900, 1000);
        break;
    }
    case 33:   /* Copycat: the front plays a random rhythm, the rear copies it */
        for (k = 0; k < 3; ++k) {
            unsigned beats = pattern_between(rng, 3, 5), on[5], gap[5];
            for (i = 0; i < beats; ++i) { on[i] = pattern_between(rng, 80, 200); gap[i] = pattern_between(rng, 100, 400); }
            for (i = 0; i < beats; ++i) pb_add(b, HB | ANGEL, on[i], gap[i]);
            pb_gap(b, 600);
            for (i = 0; i < beats; ++i) pb_add(b, BRAKE | TAIL, on[i], gap[i]);
            pb_gap(b, 900);
        }
        break;
    case 34:   /* Tennis Rally: diagonal corners, faster until a miss */
        for (i = 0; i < 14; ++i)
            pb_add(b, i % 2 ? RB(R_BRAKE_R) | RB(R_TAIL_R) : RB(R_HB_L) | RB(R_ANGEL_L), 300 - i * 18, 200 - i * 12);
        pb_gap(b, 1500);
        break;
    case 35: {   /* Park Sonar: brake beeps, slow, faster, solid */
        static const unsigned short gaps[] = {700, 500, 350, 250, 150, 100, 60, 40, 40, 40, 40};
        for (i = 0; i < sizeof gaps / sizeof gaps[0]; ++i) pb_add(b, BRAKE, 150, gaps[i]);
        pb_add(b, BRAKE, 2000, 600);
        break;
    }
    case 36:   /* Sector Splits: front, sides, rear once each, then a double flash */
        pb_add(b, HB | ANGEL, 300, 300);
        pb_add(b, MIR | IND_F | IND_R, 300, 300);
        pb_add(b, BRAKE | TAIL, 300, 600);
        pb_add(b, WHOLE, 120, 120);
        pb_add(b, WHOLE, 120, 900);
        break;
    case 37:   /* Morse Badge */
        pattern_morse(b, badge && *badge ? badge : "M", HB | BRAKE);
        break;
    case 38: {   /* Birthday: the song's rhythm only (public domain), in beats of 400 ms */
        static const unsigned char quarters[] = {3, 1, 4, 4, 4, 8, 3, 1, 4, 4, 4, 8, 3, 1, 4, 4, 4, 4, 8, 3, 1, 4, 4, 4, 8};
        for (i = 0; i < sizeof quarters; ++i) {
            unsigned ms = quarters[i] * 100u;
            pb_add(b, i + 1 == sizeof quarters ? WHOLE : i % 2 ? BRAKE : HB, ms * 6 / 10, ms * 4 / 10);
        }
        pb_gap(b, 800);
        break;
    }
    case 39: {   /* Disco Ball: random pairs flicker all round the car */
        static const unsigned char balls[] = {R_HB_L, R_HB_R, R_ANGEL_L, R_ANGEL_R, R_FOG_L, R_FOG_R, R_IND_FL, R_IND_FR,
                                              R_MIR_L, R_MIR_R, R_BRAKE_L, R_BRAKE_R, R_TAIL_L, R_TAIL_R, R_IND_RL, R_IND_RR};
        for (i = 0; i < 70; ++i) {
            unsigned a = pattern_rand(rng) % sizeof balls, c = pattern_rand(rng) % sizeof balls;
            pb_add(b, RB(balls[a]) | RB(balls[c]), pattern_between(rng, 60, 120), pattern_between(rng, 40, 120));
        }
        break;
    }
    }
}

/* Step i of pattern id (10-39): 1 and *out, or 0 after the last step. The play is built at i == 0 (drawing from
 * *rng) and kept for the next calls; it is repeated to at least 6 s and cut at 20 s. */
static __attribute__((unused)) int pattern_step(unsigned id, unsigned i, uint32_t *rng, const char *badge,
                                                struct role_step *out) {
    static struct role_step steps[PATTERN_MAX_STEPS];
    static unsigned count, built_id = ~0u;
    if (id < 10 || id >= PATTERN_COUNT) return 0;
    if (i == 0 || built_id != id) {
        struct pattern_build b;
        unsigned block;
        b.s = steps;
        b.n = 0;
        pattern_build(id, rng, badge, &b);
        block = b.n;
        while (block && pb_total(&b, 0) < 6000 && b.n + block <= PATTERN_MAX_STEPS) {
            memcpy(&steps[b.n], steps, block * sizeof steps[0]);
            b.n += block;
        }
        while (b.n > 1 && pb_total(&b, 0) > 20000) --b.n;
        count = b.n;
        built_id = id;
    }
    if (i >= count) return 0;
    *out = steps[i];
    return 1;
}

#undef P2
#undef HB
#undef ANGEL
#undef DRL
#undef IND_F
#undef MIR
#undef FOG
#undef RFOG
#undef TAIL
#undef BRAKE
#undef IND_R
#undef LEFT
#undef RIGHT
#undef WHOLE
#endif
