/* Host MxDrive worker only: what the fake DSI does when the worker uses MOST. ID6_FAKE_MOST unset: no library. "up": an
 * xDrive car in Park, engine running, its transfer case reading "clutch open" (so a rear request is confirmed).
 * "nolmv": the same car with nothing answering at 0x19. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

int most_fake_bind(void)
{
    static const uint8_t dsc[] = {0x62, 0xF1, 0x50, 0x0F, 0x18, 0x60}, lmv[] = {0x62, 0xF1, 0x50, 0x0F, 0x14, 0x80};
    static const uint8_t cap[] = {0x62, 0xDB, 0xE1, 0x01}, mode[] = {0x62, 0x40, 0x02, 0, 0, 0x28, 0, 0};
    static const uint8_t park[] = {0x62, 0xDA, 0x2E, 0x00, 0x01}, rpm[] = {0x41, 0x0C, 0x0A, 0x60}, speed[] = {0x41, 0x0D, 0};
    static const uint8_t ack[] = {0x6E, 0xDB, 0xE1};
    const char *how = getenv("ID6_FAKE_MOST");
    if (!how || (strcmp(how, "up") && strcmp(how, "nolmv"))) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("29/22F150", dsc, sizeof dsc);
    if (!strcmp(how, "up")) fake_dme_raw("19/22F150", lmv, sizeof lmv);
    fake_dme_raw("29/22DBE1", cap, sizeof cap);
    fake_dme_raw("19/224002", mode, sizeof mode);
    fake_dme_raw("18/22DA2E", park, sizeof park);
    fake_dme_raw("010C", rpm, sizeof rpm);
    fake_dme_raw("010D", speed, sizeof speed);
    fake_dme_raw("29/2EDBE100", ack, sizeof ack);
    return 0;
}
