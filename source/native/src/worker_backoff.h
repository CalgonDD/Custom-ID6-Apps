// How soon a plugin may launch its data worker again. Every launch is a spawn() (synchronous
// process-manager IPC) plus a gateway-ip.txt read on the HMI thread, so a worker that keeps dying
// - e.g. one that exits each time the OBD link is lost (diag_link_lost) - must not be relaunched
// every second or two indefinitely. Each worker that dies within kWorkerHealthyMs of its launch
// doubles the pause before the next launch, up to kWorkerBackoffMaxMs; one that ran longer resets
// it. Plain state, no HMI calls: safe to use from any handler or tick.
#ifndef WORKER_BACKOFF_H
#define WORKER_BACKOFF_H

#include <stdint.h>

const uint64_t kWorkerHealthyMs = 15000u;    // a worker that lived this long was not failing
const uint64_t kWorkerBackoffMaxMs = 30000u;
const unsigned kWorkerBackoffMaxShift = 5u;  // base << 5 is past the cap for any base used here

class WorkerBackoff {
    uint64_t launched_at_;  // 0: no worker of ours known to be running
    unsigned failures_;     // workers in a row that died young

public:
    WorkerBackoff() : launched_at_(0), failures_(0) {}
    // The pause after a launch, or after a death: base_ms doubled once per recent failure.
    uint64_t pause(uint64_t base_ms) const {
        const uint64_t pause = base_ms << failures_;
        return pause < kWorkerBackoffMaxMs ? pause : kWorkerBackoffMaxMs;
    }
    void launched(uint64_t now) { launched_at_ = now ? now : 1u; }
    // Our worker has gone. counts: it died on its own while it was wanted (not stopped by us
    // because the page was hidden). Returns the earliest time the next launch may happen.
    uint64_t ended(uint64_t now, uint64_t base_ms, bool counts) {
        const bool young = launched_at_ && now - launched_at_ < kWorkerHealthyMs;
        launched_at_ = 0;
        if (!counts) return now;
        if (!young) failures_ = 0;
        else if (failures_ < kWorkerBackoffMaxShift) ++failures_;
        return now + pause(base_ms);
    }
    // The page was opened again: start straight away, with no memory of earlier failures.
    void reset() { failures_ = 0; }
    unsigned failures() const { return failures_; }
};

#endif
