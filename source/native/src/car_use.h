// A parked car is left alone (issue 99: requests that go on for ever keep it awake and empty its battery). An app that
// asks the car again and again by itself stops kCarIdleMs after the last sign of use: a press, its page opened, the
// engine turning or the car moving. src/mshift.cpp, mboost.cpp and mtemps.cpp have the same rule in their own code.
#ifndef CAR_USE_H
#define CAR_USE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const uint64_t kCarIdleMs = 600000u;

class CarUse {
    typedef bmw::BasicString<unsigned short> Text;
    typedef bmw::Delegate<bool, const Text&> Cds;
    uint64_t at_;
    bool listening_;

    static uint64_t monoMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
    }
    // iDrive's value, e.g. {"RPMSpeed":780}; between low and high it is a sign of use.
    void value(const Text& text, const char* key, double low, double high) {
        char t[160];
        size_t n = 0;
        const unsigned short* p = text.raw();
        while (p && p[n] && n < sizeof t - 1) { t[n] = p[n] < 0x80 ? static_cast<char>(p[n]) : '?'; ++n; }
        t[n] = 0;
        const char* at = strstr(t, key);
        at = at ? strchr(at, ':') : 0;
        const double v = at ? atof(at + 1) : 0;
        if (v >= low && v <= high) used(monoMs());
    }
    bool onRpm(const Text& text) { value(text, "\"RPMSpeed\"", 400, 10000); return true; }
    bool onSpeed(const Text& text) { value(text, "\"speedActual\"", 1, 400); return true; }
    // Not in listen(): the car's compiler (GCC 4.4) refuses these in a template.
    Cds handler(bool speed) {
        Cds d;
        d.m_obj = this;
        if (speed) d.m_exec = &Cds::execImpl<CarUse, &CarUse::onSpeed>;
        else d.m_exec = &Cds::execImpl<CarUse, &CarUse::onRpm>;
        return d;
    }

public:
    CarUse() : at_(0), listening_(false) {}
    void used(uint64_t now) { at_ = now; }
    bool inUse(uint64_t now) const { return now - at_ < kCarIdleMs; }
    // iDrive's own engine and road speed, which ask the car nothing. Called from a tick, and only once it is needed
    // (every extra listener is a call into iDrive).
    template <typename Page> void listen(Page* page, const char* app) {
        if (listening_) return;
        listening_ = true;
        bmw::BasicString<char> rpm("engine.RPMSpeed"), speed("driving.speedActual");
        cds_subscribe(page, app, rpm, handler(false));
        cds_subscribe(page, app, speed, handler(true));
    }
};
#endif
