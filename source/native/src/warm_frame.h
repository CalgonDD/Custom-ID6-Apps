/* One MTemps sample, sent by mtemp-qnx to the MTemps plugin over loopback UDP (once a second;
 * the readings in it are new every 3 seconds).
 * MTemps' frame between worker and page. */
#ifndef WARM_FRAME_H
#define WARM_FRAME_H

#include <stdint.h>

enum {
    WARM_PORT = 42943,      /* 42868/42869 until 2026-12-21: also SportDeck's and DPFDeck's; 42920 MBoost, 42861 lease, 42921 MShift, 42922 trace */
    WARM_STALE_MS = 10500,  /* a reading older than this shows "--": two missed 3 s reads are allowed */
    WARM_MOST_STALE_MS = 14000   /* one missed read and its 8 s pause */
};
enum { WARM_OIL, WARM_COOLANT, WARM_TRANS, WARM_COUNT };

struct warm_frame {
    uint64_t sample[WARM_COUNT];   /* CLOCK_MONOTONIC ms of the reading, 0 = none */
    double celsius[WARM_COUNT];
    int32_t via_most;              /* 1 when this frame came through the MOST tunnel */
    int32_t differential;          /* 1: the WARM_TRANS reading is the M differential's oil, not a gearbox (issue 52) */
    int32_t running;               /* 1: the engine turns (01 0C), or this car will not say; 0: off, or no answer */
};

#endif
