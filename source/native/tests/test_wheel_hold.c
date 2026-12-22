/* The steering-wheel button's learn and hold rules (src/wheel_hold.c, docs/superpowers/specs/2026-12-16-wheel-button-flap-design.md). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wheel_hold.h"

static const uint8_t up[2] = {0x00, 0x00}, down[2] = {0x00, 0x40};

static int learn(struct wheel_learn *l, uint8_t fb, uint16_t fkt, const uint8_t *p, uint64_t ms, struct wheel_key *k)
{
    return wheel_learn_msg(l, fb, 0x02, fkt, 0xC, p, 2, ms, k);
}

int main(void)
{
    struct wheel_learn l;
    struct wheel_key k, back;
    struct wheel_watch w;
    char text[64];
    uint64_t t;

    /* A 2 s hold on a steady function is learned, with the idle payload. */
    wheel_learn_init(&l);
    memset(&k, 0, sizeof k);
    assert(!learn(&l, 0x15, 0x516, up, 0, &k));
    assert(!learn(&l, 0x15, 0x516, up, 2500, &k));
    assert(!learn(&l, 0x15, 0x516, down, 3000, &k));
    assert(learn(&l, 0x15, 0x516, up, 5000, &k));
    assert(k.fb == 0x15 && k.inst == 0x02 && k.fkt == 0x516 && k.op == 0xC && k.len == 2 && !memcmp(k.idle, up, 2));

    /* The key survives the saved text. */
    assert(wheel_key_format(&k, text, sizeof text) > 0);
    assert(!strcmp(text, "15 02 516 C 2 0000"));
    assert(wheel_key_parse(text, &back) && !memcmp(&back, &k, sizeof k));
    assert(!wheel_key_parse("15 02", &back) && !wheel_key_parse("15 02 516 C 9 00", &back));

    /* Vehicle 05.00 (speed, tyres...) is never the button. */
    wheel_learn_init(&l);
    wheel_learn_msg(&l, 0x05, 0x00, 0xC01, 0xC, up, 2, 0, &k);
    wheel_learn_msg(&l, 0x05, 0x00, 0xC01, 0xC, down, 2, 3000, &k);
    assert(!wheel_learn_msg(&l, 0x05, 0x00, 0xC01, 0xC, up, 2, 5000, &k));

    /* A tap, a change held 7 s, and a change on a function that was not steady are not learned. */
    wheel_learn_init(&l);
    learn(&l, 0x15, 0x400, up, 0, &k);
    learn(&l, 0x15, 0x400, down, 3000, &k);
    assert(!learn(&l, 0x15, 0x400, up, 3500, &k));
    learn(&l, 0x15, 0x400, down, 9000, &k);
    assert(!learn(&l, 0x15, 0x400, up, 16000, &k));
    wheel_learn_init(&l);
    for (t = 0; t < 6000; t += 300) assert(!learn(&l, 0x15, 0x401, (t / 300) % 2 ? down : up, t, &k));
    assert(!learn(&l, 0x15, 0x401, up, 6000, &k));     /* down was steady only 300 ms */
    assert(!learn(&l, 0x15, 0x401, down, 8000, &k));   /* back after 2 s: still not the button */

    /* Watching: one HOLD per hold at 1.5 s, even with no message during the hold; a tap never. */
    wheel_watch_init(&w, &k);
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, up, 2, 0));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, down, 2, 1000));
    assert(!wheel_watch_poll(&w, 2400));
    assert(wheel_watch_poll(&w, 2500));
    assert(!wheel_watch_poll(&w, 9000));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, down, 2, 9500));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, up, 2, 10000));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, down, 2, 11000));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, up, 2, 12000));
    assert(!wheel_watch_poll(&w, 20000));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x517, 0xC, down, 2, 21000));   /* another button */
    assert(!wheel_watch_poll(&w, 30000));
    assert(!wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, down, 2, 31000));
    assert(wheel_watch_msg(&w, 0x15, 0x02, 0x516, 0xC, down, 2, 32600));   /* repeated while held */
    puts("wheel hold: ok (learns a 2 s hold, not a tap, a 7 s change, 05.00 or a changing value; one HOLD per hold)");
    return 0;
}
