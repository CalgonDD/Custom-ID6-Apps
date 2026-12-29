// Warm-up estimate. Pure state, no HMI calls.
#ifndef WARM_PROGRESS_H
#define WARM_PROGRESS_H

#include "warm_frame.h"

// The default targets; 2026-12-07 the driver can choose others (src/mtemps.cpp, OPTIONS > Target temperatures).
// "Reached" drops back only below target - kWarmHysteresis (the defaults' 81/70/35), so it does not flicker.
static const double kWarmDefaultTarget[WARM_COUNT]={85,75,40};
static const double kWarmHysteresis[WARM_COUNT]={4,5,5};

class WarmProgress {
    uint64_t anchor_[WARM_COUNT];
    double baseline_[WARM_COUNT], rate_[WARM_COUNT];
    double target_[WARM_COUNT];
    bool reached_;
public:
    WarmProgress() { for (unsigned i=0;i<WARM_COUNT;++i) target_[i]=kWarmDefaultTarget[i]; reset(); }
    // A new target counts from the next update (the trend so far is kept).
    void setTarget(unsigned i, double celsius) { if (i<WARM_COUNT) target_[i]=celsius; }
    double target(unsigned i) const { return i<WARM_COUNT ? target_[i] : 0; }

    void reset() {
        reached_=false;
        for (unsigned i=0;i<WARM_COUNT;++i) {
            anchor_[i]=0;
            baseline_[i]=rate_[i]=0;
        }
    }

    // Positive estimates require a rising trend for every fluid still below its target.
    int update(const warm_frame& frame, unsigned valid) {
        if (valid != (1u<<WARM_COUNT)-1) reached_=false;
        bool all=true, estimate=true;
        double longest=0;
        for (unsigned i=0;i<WARM_COUNT;++i) {
            if (!(valid & (1u<<i))) {
                anchor_[i]=0;
                rate_[i]=0;
                all=estimate=false;
                continue;
            }
            const uint64_t stamp=frame.sample[i];
            const double value=frame.celsius[i];
            if (!anchor_[i] || stamp<anchor_[i] || stamp-anchor_[i]>45000) {
                anchor_[i]=stamp;
                baseline_[i]=value;
                rate_[i]=0;
            } else if (stamp-anchor_[i]>=15000) {
                rate_[i]=(value-baseline_[i])*1000/(stamp-anchor_[i]);
                anchor_[i]=stamp;
                baseline_[i]=value;
            }
            if (value<(reached_ ? target_[i]-kWarmHysteresis[i] : target_[i])) all=false;
            if (value>=target_[i]) rate_[i]=0;
            else {
                if (rate_[i]<0.015) estimate=false;
                else {
                    const double seconds=(target_[i]-value)/rate_[i];
                    if (seconds>longest) longest=seconds;
                }
            }
        }
        reached_=all;
        if (all) return 0;
        return estimate && longest>0 && longest<=1800 ? static_cast<int>(longest+0.99) : -1;
    }
};

#endif
