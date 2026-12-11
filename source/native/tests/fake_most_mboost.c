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
    static const char *const reads[] = {"224201", "225889", "22580F", "22DA12", "2256D7", "224300"};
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
    if (!mode || (strcmp(mode, "up") && !obd && !eth)) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    for (i = 0; i < sizeof dids / sizeof dids[0]; ++i) fake_dme_plain((uint16_t)dids[i], two, sizeof two);
    if (obd) {
        fake_dme_refuse("224300", 0x31, 0);
        fake_dme_raw("0105", coolant_obd, sizeof coolant_obd);
        fake_dme_raw("015C", oil_obd, sizeof oil_obd);
    }
    if (eth) { eth_reply[17] = 42; fake_dme_raw("2C8801", eth_reply, sizeof eth_reply); }
    atexit(counts);
    return 0;
}
