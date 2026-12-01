#ifndef HMI_DEADLINE_H
#define HMI_DEADLINE_H

#include <stdint.h>

/* A button's shorter quiet period must never cancel a page/focus settle.
 * Used from the serialized plugin callbacks; this is not a synchronization
 * primitive or proof that the HMI has completed its transition. */
static inline uint64_t hmi_defer_until(uint64_t current, uint64_t now, unsigned delay) {
    uint64_t next = now + delay;
    return current > next ? current : next;
}

#endif
