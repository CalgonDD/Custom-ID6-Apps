/* Host picture programs only: MOST as the memory button helper (src/memory_buttons.c) sees it. ID6_FAKE_BUTTONS names
 * a file with the 8 button values as hex ("0001000000000000" = a finger on button 2): the centre stack 15.0C answers a
 * Get of C02 with them. Unset: no MOST library, as on a PC. Every request is written to <file>.log. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dsi.h"

static const char *g_file;
static int g_asked;

static void put(uint8_t *b, size_t *n, const void *v, size_t k) { memcpy(b + *n, v, k); *n += k; }
static void put32(uint8_t *b, size_t *n, uint32_t v) { put(b, n, &v, 4); }
static void put16(uint8_t *b, size_t *n, uint16_t v) { put(b, n, &v, 2); }

static void sent(const fake_req_t *r) {
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s.log", g_file);
    if ((f = fopen(path, "a")) != 0) {
        if (r->id == 0x02 && r->n >= 9) {
            uint16_t fkt;
            memcpy(&fkt, r->w[8].bytes, 2);
            fprintf(f, "%02X.%02X.%03X.%X\n", r->w[6].bytes[0], r->w[7].bytes[0], fkt, r->w[9].bytes[0]);
            if (r->w[6].bytes[0] == 0x15 && fkt == 0xC02) __atomic_store_n(&g_asked, 1, __ATOMIC_RELEASE);
        } else fprintf(f, "request %02X\n", (unsigned)r->id);
        fclose(f);
    }
}

static void answer(void) {
    uint8_t b[64], p[8] = {0};
    char hex[17] = "";
    size_t n = 0;
    unsigned i, v;
    FILE *f = fopen(g_file, "r");
    if (f) { if (!fgets(hex, sizeof hex, f)) hex[0] = 0; fclose(f); }
    for (i = 0; i < 8 && sscanf(hex + 2 * i, "%2x", &v) == 1; ++i) p[i] = (uint8_t)v;
    put32(b, &n, 0); put32(b, &n, 2); put32(b, &n, 0);
    put16(b, &n, 0x0123); put16(b, &n, 0x0100);
    b[n++] = 0x15; b[n++] = 0x0C;
    put16(b, &n, 0xC02);
    b[n++] = 0xC;
    put32(b, &n, 0); put32(b, &n, 8);
    put(b, &n, p, 8);
    fake_dsi_deliver(0, 0x80000001u, b, n);
}

static void run_hook(void *app) {
    uint8_t b[64];
    size_t n = 0;
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 2); put16(b, &n, 0x0100); put16(b, &n, 0x0500); put16(b, &n, 0x0100); put16(b, &n, 0x150C);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        if (__atomic_exchange_n(&g_asked, 0, __ATOMIC_ACQ_REL)) answer();
        poll(0, 0, 5);
    }
}

int most_fake_bind(void) {
    g_file = getenv("ID6_FAKE_BUTTONS");
    if (!g_file) return -1;
    fake_dsi_reset();
    fake_dsi_set_run_hook(run_hook);
    fake_dsi_set_send_hook(sent);
    return 0;
}
