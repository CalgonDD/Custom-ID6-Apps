/* Host MBoost collector only: the fake DSI for MBoost over the MOST tunnel. ID6_FAKE_MOST "up": a DME answering
 * every gauge DID. The fake stamps every reply with ECU 0x12, so the gearbox read (EGS 0x18, DA12) never gets a
 * reply from the gearbox - a car whose tunnel does not reach the EGS. At exit it prints how often each read was
 * asked (FAKE-COUNT <hex> <n>) so the test can check the gearbox read is paused, not repeated every cycle. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

static void counts(void)
{
    static const char *const reads[] = {"224201", "225889", "22580F", "22DA12", "2256D7", "224300", "224CF0",
                                        "224841", "224517", "015C"};
    unsigned i;
    for (i = 0; i < sizeof reads / sizeof reads[0]; ++i)
        fprintf(stderr, "FAKE-COUNT %s %d\n", reads[i], fake_dme_count(reads[i]));
}

int most_fake_bind(void)
{
    static const uint8_t two[] = {0x01, 0x20};
    static const unsigned dids[] = {0x4201, 0x4205, 0x5889, 0x4A49, 0x580F, 0x56D7, 0x586F, 0x4300};
    const char *mode = getenv("ID6_FAKE_MOST");
    unsigned i;
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    /* "coolant-obd" (2026-12-09): the BMW coolant DID 4300 is refused (NRC 31) and only the OBD coolant PID 05
       answers (41 05 82 = 90 C), as on a car whose tunnel does not carry that DID; OBD oil temperature 5C too. */
    static const uint8_t coolant_obd[] = {0x41, 0x05, 0x82}, oil_obd[] = {0x41, 0x5C, 0x82};
    const int obd = mode && !strcmp(mode, "coolant-obd");
    /* "ethanol" (2026-12-11, GitHub issue 19): MHD's monitor read 2C 88 01 answers 6C 88 + 36 bytes, the active
       ethanol at reply[17] (42 %); the reply does not echo the 01. */
    const int eth = mode && !strcmp(mode, "ethanol");
    uint8_t eth_reply[38] = {0x6C, 0x88};
    /* "dde8" (2026-12-12, GitHub issue 26, G30 530d): a diesel DDE8 answering only its own DIDs (d83bx7c0):
       ambient 1000 hPa, boost 2000 hPa, charge air 40 C, rail, oil 3.5 bar, coolant 90 C, lambda 1.5, oil 100 C. */
    static const struct { uint16_t did; uint8_t v[2]; } dde8[] = {
        {0x4CF0, {0x80, 0x00}}, {0x4841, {0x33, 0x33}}, {0x4843, {0x36, 0xB0}}, {0x4748, {0x7F, 0xFF}},
        {0x4B5E, {0x0D, 0xAC}}, {0x461B, {0x4A, 0x38}}, {0x4AF4, {0x05, 0xDC}}, {0x4517, {0x4E, 0x20}}};
    const int diesel = mode && !strcmp(mode, "dde8");
    /* "dde-slot" (GitHub issue 18): refuses every plain read and answers through the F303 slot only. The fake's
       replies depend on what was asked before, so the latest asked comes first: oil 100 C, boost, ambient. */
    const int slot = mode && !strcmp(mode, "dde-slot");
    static const uint8_t ci[] = {0x41, 0x01, 0x00, 0x0F, 0x00, 0x00}, oil[] = {0x62, 0xF3, 0x03, 0x4E, 0x20},
                         boost[] = {0x62, 0xF3, 0x03, 0x33, 0x33}, amb[] = {0x62, 0xF3, 0x03, 0x80, 0x00};
    /* "mshift" (GitHub issue 48): engine speed 3000 rpm and 80 km/h; "mshift-no-speed": the road speed never answers. */
    static const uint8_t rpm[] = {0x41, 0x0C, 0x2E, 0xE0}, kph[] = {0x41, 0x0D, 0x50};
    const int shift = mode && !strncmp(mode, "mshift", 6);
    if (!mode || (strcmp(mode, "up") && !obd && !eth && !diesel && !slot && !shift)) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    if (diesel) for (i = 0; i < sizeof dde8 / sizeof dde8[0]; ++i) fake_dme_plain(dde8[i].did, dde8[i].v, 2);
    else if (slot) {
        fake_dme_raw("0101", ci, sizeof ci);
        fake_dme_positive("2C03F303");
        fake_dme_positive("2C01F3034CF0");
        fake_dme_positive("2C01F3034841");
        fake_dme_positive("2C01F3034517");
        fake_dme_raw_after("2C01F3034517", "22F303", oil, sizeof oil);
        fake_dme_raw_after("2C01F3034841", "22F303", boost, sizeof boost);
        fake_dme_raw_after("2C01F3034CF0", "22F303", amb, sizeof amb);
    } else for (i = 0; i < sizeof dids / sizeof dids[0]; ++i) fake_dme_plain((uint16_t)dids[i], two, sizeof two);
    if (obd) {
        fake_dme_refuse("224300", 0x31, 0);
        fake_dme_raw("0105", coolant_obd, sizeof coolant_obd);
        fake_dme_raw("015C", oil_obd, sizeof oil_obd);
    }
    if (shift) {
        fake_dme_raw("010C", rpm, sizeof rpm);
        if (!strcmp(mode, "mshift")) fake_dme_raw("010D", kph, sizeof kph);
    }
    if (eth) { eth_reply[17] = 42; fake_dme_raw("2C8801", eth_reply, sizeof eth_reply); }
    atexit(counts);
    return 0;
}
