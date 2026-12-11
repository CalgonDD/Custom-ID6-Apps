/* Host M Memory worker only: what the fake DSI does when mmemory-qnx records (tests/test_mmemory_worker.py).
 * ID6_FAKE_MOST unset: no library. "up": Vehicle 05.00 listed; every 100 ms C72 and CF3 Statuses and a 05.00.001
 * error (as the car sent, 2026-11-29). "nomdrive": 05.00 listed, only 001 errors (a car without M Drive). */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dsi.h"

static int g_mdrive;

static void put(uint8_t *b, size_t *n, const void *v, size_t k) { memcpy(b + *n, v, k); *n += k; }
static void put32(uint8_t *b, size_t *n, uint32_t v) { put(b, n, &v, 4); }
static void put16(uint8_t *b, size_t *n, uint16_t v) { put(b, n, &v, 2); }
static void put8(uint8_t *b, size_t *n, uint8_t v) { put(b, n, &v, 1); }

static void deliver(uint16_t fkt, uint8_t op, const uint8_t *p, uint32_t len)
{
    uint8_t b[128];
    size_t n = 0;
    put32(b, &n, 0); put32(b, &n, 2); put32(b, &n, 0);
    put16(b, &n, 0x0123); put16(b, &n, 0x0100);
    put8(b, &n, 0x05); put8(b, &n, 0x00); put16(b, &n, fkt); put8(b, &n, op);
    put32(b, &n, 0); put32(b, &n, len);
    put(b, &n, p, len);
    fake_dsi_deliver(0, 0x80000001u, b, n);
}

static void run_hook(void *app)
{
    static const uint8_t c72[] = {0x00, 0x00, 0x03, 0x01, 0x02, 0x03, 0x02, 0x01, 0x01, 0x00, 0x02};
    static const uint8_t cf3[] = {0x00, 0x02, 0x01, 0x03, 0x02, 0x03, 0x01, 0x00, 0x02, 0x03, 0xFF, 0xFF};
    static const uint8_t err[] = {0x20, 0x10, 0x0C, 0x72};
    uint8_t b[32];
    size_t n = 0;
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 1); put16(b, &n, 0x0100); put16(b, &n, 0x0500);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        if (g_mdrive) {
            deliver(0xC72, 0xC, c72, sizeof c72);
            deliver(0xCF3, 0xC, cf3, sizeof cf3);
        }
        deliver(0x001, 0xF, err, sizeof err);
        poll(0, 0, 100);
    }
}

int most_fake_bind(void)
{
    const char *mode = getenv("ID6_FAKE_MOST");
    if (!mode || (strcmp(mode, "up") && strcmp(mode, "nomdrive"))) return -1;
    g_mdrive = !strcmp(mode, "up");
    fake_dsi_reset();
    fake_dsi_set_run_hook(run_hook);
    return 0;
}
