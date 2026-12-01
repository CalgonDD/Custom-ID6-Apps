#include "hmi_deadline.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    uint64_t gate = hmi_defer_until(0, 1000, 1500);
    /* Open, immediate click, and another click must retain the transition. */
    assert(gate == 2500);
    gate = hmi_defer_until(gate, 1100, 400);
    assert(gate == 2500);
    gate = hmi_defer_until(gate, 1200, 400);
    assert(gate == 2500);
    /* A late click and restored focus must extend, rather than reset, it. */
    gate = hmi_defer_until(gate, 2400, 400);
    assert(gate == 2800);
    gate = hmi_defer_until(gate, 2600, 1500);
    assert(gate == 4100);
    gate = hmi_defer_until(gate, 2700, 400);
    assert(gate == 4100);
    /* Sweep the entire early-click window and both sides of expiry. */
    {
        unsigned click;
        for (click = 0; click < 3000; ++click) {
            uint64_t next = hmi_defer_until(2500, 1000 + click, 400);
            assert(next >= 2500 && next >= 1400 + click);
            assert(next == (1400 + click > 2500 ? 1400 + click : 2500));
        }
    }
    puts("HMI deadlines: early clicks retain settle; late clicks/refocus extend it.");
    return 0;
}
