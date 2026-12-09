/* Host MGFlasher worker only: what the fake DSI does when the worker uses MOST (2026-12-09: MGFlasher may use the
 * MOST tunnel like BM3; its requests are 5-7 bytes). ID6_FAKE_MOST unset: no library. "up": a Gen 2 MG Flasher DME
 * holding map slot 2 that accepts writing map 2 (2E 6945 02 B0), echoes DID 6945 and reads map 2 back. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "most/dsi_abi.h"
#include "fake_dme.h"
#include "fake_dsi.h"

int most_fake_bind(void)
{
    static const uint8_t map2[] = {0x63, 0x02, 0x00};          /* Gen 2: little-endian */
    static const uint8_t ack[] = {0x6E, 0x69, 0x45};
    static const uint8_t echo[] = {0x63, 0x45, 0x69};          /* active DID 0x6945 */
    const char *mode = getenv("ID6_FAKE_MOST");
    fprintf(stderr, "FAKE-MOST bind %s\n", mode ? mode : "unset");
    if (!mode || strcmp(mode, "up")) return -1;
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_raw("231460107F3202", map2, sizeof map2);
    fake_dme_raw("2E694502B0", ack, sizeof ack);
    fake_dme_raw("231460107F1402", echo, sizeof echo);
    return 0;
}
