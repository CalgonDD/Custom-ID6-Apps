/* See wheel_hold.h. */
#include "wheel_hold.h"

#include <stdio.h>
#include <string.h>

static int same(const uint8_t *a, size_t an, const uint8_t *b, size_t bn) { return an == bn && !memcmp(a, b, an); }

static int is_key(const struct wheel_key *k, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op)
{
    return k->fb == fb && k->inst == inst && k->fkt == fkt && k->op == op;
}

int wheel_key_format(const struct wheel_key *k, char *out, size_t cap)
{
    int at = snprintf(out, cap, "%02X %02X %03X %X %u ", k->fb, k->inst, k->fkt, k->op, k->len);
    unsigned i;
    for (i = 0; i < k->len && at > 0 && (size_t)at + 3 <= cap; ++i) at += snprintf(out + at, cap - (size_t)at, "%02X", k->idle[i]);
    return at > 0 && i == k->len ? at : 0;
}

int wheel_key_parse(const char *text, struct wheel_key *k)
{
    unsigned fb, inst, fkt, op, len, i, byte;
    char hex[40];
    struct wheel_key r;
    if (sscanf(text, "%x %x %x %x %u %39s", &fb, &inst, &fkt, &op, &len, hex) != 6) return 0;
    if (fb > 0xFF || inst > 0xFF || fkt > 0xFFF || op > 0xF || len < 1 || len > 8 || strlen(hex) != 2 * len) return 0;
    memset(&r, 0, sizeof r);
    r.fb = (uint8_t)fb; r.inst = (uint8_t)inst; r.fkt = (uint16_t)fkt; r.op = (uint8_t)op; r.len = (uint8_t)len;
    for (i = 0; i < len; ++i) {
        if (sscanf(hex + 2 * i, "%2x", &byte) != 1) return 0;
        r.idle[i] = (uint8_t)byte;
    }
    *k = r;
    return 1;
}

void wheel_learn_init(struct wheel_learn *l) { memset(l, 0, sizeof *l); }

int wheel_learn_msg(struct wheel_learn *l, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p,
                    size_t n, uint64_t ms, struct wheel_key *out)
{
    struct wheel_fn_state *f = 0;
    unsigned i;
    int learned = 0;
    if ((fb == 0x05 && inst == 0x00) || n == 0 || n > sizeof f->now) return 0;   /* 05.00 is car data, not a button */
    for (i = 0; i < l->n && !f; ++i)
        if (is_key(&l->f[i].key, fb, inst, fkt, op)) f = &l->f[i];
    if (!f) {
        if (l->n == WHEEL_FUNCS) return 0;
        f = &l->f[l->n++];
        memset(f, 0, sizeof *f);
        f->key.fb = fb; f->key.inst = inst; f->key.fkt = fkt; f->key.op = op;
        memcpy(f->now, p, n);
        f->now_len = (uint8_t)n;
        f->since = ms;
        return 0;
    }
    if (same(f->now, f->now_len, p, n)) return 0;
    if (!f->changed) {
        if (ms - f->since >= WHEEL_STEADY_MS) {   /* a steady value just changed: maybe the button */
            memcpy(f->key.idle, f->now, f->now_len);
            f->key.len = f->now_len;
            f->changed = 1;
            f->idle_since = ms;   /* here: when the change began */
        }
        f->since = ms;
    } else if (same(f->key.idle, f->key.len, p, n)) {
        const uint64_t held = ms - f->idle_since;
        learned = held >= WHEEL_HOLD_MS && held <= WHEEL_LEARN_MAX;
        if (learned) *out = f->key;
        f->changed = 0;
        f->since = ms;
    }
    memcpy(f->now, p, n);
    f->now_len = (uint8_t)n;
    return learned;
}

void wheel_watch_init(struct wheel_watch *w, const struct wheel_key *k)
{
    memset(w, 0, sizeof *w);
    w->key = *k;
}

int wheel_watch_poll(struct wheel_watch *w, uint64_t ms)
{
    if (!w->down || w->fired || ms - w->since < WHEEL_HOLD_MS) return 0;
    w->fired = 1;
    return 1;
}

int wheel_watch_msg(struct wheel_watch *w, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p,
                    size_t n, uint64_t ms)
{
    if (!is_key(&w->key, fb, inst, fkt, op)) return 0;
    if (same(w->key.idle, w->key.len, p, n)) {
        w->down = w->fired = 0;
        return 0;
    }
    if (!w->down) {
        w->down = 1;
        w->fired = 0;
        w->since = ms;
    }
    return wheel_watch_poll(w, ms);
}
