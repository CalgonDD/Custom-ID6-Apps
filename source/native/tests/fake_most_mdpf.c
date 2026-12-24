/* Host MDPF worker only: what the fake DSI does when the worker uses MOST. ID6_FAKE_MOST unset: no library. "dde7" /
 * "dde8": a running diesel that answers Start regeneration only when every one of its 100 bytes is right. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

static void reading(const char *did, const uint8_t *value, size_t n)
{
    char request[8];
    uint8_t reply[8] = {0x62, 0, 0};
    unsigned id;
    sscanf(did, "%4x", &id);
    reply[1] = (uint8_t)(id >> 8); reply[2] = (uint8_t)id;
    memcpy(reply + 3, value, n);
    snprintf(request, sizeof request, "22%s", did);
    fake_dme_raw(request, reply, n + 3);
}

int most_fake_bind(void)
{
    static const uint8_t rpm[] = {0x41, 0x0C, 0x0A, 0x60}, ack[] = {0x6E, 0x5F, 0xB4};
    static const uint8_t soot[] = {0x04, 0xB0}, zero[4] = {0}, fuel[] = {0x28, 0xF8};
    uint8_t index[] = {0x62, 0xF1, 0x50, 0x0F, 0x17, 0x40}, block[100] = {0x62, 0x5F, 0xB4}, sent[100] = {0x2E, 0x5F, 0xB4, 4, 6, 5};
    char hex[201];
    const char *how = getenv("ID6_FAKE_MOST");
    const int dde8 = how && !strcmp(how, "dde8");
    int i;
    if (!how || (!dde8 && strcmp(how, "dde7"))) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    for (i = 3; i < 100; ++i) block[i] = (uint8_t)(i - 2);
    if (dde8) {
        index[4] = 0x26; index[5] = 0x70;
        memcpy(sent + 3, block + 3, 97);
        memset(sent + 62, 0, 4);
    }
    sent[dde8 ? 46 : 48] = 0x4E; sent[dde8 ? 47 : 49] = 0x20;
    for (i = 0; i < 100; ++i) sprintf(hex + 2 * i, "%02X", sent[i]);
    fake_dme_raw("22F150", index, sizeof index);
    reading("44BE", soot, 2);
    reading("44BD", soot, 2);
    reading("44EF", fuel, 2);
    reading("44BF", soot, 2);   /* the wrong size: shown as unknown */
    reading("4458", fuel, 2);
    reading("467E", zero, 4);
    reading("44BB", zero, 1);
    reading("44C2", zero, 1);
    fake_dme_raw("225FB4", block, sizeof block);
    fake_dme_raw("010C", rpm, sizeof rpm);
    fake_dme_raw(hex, ack, sizeof ack);
    return 0;
}
