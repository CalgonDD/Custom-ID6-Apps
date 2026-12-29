/* mtyres-qnx's loop (tyre_watch in src/most_vehicle.c) against the fake DSI: one Get per tyre function per period
 * at most, none for a function the car already sent, none without Vehicle 05.00, never a Notification Set. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "most/dsi_abi.h"
#include "most/dsi_client.h"
#include "most_vehicle.h"
#include "tyre_frame.h"
#include "fake_dsi.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static volatile sig_atomic_t g_stop;

int most_fake_bind(void) { return 0; }

static void put(uint8_t *b, size_t *n, const void *v, size_t k) { memcpy(b + *n, v, k); *n += k; }
static void put32(uint8_t *b, size_t *n, uint32_t v) { put(b, n, &v, 4); }
static void put16(uint8_t *b, size_t *n, uint16_t v) { put(b, n, &v, 2); }
static void put8(uint8_t *b, size_t *n, uint8_t v) { put(b, n, &v, 1); }

static void deliver_msg(uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                        const uint8_t *p, uint32_t len)
{
    uint8_t b[128];
    size_t n = 0;
    put32(b, &n, 0); put32(b, &n, 2); put32(b, &n, 0);
    put16(b, &n, dst); put16(b, &n, src);
    put8(b, &n, fb); put8(b, &n, inst); put16(b, &n, fkt); put8(b, &n, op);
    put32(b, &n, 0); put32(b, &n, len);
    put(b, &n, p, len);
    fake_dsi_deliver(0, 0x80000001u, b, n);
}

static int vehicle_listed, c02_broadcast;
static char answer;   /* 'C' Status, 'F' Error, 0 none */
static volatile int pending[3];
static int frames, max_frames;
static struct tyre_frame last;

static int slot(uint16_t fkt) { return fkt == 0xC01 ? 0 : fkt == 0xC02 ? 1 : fkt == 0xC09 ? 2 : -1; }

static void send_hook(const fake_req_t *r)
{
    if (r->id == 0x02 && r->n >= 10 && r->w[9].bytes[0] == 0x1) {
        uint16_t fkt;
        memcpy(&fkt, r->w[8].bytes, 2);
        if (slot(fkt) >= 0) __atomic_store_n(&pending[slot(fkt)], 1, __ATOMIC_RELEASE);
    }
}

static void run_hook(void *app)
{
    uint8_t b[64];
    size_t n = 0;
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 1); put16(b, &n, 0x0100); put16(b, &n, vehicle_listed ? 0x0500 : 0x0600);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        static const uint8_t st[] = {0x00, 0x00, 0x01, 0x00, 0x00},
                             pr[] = {0x00, 0xF0, 0x00, 0xF2, 0x00, 0xEE, 0x00, 0xF0},
                             tm[] = {0x00, 0x64, 0x00, 0x65, 0x00, 0x63, 0x00, 0x64}, err[] = {0x01};
        static const uint16_t fkts[] = {0xC01, 0xC02, 0xC09};
        static const uint8_t *pay[] = {st, pr, tm};
        static const uint32_t len[] = {5, 8, 8};
        int k;
        if (c02_broadcast) deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0xC02, 0xC, pr, 8);
        for (k = 0; k < 3; ++k) {
            if (!__atomic_exchange_n(&pending[k], 0, __ATOMIC_ACQ_REL) || !answer) continue;
            if (answer == 'F') deliver_msg(0x0100, 0x0123, 0x05, 0x00, fkts[k], 0xF, err, 1);
            else deliver_msg(0x0100, 0x0123, 0x05, 0x00, fkts[k], 0xC, pay[k], len[k]);
        }
        poll(0, 0, 20);
    }
}

static int gaps;   /* frames after the first with no fresh pressure */

static void on_frame(const struct tyre_frame *f, void *u)
{
    (void)u;
    if (frames > 0 && f->have_press != 1) gaps++;
    last = *f;
    if (++frames >= max_frames) g_stop = 1;
}

/* Runs tyre_watch for n periods of 200 ms; returns tyre_watch's result. */
static int run(int listed, int broadcast, char ans, int n)
{
    int rc;
    fake_dsi_reset();
    fake_dsi_set_run_hook(run_hook);
    fake_dsi_set_send_hook(send_hook);
    vehicle_listed = listed; c02_broadcast = broadcast; answer = ans;
    pending[0] = pending[1] = pending[2] = 0;
    frames = 0; max_frames = n; g_stop = 0; gaps = 0;
    memset(&last, 0, sizeof last);
    rc = tyre_watch(200, on_frame, NULL, &g_stop);
    fake_dsi_set_send_hook(NULL);
    return rc;
}

/* Gets per tyre function in the last run; fails on anything but a Get. */
static void count_gets(int out[3])
{
    int i;
    out[0] = out[1] = out[2] = 0;
    for (i = 0; i < fake_nreq; ++i) {
        const fake_req_t *r = &fake_req[i];
        uint16_t fkt;
        CHECK(r->id == 0x02 || r->id == 0x0F || r->id == 0x10);
        CHECK(dsi_request_allowed(r->id));
        if (r->id != 0x02) continue;
        memcpy(&fkt, r->w[8].bytes, 2);
        CHECK(r->w[9].bytes[0] == 0x1);
        CHECK(r->w[6].bytes[0] == 0x05 && r->w[7].bytes[0] == 0x00);
        CHECK(slot(fkt) >= 0);
        if (slot(fkt) >= 0) out[slot(fkt)]++;
    }
}

int main(void)
{
    int g[3];
    char text[8];

    /* tyre_word_text: a word with no value prints "--", not 6553.5 bar or 65495 C (emulator 2026-12-22) */
    CHECK(!strcmp(tyre_word_text(text, sizeof text, 24, 1), "2.4") && !strcmp(tyre_word_text(text, sizeof text, 100, 0), "60"));
    /* a car that hands the pressure over in kPa (240) shows the same 2.4 bar as one sending tenths of a bar (24) */
    CHECK(!strcmp(tyre_word_text(text, sizeof text, 240, 1), "2.4") && tyre_press_tenths(240) == 24 && tyre_press_tenths(24) == 24 && tyre_press_tenths(99) == 99 && tyre_press_tenths(100) == 10);
    CHECK(!strcmp(tyre_word_text(text, sizeof text, 0xFFFF, 1), "--") && !strcmp(tyre_word_text(text, sizeof text, 0xFFFF, 0), "--"));
    CHECK(!strcmp(tyre_word_text(text, sizeof text, 0xFFFC, 1), "--") && !strcmp(tyre_word_text(text, sizeof text, 0xFFFE, 0), "--"));

    /* tyre_worker_frames */
    CHECK(run(1, 0, 'C', 3) == 0);
    CHECK(frames == 3 && last.magic == TYRE_FRAME_MAGIC && last.seq == 3);
    CHECK(last.have_status == 1 && last.have_press == 1 && last.have_temp == 1);
    CHECK(last.press[0] == 240 && last.press[1] == 242 && last.press[2] == 238 && last.press[3] == 240);
    CHECK(last.temp[0] == 100 && last.temp[1] == 101 && last.temp[2] == 99 && last.temp[3] == 100);
    CHECK(last.status[2] == 1 && last.status[1] == 0);
    CHECK(fake_dsi_req_count(0x10) == 1);   /* unregistered at the end */

    /* tyre_worker_values_never_drop_out (seen on a car 2026-12-18: the page blanked every other period because our
       own answer made the next Get skip, and the value then aged past the freshness window by a few ms) */
    CHECK(run(1, 0, 'C', 12) == 0);
    CHECK(gaps == 0);

    /* tyre_worker_error_backs_off_to_period: one Get per function per period, not more */
    CHECK(run(1, 0, 'F', 3) == 0);
    count_gets(g);
    CHECK(g[0] >= 1 && g[0] <= 3 && g[1] >= 1 && g[1] <= 3 && g[2] >= 1 && g[2] <= 3);
    CHECK(last.have_press == 2 && last.have_temp == 2 && last.have_status == 2);

    /* tyre_worker_status_heard_needs_no_get: C02 arrives by itself */
    CHECK(run(1, 1, 'C', 3) == 0);
    count_gets(g);
    CHECK(g[1] == 0 && g[0] >= 1 && g[2] >= 1);
    CHECK(last.have_press == 1 && last.press[1] == 242);

    /* tyre_worker_no_vehicle: nothing sent, frames say nothing */
    CHECK(run(0, 0, 'C', 2) == 0);
    CHECK(fake_dsi_req_count(0x02) == 0);
    CHECK(frames == 2 && last.have_press == 0 && last.have_temp == 0 && last.have_status == 0);

    /* nothing answers at all */
    CHECK(run(1, 0, 0, 2) == 0);
    CHECK(last.have_press == 0);

    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("mtyres worker: Gets only, one per tyre function per period at most, none for a broadcast function or "
           "without Vehicle 05.00; frames carry the raw words.\n");
    return 0;
}
