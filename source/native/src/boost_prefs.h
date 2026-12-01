// MBoost settings and alerts.
// File format kept ('G', 2, colour, 8 choices), so older settings files still load. Saved with
// small_file.h (no fsync); a first start with no file takes the old MBoost colour and Metric/Imperial choice.
// Pure state; no HMI calls.
#ifndef MBOOST_PREFS_H
#define MBOOST_PREFS_H

#include "gauge_core.h"
#include "small_file.h"

#include <stdio.h>
#include <stdlib.h>

enum BoostSetting {
    BOOST_PRESSURE, BOOST_SPEED, BOOST_TEMPERATURE, BOOST_STYLE,
    BOOST_CHIME, BOOST_COOLANT_ALERT, BOOST_OIL_TEMP_ALERT, BOOST_OIL_PRESSURE_ALERT,
    BOOST_SETTING_COUNT
};

static const unsigned char kBoostChoices[BOOST_SETTING_COUNT] = {3, 2, 2, 2, 2, 10, 10, 6};

struct BoostPreferences {
    unsigned color;
    unsigned char choice[BOOST_SETTING_COUNT];

    BoostPreferences() : color(0) {
        for (unsigned i = 0; i < BOOST_SETTING_COUNT; ++i) choice[i] = 0;
    }

    // true when the file was there and valid.
    bool load(const char* path, unsigned colors) {
        FILE* file = fopen(path, "rb");
        if (!file) return false;
        unsigned char data[3 + BOOST_SETTING_COUNT];
        size_t length = fread(data, 1, sizeof data, file);
        bool complete = fgetc(file) == EOF && !ferror(file);
        fclose(file);
        if (!complete || length < 4 || data[0] != 'G' || data[2] >= colors) return false;
        if (data[1] == 1 && length == 4 && data[3] <= 1) {
            color = data[2];
            choice[BOOST_PRESSURE] = choice[BOOST_SPEED] = choice[BOOST_TEMPERATURE] = data[3];
            return true;
        }
        if (data[1] != 2 || length != sizeof data) return false;
        unsigned char& floor = data[3 + BOOST_OIL_PRESSURE_ALERT];   // early betas allowed up to 60 psi
        const unsigned char maximum = kBoostChoices[BOOST_OIL_PRESSURE_ALERT] - 1;
        if (floor > maximum && floor <= 12) floor = maximum;
        for (unsigned i = 0; i < BOOST_SETTING_COUNT; ++i)
            if (data[3 + i] >= kBoostChoices[i]) return false;
        color = data[2];
        for (unsigned i = 0; i < BOOST_SETTING_COUNT; ++i) choice[i] = data[3 + i];
        return true;
    }

    // The old MBoost (before 2026-11-23) kept "MBoost-color" (a number) and "MBoost-units" ('1' metric, '0'
    // imperial; no file = metric). Read once when the new file does not exist yet. Speed stays mph.
    void migrate(const char* colorFile, const char* unitsFile, unsigned colors) {
        char text[8] = {0};
        FILE* file = fopen(colorFile, "r");
        if (file) {
            size_t n = fread(text, 1, sizeof text - 1, file);
            fclose(file);
            text[n] = 0;
            unsigned value = static_cast<unsigned>(strtoul(text, 0, 10));
            if (n && value < colors) color = value;
        }
        int c = EOF;
        file = fopen(unitsFile, "r");
        if (file) { c = fgetc(file); fclose(file); }
        const unsigned char metric = c == '0' ? 0 : 1;
        choice[BOOST_PRESSURE] = metric;   // bar / psi
        choice[BOOST_TEMPERATURE] = metric;
    }

    bool save(const char* path) const {
        unsigned char data[3 + BOOST_SETTING_COUNT] = {'G', 2, static_cast<unsigned char>(color)};
        for (unsigned i = 0; i < BOOST_SETTING_COUNT; ++i) data[3 + i] = choice[i];
        return saveSmallFile(path, data, sizeof data);
    }

    int units(unsigned signal) const {
        if (signal == BD_SPEED) return choice[BOOST_SPEED];
        if (bd_is_pressure(signal)) return choice[BOOST_PRESSURE];
        return choice[BOOST_TEMPERATURE];
    }
};

inline double boostAlertThreshold(unsigned alarm, unsigned option) {
    if (alarm == 2) return option * 5.0 / 14.5037738;           // psi floor converted to bar
    return (220.0 + 5.0 * (option - 1) - 32.0) / 1.8;           // Fahrenheit limit converted to Celsius
}

// An alert needs 1.2 s over (or under) its limit to latch, and a margin back to clear.
class BoostAlerts {
    uint64_t since_[3];
    bool latched_[3];
public:
    BoostAlerts() { for (unsigned i = 0; i < 3; ++i) reset(i); }
    void reset(unsigned i) { since_[i] = 0; latched_[i] = false; }

    bool evaluate(unsigned i, bool enabled, bool fresh, double value, double threshold, uint64_t sample,
                  bool& entered) {
        entered = false;
        if (!enabled) { reset(i); return false; }
        if (!fresh) { since_[i] = 0; return false; }
        const double margin = i == 2 ? 0.2 : 3.0;
        if (latched_[i]) {
            const bool recovered = i == 2 ? value >= threshold + margin : value <= threshold - margin;
            if (recovered) reset(i);
        } else if (i == 2 ? value < threshold : value >= threshold) {
            if (!since_[i]) since_[i] = sample;
            if (sample >= since_[i] && sample - since_[i] >= 1200) entered = latched_[i] = true;
        } else {
            since_[i] = 0;
        }
        return latched_[i];
    }
};

#endif
