/* Host MService worker only (build/mservice-most): the fake DSI for service status and reset over the MOST UDS
 * tunnel, no OBD. ID6_FAKE_MOST:
 *   "mixed"   the owner's car: cluster 0x60 0F163A (CBS 6), engine 0x12 0F2428 (CBS 6), DSC 0x29 0F1860 (CBS 5),
 *             each answering as itself; stopped (01 0D = 0); a reset takes (the owner's next 22 10 01 shows 100 %)
 *   "refuse"  the same, but the cluster refuses 2E 10 01 (NRC 22) and 22 10 02 gives reason 5 (moving)
 *   "stall"   the same, but every request after the engine's reset (request 8 of --cbs-reset 01) gets no answer
 * At exit: FAKE-COUNT <prefix> <n> for each write prefix and the speed read, so a test can check how often each
 * was sent. Item bytes are made up. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

static void counts(void)
{
    static const char *const sent[] = {"60/2E", "12/2E", "29/2E", "12/010D", "60/221002"};
    unsigned i;
    for (i = 0; i < sizeof sent / sizeof sent[0]; ++i) fprintf(stderr, "FAKE-COUNT %s %d\n", sent[i], fake_dme_count(sent[i]));
}

static void item(uint8_t *p, uint8_t id, uint8_t avail)
{
    const uint8_t one[12] = {id, 0x01, 0x2C, 0x01, 0x01, avail, 0xFF, 0x0F, 0x3F, 0xFF, 0, 0};
    memcpy(p, one, 12);
}

static void listing(const char *ecu_prefix, const char *after, const uint8_t *ids, unsigned n, uint8_t took_id)
{
    uint8_t r[3 + 12 * 8] = {0x62, 0x10, 0x01};
    unsigned i;
    for (i = 0; i < n; ++i) item(r + 3 + 12 * i, ids[i], ids[i] == took_id ? 0x64 : 0x50);
    fake_dme_raw_after(after, ecu_prefix, r, 3 + 12 * n);
}

int most_fake_bind(void)
{
    static const uint8_t k_ids[] = {0x01, 0x02, 0x03, 0x06, 0x11, 0x20}, e_ids[] = {0x01, 0x0D}, d_ids[] = {0x02, 0x06};
    static const uint8_t f60[] = {0x62, 0xF1, 0x50, 0x0F, 0x16, 0x3A}, f12[] = {0x62, 0xF1, 0x50, 0x0F, 0x24, 0x28},
                         f29[] = {0x62, 0xF1, 0x50, 0x0F, 0x18, 0x60}, stopped[] = {0x41, 0x0D, 0x00},
                         ok[] = {0x6E, 0x10, 0x01}, why[] = {0x62, 0x10, 0x02, 0x05};
    const char *mode = getenv("ID6_FAKE_MOST");
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    if (!mode || (strcmp(mode, "mixed") && strcmp(mode, "refuse") && strcmp(mode, "stall"))) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("60/22F150", f60, sizeof f60);
    fake_dme_raw("12/22F150", f12, sizeof f12);
    fake_dme_raw("29/22F150", f29, sizeof f29);
    fake_dme_raw("12/010D", stopped, sizeof stopped);
    listing("60/221001", "", k_ids, sizeof k_ids, 0);
    listing("12/221001", "", e_ids, sizeof e_ids, 0);
    listing("29/221001", "", d_ids, sizeof d_ids, 0);
    listing("12/221001", "12/2E10010101", e_ids, sizeof e_ids, 0x01);   /* oil reset took */
    listing("29/221001", "29/2E10010102", d_ids, sizeof d_ids, 0x02);   /* front pads */
    listing("60/221001", "60/2E10010103", k_ids, sizeof k_ids, 0x03);   /* brake fluid */
    fake_dme_raw("12/2E1001", ok, sizeof ok);
    fake_dme_raw("29/2E1001", ok, sizeof ok);
    if (!strcmp(mode, "refuse")) {
        fake_dme_refuse("60/2E1001", 0x22, 0);
        fake_dme_raw("60/221002", why, sizeof why);
    } else fake_dme_raw("60/2E1001", ok, sizeof ok);
    if (!strcmp(mode, "stall")) fake_dme_silent_window(9, -1);
    atexit(counts);
    return 0;
}
