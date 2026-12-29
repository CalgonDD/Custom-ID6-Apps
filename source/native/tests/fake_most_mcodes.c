/* Host MCodes worker only: what the fake DSI does when the worker falls back to MOST.
 * ID6_FAKE_MOST unset: no library, as on a unit without DSI. "refuse": as "up" but every clear is
 * refused with NRC 22. "refuse-14": only BMW's own clear (14) is, the OBD one (04) works. "up": a DME answering MCodes' own
 * requests (fault read, info read, clear, info clear, battery voltage, both flap requests). The fake
 * "wheel": no DME; a wheel button (15.02.516) idle for 2.5 s, held for 2 s, then idle again. The fake
 * stamps every tunnel reply with ECU 0x12 whatever was asked, so a request to any other module gets
 * a reply naming the wrong ECU - which the worker must ignore and report as silent. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"
#include <poll.h>

static void put(uint8_t *b, size_t *n, const void *p, size_t len) { memcpy(b + *n, p, len); *n += len; }
static void put16(uint8_t *b, size_t *n, uint16_t v) { put(b, n, &v, 2); }
static void put32(uint8_t *b, size_t *n, uint32_t v) { put(b, n, &v, 4); }

static void wheel_hook(void *app)
{
    uint8_t b[128];
    size_t n = 0;
    int i;
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 1); put16(b, &n, 0x0200); put16(b, &n, 0x1502);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    for (i = 0; !__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE); ++i) {
        const uint8_t where[] = {0x15, 0x02}, op = 0xC, value[] = {0x00, i >= 50 && i < 90 ? 0x40 : 0x00};
        n = 0;
        put32(b, &n, 0); put32(b, &n, 2); put32(b, &n, 0);
        put16(b, &n, 0xFFFF); put16(b, &n, 0x0200);
        put(b, &n, where, 2); put16(b, &n, 0x516); put(b, &n, &op, 1);
        put32(b, &n, 0); put32(b, &n, 2); put(b, &n, value, 2);
        fake_dsi_deliver(0, 0x80000001u, b, n);
        poll(0, 0, 50);
    }
}

/* "silent": the server connects and refuses the client id request, as nothing else was ever seen from it. */
static void silent_hook(void *app)
{
    (void)app;
    fake_dsi_connect();
    fake_dsi_deliver(0x204, 0x80000000u, "", 0);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) poll(0, 0, 50);
}

int most_fake_bind(void)
{
    static const uint8_t codes[] = {0x59,0x02,0xFF,0x12,0x34,0x56,0x2F};   /* one confirmed code */
    static const uint8_t cleared[] = {0x54}, info_cleared[] = {0x71,0x01,0x0F,0x06};
    static const uint8_t volts[] = {0x41,0x42,0x31,0x2D};                   /* 12589 mV */
    static const uint8_t flap_release[] = {0x6F,0x60,0xFD,0x00}, flap_hold[] = {0x6F,0x60,0xFD,0x03};
    const char *mode = getenv("ID6_FAKE_MOST");
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    static const uint8_t refused[] = {0x7F,0x14,0x22}, extended[] = {0x50,0x03}, normal[] = {0x50,0x01};
    static const uint8_t refused_obd[] = {0x7F,0x04,0x22}, cleared_obd[] = {0x44};
    const int only14 = mode && !strcmp(mode, "refuse-14");
    const int refuse = only14 || (mode && !strcmp(mode, "refuse"));   /* issue 9: the DME refuses every clear */
    if (mode && !strcmp(mode, "silent")) {
        fake_dsi_reset();
        fake_dsi_set_run_hook(silent_hook);
        return 0;
    }
    if (mode && !strcmp(mode, "wheel")) {
        fake_dsi_reset();
        fake_dsi_set_run_hook(wheel_hook);
        return 0;
    }
    if (!mode || (strcmp(mode, "up") && !refuse)) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("19020C", codes, sizeof codes);
    if (refuse) {
        fake_dme_raw("14FFFFFF", refused, sizeof refused);
        fake_dme_raw("04", only14 ? cleared_obd : refused_obd, only14 ? sizeof cleared_obd : sizeof refused_obd);
        fake_dme_raw("1003", extended, sizeof extended);
        fake_dme_raw("1001", normal, sizeof normal);
    } else {
        fake_dme_raw("14FFFFFF", cleared, sizeof cleared);
    }
    fake_dme_raw("31010F06", info_cleared, sizeof info_cleared);
    fake_dme_raw("0142", volts, sizeof volts);
    fake_dme_raw("2F60FD00", flap_release, sizeof flap_release);
    fake_dme_raw("2F60FD03", flap_hold, sizeof flap_hold);
    return 0;
}
