// MBoost: nine configurable gauges (bars or round dials) from 36 signals, coolant / oil temperature / oil
// pressure alerts with an optional soft chime, and a settings menu. Petrol only (no diesel profile). Data comes from
// Look: "Option A" (2026-11-23, tools/make_mboost_art.py): charcoal tiles, 16-segment LED bars, round dials, a
// bottom status strip; the "Range" colour shows each value as blue/silver/orange/red by its operating range.
// mboost-collector-qnx (collector.c) as NBG7 frames on BD_UDP_PORT; it reads only the signals on screen and in
// the alerts (--signals), and keeps our MOST behaviour (gearbox over MOST, failed reads paused, not repeated).
//
// Freeze rules (Diagnostics/Crash_analysis_work/FREEZE_AB_TEST_RESULTS_2026-11-18.md). Polling every
// 25 ms with no write budget and wrote from every handler: a radio-button press re-sent the whole settings menu
// (about 80 models) and opening a gauge's signal list sent 31 models, all inside the button event. Here:
//  - ONLY tick() writes. Show/hide, focus, radio buttons and colour choices change state only (a pending change);
//    onInit() writes nothing;
//  - nothing until kSettleMs after any of our pages appears or focus returns, nothing for kQuietMs after a press;
//  - one write budget per tick for the whole app (kMaxUpdatesPerTick, 100 ms tick): gauges first while the gauge
//    page is up, the settings menu's models when a settings page is up, the rest catching up over the next ticks;
//  - every model is compared with what it shows (layout default or our last write): one change is one write;
//  - settings are saved from the tick (small_file.h, no fsync), the worker is restarted from the tick;
//  - the worker and the chime run only while the gauge page is shown; hide or finalize stops both.
#ifndef HMI_RESCUE_APP   // freeze rescue trace tag (host tests may have set it already)
#define HMI_RESCUE_APP "MBoost"
#endif
#include "plugin_factory.h"
#include "gauge_core.h"
#include "lang.h"   // before dial_scales.h: its colour names are marked N_()
#include "dial_scales.h"
#include "boost_prefs.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "cds_oil.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "dash_models_MBoost.h"
#include "dash_ctl.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#if defined(__arm__)
// C++98 target ABI gates. Host builds have 64-bit pointers and cannot prove these.
typedef char bd_pointer_size[(sizeof(void*)==4) ? 1 : -1];
typedef char bd_parcel_size[(sizeof(bmw::Parcel)==20) ? 1 : -1];
typedef char bd_message_size[(sizeof(bmw::Message)==80 && __alignof__(bmw::Message)==8) ? 1 : -1];
typedef char bd_std_string_size[(sizeof(std::string)==4) ? 1 : -1];
typedef char bd_delegate_size[(sizeof(bmw::Delegate<bool,const bmw::Parcel&>)==8) ? 1 : -1];
#endif

namespace {
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kPollKey = 0x4244504cu;   // BDPL
// HMI_FAST_DRAW (default with the rescue, owner 2026-11-20): 100 ms tick; =0 gives 250 ms.
#ifndef HMI_FAST_DRAW
#ifdef HMI_RESCUE
#define HMI_FAST_DRAW 1
#else
#define HMI_FAST_DRAW 0
#endif
#endif
#if HMI_FAST_DRAW && !defined(HMI_RESCUE)
#error HMI_FAST_DRAW needs HMI_RESCUE: the faster tick is only meant to run with the freeze rescue
#endif
const unsigned kActivePollIntervalMs = HMI_FAST_DRAW ? 100u : 250u;
const unsigned kIdlePollIntervalMs = 1000u;
const unsigned kDashPollIntervalMs = 100u;      // gauge page open, full-screen: "show" 10 times a second
// Trace flood (car pull 2026-11-27 14:30: 5 apps ticking every 200 ms while hidden filled the trace in ~80 s): hidden
// ticks only while full-screen still has something to do; opening the page posts a tick itself.
const unsigned kHiddenDashPollMs = 200u;        // hidden while the full-screen program still runs / is up
// Full-screen (2026-11-27, step 2 of FULLSCREEN_DESIGN_2026-11-26.md): src/dash_screen.c draws the gauge page; it is
// the plain page and never written. The settings pages stay iDrive pages. Without the program and pack, nothing is
// shown full-screen.
#ifndef MBOOST_DASH_PROGRAM   // host tests point these at files that exist
#define MBOOST_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MBoost/dash-screen-qnx"
#define MBOOST_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MBoost/MBoost_screen.pak"
#endif
const DashConfig kDash = {"MBoost", MBOOST_DASH_PROGRAM, MBOOST_DASH_PACK, MBOOST_SCREEN_CONTROL_PORT,
                          MBOOST_SCREEN_STATUS_PORT, MBOOST_SCREEN_SURFACE};
const unsigned kQuietMs = 400u;
const unsigned kSettleMs = 1500u;
const unsigned kMaxUpdatesPerTick = 3u;
#ifndef MBOOST_WORKER   // M Apps (src/mapps.cpp) points this into its own folder
#define MBOOST_WORKER "/var/opt/hmi/data/ID5/Plugins/MBoost/mboost-collector-qnx"
#endif
const char kCollector[] = MBOOST_WORKER;
const uint64_t kCollectorRetryMs = 2000u;
// Parked (GitHub battery issue: a page left on screen in a locked car, iDrive never says "hidden"): this long
// without a sign of use, the worker and its requests to the car stop (carInUse, as MCodes' kFlapGraceMs).
const uint64_t kIdleGraceMs = 600000u;
const char kPreferences[] = "/var/opt/hmi/data/ID5/MBoost.prefs";
const char kAssignments[] = "/var/opt/hmi/data/ID5/MBoost.signals";
const char kOldColorFile[] = "/var/opt/hmi/data/ID5/MBoost-color";   // the pre-2026-11-23 MBoost
const char kOldUnitsFile[] = "/var/opt/hmi/data/ID5/MBoost-units";
const unsigned kColorCount = sizeof(kColorNames) / sizeof(kColorNames[0]);
const unsigned kGauges = 9u, kVerticalSlot = 8u;
// A caption in capitals. One with an accented or non-Latin letter stays as translated: capitals for the plain
// letters only gave "KüHLMITTEL" (emulator 2026-12-23).
// shortcut: such captions are not in capitals; needs a letter table here and those capitals in the screen file's font.
// With a language loaded no caption is: German showed "GETRIEBETEMP." beside "Öltemp." (tester, 2026-12-25).
void captionCaps(char* s) {
    if (lang_count_) return;
    for (const char* c = s; *c; ++c) if (static_cast<unsigned char>(*c) >= 0x80u) return;
    for (char* c = s; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
}
const unsigned kVerticalFirst = 56100u, kVerticalSteps = 16u, kBarSteps = 16u, kStripNormal = 55500u;
const unsigned kVerticalGradient = 8u;   // the vertical bar's blue-silver-orange-red palette
// The tall tile (slot 8) also has a ")" arc beside its number (bars style only) and its unit as a small picture,
// so the number itself fits: 55300 + palette*16 + step (55300 = unlit), unit 55450 + index in kUnitNames.
const unsigned kArcFirst = 55300u, kUnitFirst = 55450u;
const char* const kUnitNames[] = {"psi", "bar", "kPa", "deg", "\260C", "\260F", "%", "V", "rpm", "km/h", "mph", "g/s",
                                  "L/h"};
unsigned unitPicture(const char* unit) {
    for (unsigned k = 0; k < sizeof kUnitNames / sizeof kUnitNames[0]; ++k)
        if (!strcmp(unit, kUnitNames[k])) return kUnitFirst + k;
    return 58400u;   // no unit (AFR, lambda): transparent
}
const unsigned kBannerImage = 58399u, kTransparent = 58400u, kDialFirst = 58401u, kCircularSteps = 12u;
// "Last 20 seconds" of the tall tile, for the looks that draw it (Clean): one column every 417 ms, the newest on the
// right, each a picture of one of 20 heights (kTrendFirst = nothing). Full-screen only, never written to iDrive.
const unsigned kTrendModel = 400u, kTrendColumns = 48u, kTrendFirst = 57000u, kTrendHeights = 20u, kTrendMs = 417u;
const unsigned kChimeGapMs = 12000u;
// Fresh install (no MBoost.signals): top row oil temp, coolant, gearbox, intake air; bottom row oil pressure, rail
// pressure, timing, AFR; boost in the tall tile. Slots 0-3 are the top row, 4-7 the bottom row, 8 the tall tile.
const unsigned char kDefaultSignals[9] = {BD_OIL_TEMP, BD_COOLANT, BD_TRANS, BD_IAT, BD_OIL, BD_RAIL, BD_TIMING,
                                          BD_AFR, BD_BOOST};
// Range colour: operating zones in the stored units (degrees C). Below cold = blue, normal = silver, from warm =
// BMW orange, from hot = red. A value must be `margin` past a limit before the zone changes (no flicker).
enum Zone { kZoneCold, kZoneNormal, kZoneWarm, kZoneHot };
struct ZoneLimits { unsigned signal; double cold, warm, hot, margin; };
const ZoneLimits kZones[] = {
    {BD_COOLANT, 60, 108, 115, 1.5}, {BD_OIL_TEMP, 70, 125, 135, 1.5}, {BD_TRANS, 40, 100, 115, 1.5},
    {BD_IAT, -100, 50, 65, 1.5}, {BD_CAT_TEMP, -100, 850, 950, 10},
};
const unsigned kZonePalette[4] = {1u, 3u, 0u, 7u};   // Blue, White (silver), BMW Orange, Red (kColorNames)
const unsigned kSilver = 3u, kRed = 7u;
int rawZone(const ZoneLimits& z, double value) {
    return value >= z.hot ? kZoneHot : value >= z.warm ? kZoneWarm : value < z.cold ? kZoneCold : kZoneNormal;
}
// iDrive's own fuel reading (sensors.fuel: {"fuel":{"range":..,"reserve":..,"tanklevel":<litres>}}), the one behind
// the cluster. The engine's OBD fuel level is far off on some cars (issue 41: 77 % on a full tank), so it is only
// the fallback. 0 = not known.
unsigned fuelLitres(const char* json) {
    const char* at = strstr(json, "\"tanklevel\":");
    const unsigned long litres = at ? strtoul(at + 12, 0, 10) : 0;
    return litres <= 150 ? static_cast<unsigned>(litres) : 0;
}
void fuelText(unsigned litres, bool metric, char* out, size_t size) {
    snprintf(out, size, metric ? "%.0f L" : "%.1f gal", metric ? litres * 1.0 : litres / 3.785411784);
}
// shortcut: iDrive does not say how big the tank is, so the bar is full from 60 L; add a tank setting if people ask.
double fuelBar(unsigned litres) { return litres >= 60 ? 100.0 : litres / 0.6; }
const unsigned kAlertSignals[3] = {BD_COOLANT, BD_OIL_TEMP, BD_OIL};
const char* const kCaptions[][2] = {
#define SIGNAL(id, name, lo, hi, unit, wide, narrow) {wide, narrow},
#include "boost_signals.def"
#undef SIGNAL
};
const char* const kSettingLabels[BOOST_SETTING_COUNT] = {
    N_("Pressure"), N_("Speed"), N_("Temperature"), N_("Gauge style"), N_("Alert mode"), N_("Coolant high"),
    N_("Oil temp high"), N_("Oil pressure low")
};
// Our pages (MBoost.xml): 100 gauges; 520 settings, 521-528 its lists, 104 colour, 500 gauge list, 510-518 a gauge.
const unsigned kPages[] = {100u, 520u, 521u, 522u, 523u, 524u, 525u, 526u, 527u, 528u, 104u, 500u,
                           510u, 511u, 512u, 513u, 514u, 515u, 516u, 517u, 518u};
const unsigned kPageCount = sizeof kPages / sizeof kPages[0];

void settingValue(const BoostPreferences& prefs, unsigned row, unsigned choice, char* text, size_t size) {
    static const char* const values[][3] = {
        {"psi", "bar", "kPa"}, {"mph", "km/h", 0}, {"\260F", "\260C", 0},
        {N_("Bars"), N_("Circular dials"), 0}, {N_("Screen + soft chime"), N_("Screen only"), 0},
    };
    if (row < BOOST_COOLANT_ALERT) { snprintf(text, size, "%s", tr(values[row][choice])); return; }
    if (!choice) { snprintf(text, size, "%s", tr("Off")); return; }
    const unsigned alarm = row - BOOST_COOLANT_ALERT, signal = kAlertSignals[alarm];
    const unsigned units = prefs.units(signal);
    const double value = bd_display_selected(signal, boostAlertThreshold(alarm, choice), units);
    const int decimals = units == 1 ? (alarm == 2 ? 2 : 1) : 0;
    snprintf(text, size, "%.*f %s", decimals, value, bd_unit_selected(signal, units));
}
}

class MBoost : public bmw::PluginApp {
    int fd_;
    unsigned generation_;
    bd_frame frame_;
    uint64_t received_;
    pid_t collector_, tone_;
    WorkerBackoff backoff_;
    uint64_t retryAt_, settleUntil_, quietUntil_, lastTone_;
    uint64_t inUseAt_;            // the last sign of use: answers with the engine turning, a press, a page opened (carInUse)
    unsigned visible_;            // bit per kPages entry
    bool focused_, restartWanted_;
    uint64_t workerMask_;         // the --signals of the running worker
    BoostPreferences prefs_;
    BoostAlerts alerts_;
    unsigned alertMask_;
    bool chimeWanted_;
    unsigned char signals_[kGauges];
    unsigned editing_;            // the gauge whose signal list is open, or kGauges
    unsigned cursor_;             // round-robin over the gauges
    // Pending changes from handlers, applied by the tick.
    int pendingColor_, pendingRow_, pendingChoice_, pendingSignal_, pendingSlot_;
    // What the screen shows now (layout defaults until our writes).
    char value_[kGauges][24], caption_[kGauges][48], name_[kGauges][80];
    unsigned bar_[kGauges], dial_[kGauges], bannerImage_, arc_, unit_;
    char banner_[160], status_[48], colorLabel_[80], rowLabel_[BOOST_SETTING_COUNT][96];
    char choiceText_[BOOST_SETTING_COUNT][10][64];
    bool choiceOn_[BOOST_SETTING_COUNT][10], colorOn_[10], signalOn_[BD_COUNT];
    // Per gauge, kept by the tick (updateGauges): the bar/dial step shown, with hysteresis (a one-step change must
    // hold for two ticks, two steps or more go at once), and the Range zone. -1 = none yet.
    int step_[kGauges], candidate_[kGauges], zone_[kGauges];
    unsigned candidateTicks_[kGauges], stepScale_;
    unsigned char trend_[kTrendColumns];   // the tall tile's last 20 seconds: 0 no reading, else 1-20
    unsigned trendSignal_;                 // the reading they are of
    uint64_t trendAt_;                     // when the next column is due
    DashCtl dash_;            // full-screen (src/dash_ctl.h)
    bool cdsRegistered_, fuelRegistered_, rpmListening_;
    bool oilCarSet_;              // the car's own oil temperature has come (engine.temperature)
    double oilCar_;
    unsigned oilLogged_;
    unsigned fuel_;               // litres in the tank as iDrive shows it, 0 = not known

    bool pageVisible(unsigned page) const {
        for (unsigned i = 0; i < kPageCount; ++i) if (kPages[i] == page) return (visible_ >> i) & 1u;
        return false;
    }
    bool settingsVisible() const { return (visible_ & ~1u) != 0; }

    // Writes, each within the budget; true while budget lasts.
    bool text(unsigned model, char* shown, size_t size, const char* value, unsigned& budget) {
        if (dash_.available() && DashCtl::owns(model)) {   // full-screen: recorded, never written to the plain page
            snprintf(shown, size, "%s", value);
            dash_.text(model, value);
            return true;
        }
        if (!strcmp(shown, value)) return true;
        if (!budget) return false;
        snprintf(shown, size, "%s", value);
        trace_update(this, "MBoost", model, bmw::BasicString<char>(shown));
        --budget;
        return true;
    }
    bool image(unsigned model, unsigned& shown, unsigned value, unsigned& budget) {
        if (dash_.available() && DashCtl::owns(model)) {
            dash_.image(model, value);
            shown = value;
            return true;
        }
        if (shown == value) return true;
        if (!budget) return false;
        trace_update(this, "MBoost", model, bmw::ImageID(value));
        shown = value;
        --budget;
        return true;
    }
    bool flag(unsigned model, bool& shown, bool value, unsigned& budget) {
        if (shown == value) return true;
        if (!budget) return false;
        trace_update(this, "MBoost", model, value);
        shown = value;
        --budget;
        return true;
    }

    uint64_t wantedMask() const {
        uint64_t mask = 0;
        for (unsigned i = 0; i < kGauges; ++i) mask |= BD_BIT(signals_[i]);
        for (unsigned i = 0; i < 3; ++i)
            if (prefs_.choice[BOOST_COOLANT_ALERT + i]) mask |= BD_BIT(kAlertSignals[i]);
        // Always: the oil pressure alert's engine speed; with the road speed it also tells a parked car (carInUse).
        return mask | BD_BIT(BD_RPM) | BD_BIT(BD_SPEED);
    }
    void loadAssignments() {
        memcpy(signals_, kDefaultSignals, kGauges);
        FILE* file = fopen(kAssignments, "rb");
        if (!file) return;
        unsigned char data[3 + kGauges];
        const size_t length = fread(data, 1, sizeof data, file);
        const bool complete = fgetc(file) == EOF && !ferror(file);
        fclose(file);
        if (!complete || length != sizeof data || data[0] != 'B' || data[1] != 3) return;
        for (unsigned i = 0; i < kGauges; ++i) if (data[3 + i] >= BD_COUNT) return;
        memcpy(signals_, data + 3, kGauges);
    }
    bool saveAssignments() const {
        unsigned char data[3 + kGauges] = {'B', 3, 0};   // version 3: petrol only, one set of nine
        memcpy(data + 3, signals_, kGauges);
        return saveSmallFile(kAssignments, data, sizeof data);
    }

    void reap() {
        if (tone_ > 0) reap_worker(tone_);
        const bool wasRunning = collector_ > 0;
        reap_worker(collector_);
        if (!wasRunning || collector_ > 0) return;
        const uint64_t next = backoff_.ended(bd_mono_ms(), kCollectorRetryMs, pageVisible(100u));
        if (next > retryAt_) retryAt_ = next;
    }
    void stopCollector() {
        reap();
        if (collector_ > 0) kill(collector_, SIGTERM);
    }
    void stopTone() {
        reap();
        if (tone_ > 0) kill(tone_, SIGTERM);
    }
    void shutdown() {
        visible_ = 0;
        ++generation_;
        stopCollector();
        stopTone();
        if (fd_ >= 0) { close(fd_); fd_ = -1; }
        dash_.shutdown();
    }
    bool carInUse(uint64_t now) const { return now - inUseAt_ < kIdleGraceMs; }
    // State only: safe in every handler. After a stop the worker starts at once, as when the page opens.
    void used() {
        const uint64_t now = bd_mono_ms();
        if (!carInUse(now)) { retryAt_ = 0; backoff_.reset(); }
        inUseAt_ = now;
    }
    void postPoll(bool at_once = false) {   // at_once: a page just opened, its first turn is not a poll later (2026-12-21)
        bmw::Parcel data;
        data.writeUInt32(kPollKey);
        data.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, data), at_once ? 0u : pageVisible(100u) && dash_.available() ? kDashPollIntervalMs :
                                                     visible_ ? kActivePollIntervalMs :
                                                     dash_.wantsFastTick() ? kHiddenDashPollMs : kIdlePollIntervalMs);
    }

    // Handlers: state only.
    bool pageEvent(unsigned index, bool show) {
        const unsigned bit = 1u << index;
        if (show == ((visible_ & bit) != 0)) return true;
        trace_event("MBoost", show ? "page_shown" : "page_hidden");
        const unsigned before = visible_;
        visible_ = show ? visible_ | bit : visible_ & ~bit;
        if (show) {
            used();
            settleUntil_ = hmi_defer_until(settleUntil_, bd_mono_ms(), kSettleMs);
            const unsigned page = kPages[index];
            if (page >= 510u && page < 510u + kGauges) editing_ = page - 510u;
        } else if (kPages[index] >= 510u && kPages[index] - 510u == editing_) {
            editing_ = kGauges;
        }
        if (index == 0 && show) { retryAt_ = 0; backoff_.reset(); dash_.pageShown(); }
        if (index == 0 && !show) dash_.pageHidden();
        dash_.settings(settingsVisible());   // a settings page over the gauges: no full-screen
        if (index == 0 && !show) {
            stopCollector();
            stopTone();
            received_ = 0;
            memset(&frame_, 0, sizeof frame_);
            trendSignal_ = BD_COUNT;   // the next opening starts a new graph
        }
        if (!before && visible_) { ++generation_; postPoll(true); }
        return true;
    }
    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MBoost", "preview", this, 0);
        bool shown;
        if (!PAGE_BOOL(event, shown)) return true;
        trace_event("MBoost", shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (!visible_ && dash_.available()) { ++generation_; postPoll(); }
        return true;
    }
    template <unsigned Index> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MBoost", "visibility", this, Index);
        bool show;
        return PAGE_BOOL(event, show) ? pageEvent(Index, show) : true;
    }
    template <unsigned Index> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall scope("MBoost", "focus", this, Index);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        focused_ = focused;
        if (Index == 0) dash_.focus(focused);
        if (focused) { used(); settleUntil_ = hmi_defer_until(settleUntil_, bd_mono_ms(), kSettleMs); }
        return true;
    }
    void pressed() { used(); quietUntil_ = hmi_defer_until(quietUntil_, bd_mono_ms(), kQuietMs); }
    template <unsigned Color> bool chooseColor(const bmw::Parcel&) {
        HmiTraceCall scope("MBoost", "color", this, Color);
        pendingColor_ = Color;
        pressed();
        return true;
    }
    template <unsigned Row, unsigned Choice> bool chooseSetting(const bmw::Parcel&) {
        HmiTraceCall scope("MBoost", "setting", this, Row * 20 + Choice);
        pendingRow_ = Row;
        pendingChoice_ = Choice;
        pressed();
        return true;
    }
    template <unsigned Signal> bool chooseSignal(const bmw::Parcel&) {
        HmiTraceCall scope("MBoost", "signal", this, Signal);
        if (editing_ < kGauges) { pendingSlot_ = static_cast<int>(editing_); pendingSignal_ = Signal; }
        pressed();
        return true;
    }

    // Tick parts.
    void applyPending() {
        if (pendingColor_ >= 0) {
            BoostPreferences changed = prefs_;
            changed.color = kRangeColor;   // only Range is offered: a stray colour action changes nothing
            if (changed.color != prefs_.color) {
                const bool saved = changed.save(kPreferences);
                prefs_ = changed;
                snprintf(status_wanted_, sizeof status_wanted_, "%s", saved ? "" : N_("Could not save settings"));
            }
            pendingColor_ = -1;
        }
        if (pendingRow_ >= 0) {
            const unsigned row = static_cast<unsigned>(pendingRow_), choice = static_cast<unsigned>(pendingChoice_);
            // Gauge style is no longer offered (owner, 2026-11-23: options change settings, never the look).
            if (row < BOOST_SETTING_COUNT && row != BOOST_STYLE && choice < kBoostChoices[row] &&
                prefs_.choice[row] != choice) {
                BoostPreferences changed = prefs_;
                changed.choice[row] = static_cast<unsigned char>(choice);
                const bool saved = changed.save(kPreferences);
                prefs_ = changed;
                snprintf(status_wanted_, sizeof status_wanted_, "%s", saved ? "" : N_("Could not save settings"));
                if (row >= BOOST_COOLANT_ALERT) { alerts_.reset(row - BOOST_COOLANT_ALERT); restartWanted_ = true; }
            }
            pendingRow_ = -1;
        }
        if (pendingSignal_ >= 0) {
            const unsigned slot = static_cast<unsigned>(pendingSlot_), signal = static_cast<unsigned>(pendingSignal_);
            if (slot < kGauges && signal < BD_COUNT && signals_[slot] != signal) {
                // Applied for this session even when the file cannot be written (as the settings above).
                signals_[slot] = static_cast<unsigned char>(signal);
                restartWanted_ = true;
                for (unsigned i = 0; i < 3; ++i) alerts_.reset(i);
                snprintf(status_wanted_, sizeof status_wanted_, "%s",
                         saveAssignments() ? "" : N_("Could not save gauge selection"));
            }
            pendingSignal_ = -1;
        }
        if (restartWanted_ && workerMask_ != wantedMask()) {
            stopCollector();
            received_ = 0;
            memset(&frame_, 0, sizeof frame_);
            retryAt_ = 0;
        }
        restartWanted_ = false;
    }
    char status_wanted_[144];

    void startCollector(uint64_t now) {
        // Full-screen: the collector starts with the page, not after the write settle (nothing goes to iDrive).
        if (!pageVisible(100u) || collector_ > 0 || fd_ < 0 || now < retryAt_ || !carInUse(now) ||
            (!dash_.available() && now < settleUntil_)) return;
        char host[16], mask[24];
        if (installed_gateway(kCollector, host)) {
            workerMask_ = wantedMask();
            snprintf(mask, sizeof mask, "%llu", static_cast<unsigned long long>(workerMask_));
            const char* args[] = {kCollector, "--host", host, "--session", "--signals", mask, 0};
            collector_ = trace_launch("MBoost", this, args, -1);
            if (collector_ > 0) backoff_.launched(now);
        }
        retryAt_ = now + backoff_.pause(kCollectorRetryMs);
    }
    void drain() {
        char data[BD_MAX_PACKET];
        for (unsigned n = 0; fd_ >= 0 && n < 16; ++n) {
            const ssize_t k = recv(fd_, data, sizeof data, 0);
            if (k <= 0) break;
            bd_frame next;
            if (pageVisible(100u) && bd_parse(data, static_cast<size_t>(k), &next) && next.sent_ms &&
                next.sent_ms <= bd_mono_ms() && (!received_ || next.sent_ms >= received_)) {
                if (received_) bd_hold(&next, &frame_);   // a lost connection or a new worker: not blank at once
                frame_ = next;
                received_ = next.sent_ms;
                const bool ecu = (frame_.valid & BD_BIT(BD_OIL_TEMP)) != 0;
                if (oilCarSet_ && !frame_.demo && cds_oil_use(oilCar_, ecu, frame_.value[BD_OIL_TEMP])) {
                    frame_.value[BD_OIL_TEMP] = oilCar_;
                    if (!ecu) { frame_.valid |= BD_BIT(BD_OIL_TEMP); frame_.age_ms[BD_OIL_TEMP] = 0; }
                }
            }
        }
    }
    // Alerts: state only (banner and chime wanted).
    void evaluateAlerts(uint64_t now, uint64_t elapsed) {
        unsigned mask = 0;
        bool entered_any = false;
        for (unsigned i = 0; i < 3; ++i) {
            const unsigned option = prefs_.choice[BOOST_COOLANT_ALERT + i];
            const unsigned signal = kAlertSignals[i];
            if (i == 2 && received_ && bd_is_fresh(&frame_, BD_RPM, elapsed) && frame_.value[BD_RPM] < 600)
                alerts_.reset(i);   // oil pressure only counts with the engine running
            const bool valid = received_ && bd_is_fresh(&frame_, signal, elapsed) &&
                (i != 2 || (bd_is_fresh(&frame_, BD_RPM, elapsed) && frame_.value[BD_RPM] >= 600));
            if ((alertMask_ & (1u << i)) && !bd_is_fresh(&frame_, signal, elapsed) && bd_is_shown(&frame_, signal, elapsed)) {
                mask |= 1u << i;   // lost connection: a warning stays as long as the value it is about
                continue;
            }
            const uint64_t sample = valid && received_ > frame_.age_ms[signal] ? received_ - frame_.age_ms[signal] : 0;
            bool entered = false;
            if (alerts_.evaluate(i, option != 0, sample != 0, frame_.value[signal],
                                 option ? boostAlertThreshold(i, option) : 0, sample, entered))
                mask |= 1u << i;
            entered_any = entered_any || entered;
        }
        alertMask_ = mask;
        if (entered_any && !prefs_.choice[BOOST_CHIME] && (!lastTone_ || now - lastTone_ >= kChimeGapMs))
            chimeWanted_ = true;
    }
    void bannerText(char* out, size_t size, uint64_t elapsed) const {
        static const char* const text[] = {N_("COOLANT HOT"), N_("OIL TEMP HIGH"), N_("OIL PRESSURE LOW")};
        static const unsigned priority[] = {2, 0, 1};
        out[0] = 0;
        if (!alertMask_) {   // the normal strip: live data, or none after a while
            bool live = false;
            for (unsigned i = 0; i < kGauges && !live; ++i) live = received_ && bd_is_fresh(&frame_, signals_[i], elapsed);
            bool all = live;   // "normal" needs every reading that has its alarm switched on
            for (unsigned a = 0; a < 3 && all; ++a)
                all = !prefs_.choice[BOOST_COOLANT_ALERT + a] || (received_ && bd_is_fresh(&frame_, kAlertSignals[a], elapsed));
            if (live) snprintf(out, size, "%s", all ? N_("OK - ALL SYSTEMS NORMAL") : N_("WAITING FOR MORE READINGS"));
            else if (dash_.available() && bd_mono_ms() >= settleUntil_ + 2500u) snprintf(out, size, "%s", N_("WAITING FOR THE CAR"));
            return;
        }
        for (unsigned i = 0; i < 3; ++i) {
            if (!(alertMask_ & (1u << priority[i]))) continue;
            if (out[0]) strncat(out, " | ", size - strlen(out) - 1);
            strncat(out, tr(text[priority[i]]), size - strlen(out) - 1);   // each part: the joined line has no translation
        }
    }
    void gaugeWanted(unsigned i, uint64_t elapsed, char* label, size_t size, unsigned& barImage, unsigned& dialImage) const {
        const unsigned signal = signals_[i];
        const bool circular = prefs_.choice[BOOST_STYLE] != 0, vertical = i == kVerticalSlot;
        const unsigned steps = vertical ? kVerticalSteps : kBarSteps;
        barImage = circular ? kTransparent : vertical ? kVerticalFirst : kBarFirst;
        dialImage = circular ? kDialFirst : kTransparent;
        if (fromIdrive(signal)) {
            fuelText(fuel_, prefs_.units(signal) != 0, label, size);
            drawBar(i, steps, barImage, dialImage);
            return;
        }
        if (!(received_ && bd_is_shown(&frame_, signal, elapsed))) { snprintf(label, size, "--"); return; }
        const double value = frame_.value[signal];
        const unsigned units = prefs_.units(signal);
        const char* unit = bd_unit_selected(signal, units);
        double reading = bd_display_selected(signal, value, units);
        if (signal == BD_BOOST && fabs(reading) < 0.05) reading = 0;
        const int decimals = signal == BD_BATTERY || signal == BD_LAMBDA_TARGET || signal == BD_DDE_LAMBDA ? 2 :
            signal == BD_RPM || signal == BD_RAIL || signal == BD_ETHANOL || signal == BD_EGT || signal == BD_TORQUE ? 0 : 1;
        if (vertical) snprintf(label, size, "%.*f", decimals, reading);   // its unit is a picture (unit_)
        else snprintf(label, size, "%.*f%s%s", decimals, reading, *unit && *unit != '%' ? " " : "", unit);
        drawBar(i, steps, barImage, dialImage);
    }
    bool fromIdrive(unsigned signal) const { return signal == BD_FUEL_LEVEL && fuel_; }
    void drawBar(unsigned i, unsigned steps, unsigned& barImage, unsigned& dialImage) const {
        const bool circular = prefs_.choice[BOOST_STYLE] != 0, vertical = i == kVerticalSlot;
        unsigned palette, verticalPalette;
        colorsFor(i, palette, verticalPalette);
        if (step_[i] < 0) return;
        const unsigned step = static_cast<unsigned>(step_[i]);
        if (circular) dialImage += palette * (kCircularSteps + 1) + step;
        else if (step) barImage += (vertical ? verticalPalette : palette) * steps + step;
    }
    // The tall tile's arc (bars style; hidden with dials) and unit picture.
    void heroWanted(unsigned& arcImage, unsigned& unitImage) const {
        const unsigned signal = signals_[kVerticalSlot];
        unitImage = fromIdrive(signal) ? kTransparent   // its unit is in the number's text
                                       : unitPicture(bd_unit_selected(signal, prefs_.units(signal)));
        if (prefs_.choice[BOOST_STYLE] != 0) { arcImage = kTransparent; return; }
        arcImage = kArcFirst;
        unsigned palette, verticalPalette;
        colorsFor(kVerticalSlot, palette, verticalPalette);
        if (step_[kVerticalSlot] > 0) arcImage += verticalPalette * kVerticalSteps + static_cast<unsigned>(step_[kVerticalSlot]);
    }
    // Which palette gauge i uses now: the chosen colour, Multicolor's per-gauge swatch, or (Range) the zone's
    // colour; red in every mode while that gauge's signal has an active alert.
    void colorsFor(unsigned i, unsigned& palette, unsigned& verticalPalette) const {
        const unsigned color = prefs_.color, signal = signals_[i];
        bool alert = false;
        for (unsigned a = 0; a < 3; ++a) if ((alertMask_ & (1u << a)) && kAlertSignals[a] == signal) alert = true;
        if (color == kRangeColor) {
            palette = zone_[i] >= 0 ? kZonePalette[zone_[i]] : kSilver;
            verticalPalette = zone_[i] >= 0 ? palette : kVerticalGradient;
        } else {
            palette = color == kMulticolor ? kMulticolor + (i % 8) : color;
            verticalPalette = color;
        }
        if (alert) palette = verticalPalette = kRed;
    }
    // Once per tick, before any write: the step each gauge should show (with hysteresis) and its Range zone.
    void updateGauges(uint64_t elapsed) {
        const bool circular = prefs_.choice[BOOST_STYLE] != 0;
        const unsigned scale = circular ? kCircularSteps : kBarSteps;
        if (scale != stepScale_) { stepScale_ = scale; for (unsigned i = 0; i < kGauges; ++i) step_[i] = -1; }
        for (unsigned i = 0; i < kGauges; ++i) {
            const unsigned signal = signals_[i];
            if (!fromIdrive(signal) && !(received_ && bd_is_shown(&frame_, signal, elapsed))) {
                step_[i] = zone_[i] = -1;
                continue;
            }
            const double value = fromIdrive(signal) ? fuelBar(fuel_) : frame_.value[signal];
            const int raw = static_cast<int>((bd_bar(signal, value) * scale + 500) / 1000);
            if (step_[i] < 0 || raw - step_[i] >= 2 || step_[i] - raw >= 2) {
                step_[i] = raw;
                candidateTicks_[i] = 0;
            } else if (raw != step_[i]) {
                if (candidate_[i] == raw && ++candidateTicks_[i] >= 2) { step_[i] = raw; candidateTicks_[i] = 0; }
                else if (candidate_[i] != raw) { candidate_[i] = raw; candidateTicks_[i] = 1; }
            } else {
                candidateTicks_[i] = 0;
            }
            int zone = -1;
            for (unsigned z = 0; z < sizeof kZones / sizeof kZones[0]; ++z) {
                if (kZones[z].signal != signal) continue;
                const int now = rawZone(kZones[z], value);
                const bool clear = rawZone(kZones[z], value - kZones[z].margin) ==
                                   rawZone(kZones[z], value + kZones[z].margin);
                zone = zone_[i] < 0 || (now != zone_[i] && clear) ? now : zone_[i];
            }
            zone_[i] = zone;
        }
    }
    void updateTrend(uint64_t now, uint64_t elapsed) {
        const unsigned signal = signals_[kVerticalSlot];
        if (signal != trendSignal_ || now > trendAt_ + kTrendColumns * kTrendMs) {
            memset(trend_, 0, sizeof trend_);
            trendSignal_ = signal;
            trendAt_ = now;
        }
        unsigned char height = 0;
        if (fromIdrive(signal) || (received_ && bd_is_shown(&frame_, signal, elapsed))) {
            const int bar = bd_bar(signal, fromIdrive(signal) ? fuelBar(fuel_) : frame_.value[signal]);
            height = static_cast<unsigned char>((bar * static_cast<int>(kTrendHeights) + 500) / 1000);
            if (!height) height = 1;
        }
        for (; now >= trendAt_; trendAt_ += kTrendMs) {
            memmove(trend_, trend_ + 1, kTrendColumns - 1);
            trend_[kTrendColumns - 1] = height;
        }
        for (unsigned c = 0; c < kTrendColumns; ++c) dash_.image(kTrendModel + c, kTrendFirst + trend_[c]);
    }
    void flushGauges(uint64_t now, unsigned& budget) {
        const uint64_t elapsed = received_ ? now - received_ : static_cast<uint64_t>(BD_STALE_MS);
        char banner[160];
        bannerText(banner, sizeof banner, elapsed);
        text(119u, banner_, sizeof banner_, banner, budget);
        image(68u, bannerImage_, alertMask_ ? kBannerImage : kStripNormal, budget);
        for (unsigned n = 0; n < kGauges && budget; ++n) {
            const unsigned i = (cursor_ + n) % kGauges;
            char label[24];
            unsigned barImage, dialImage;
            gaugeWanted(i, elapsed, label, sizeof label, barImage, dialImage);
            char caption[48];   // translated before the upper-casing below, which would hide it from tr()
            snprintf(caption, sizeof caption, "%s", tr(kCaptions[signals_[i]][i == kVerticalSlot]));
            captionCaps(caption);
            bool done = text(300u + i, value_[i], sizeof value_[i], label, budget) &&
                        image(320u + i, bar_[i], barImage, budget) &&
                        image(330u + i, dial_[i], dialImage, budget) &&
                        text(370u + i, caption_[i], sizeof caption_[i], caption, budget);
            if (done && i == kVerticalSlot) {
                unsigned arcImage, unitImage;
                heroWanted(arcImage, unitImage);
                done = image(361u, arc_, arcImage, budget) && image(362u, unit_, unitImage, budget);
            }
            if (!done) { cursor_ = i; return; }
        }
        cursor_ = (cursor_ + 1) % kGauges;
    }
    void flushSettings(unsigned& budget) {
        char line[128], value[64];
        if (!text(118u, status_, sizeof status_, status_wanted_, budget)) return;
        snprintf(line, sizeof line, tr("Gauge color: %s"), tr(kColorNames[prefs_.color]));
        if (!text(110u, colorLabel_, sizeof colorLabel_, line, budget)) return;
        for (unsigned row = 0; row < BOOST_SETTING_COUNT; ++row) {
            settingValue(prefs_, row, prefs_.choice[row], value, sizeof value);
            snprintf(line, sizeof line, "%s: %s", tr(kSettingLabels[row]), value);
            if (!text(120u + row, rowLabel_[row], sizeof rowLabel_[row], line, budget)) return;
        }
        for (unsigned color = 0; color < kColorCount; ++color)
            if (!flag(5200u + color, colorOn_[color], prefs_.color == color, budget)) return;
        for (unsigned row = 0; row < BOOST_SETTING_COUNT; ++row)
            for (unsigned choice = 0; choice < kBoostChoices[row]; ++choice) {
                settingValue(prefs_, row, choice, value, sizeof value);
                if (!text(700u + row * 20u + choice, choiceText_[row][choice], sizeof choiceText_[row][choice], value, budget) ||
                    !flag(5000u + row * 20u + choice, choiceOn_[row][choice], prefs_.choice[row] == choice, budget))
                    return;
            }
        for (unsigned i = 0; i < kGauges; ++i) {
            snprintf(line, sizeof line, tr("Gauge %u: %s"), i + 1, tr(bd_name(signals_[i])));
            if (!text(340u + i, name_[i], sizeof name_[i], line, budget)) return;
        }
        if (editing_ < kGauges)   // the open gauge's list: only the two radio states that change
            for (unsigned signal = 0; signal < BD_COUNT; ++signal)
                if (!flag(5300u + signal, signalOn_[signal], signals_[editing_] == signal, budget)) return;
    }

    // Car data for full-screen's step-aside rules (as MShift; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    // iDrive's own engine speed, {"RPMSpeed":780} (as MCodes' onRpm; not on every car): it only ever resumes.
    bool onRpm(const bmw::BasicString<unsigned short>& value) {
        char t[160];
        dash_narrow(value, t, sizeof t);
        const char* p = strstr(t, "\"RPMSpeed\"");
        p = p ? strchr(p, ':') : 0;
        const int rpm = p ? atoi(p + 1) : 0;
        if (rpm >= 400 && rpm <= 10000) used();
        return true;
    }
    // Listened to from the first stop on, not before (every extra listener is a call into iDrive); tick only.
    void listenRpm() {
        bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> d;
        d.m_obj = this;
        d.m_exec = &bmw::Delegate<bool, const bmw::BasicString<unsigned short>&>::execImpl<MBoost, &MBoost::onRpm>;
        bmw::BasicString<char> name("engine.RPMSpeed");
        cds_subscribe(this, "MBoost", name, d);
        rpmListening_ = true;
    }
    bool onFuel(const bmw::BasicString<unsigned short>& value) {
        char t[160];
        dash_narrow(value, t, sizeof t);
        const unsigned litres = fuelLitres(t);
        if (litres != fuel_) {
            char event[48];
            snprintf(event, sizeof event, "idrive_fuel litres=%u", litres);
            trace_event("MBoost", event);
        }
        fuel_ = litres;
        return true;
    }
    // The car's own oil temperature (src/cds_oil.h, issue 68): the gauge agrees with the instrument cluster.
    bool onOil(const bmw::BasicString<unsigned short>& value) {
        char t[200];
        dash_narrow(value, t, sizeof t);
        oilCarSet_ = cds_oil_celsius(t, &oilCar_) != 0;
        if (oilLogged_ < 8u) {   // its first values: the text's shape is not confirmed on a car
            char event[300];
            ++oilLogged_;
            snprintf(event, sizeof event, "cds engine.temperature='%.150s' oil=%s%.1f ecu=%s", t, oilCarSet_ ? "" : "none ",
                     oilCarSet_ ? oilCar_ : 0.0, (frame_.valid & BD_BIT(BD_OIL_TEMP)) ? "yes" : "no");
            trace_event("MBoost", event);
        }
        return true;
    }
    void registerFuel() {
        bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> d;
        d.m_obj = this;
        d.m_exec = &bmw::Delegate<bool, const bmw::BasicString<unsigned short>&>::execImpl<MBoost, &MBoost::onFuel>;
        bmw::BasicString<char> fuel("sensors.fuel");
        cds_subscribe(this, "MBoost", fuel, d);
        d.m_exec = &bmw::Delegate<bool, const bmw::BasicString<unsigned short>&>::execImpl<MBoost, &MBoost::onOil>;
        bmw::BasicString<char> oil("engine.temperature");
        cds_subscribe(this, "MBoost", oil, d);
        fuelRegistered_ = true;
        trace_event("MBoost", "cds_registered fuel engine.temperature");
    }
    void registerCarData() {
        typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj = this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec = &Cds::execImpl<MBoost, &MBoost::onGear>;
        cds_subscribe(this, "MBoost", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MBoost, &MBoost::onPdc>;
        cds_subscribe(this, "MBoost", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MBoost, &MBoost::onContext>;
        cds_subscribe(this, "MBoost", context, d);
        cdsRegistered_ = true;
        trace_event("MBoost", "cds_registered gear pdc graphicalContext");
    }

    void tick() {
        HmiTraceCall scope("MBoost", "tick", this, generation_, !dash_.available());
        reap();
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        if (!visible_) { dash_.tick(); if (collector_ > 0 || tone_ > 0 || dash_.wantsFastTick()) postPoll(); return; }
        const uint64_t now = bd_mono_ms();
        if (!fuelRegistered_ && now >= settleUntil_) registerFuel();
        applyPending();
        startCollector(now);
        drain();
        const uint64_t elapsed = received_ ? now - received_ : static_cast<uint64_t>(BD_STALE_MS);
        // In use: the car answers, and not with engine speed 0 at a standstill (answers without an engine speed never
        // stop a gauge; a hybrid drives with the engine off). Both are read every 2 s: their last value counts.
        bool answers = false;
        for (unsigned i = 0; received_ && i < BD_COUNT && !answers; ++i) answers = bd_is_fresh(&frame_, i, elapsed) != 0;
        const bool engineOff = received_ && bd_is_shown(&frame_, BD_RPM, elapsed) && frame_.value[BD_RPM] <= 0;
        const bool moving = received_ && bd_is_shown(&frame_, BD_SPEED, elapsed) && frame_.value[BD_SPEED] > 0;
        if (answers && (!engineOff || moving)) inUseAt_ = now;
        if (!carInUse(now)) {   // parked: no more requests
            if (!rpmListening_) listenRpm();
            stopCollector();
        }
        if (pageVisible(100u)) { evaluateAlerts(now, elapsed); updateGauges(elapsed); }
        if (chimeWanted_ && pageVisible(100u) && tone_ <= 0) {
            const char* args[] = {kCollector, "--alert-tone", 0};
            tone_ = trace_launch("MBoost", this, args, -1);
            lastTone_ = now;
        }
        chimeWanted_ = false;
        if (dash_.available()) {
            // Full-screen: the gauges every tick with no write budget (recorded, nothing goes to iDrive); the
            // settings pages are still iDrive pages, written as before.
            unsigned all = 1000u;
            if (pageVisible(100u)) { updateTrend(now, elapsed); flushGauges(now, all); }
            if (focused_ && now >= settleUntil_ && now >= quietUntil_) {
                unsigned budget = kMaxUpdatesPerTick;
                flushSettings(budget);
            }
            dash_.tick();
        } else if (focused_ && now >= settleUntil_ && now >= quietUntil_) {
            unsigned budget = kMaxUpdatesPerTick;
            if (settingsVisible()) { flushSettings(budget); if (pageVisible(100u)) flushGauges(now, budget); }
            else { flushGauges(now, budget); flushSettings(budget); }   // the menu catches up in the background
        }
        postPoll();   // only after this tick's writes
    }

public:
    MBoost(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned mn,
           bmw::RHMIInterfaceVersion rhmi, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : bmw::PluginApp(d, name, maj, mn, rhmi, cfg, res), fd_(-1), generation_(0), received_(0), collector_(-1),
          tone_(-1), retryAt_(0), settleUntil_(0), quietUntil_(0), lastTone_(0), inUseAt_(0), visible_(0), focused_(true),
          restartWanted_(false), workerMask_(0), alertMask_(0), chimeWanted_(false), editing_(kGauges), cursor_(0),
          pendingColor_(-1), pendingRow_(-1), pendingChoice_(0), pendingSignal_(-1), pendingSlot_(-1), stepScale_(0),
          trendSignal_(BD_COUNT), trendAt_(0),
          cdsRegistered_(false), fuelRegistered_(false), rpmListening_(false), oilCarSet_(false), oilCar_(0), oilLogged_(0u), fuel_(0) {
        memset(&frame_, 0, sizeof frame_);
        memset(value_, 0, sizeof value_); memset(caption_, 0, sizeof caption_); memset(name_, 0, sizeof name_);
        memset(banner_, 0, sizeof banner_); memset(status_, 0, sizeof status_); memset(colorLabel_, 0, sizeof colorLabel_);
        memset(rowLabel_, 0, sizeof rowLabel_); memset(choiceText_, 0, sizeof choiceText_);
        memset(choiceOn_, 0, sizeof choiceOn_); memset(colorOn_, 0, sizeof colorOn_); memset(signalOn_, 0, sizeof signalOn_);
        status_wanted_[0] = 0;
        for (unsigned i = 0; i < kGauges; ++i) {   // MBoost.xml defaults
            bar_[i] = i == kVerticalSlot ? kVerticalFirst : kBarFirst;
            dial_[i] = kTransparent;
            signals_[i] = kDefaultSignals[i];
            step_[i] = candidate_[i] = zone_[i] = -1;
            candidateTicks_[i] = 0;
        }
        bannerImage_ = kStripNormal;
        arc_ = kArcFirst;      // MBoost.xml defaults of models 361/362
        unit_ = kTransparent;
    }
    const char* bannerShown() const { return banner_; }   // host tests
    virtual ~MBoost() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown(); trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown(); trace_stop(); return true;
    }
    virtual bool onInit();
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key != kPollKey) return bmw::PluginApp::invokeDataUpdate(key, data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (fd_ < 0 || generation != generation_) return true;
        tick();
        return true;
    }
};

bool MBoost::onInit() {
    trace_start(kCollector);
#ifdef HMI_RESCUE
    rescue_start();
#endif
    if (!prefs_.load(kPreferences, kColorCount)) prefs_.migrate(kOldColorFile, kOldUnitsFile, kColorCount);
    // Only the Range look (owner, 2026-11-23): the Gauge color menu is gone and only Range's images are installed,
    // so a colour saved by an earlier version is ignored.
    prefs_.color = kRangeColor;
    prefs_.choice[BOOST_STYLE] = 0;   // bars only: the designed look (no Gauge style option, no dial images)
    loadAssignments();
    struct sockaddr_in a;
    fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(BD_UDP_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd_ >= 0 && (fcntl(fd_, F_SETFL, O_NONBLOCK) < 0 || fcntl(fd_, F_SETFD, FD_CLOEXEC) < 0 ||
        bind(fd_, reinterpret_cast<struct sockaddr*>(&a), sizeof a) < 0)) {
        close(fd_); fd_ = -1;
    }
    typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
    typedef bool (*Handler)(void*, const bmw::Parcel&);
    Action action;
    action.m_obj = this;
#define PAGE(i) &Action::execImpl<MBoost, &MBoost::pageVisibility<i> >
    static const Handler shows[] = {PAGE(0), PAGE(1), PAGE(2), PAGE(3), PAGE(4), PAGE(5), PAGE(6), PAGE(7), PAGE(8),
                                    PAGE(9), PAGE(10), PAGE(11), PAGE(12), PAGE(13), PAGE(14), PAGE(15), PAGE(16),
                                    PAGE(17), PAGE(18), PAGE(19), PAGE(20)};
#undef PAGE
#define FOCUS(i) &Action::execImpl<MBoost, &MBoost::pageFocus<i> >
    static const Handler focuses[] = {FOCUS(0), FOCUS(1), FOCUS(2), FOCUS(3), FOCUS(4), FOCUS(5), FOCUS(6), FOCUS(7),
                                      FOCUS(8), FOCUS(9), FOCUS(10), FOCUS(11), FOCUS(12), FOCUS(13), FOCUS(14),
                                      FOCUS(15), FOCUS(16), FOCUS(17), FOCUS(18), FOCUS(19), FOCUS(20)};
#undef FOCUS
    typedef char page_handlers[(sizeof shows / sizeof shows[0] == kPageCount &&
                                sizeof focuses / sizeof focuses[0] == kPageCount) ? 1 : -1];
    (void)sizeof(page_handlers);
    for (unsigned i = 0; i < kPageCount; ++i) {
        action.m_exec = shows[i];
        addHandler(kPages[i], 11u, action);
        action.m_exec = focuses[i];
        addHandler(kPages[i], 1u, action);
    }
        action.m_exec = &Action::execImpl<MBoost, &MBoost::previewVisibility>;
        addHandler(196u, 11u, action);
#define COLOR(c) &Action::execImpl<MBoost, &MBoost::chooseColor<c> >
    static const Handler colors[] = {COLOR(0), COLOR(1), COLOR(2), COLOR(3), COLOR(4), COLOR(5), COLOR(6), COLOR(7),
                                     COLOR(kMulticolor), COLOR(kRangeColor)};
#undef COLOR
    typedef char color_handlers[(sizeof colors / sizeof colors[0] == kColorCount) ? 1 : -1];
    (void)sizeof(color_handlers);
    for (unsigned i = 0; i < kColorCount; ++i) { action.m_exec = colors[i]; addHandler(40u + i, action); }
    static const Handler settings[][10] = {
#define C(row, choice) &Action::execImpl<MBoost, &MBoost::chooseSetting<row, choice> >
#define TWO(row) C(row, 0), C(row, 1)
#define SIX(row) TWO(row), C(row, 2), C(row, 3), C(row, 4), C(row, 5)
#define TEN(row) SIX(row), C(row, 6), C(row, 7), C(row, 8), C(row, 9)
        {TWO(BOOST_PRESSURE), C(BOOST_PRESSURE, 2)}, {TWO(BOOST_SPEED)},
        {TWO(BOOST_TEMPERATURE)}, {TWO(BOOST_STYLE)}, {TWO(BOOST_CHIME)},
        {TEN(BOOST_COOLANT_ALERT)}, {TEN(BOOST_OIL_TEMP_ALERT)},
        {SIX(BOOST_OIL_PRESSURE_ALERT)}
#undef TEN
#undef SIX
#undef TWO
#undef C
    };
    for (unsigned row = 0; row < BOOST_SETTING_COUNT; ++row)
        for (unsigned choice = 0; choice < kBoostChoices[row]; ++choice) {
            action.m_exec = settings[row][choice];
            addHandler(2400u + 20u * row + choice, action);
        }
    static const Handler signalChoices[] = {
#define SIGNAL(id, name, lo, hi, unit, wide, narrow) &Action::execImpl<MBoost, &MBoost::chooseSignal<BD_##id> >,
#include "boost_signals.def"
#undef SIGNAL
    };
    for (unsigned i = 0; i < BD_COUNT; ++i) { action.m_exec = signalChoices[i]; addHandler(600u + i, action); }
    const bool fullscreen = dash_.init(this, kDash);
    trace_event("MBoost", fullscreen ? "build fullscreen=1" : "build fullscreen=0");
    if (fullscreen) postPoll();   // car data subscriptions from the first tick
    return true;   // nothing is written here: the first page to appear gets its models after settling
}

#ifndef MAPPS_SUB   // M Apps builds this app inside its own plugin (src/mapps.cpp)
extern "C" {
PluginAppInfo pluginAppInfo = {1, "MBoost", "owner-development", 1, create_app<MBoost>, destroy_app};
}
#endif
