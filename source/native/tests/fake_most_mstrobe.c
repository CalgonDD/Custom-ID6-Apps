/* Host MStrobe worker only: what the fake DSI does for mstrobe-qnx --most --identify.
 * ID6_FAKE_MOST unset: no library, as on a unit without DSI. "up": a DME answering 22 F150. The fake stamps
 * every tunnel reply with ECU 0x12 whatever was asked, so the lighting module (0x40) never answers - the
 * usual situation on other cars. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

int most_fake_bind(void)
{
    static const uint8_t dme_version[] = {0x62, 0xF1, 0x50, 0x0A, 0x1B, 0x2C};
    const char *mode = getenv("ID6_FAKE_MOST");
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    if (!mode || strcmp(mode, "up")) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("22F150", dme_version, sizeof dme_version);
    return 0;
}
