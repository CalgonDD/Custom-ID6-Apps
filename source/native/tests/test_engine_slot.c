/* The F303 slot over MOST (engine_family.h, GitHub issue 18). The reply does not say which DID it holds, so no other
 * worker of ours may get the diagnostic lease between the clear, the definition and the read. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "diagnostic_lease.h"
#include "engine_family.h"
#include "fake_dme.h"
#include "most/dsi_abi.h"

int most_fake_bind(void) { return 0; }

static volatile int done, taken, stolen;
static void *rival(void *unused) {
    while (!done) {
        int lock = reserve_gateway();
        if (lock < 0) continue;
        ++taken;
        if (fake_dme_count("2C03F303") != fake_dme_count("22F303")) ++stolen;
        close(lock);
        poll(0, 0, 1);
    }
    return unused;
}

int main(void) {
    static const uint8_t value[] = {0x62, 0xF3, 0x03, 0x12, 0x34};
    struct diag_link_cfg cfg;
    struct diag_link link;
    pthread_t t;
    unsigned raw = 0, i, good = 0;
    memset(&cfg, 0, sizeof cfg);
    cfg.transport = DIAG_MOST; cfg.kind = DIAG_LOOP; cfg.dsi_name = "slot-test";
    fake_dsi_reset();
    fake_dme_start(FAKE_UP);
    fake_dme_positive("2C03F303");
    fake_dme_positive("2C01F303");
    fake_dme_raw("22F303", value, sizeof value);
    diag_link_init(&link, &cfg);
    if (!diag_link_up(&link)) { puts("FAIL no tunnel"); return 1; }
    engine_diesel = 1;
    pthread_create(&t, 0, rival, 0);
    for (i = 0; i < 20; ++i) good += engine_read2(&link, 0x4517, &raw) == 1 && raw == 0x1234;
    done = 1;
    pthread_join(t, 0);
    if (good != 20 || !taken || stolen) { printf("FAIL good=%u taken=%d stolen=%d\n", good, taken, stolen); return 1; }

    /* A read that was never answered: its late reply must not be taken for the next DID's. */
    fake_dme_silent_window(1, -1);
    i = (unsigned)fake_dme_count("22F303");
    if (engine_read2(&link, 0x4517, &raw) != -3) { puts("FAIL silent read"); return 1; }
    fake_dme_silent_window(0, 0);
    if (engine_read2(&link, 0x4517, &raw) != -3 || fake_dme_count("22F303") != (int)i) { puts("FAIL no pause"); return 1; }
    diag_link_close(&link);
    fake_dme_stop();
    puts("engine slot: ok");
    return 0;
}
