/* One MHybrid sample, sent by mhybrid-qnx to the MHybrid plugin over loopback UDP after every cycle. */
#ifndef HYBRID_FRAME_H
#define HYBRID_FRAME_H

#include <stdint.h>
#include "hybrid_proto.h"

enum {
    HYB_FRAME_PORT = 42916,    /* 42909 / 42915 the screen program; 42910-42914 are upstream iDriveDeck's */
    HYB_STALE_CYCLES = 3,      /* a reading this many cycles old shows "--" */
    HYB_NO_FRAME_MS = 10000    /* no frame this long: every reading "--" */
};

struct hybrid_frame {
    uint32_t cycle;                       /* counts from 1 */
    uint32_t sample_cycle[HYB_COUNT];     /* the cycle that read it, 0 = never */
    double value[HYB_COUNT];
    int32_t via_most;
    int32_t battery_silent;               /* 07 gave no answer for 3 cycles: only DD BC, every 10 s */
    char sgbd[12];                        /* "SME_F15", the index as hex when unknown, "" not read yet */
};

#endif
