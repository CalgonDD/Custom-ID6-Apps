/* The steering-wheel button for the exhaust flap (docs/superpowers/specs/2026-12-16-wheel-button-flap-design.md):
 * learning which MOST function a held button changes, then spotting a hold on it. Pure logic, no I/O. */
#ifndef WHEEL_HOLD_H
#define WHEEL_HOLD_H

#include <stddef.h>
#include <stdint.h>

#define WHEEL_HOLD_MS    1500u   /* a hold: the value differs from idle at least this long */
#define WHEEL_LEARN_MAX  6000u   /* learning: the change lasted at most this long, then went back */
#define WHEEL_STEADY_MS  2000u   /* learning: the idle value was steady this long before the change */
#define WHEEL_FUNCS      48

struct wheel_key { uint8_t fb, inst, op, len; uint16_t fkt; uint8_t idle[8]; };

struct wheel_fn_state {
    struct wheel_key key;   /* idle = the value before the change */
    uint8_t now[8];
    uint8_t now_len, changed;
    uint64_t since;         /* when the current value (or the change) started */
    uint64_t idle_since;
};
struct wheel_learn { struct wheel_fn_state f[WHEEL_FUNCS]; unsigned n; };
struct wheel_watch { struct wheel_key key; int down, fired; uint64_t since; };

/* "15 02 516 C 2 0000": fb inst fkt op len idle-hex. format returns the length (0 if cap is too small). */
int wheel_key_format(const struct wheel_key *k, char *out, size_t cap);
int wheel_key_parse(const char *text, struct wheel_key *k);   /* 1 ok */

void wheel_learn_init(struct wheel_learn *l);
/* 1 when this message ends a learnable hold; *out is then the button. 05.00 is never learned. */
int wheel_learn_msg(struct wheel_learn *l, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p,
                    size_t n, uint64_t ms, struct wheel_key *out);

void wheel_watch_init(struct wheel_watch *w, const struct wheel_key *k);
/* 1 once per hold (WHEEL_HOLD_MS away from idle); poll covers holds with no message during them. */
int wheel_watch_msg(struct wheel_watch *w, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p,
                    size_t n, uint64_t ms);
int wheel_watch_poll(struct wheel_watch *w, uint64_t ms);

#endif
