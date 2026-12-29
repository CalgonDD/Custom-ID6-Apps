#ifndef DRIVE_FRAME_H
#define DRIVE_FRAME_H

#include <stdint.h>

enum { DRIVE_PORT = 42921, DRIVE_STALE_MS = 750,
       DRIVE_HOLD_MS = 2000 };   /* MShift keeps the last value this long; MLaunch's timer must not */

struct drive_frame {
    uint64_t sampled_ms;
    int32_t rpm;
    int32_t kph;
};

#endif
