// MHybrid: a plug-in hybrid's high-voltage battery, live (design docs/superpowers/specs/2026-12-10-mhybrid-design.md;
// owner-approved look D:/BMW APP DEV/Previews/MHybrid_2026-12-10). Every diagnostic request is made by mhybrid-qnx
// (src/mhybrid_worker.c), which reads what MHybrid-poll lists and sends a hybrid_frame on HYB_FRAME_PORT each cycle.
//
// Full-screen only, the MGFlasher way (tools/make_mhybrid.py, tools/tune_app.py): every page is the plain picture plus
// real buttons at the tile places; src/dash_screen.c draws everything. Nothing is written to iDrive.
//   100 the battery: 8 tiles + the power dial   103 Battery detail (the button; Back returns). Both are drawn as page
//   100: detail_ says which.
//   101 Choose tiles (OPTION)   102 Temperature units (OPTION)   OPTION "All back to default" (action 47)
// Rules:
//   - Live: the worker runs while page 100 is shown and is stopped when it is hidden (MTemps' back-off on deaths).
//   - Handlers only note presses; tick() acts on them (one per tick) and is the only place files are written.
//   - A reading older than HYB_HOLD_MS, or with no frame for HYB_NO_FRAME_MS, shows "--".
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MHybrid"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "hybrid_frame.h"
#include "dash_models_MHybrid.h"
#include "dash_ctl.h"
#include "lang.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace {
const unsigned kTick = 0x4D485942u;      // "MHYB"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const uint64_t kWorkerRetryMs = 2000u;
#ifndef MHYB_DASH_PROGRAM
#define MHYB_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MHybrid/dash-screen-qnx"
#define MHYB_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MHybrid/MHybrid_screen.pak"
#endif
#ifndef MHYB_WORKER
#define MHYB_WORKER "/var/opt/hmi/data/ID5/Plugins/MHybrid/mhybrid-qnx"
#endif
#ifndef MHYB_DATA_DIR
#define MHYB_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const DashConfig kDash = {"MHybrid", MHYB_DASH_PROGRAM, MHYB_DASH_PACK, MHYB_SCREEN_CONTROL_PORT,
                          MHYB_SCREEN_STATUS_PORT, MHYB_SCREEN_SURFACE};
const char kWorker[] = MHYB_WORKER;
const char kTilesFile[] = MHYB_DATA_DIR "/MHybrid-tiles";   // 8 reading numbers, "0 2 3 4 5 6 7 9\n"
const char kUnitsFile[] = MHYB_DATA_DIR "/MHybrid-units";   // "C\n" or "F\n"
const char kPollFile[] = MHYB_DATA_DIR "/MHybrid-poll";     // what the worker reads (src/mhybrid_worker.c)
const char kDetailPoll[] = "1 8 9 10 11 12 13 14 15\n";
const unsigned kTextSize = 384u;   // 3x DashCtl's limit: a translated text is cut there, between letters (as src/mservice.cpp)
const unsigned kTiles = 8u;
const unsigned kDefaultTiles[kTiles] = {HYB_CHARGE, HYB_HEALTH, HYB_VOLT, HYB_CURRENT, HYB_BATT_COOL, HYB_ENG_COOL,
                                        HYB_12V, HYB_CELL_MAX};
// raAction ids and text models (tools/make_mhybrid.py)
enum { kCelsius = 41u, kFahrenheit = 42u, kDefaults = 47u, kSelectTile0 = 60u, kPickReading0 = 70u,
       kPressIds = 86u };
enum { kPlaceSelect0 = 1u, kPlaceReading0 = 9u, kPlaceCelsius = 25u };
enum { kTStatus = 60u, kTWarn = 61u, kTMost = 62u, kTButton = 63u, kTValue0 = 64u, kTUnit0 = 72u, kTLabel0 = 80u,
       kTDial = 88u, kTDetail0 = 89u, kTDetailOk0 = 99u, kTChoose = 101u };
const char* const kLabel[HYB_PICKABLE] = {
    N_("CHARGE"), N_("REAL CHARGE"), N_("BATTERY HEALTH"), N_("PACK VOLTAGE"), N_("PACK CURRENT"), N_("BATTERY COOLANT"),
    N_("ENGINE COOLANT"), N_("12 V BATTERY"), N_("CELL TEMP LOW"), N_("CELL TEMP HIGH"), N_("CELL TEMP AVG"),
    N_("CONTACTORS"), N_("HV INTERLOCK"), N_("INSULATION"), N_("CHARGE LIMIT"), N_("DISCHARGE LIMIT")};
const char* const kName[HYB_PICKABLE] = {
    N_("Charge"), N_("Real charge"), N_("Health"), N_("Pack voltage"), N_("Pack current"), N_("Battery coolant"),
    N_("Engine coolant"), "12 V", N_("Cell temp lowest"), N_("Cell temp highest"), N_("Cell temp average"),
    N_("Contactors"), N_("HV interlock"), N_("Insulation"), N_("Charge limit"), N_("Discharge limit")};
// The detail view's ten tiles: readings, and -1 for the battery unit's name.
const int kDetailReading[10] = {HYB_REAL_CHARGE, HYB_CELL_MIN, HYB_CELL_MAX, HYB_CELL_AVG, HYB_CONTACTORS, HYB_HVIL,
                                HYB_INSULATION, -1, HYB_CHG_LIMIT, HYB_DIS_LIMIT};
const char* const kContactor[4] = {N_("OPEN"), N_("CLOSED"), N_("WELDED"), N_("UNDEFINED")};
template <unsigned K> struct Place {};

bool isTemperature(unsigned r) {
    return r == HYB_BATT_COOL || r == HYB_ENG_COOL || (r >= HYB_CELL_MIN && r <= HYB_CELL_AVG);
}

class MHybrid : public bmw::PluginApp {
    int socket_;
    pid_t child_;
    CarUse use_;
    unsigned generation_;
    WorkerBackoff backoff_;
    uint64_t retryAt_;
    hybrid_frame frame_;
    double value_[HYB_COUNT];        // the last value of each reading, and when it came (0 = never)
    uint64_t valueAt_[HYB_COUNT];
    uint64_t frameAt_;           // when the last frame came, 0 none

    unsigned tiles_[kTiles];
    bool fahrenheit_, detail_;
    unsigned selTile_;           // the tile Choose tiles is changing
    bool tilesDirty_, unitsDirty_;
    char shownPoll_[64];

    unsigned presses_[kPressIds];
    unsigned firstPress_;

    bool tickRunning_;
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, lastPage_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_, pageKnob_[3];
    char text_[kLastText - kFirstText + 1][kTextSize];

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
    }
    __attribute__((format(printf, 2, 3))) void trace(const char* fmt, ...) {
        char event[160];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(event, sizeof event, fmt, ap);
        va_end(ap);
        trace_event("MHybrid", event);
    }
    __attribute__((format(printf, 3, 4))) void put(unsigned model, const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text_[model - kFirstText], kTextSize, fmt, ap);
        va_end(ap);
    }

    // ---- saved files (read at start, written only from tick) ----
    static bool readLine(const char* path, char* line, size_t room) {
        FILE* f = fopen(path, "r");
        if (!f) return false;
        const bool ok = fgets(line, static_cast<int>(room), f) != 0;
        fclose(f);
        return ok;
    }
    static bool writeLine(const char* path, const char* line) {
        char tmp[256];
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        FILE* f = fopen(tmp, "w");
        if (!f) return false;
        const bool ok = fputs(line, f) >= 0;
        if (fclose(f) != 0 || !ok) { remove(tmp); return false; }
        return rename(tmp, path) == 0;
    }
    void defaults() {
        for (unsigned t = 0; t < kTiles; ++t) tiles_[t] = kDefaultTiles[t];
        fahrenheit_ = false;
    }
    void loadSettings() {
        defaults();
        char line[64] = "";
        if (readLine(kTilesFile, line, sizeof line)) {   // exactly 8 numbers 0-15, else the defaults
            unsigned got[kTiles], n = 0;
            const char* p = line;
            bool ok = true;
            while (ok && *p && *p != '\n') {
                char* end;
                const long v = strtol(p, &end, 10);
                if (end == p || v < 0 || v >= HYB_PICKABLE || n == kTiles) ok = false;
                else got[n++] = static_cast<unsigned>(v);
                p = end;
                while (*p == ' ') ++p;
            }
            if (ok && n == kTiles) for (unsigned t = 0; t < kTiles; ++t) tiles_[t] = got[t];
        }
        if (readLine(kUnitsFile, line, sizeof line)) fahrenheit_ = !strcmp(line, "F\n");
    }
    void saveSettings() {
        if (tilesDirty_) {
            char line[64];
            snprintf(line, sizeof line, "%u %u %u %u %u %u %u %u\n", tiles_[0], tiles_[1], tiles_[2], tiles_[3],
                     tiles_[4], tiles_[5], tiles_[6], tiles_[7]);
            if (!writeLine(kTilesFile, line)) trace("tiles_not_saved");
            tilesDirty_ = false;   // one attempt: a write that fails is not tried again at every tick
        }
        if (unitsDirty_) {
            if (!writeLine(kUnitsFile, fahrenheit_ ? "F\n" : "C\n")) trace("units_not_saved");
            unitsDirty_ = false;
        }
    }
    // What the worker should read: the detail view's readings, or the tiles plus the dial's voltage and current.
    void writePoll() {
        char line[64] = "";
        if (detail_) snprintf(line, sizeof line, "%s", kDetailPoll);
        else {
            bool want[HYB_PICKABLE] = {false};
            for (unsigned t = 0; t < kTiles; ++t) want[tiles_[t]] = true;
            want[HYB_VOLT] = want[HYB_CURRENT] = true;
            size_t used = 0;
            for (unsigned r = 0; r < HYB_PICKABLE; ++r)
                if (want[r]) used += static_cast<size_t>(snprintf(line + used, sizeof line - used, used ? " %u" : "%u", r));
            snprintf(line + used, sizeof line - used, "\n");
        }
        if (!strcmp(line, shownPoll_)) return;
        if (!writeLine(kPollFile, line)) trace("poll_not_saved");
        snprintf(shownPoll_, sizeof shownPoll_, "%s", line);   // one attempt for each change, as the settings
    }

    // ---- the worker ----
    bool pageShown() const { return (visibleMask_ & (1u | 1u << 3)) != 0; }   // 100 or 103
    void reap() {
        const bool was = child_ > 0;
        reap_worker(child_);
        if (!was || child_ > 0) return;
        const uint64_t next = backoff_.ended(nowMs(), kWorkerRetryMs, pageShown());
        if (next > retryAt_) retryAt_ = next;
    }
    void stopWorker() {
        reap();
        if (child_ > 0) { kill(child_, SIGTERM); trace("worker_stop pid=%d", child_); }
    }
    void runWorker(uint64_t now) {
        if (!pageShown()) { stopWorker(); return; }
        if (!use_.inUse(now)) {   // parked: no more requests, and a fresh start with the next sign of use
            use_.listen(this, "MHybrid");
            stopWorker();
            retryAt_ = 0;
            backoff_.reset();
            return;
        }
        if (child_ > 0 || now < retryAt_) return;
        char host[16];
        if (!installed_gateway(kWorker, host)) host[0] = 0;   // no saved gateway: the worker uses MOST
        const char* args[] = {kWorker, "--host", host, 0};
        child_ = trace_launch("MHybrid", this, args, -1);
        if (child_ > 0) { backoff_.launched(now); trace("worker_start pid=%d", child_); }
        retryAt_ = now + backoff_.pause(kWorkerRetryMs);
    }
    void readFrames(uint64_t now) {
        for (unsigned i = 0; i < 16u && socket_ >= 0; ++i) {   // keep only the newest
            hybrid_frame next;
            const ssize_t n = recv(socket_, &next, sizeof next, 0);
            if (n <= 0) break;
            if (n != static_cast<ssize_t>(sizeof next)) continue;
            frame_ = next;
            frameAt_ = now ? now : 1u;
            for (unsigned r = 0; r < HYB_COUNT; ++r)   // kept here, so a lost connection or a new worker does not blank it
                if (next.cycle && next.sample_cycle[r] == next.cycle) { value_[r] = next.value[r]; valueAt_[r] = frameAt_; }
            // Current flows: the high-voltage battery is switched on (driving, also without the engine, or charging).
            const double amps = next.value[HYB_CURRENT];
            if (next.cycle && next.sample_cycle[HYB_CURRENT] == next.cycle && (amps > 0.5 || amps < -0.5)) use_.used(now);
        }
    }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MHybrid", "press", this, Id);
        if (presses_[Id] < 1000u) ++presses_[Id];
        if (!firstPress_) firstPress_ = Id;
        use_.used(nowMs());
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        if (kFsPlacePage[K] != lastPage_) return true;
        knob_ = K;
        use_.used(nowMs());
        pageKnob_[kFsPlacePageIndex[K]] = K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MHybrid", "pageVisibility", this, Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s", Page, visible ? "shown" : "hidden");
        if (visible) { visibleMask_ |= 1u << (Page - 100u); use_.used(nowMs()); }
        else visibleMask_ &= ~(1u << (Page - 100u));
        if (Page == 100u && visible) backoff_.reset();
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(), visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MHybrid", "pageFocus", this, Page);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_ |= 1u << (Page - 100u); else focusMask_ &= ~(1u << (Page - 100u));
        if (focused) {
            use_.used(nowMs());
            detail_ = Page == 103u;
            lastPage_ = detail_ ? 100u : Page;
            dash_.pageSwitched();
            knob_ = pageKnob_[lastPage_ - 100u];
        }
        ensureTick();
        dashPages(nowMs(), focused);
        return true;
    }

    // ---- tick: acts on the presses ----
    void applyPresses() {
        const unsigned id = firstPress_;
        firstPress_ = 0;
        memset(presses_, 0, sizeof presses_);
        if (!id) return;
        if (id == kDefaults) {
            defaults();
            tilesDirty_ = unitsDirty_ = true;
        } else if (id == kCelsius || id == kFahrenheit) {
            fahrenheit_ = id == kFahrenheit;
            unitsDirty_ = true;
        } else if (id >= kSelectTile0 && id < kSelectTile0 + kTiles) {
            selTile_ = id - kSelectTile0;
        } else if (id >= kPickReading0 && id < kPickReading0 + HYB_PICKABLE) {
            tiles_[selTile_] = id - kPickReading0;
            tilesDirty_ = true;
        }
    }

    // ---- the screen ----
    bool fresh(uint64_t now) const { return frameAt_ && now - frameAt_ < HYB_NO_FRAME_MS; }
    // The reading's value if it is current, else false.
    bool reading(unsigned r, uint64_t now, double& v) const {
        if (!fresh(now) || r >= HYB_COUNT || !valueAt_[r] || now - valueAt_[r] >= HYB_HOLD_MS) return false;
        v = value_[r];
        if (isTemperature(r) && fahrenheit_) v = v * 9.0 / 5.0 + 32.0;
        return true;
    }
    // Something came from the battery unit itself, not only from the engine computer.
    bool batteryAnswered(uint64_t now) const {
        double v;
        for (unsigned r = 0; r < HYB_PICKABLE; ++r)
            if (r != HYB_ENG_COOL && r != HYB_12V && reading(r, now, v)) return true;
        return frame_.sgbd[0] != 0;
    }
    void format(unsigned r, uint64_t now, char* value, size_t room, const char*& unit) const {
        double v;
        unit = r == HYB_CHARGE || r == HYB_REAL_CHARGE || r == HYB_HEALTH ? "%"
             : r == HYB_VOLT || r == HYB_12V ? "V" : r == HYB_CURRENT || r == HYB_CHG_LIMIT || r == HYB_DIS_LIMIT ? "A"
             : isTemperature(r) ? (fahrenheit_ ? "\xb0" "F" : "\xb0" "C") : r == HYB_INSULATION ? "kOhm" : "";
        if (!reading(r, now, v)) { snprintf(value, room, "--"); return; }
        switch (r) {
        case HYB_CHARGE: case HYB_HEALTH: case HYB_ENG_COOL: case HYB_INSULATION: case HYB_CHG_LIMIT:
        case HYB_DIS_LIMIT: snprintf(value, room, "%.0f", v); break;
        case HYB_CURRENT: snprintf(value, room, "%+.1f", v); break;
        case HYB_CONTACTORS: snprintf(value, room, "%s", kContactor[static_cast<unsigned>(v) & 3u]); break;
        case HYB_HVIL: snprintf(value, room, "%s", v >= 1 ? N_("OK") : N_("NOT OK")); break;
        default: snprintf(value, room, "%.1f", v); break;
        }
        if (r == HYB_CURRENT && v < 0.05 && v > -0.05) snprintf(value, room, "0.0");
    }
    // The bar over a tile: its picture, or blank for readings without one.
    unsigned barImage(unsigned r, uint64_t now) const {
        double v, lo = 0, hi = 100;
        bool blue = false;
        switch (r) {
        case HYB_CHARGE: case HYB_REAL_CHARGE: case HYB_HEALTH: break;
        case HYB_ENG_COOL: hi = 120; break;
        case HYB_12V: lo = 11; hi = 15; break;
        case HYB_BATT_COOL: case HYB_CELL_MIN: case HYB_CELL_MAX: case HYB_CELL_AVG: hi = 60; blue = true; break;
        default: return kFsBlank;
        }
        if (!reading(r, now, v)) return blue ? kBarBlue0 : kBarGreen0;
        if (isTemperature(r) && fahrenheit_) v = (v - 32.0) * 5.0 / 9.0;
        double k = (v - lo) / (hi - lo);
        if (k < 0) k = 0;
        if (k > 1) k = 1;
        return (blue ? kBarBlue0 : kBarGreen0) + static_cast<unsigned>(k * kBarSteps + 0.5);
    }
    unsigned dialImage(uint64_t now) const {
        double kw;
        if (!reading(HYB_POWER, now, kw)) return kDialEmpty;
        double i = (kw - kDialMin) / kDialStep + 0.5;
        if (i < 0) i = 0;
        if (i > kDialSteps - 1) i = kDialSteps - 1;
        return kDial0 + static_cast<unsigned>(i);
    }
    void fillTexts(unsigned page) {
        const uint64_t now = nowMs();
        memset(text_, 0, sizeof text_);
        if (page == 101u) {
            put(kTChoose, tr("Tile %u shows %s.  Pick a tile, then a reading."), selTile_ + 1u, tr(kName[tiles_[selTile_]]));
            return;
        }
        if (page != 100u) return;
        put(kTButton, "%s", detail_ ? N_("Back") : N_("Battery detail"));
        if (!fresh(now)) put(kTStatus, "%s", N_("Waiting for the car"));
        else if (frame_.battery_silent) put(kTWarn, "%s", N_("Hybrid battery not answering - get diagnostics and send them"));
        else if (frame_.sgbd[0] && strncmp(frame_.sgbd, "SME_", 4))
            put(kTWarn, tr("Battery unit %.11s not recognised - send diagnostics"), frame_.sgbd);
        else put(kTStatus, "%s", batteryAnswered(now) ? N_("OK - hybrid battery answering") : N_("Waiting for the car"));
        if (fresh(now) && frame_.via_most) put(kTMost, "%s", "MOST");
        const char* unit;
        if (detail_) {
            for (unsigned i = 0; i < 10u; ++i) {
                if (kDetailReading[i] < 0) {
                    put(kTDetail0 + i, "%.11s", fresh(now) && frame_.sgbd[0] ? frame_.sgbd : "--");
                    continue;
                }
                const unsigned r = static_cast<unsigned>(kDetailReading[i]);
                char value[32];
                format(r, now, value, sizeof value, unit);
                double v;
                const bool good = (r == HYB_CONTACTORS || r == HYB_HVIL) && reading(r, now, v) &&
                                  ((r == HYB_CONTACTORS && v == 1) || (r == HYB_HVIL && v == 1));
                if (good) put(kTDetailOk0 + (r == HYB_HVIL ? 1u : 0u), "%s", value);
                else put(kTDetail0 + i, unit[0] && strcmp(value, "--") ? "%s %s" : "%s", value, unit);
            }
            return;
        }
        for (unsigned t = 0; t < kTiles; ++t) {
            char value[32];
            format(tiles_[t], now, value, sizeof value, unit);
            put(kTValue0 + t, "%s", value);
            put(kTUnit0 + t, "%s", strcmp(value, "--") ? unit : "");
            put(kTLabel0 + t, "%s", kLabel[tiles_[t]]);
        }
        double kw;
        if (reading(HYB_POWER, now, kw)) put(kTDial, "%+.1f", kw);
        else put(kTDial, "%s", "--");
    }
    bool lit(unsigned k) const {
        if (k >= kPlaceSelect0 && k < kPlaceSelect0 + kTiles) return k - kPlaceSelect0 == selTile_;
        if (k >= kPlaceReading0 && k < kPlaceReading0 + HYB_PICKABLE) return k - kPlaceReading0 == tiles_[selTile_];
        if (k == kPlaceCelsius) return !fahrenheit_;
        if (k == kPlaceCelsius + 1u) return fahrenheit_;
        return false;
    }
    unsigned tilePicture(unsigned k) const { return kFsLit[k] && lit(k) ? kFsOnImage0 + k : kFsTileImage0 + k; }
    void dashValues() {
        const unsigned page = lastPage_;
        const uint64_t now = nowMs();
        const bool main = page == 100u && !detail_;
        for (unsigned i = 0; i < kFsPages; ++i) dash_.image(kFsBgModel0 + i, kFsPage[i] == page ? kFsBgImage0 + i : kFsBlank);
        dash_.image(kDetailBgModel, page == 100u && detail_ ? kDetailBgImage : kFsBlank);
        for (unsigned t = 0; t < kTiles; ++t) dash_.image(kBarModel0 + t, main ? barImage(tiles_[t], now) : kFsBlank);
        dash_.image(kDialModel, main ? dialImage(now) : kFsBlank);
        for (unsigned k = 0; k < kFsPlaces; ++k) {
            const bool here = kFsPlacePage[k] == page;
            dash_.image(kFsTileModel0 + k, here ? tilePicture(k) : kFsBlank);
            dash_.image(kFsRingModel0 + k, here && k == knob_ ? kFsRingImage[k] : kFsBlank);
        }
        fillTexts(page);
        for (unsigned i = 0; i < kTextModelCount; ++i) dash_.text(kTextModels[i], text_[kTextModels[i] - kFirstText]);
    }
    void dashPages(uint64_t now, bool focusIn = false) {
        if (!dash_.available()) return;
        if (visibleMask_) {
            noPageSince_ = 0;
            if (!dashVisible_) { dash_.pageShown(); dashVisible_ = true; }
        } else if (dashVisible_) {
            if (!noPageSince_) noPageSince_ = now;
            if (now - noPageSince_ >= kPageGoneMs) { dash_.pageHidden(); dashVisible_ = false; noPageSince_ = 0; }
        }
        if (visibleMask_ & focusMask_) {
            noFocusSince_ = 0;
            if (focusIn) dash_.focusBack();
            dashFocused_ = true;
        } else if (dashFocused_ && visibleMask_) {
            if (!noFocusSince_) noFocusSince_ = now;
            if (now - noFocusSince_ >= kFocusGoneMs) { dash_.focus(false); dashFocused_ = false; noFocusSince_ = 0; }
        }
    }
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    void registerCarData() {
        typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj = this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec = &Cds::execImpl<MHybrid, &MHybrid::onGear>;
        cds_subscribe(this, "MHybrid", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MHybrid, &MHybrid::onPdc>;
        cds_subscribe(this, "MHybrid", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MHybrid, &MHybrid::onContext>;
        cds_subscribe(this, "MHybrid", context, d);
        cdsRegistered_ = true;
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MHybrid","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MHybrid",shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (dash_.available()) ensureTick(kDashTickMs);
        return true;
    }
    void ensureTick(unsigned delay = kTickMs) {
        if (tickRunning_) return;
        tickRunning_ = true;
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u, data), delay);
    }
    void tick() {
        HmiTraceCall scope("MHybrid", "tick", this, generation_, !dash_.available());
        tickRunning_ = true;
        reap();
        const uint64_t now = nowMs();
        applyPresses();
        saveSettings();
        if (pageShown()) writePoll();
        runWorker(now);
        readFrames(now);
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
        if (dash_.available()) { dashValues(); dash_.tick(); }
        tickRunning_ = false;
        if (dashVisible_ || dash_.wantsFastTick()) ensureTick(kDashTickMs);
        else if (child_ > 0 || visibleMask_ || firstPress_ || tilesDirty_ || unitsDirty_) ensureTick();
    }
    void shutdown() {
        ++generation_;
        tickRunning_ = false;
        visibleMask_ = 0;
        stopWorker();
        child_ = -1;
        if (socket_ >= 0) { close(socket_); socket_ = -1; }
        dash_.shutdown();
    }

    typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec = &Action::execImpl<MHybrid, &MHybrid::onKnob<K> >;
        addHandler(kFsSelect0 + K, action);
        addKnobs(action, Place<K + 1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec = &Action::execImpl<MHybrid, &MHybrid::onPress<Id> >;
        addHandler(Id, action);
    }
    template <unsigned First, unsigned Count> void addPresses(Action& action, Place<Count>) {
        addPress<First>(action);
        addPresses<First + 1u>(action, Place<Count - 1u>());
    }
    template <unsigned First> void addPresses(Action&, Place<0u>) {}

public:
    MHybrid(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
            bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), socket_(-1), child_(-1), generation_(0), retryAt_(0),
          frameAt_(0), fahrenheit_(false), detail_(false), selTile_(0), tilesDirty_(false), unitsDirty_(false),
          firstPress_(0), tickRunning_(false), cdsRegistered_(false), dashVisible_(false), dashFocused_(true),
          visibleMask_(0), focusMask_(0), lastPage_(0), noPageSince_(0), noFocusSince_(0), knob_(0) {
        memset(&frame_, 0, sizeof frame_);
        memset(valueAt_, 0, sizeof valueAt_);
        memset(presses_, 0, sizeof presses_);
        memset(text_, 0, sizeof text_);
        shownPoll_[0] = 0;
        defaults();
        for (unsigned i = 0; i < 3u; ++i) pageKnob_[i] = kFsFirstPlace[i];
    }
    virtual ~MHybrid() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown();
        trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown();
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        loadSettings();
        socket_ = socket(AF_INET, SOCK_DGRAM, 0);
        if (socket_ >= 0) {
            struct sockaddr_in address;
            memset(&address, 0, sizeof address);
            address.sin_family = AF_INET;
            address.sin_port = htons(HYB_FRAME_PORT);
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (fcntl(socket_, F_SETFL, O_NONBLOCK) < 0 || fcntl(socket_, F_SETFD, FD_CLOEXEC) < 0 ||
                bind(socket_, reinterpret_cast<struct sockaddr*>(&address), sizeof address) < 0) {
                close(socket_);
                socket_ = -1;
            }
        }
        Action action;
        action.m_obj = this;
        addPresses<kCelsius>(action, Place<2u>());          // 41-42
        addPress<kDefaults>(action);                         // 47
        addPresses<kSelectTile0>(action, Place<kTiles>());   // 60-67
        addPresses<kPickReading0>(action, Place<16u>());     // 70-85
#define MHYB_PAGE(id) \
        action.m_exec = &Action::execImpl<MHybrid, &MHybrid::pageVisibility<id> >; addHandler(id, 11u, action); \
        action.m_exec = &Action::execImpl<MHybrid, &MHybrid::pageFocus<id> >; addHandler(id, 1u, action);
        MHYB_PAGE(100u) MHYB_PAGE(101u) MHYB_PAGE(102u) MHYB_PAGE(103u)
#undef MHYB_PAGE
        action.m_exec=&Action::execImpl<MHybrid,&MHybrid::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action, Place<0u>());
        const bool fullscreen = dash_.init(this, kDash);
        trace_event("MHybrid", fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
        ensureTick();
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key != kTick) return PluginApp::invokeDataUpdate(key, data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation != generation_) return true;
        tick();
        return true;
    }
};
}

extern "C" {
PluginAppInfo pluginAppInfo = {1, "MHybrid", "owner-development", 1, create_app<MHybrid>, destroy_app};
}
