/* Host MStrobe worker only: what the fake DSI does for mstrobe-qnx over MOST.
 * ID6_FAKE_MOST unset: no library, as on a unit without DSI. "up": a DME answering 22 F150; every other module is
 * silent - the usual situation on other cars. "fem", "bdc", "frm3", "led": that lighting family answering as itself
 * (replies are stamped with the asked ECU), like tests/test_mstrobe.py's car(rear="2e"), bdc_car(), frm_car() and
 * bdc_car(led=True) plus FLM02 modules at 0x43/0x44. "fem_stall": fem, silent from request 20 on.
 * ID6_FAKE_MOST_LOG=path: every request is written there at exit, one "EE/HEX" line each. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

#define RAW(prefix, ...) do { static const uint8_t r_[] = {__VA_ARGS__}; fake_dme_raw(prefix, r_, sizeof r_); } while (0)

static void dump_log(void)
{
    const char *path = getenv("ID6_FAKE_MOST_LOG");
    if (path) fake_dme_dump(path);
}

static void session(const char *ecu)   /* 10 03 / 10 01 at that ECU */
{
    char p[8];
    snprintf(p, sizeof p, "%s/1003", ecu); RAW(p, 0x50, 0x03);
    snprintf(p, sizeof p, "%s/1001", ecu); RAW(p, 0x50, 0x01);
}

static void bdc(int led)
{
    uint8_t states[3 + 36] = {0x62, 0x45, 0x00};
    states[3 + 0x00] = states[3 + 0x0F] = 0xFF;
    states[3 + 1] = states[3 + 2] = states[3 + 3] = states[3 + 4] = 1;
    if (led) states[3 + 0x12] = states[3 + 0x13] = 0xFF;
    RAW("40/22F150", 0x62, 0xF1, 0x50, 0x0A, 0x0B, 0x0C);
    RAW("40/22D542", 0x62, 0xD5, 0x42, 0x00);
    fake_dme_raw("40/224500", states, sizeof states);
    session("40");
    fake_dme_positive("40/2F4501");
    RAW("40/2ED542", 0x6E, 0xD5, 0x42);
    if (led) {   /* FLM02 left/right */
        RAW("43/22D7A7", 0x62, 0xD7, 0xA7, 0x01); RAW("44/22D7A7", 0x62, 0xD7, 0xA7, 0x01);
        session("43"); session("44");
        fake_dme_positive("43/2ED6DC"); fake_dme_positive("44/2ED6DC");
    }
}

static void flm01(void)   /* bdc with FLM01 headlights: 28-byte commands, the longest sent through the tunnel */
{
    static const uint8_t list[3 + 26] = {0x62, 0xD6, 0x3A, 1, 2, 3, 4, 5, 6, 8, 18, 20, 17};
    bdc(0);
    RAW("43/22D7A7", 0x7F, 0x22, 0x31); RAW("44/22D7A7", 0x7F, 0x22, 0x31);
    fake_dme_raw("43/22D63A", list, sizeof list); fake_dme_raw("44/22D63A", list, sizeof list);
    session("43"); session("44");
    RAW("43/31013000", 0x71, 0x01, 0x30, 0x00); RAW("44/31013000", 0x71, 0x01, 0x30, 0x00);
    RAW("43/31023000", 0x71, 0x02, 0x30, 0x00); RAW("44/31023000", 0x71, 0x02, 0x30, 0x00);
}

static void fem(void)
{
    static const uint8_t front[3 + 34] = {0x62, 0x45, 0x00, 0xFF, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0, 0,
                                          0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                          0xFF, 0xFF};
    static const uint8_t rear[3 + 16] = {0x62, 0x45, 0x00, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    RAW("40/22F150", 0x62, 0xF1, 0x50, 0x0F, 0x16, 0xB0);
    RAW("40/22D542", 0x62, 0xD5, 0x42, 0x00);
    fake_dme_raw("40/224500", front, sizeof front);
    RAW("72/22F150", 0x62, 0xF1, 0x50, 0x0F, 0x16, 0xC0);
    fake_dme_raw("72/224500", rear, sizeof rear);
    session("40"); session("72");
    RAW("40/2E4501", 0x7F, 0x2E, 0x31);   /* 0x4501 is not writable at the FEM */
    fake_dme_positive("40/2F4501");
    RAW("40/2ED542", 0x6E, 0xD5, 0x42);
    fake_dme_positive("72/2E4501");   /* the REM takes 2E (car(rear="2e")) */
}

static void frm3(void)
{
    static const uint8_t d530[3 + 12] = {0x62, 0xD5, 0x30};
    fake_dme_raw("72/22D530", d530, sizeof d530);
    session("72");
    RAW("72/2ED542", 0x6E, 0xD5, 0x42);
    fake_dme_positive("72/2F01");
}

int most_fake_bind(void)
{
    static const uint8_t dme_version[] = {0x62, 0xF1, 0x50, 0x0A, 0x1B, 0x2C};
    const char *mode = getenv("ID6_FAKE_MOST");
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    if (!mode) return -1;
    if (strcmp(mode, "up") && strcmp(mode, "fem") && strcmp(mode, "fem_stall") && strcmp(mode, "bdc") &&
        strcmp(mode, "frm3") && strcmp(mode, "led") && strcmp(mode, "flm01"))
        return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("22F150", dme_version, sizeof dme_version);
    if (!strncmp(mode, "fem", 3)) fem();
    if (!strcmp(mode, "bdc")) bdc(0);
    if (!strcmp(mode, "led")) bdc(1);
    if (!strcmp(mode, "flm01")) flm01();
    if (!strcmp(mode, "frm3")) frm3();
    if (!strcmp(mode, "fem_stall")) fake_dme_silent_window(20, -1);
    atexit(dump_log);
    return 0;
}
