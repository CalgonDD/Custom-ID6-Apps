/* Host MHybrid worker only: what the fake DSI does when mhybrid-qnx uses MOST. ID6_FAKE_MOST unset: no library.
 * "up": a DME answering OBD 01 05 (88 degC) and 01 42 (14.1 V). The fake stamps every tunnel reply with ECU 0x12
 * whatever was asked, so the battery unit (0x07) never answers - a car whose battery unit is not reachable
 * through the tunnel. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

int most_fake_bind(void)
{
    static const uint8_t coolant[] = {0x41, 0x05, 0x80};
    static const uint8_t volts[] = {0x41, 0x42, 0x37, 0x14};
    const char *mode = getenv("ID6_FAKE_MOST");
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    if (!mode || strcmp(mode, "up")) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("0105", coolant, sizeof coolant);
    fake_dme_raw("0142", volts, sizeof volts);
    return 0;
}
