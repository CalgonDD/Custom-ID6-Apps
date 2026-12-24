// MTemps: engine oil, coolant and gearbox oil warm-up, with a time estimate and a rev guide.
// MTemps' iDrive page;
// data from mtemp-qnx (src/warm_worker.c) as warm_frame datagrams on WARM_PORT, once a second.
//
// Rewritten on this project's freeze rules (Diagnostics/Crash_analysis_work/FREEZE_AB_TEST_RESULTS_2026-11-18.md);
// writing from the visibility event (calling tick() there) or from onInit() is avoided:
//  - only tick() writes; show/hide and focus events change state only; onInit() writes nothing;
//  - nothing until kSettleMs after the page appears or focus returns, then one write per tick for kRampMs;
//  - at most kMaxWritesPerTick writes per tick, values first, then bars, then the status lines; deltas only;
//  - a 250 ms tick (the data changes every 3 seconds; not every 100 ms);
//  - the worker runs only while the page is shown, is restarted with back-off (worker_backoff.h) and stopped
//    on hide and on finalize; the freeze rescue (hmi_rescue.h) times every write via trace_update().
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MTemps"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "gauge_core.h"
#include "warm_frame.h"
#include "warm_progress.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "cds_oil.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "small_file.h"
#include "dash_models_MTemps.h"
#include "dash_ctl.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

namespace {
const unsigned kPoll = 0x5744504cu;       // "WDPL"
#ifndef MTEMPS_WORKER   // M Apps (src/mapps.cpp) points this into its own folder
#define MTEMPS_WORKER "/var/opt/hmi/data/ID5/Plugins/MTemps/mtemp-qnx"
#endif
const char kWorker[] = MTEMPS_WORKER;
const unsigned kTickMs = 250u;            // visible
const unsigned kDashTickMs = 100u;        // visible, full-screen: the program hides after 1 s without "show"
// Trace flood (car pull 2026-11-27 14:30: 5 apps ticking every 200 ms while hidden filled the trace in ~80 s): hidden
// ticks only while full-screen still has something to do; opening the page posts a tick itself.
const unsigned kHiddenDashPollMs = 200u;  // hidden while the full-screen program still runs / is up
// Full-screen (2026-11-27, step 2 of FULLSCREEN_DESIGN_2026-11-26.md): src/dash_screen.c draws the page; the iDrive
// page is the plain page and never written. Without the program and pack, nothing is shown full-screen.
#ifndef MTEMPS_DASH_PROGRAM   // host tests point these at files that exist
#define MTEMPS_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MTemps/dash-screen-qnx"
#define MTEMPS_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MTemps/MTemps_screen.pak"
#endif
const DashConfig kDash = {"MTemps", MTEMPS_DASH_PROGRAM, MTEMPS_DASH_PACK, MTEMPS_SCREEN_CONTROL_PORT,
                          MTEMPS_SCREEN_STATUS_PORT, MTEMPS_SCREEN_SURFACE};
const unsigned kHiddenPollMs = 1000u;     // hidden: only reaps the worker
const unsigned kSettleMs = 1500u;
const unsigned kRampMs = 2000u;           // one write per tick this long after settling
const unsigned kMaxWritesPerTick = 3u;
const uint64_t kWorkerRetryMs = 2000u;
// Parked (GitHub battery issue: a page left on screen in a locked car, iDrive never says "hidden"): this long
// without a sign of use, the worker and its requests to the car stop (carInUse, as MCodes' kFlapGraceMs).
const uint64_t kIdleGraceMs = 600000u;
// Option C (OEM thermal dial trio, 2026-11-23; art from tools/make_mtemps_art.py). Every default below is the
// layout's own, so an empty page needs no writes.
// The big reading (centred 2026-12-09; owner: "102" sat left of the dial and touched the ring): four cells per fluid
// (models 70-72 and 79 oil, 73-75 and 82 coolant, 76-78 and 85 gearbox) hold the digits AND the unit, centred as one
// group: an even count of symbols uses whole cells (58700 + g), an odd count the same pictures drawn half a cell to
// the right (58720 + g); g = 0-9, 10 '-', 11 blank, 12 degC, 13 degF (tools/make_mtemps_art.py). One shared set
// keeps the image file small enough for the head unit (2026-11-23).
const unsigned kCellModel[4] = {70u, 71u, 72u, 79u};   // + 3 per fluid
const unsigned kGlyphWhole = 58700u, kGlyphHalf = 58720u;
const unsigned kGlyphDash = 10u, kGlyphBlank = 11u, kGlyphUnitC = 12u, kGlyphUnitF = 13u;
const unsigned kCells = 4u;
const unsigned kStatusModel = 53u;        // the status line, a text label
const unsigned kGuideModel = 54u;         // rev guide image: blank / 2500 / 3500
const unsigned kGuideNone = 58160u, kGuide2500 = 58161u, kGuide3500 = 58162u;
const unsigned kBarModel = 60u;           // 60-62
const unsigned kBarImage = 58100u;        // + step 0..20
// Temperature units (2026-11-26, OPTIONS > "Temperature units", page 101): Fahrenheit shows the page's Fahrenheit
// background (model 65 = 58151) and degF in the reading's cells. Saved by the tick.
const unsigned kBackgroundModel = 65u, kBackgroundC = 58150u, kBackgroundF = 58151u;
const unsigned kBackgroundDiff = 58152u;  // the third dial is named DIFFERENTIAL (a manual M car, issue 52); both units
const unsigned kUnitsLabelModel = 55u;
const char kUnitFile[] = "/var/opt/hmi/data/ID5/MTemps-temperature-unit";
const unsigned kQuietMs = 400u;           // no writes this long after a button press
enum { UNIT_C = 0, UNIT_F = 1 };
// Each dial: steps 0-14 run up to the target mark, 15-19 the green zone up to the warning temperature, 20 red.
const double kWarmWarn[WARM_COUNT] = {130, 110, 115};
// Target temperatures (2026-12-07, owner approved MTEMPS_TARGETS_DESIGN_2026-12-07.md; art and pages from
// tools/make_mtemps_art.py): OPTIONS > "Target temperatures" (page 102, label model 56) > one page per fluid
// (103-105) with a button per value, 5 °C steps. The highest choice stays 10° under the red zone. Saved as
// "oil coolant gearbox\n" in °C; a missing or damaged file means the defaults (85 / 75 / 40).
const unsigned kTargetMin[WARM_COUNT] = {60, 50, 30};
const unsigned kTargetMax[WARM_COUNT] = {120, 100, 105};
const unsigned kTargetAction0[WARM_COUNT] = {200, 220, 240};   // + (value - min) / 5
const unsigned kTargetDefaultsAction = 47u;
const unsigned kTargetsLabelModel = 56u;
const unsigned kTargetLabelModel = 88u;                          // 88-90: the label next to each dial's mark
const unsigned kTargetLabelC = 58740u, kTargetLabelF = 58760u;   // + (target - 30) / 5
const char kTargetFile[] = "/var/opt/hmi/data/ID5/MTemps-targets";
// Third dial (issue 52, OPTIONS > "Third dial", page 106, label model 57): gearbox (default) or the M differential,
// for an M car whose gearbox unit answers (M2 DKG). Saved as "1\n" = differential; read by the worker from its start.
const unsigned kThirdLabelModel = 57u, kThirdGearboxAction = 49u, kThirdDiffAction = 50u;
const char kThirdFile[] = "/var/opt/hmi/data/ID5/MTemps-third-dial";

bool validTarget(unsigned i, unsigned t) {
    return i < WARM_COUNT && t >= kTargetMin[i] && t <= kTargetMax[i] && t % 5u == 0u;
}
unsigned toFahrenheit(unsigned c) { return (c * 9u + 2u) / 5u + 32u; }   // 85 -> 185, 75 -> 167, 40 -> 104

unsigned barStep(unsigned i, double celsius, double target) {
    const double warn = kWarmWarn[i];
    if (celsius <= 0) return 0u;
    if (celsius < target) return static_cast<unsigned>(celsius * 14 / target);
    if (celsius < warn) {
        const unsigned step = 15u + static_cast<unsigned>((celsius - target) * 5 / (warn - target));
        return step > 19u ? 19u : step;
    }
    return 20u;
}
}

class MTemps : public bmw::PluginApp {
    int socket_;
    pid_t child_;
    unsigned generation_;
    bool visible_, focused_;
    uint64_t shown_at_, settle_until_, retry_at_;
    bool rpm_listening_;
    uint64_t in_use_at_;     // the last sign of use: the engine turning, a press, a page opened (carInUse)
    WorkerBackoff backoff_;
    warm_frame frame_;
    WarmProgress progress_;
    // What the screen shows now: the layout's defaults ("--", empty arcs, no guide, empty status) until we write.
    char shownStatus_[128];
    unsigned shownCell_[WARM_COUNT * kCells], shownBar_[WARM_COUNT], shownGuide_;
    unsigned shownBackground_;
    unsigned unit_;
    bool unit_save_pending_, settings_visible_, settings_focused_, units_label_dirty_;
    bool third_diff_, third_save_pending_, third_label_dirty_;
    bool frame_seen_;   // a frame came from the worker since the choice: it says which unit answers (a diesel: gearbox)
    unsigned targets_[WARM_COUNT], shownLabel_[WARM_COUNT], settingsPages_;
    bool targets_save_pending_, targets_label_dirty_;
    uint64_t label_at_;
    DashCtl dash_;           // full-screen (src/dash_ctl.h)
    bool cdsRegistered_;
    bool oilRegistered_, oilCarSet_;    // the car's own oil temperature has come (engine.temperature)
    double oilCar_;
    unsigned oilLogged_;

    void reap() {
        const bool was_running = child_ > 0;
        reap_worker(child_);
        if (!was_running || child_ > 0) return;
        const uint64_t next = backoff_.ended(bd_mono_ms(), kWorkerRetryMs, visible_);
        if (next > retry_at_) retry_at_ = next;
    }
    void stopChild() {
        reap();
        if (child_ > 0) kill(child_, SIGTERM);
    }
    void shutdown() {
        visible_ = false;
        ++generation_;
        stopChild();
        if (socket_ >= 0) { close(socket_); socket_ = -1; }
        dash_.shutdown();
    }
    bool carInUse(uint64_t now) const { return now - in_use_at_ < kIdleGraceMs; }
    // State only: safe in every handler. After a stop the worker starts at once, as when the page opens.
    void used() {
        const uint64_t now = bd_mono_ms();
        if (!carInUse(now)) { retry_at_ = 0; backoff_.reset(); }
        in_use_at_ = now;
    }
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
        d.m_exec = &bmw::Delegate<bool, const bmw::BasicString<unsigned short>&>::execImpl<MTemps, &MTemps::onRpm>;
        bmw::BasicString<char> name("engine.RPMSpeed");
        cds_subscribe(this, "MTemps", name, d);
        rpm_listening_ = true;
    }
    void postPoll(bool at_once = false) {   // at_once: the page just opened, its first turn is not a poll later (2026-12-21)
        bmw::Parcel data;
        data.writeUInt32(kPoll);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u, data), at_once ? 0u : visible_ && dash_.available() ? kDashTickMs :
                                            visible_ || settings_visible_ ? kTickMs :
                                            dash_.wantsFastTick() ? kHiddenDashPollMs : kHiddenPollMs);
    }

    bool putStatus(const char* value, unsigned& budget) {
        if (dash_.available()) {   // full-screen: recorded for the program, never written to the plain page
            snprintf(shownStatus_, sizeof shownStatus_, "%s", value);
            dash_.text(kStatusModel, value);
            return true;
        }
        if (!strcmp(shownStatus_, value)) return true;
        if (!budget) return false;
        snprintf(shownStatus_, sizeof shownStatus_, "%s", value);
        trace_update(this, "MTemps", kStatusModel, bmw::BasicString<char>(shownStatus_));
        --budget;
        return true;
    }
    bool putImage(unsigned model, unsigned& shown, unsigned image, unsigned& budget) {
        if (dash_.available()) {
            dash_.image(model, image);
            shown = image;
            return true;
        }
        if (shown == image) return true;
        if (!budget) return false;
        trace_update(this, "MTemps", model, bmw::ImageID(image));
        shown = image;
        --budget;
        return true;
    }

    // What should be on screen now (state only), then at most `budget` changed models.
    void flush(uint64_t now, unsigned budget) {
        const unsigned stale = frame_.via_most ? WARM_MOST_STALE_MS : WARM_STALE_MS;
        char value[WARM_COUNT][8];
        unsigned step[WARM_COUNT], valid = 0;
        for (unsigned i = 0; i < WARM_COUNT; ++i) {
            snprintf(value[i], sizeof value[i], "--");
            step[i] = 0;
            if (frame_.sample[i] >= shown_at_ && frame_.sample[i] <= now && now - frame_.sample[i] < stale &&
                frame_.celsius[i] >= -48 && frame_.celsius[i] <= 180) {
                valid |= 1u << i;
                double c = frame_.celsius[i] < -40 ? -40 : frame_.celsius[i] > 160 ? 160 : frame_.celsius[i];
                if (unit_ == UNIT_F) c = c * 9.0 / 5.0 + 32.0;
                const int whole = static_cast<int>(c < 0 ? c - 0.5 : c + 0.5);
                snprintf(value[i], sizeof value[i], "%d", whole);
                step[i] = barStep(i, frame_.celsius[i], targets_[i]);
            }
        }
        const int eta = progress_.update(frame_, valid);
        const bool diff = frame_seen_ ? frame_.differential != 0 : third_diff_;   // the choice until the car answers
        char status[128];
        if (!valid) {
            snprintf(status, sizeof status, "%s",
                     now >= settle_until_ + 4000u ? N_("WAITING FOR TEMPERATURE READINGS") : "");
        } else if (valid != (1u << WARM_COUNT) - 1u) {
            snprintf(status, sizeof status, "%s", (valid & 3u) == 3u && !(valid & 4u) ?
                     (diff ? N_("DIFFERENTIAL TEMPERATURE UNAVAILABLE") : N_("GEARBOX TEMPERATURE UNAVAILABLE")) :
                     N_("WAITING FOR ALL THREE TEMPERATURES"));
        } else if (!eta) {
            snprintf(status, sizeof status, "%s", N_("TEMPERATURE TARGETS REACHED"));
        } else if (eta < 0) {
            snprintf(status, sizeof status, "%s", N_("MEASURING WARM-UP TREND"));
        } else {
            snprintf(status, sizeof status, tr("ESTIMATED WARM-UP  %d:%02d"), eta / 60, eta % 60);
        }
        const unsigned guide = (valid & 1u) && eta != 0 ?
                               (frame_.celsius[WARM_OIL] < 60 ? kGuide2500 : kGuide3500) : kGuideNone;
        putImage(kBackgroundModel, shownBackground_,
                 diff ? kBackgroundDiff : unit_ == UNIT_F ? kBackgroundF : kBackgroundC, budget);
        for (unsigned i = 0; i < WARM_COUNT; ++i) {   // the digits and the unit, centred in the 4 cells
            unsigned glyph[kCells + 1], n = 0;
            for (const char* c = value[i]; *c && n < kCells - 1; ++c)
                glyph[n++] = *c == '-' ? kGlyphDash : *c >= '0' && *c <= '9' ? static_cast<unsigned>(*c - '0') : kGlyphBlank;
            glyph[n++] = unit_ == UNIT_F ? kGlyphUnitF : kGlyphUnitC;
            const unsigned start = (kCells - n) / 2, base = (kCells - n) % 2 ? kGlyphHalf : kGlyphWhole;
            for (unsigned cell = 0; cell < kCells; ++cell) {
                const unsigned g = cell >= start && cell < start + n ? glyph[cell - start] : kGlyphBlank;
                putImage(kCellModel[cell] + 3u * i, shownCell_[kCells * i + cell], base + g, budget);
            }
        }
        for (unsigned i = 0; i < WARM_COUNT; ++i) putImage(kBarModel + i, shownBar_[i], kBarImage + step[i], budget);
        putStatus(status, budget);
        putImage(kGuideModel, shownGuide_, guide, budget);
        for (unsigned i = 0; i < WARM_COUNT; ++i)
            putImage(kTargetLabelModel + i, shownLabel_[i],
                     (unit_ == UNIT_F ? kTargetLabelF : kTargetLabelC) + (targets_[i] - 30u) / 5u, budget);
    }

    // Page shown/hidden (event 11): state only, never a write.
    bool visibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MTemps", "visibility", this, 0);
        bool show;
        if (!PAGE_BOOL(event, show) || show == visible_) return true;
        trace_event("MTemps", show ? "main_shown" : "main_hidden");
        visible_ = show;
        ++generation_;
        if (show) {
            const uint64_t now = bd_mono_ms();
            used();
            shown_at_ = now;
            settle_until_ = hmi_defer_until(settle_until_, now, kSettleMs);
            retry_at_ = 0;
            backoff_.reset();
            memset(&frame_, 0, sizeof frame_);
            progress_.reset();
            dash_.pageShown();
        } else {
            dash_.pageHidden();
            stopChild();
        }
        postPoll(show);
        return true;
    }
    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MTemps", "preview", this, 0);
        bool shown;
        if (!PAGE_BOOL(event, shown)) return true;
        trace_event("MTemps", shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (!visible_ && dash_.available()) { ++generation_; postPoll(); }
        return true;
    }
    // Settings pages (101-106) and their buttons: state only; the labels and the saved files are written by the
    // tick. Moving between two settings pages can report the new page shown before the old one hidden, so each
    // page has its own bit.
    template <unsigned Page> bool settingsVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MTemps", "settingsVisibility", this, Page);
        bool show;
        if (!PAGE_BOOL(event, show)) return true;
        trace_event("MTemps", show ? "settings_shown" : "settings_hidden");
        const unsigned bit = 1u << (Page - 101u);
        if (show) used();
        settingsPages_ = show ? settingsPages_ | bit : settingsPages_ & ~bit;
        settings_visible_ = settingsPages_ != 0u;
        dash_.settings(settings_visible_);
        if (show) {
            units_label_dirty_ = targets_label_dirty_ = third_label_dirty_ = true;   // a page's label is empty until written
            label_at_ = hmi_defer_until(label_at_, bd_mono_ms(), kSettleMs);
            ++generation_;
            postPoll();
        }
        return true;
    }
    // A value button: action K is fluid i's value kTargetMin[i] + 5 * (K - kTargetAction0[i]).
    template <unsigned K> bool setTarget(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MTemps", "setTarget", this, K);
        for (unsigned i = 0; i < WARM_COUNT; ++i) {
            const unsigned value = kTargetMin[i] + 5u * (K - kTargetAction0[i]);
            if (K >= kTargetAction0[i] && validTarget(i, value)) chooseTarget(i, value);
        }
        return true;
    }
    bool defaultTargets(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MTemps", "defaultTargets", this, 0);
        for (unsigned i = 0; i < WARM_COUNT; ++i) chooseTarget(i, static_cast<unsigned>(kWarmDefaultTarget[i]));
        return true;
    }
    void chooseTarget(unsigned i, unsigned value) {
        char note[40];
        snprintf(note, sizeof note, "target_button=%u:%u", i, value);
        trace_event("MTemps", note);
        used();
        if (targets_[i] != value) targets_save_pending_ = true;
        targets_[i] = value;
        progress_.setTarget(i, value);
        targets_label_dirty_ = true;
        label_at_ = hmi_defer_until(label_at_, bd_mono_ms(), kQuietMs);
    }
    template <unsigned K> void addTargetHandlers() {
        bool used = false;
        for (unsigned i = 0; i < WARM_COUNT; ++i)
            if (K >= kTargetAction0[i] && validTarget(i, kTargetMin[i] + 5u * (K - kTargetAction0[i]))) used = true;
        if (used) {
            typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
            Action action;
            action.m_obj = this;
            action.m_exec = &Action::execImpl<MTemps, &MTemps::setTarget<K> >;
            addHandler(K, action);
        }
        addTargetHandlers<K + 1u>();
    }
    void loadTargets() {
        for (unsigned i = 0; i < WARM_COUNT; ++i) targets_[i] = static_cast<unsigned>(kWarmDefaultTarget[i]);
        const int fd = open(kTargetFile, O_RDONLY);
        if (fd < 0) return;
        char text[40] = {0};
        const ssize_t n = read(fd, text, sizeof text - 1);
        close(fd);
        unsigned v[WARM_COUNT];
        if (n <= 0 || sscanf(text, "%u %u %u", &v[0], &v[1], &v[2]) != 3) return;
        for (unsigned i = 0; i < WARM_COUNT; ++i) if (!validTarget(i, v[i])) return;
        for (unsigned i = 0; i < WARM_COUNT; ++i) { targets_[i] = v[i]; progress_.setTarget(i, v[i]); }
    }
    bool settingsFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MTemps", "settingsFocus", this, 0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        settings_focused_ = focused;
        if (focused) label_at_ = hmi_defer_until(label_at_, bd_mono_ms(), kSettleMs);
        return true;
    }
    template <unsigned Unit> bool setUnit(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MTemps", "setUnit", this, 0);
        trace_event("MTemps", Unit == UNIT_F ? "unit_button=F" : "unit_button=C");
        used();
        if (unit_ != Unit) unit_save_pending_ = true;
        unit_ = Unit;
        units_label_dirty_ = true;
        label_at_ = hmi_defer_until(label_at_, bd_mono_ms(), kQuietMs);
        return true;
    }
    template <bool Diff> bool setThird(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MTemps", "setThird", this, 0);
        trace_event("MTemps", Diff ? "third_button=differential" : "third_button=gearbox");
        used();
        if (third_diff_ != Diff) {
            third_save_pending_ = true;
            stopChild();   // a running worker asks the other unit: the next one starts with the new choice
        }
        third_diff_ = Diff;
        third_label_dirty_ = true;
        label_at_ = hmi_defer_until(label_at_, bd_mono_ms(), kQuietMs);
        return true;
    }
    static bool loadThird() {
        const int fd = open(kThirdFile, O_RDONLY);
        if (fd < 0) return false;
        char text[4] = {0};
        const ssize_t n = read(fd, text, sizeof text - 1);
        close(fd);
        return n > 0 && text[0] == '1';
    }
    static unsigned loadUnit() {
        const int fd = open(kUnitFile, O_RDONLY);
        if (fd < 0) return UNIT_C;
        char text[4] = {0};
        const ssize_t n = read(fd, text, sizeof text - 1);
        close(fd);
        return n > 0 && text[0] == '1' ? UNIT_F : UNIT_C;
    }
    // Focus (event 1): lost while OPTION is open over the page. State only.
    bool focus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MTemps", "focus", this, 0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MTemps", focused ? "main_focus_in" : "main_focus_out");
        focused_ = focused;
        dash_.focus(focused);
        if (focused) { used(); settle_until_ = hmi_defer_until(settle_until_, bd_mono_ms(), kSettleMs); }
        return true;
    }

    // The settings page's label, and the saved unit, from the tick only.
    void settingsTick(uint64_t now) {
        if (unit_save_pending_ && now >= label_at_) {
            const char text[2] = {unit_ == UNIT_F ? '1' : '0', '\n'};
            if (!saveSmallFile(kUnitFile, reinterpret_cast<const unsigned char*>(text), sizeof text))
                trace_event("MTemps", "unit_not_saved");
            unit_save_pending_ = false;
        }
        if (targets_save_pending_ && now >= label_at_) {
            char text[40];
            const int n = snprintf(text, sizeof text, "%u %u %u\n", targets_[0], targets_[1], targets_[2]);
            if (!saveSmallFile(kTargetFile, reinterpret_cast<const unsigned char*>(text), static_cast<size_t>(n)))
                trace_event("MTemps", "targets_not_saved");
            targets_save_pending_ = false;
        }
        if (settings_visible_ && settings_focused_ && targets_label_dirty_ && now >= label_at_) {
            targets_label_dirty_ = false;
            char text[256];
            const char* third = tr(frame_.differential ? N_("differential") : N_("gearbox"));
            if (unit_ == UNIT_F)
                snprintf(text, sizeof text, tr("In use (Fahrenheit): engine oil %u, coolant %u, %s %u"),
                         toFahrenheit(targets_[0]), toFahrenheit(targets_[1]), third, toFahrenheit(targets_[2]));
            else
                snprintf(text, sizeof text, tr("In use (Celsius): engine oil %u, coolant %u, %s %u"),
                         targets_[0], targets_[1], third, targets_[2]);
            trace_update(this, "MTemps", kTargetsLabelModel, bmw::BasicString<char>(text));
        }
        if (third_save_pending_ && now >= label_at_) {
            const char text[2] = {third_diff_ ? '1' : '0', '\n'};
            if (!saveSmallFile(kThirdFile, reinterpret_cast<const unsigned char*>(text), sizeof text))
                trace_event("MTemps", "third_not_saved");
            third_save_pending_ = false;
        }
        if (settings_visible_ && settings_focused_ && third_label_dirty_ && now >= label_at_) {
            third_label_dirty_ = false;
            trace_update(this, "MTemps", kThirdLabelModel, bmw::BasicString<char>(
                third_diff_ ? N_("Third dial shows: M differential") : N_("Third dial shows: gearbox")));
        }
        if (settings_visible_ && settings_focused_ && units_label_dirty_ && now >= label_at_) {
            units_label_dirty_ = false;
            trace_update(this, "MTemps", kUnitsLabelModel, bmw::BasicString<char>(
                unit_ == UNIT_F ? N_("Temperatures shown in Fahrenheit") : N_("Temperatures shown in Celsius")));
        }
    }
    // Car data for full-screen's step-aside rules (as MShift; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    // The car's own oil temperature (src/cds_oil.h, issue 68): the gauge agrees with the instrument cluster.
    bool onOil(const bmw::BasicString<unsigned short>& value) {
        char t[200];
        dash_narrow(value, t, sizeof t);
        oilCarSet_ = cds_oil_celsius(t, &oilCar_) != 0;
        if (oilLogged_ < 8u) {   // its first values: the text's shape is not confirmed on a car
            char event[300];
            ++oilLogged_;
            snprintf(event, sizeof event, "cds engine.temperature='%.150s' oil=%s%.1f ecu=%s", t, oilCarSet_ ? "" : "none ",
                     oilCarSet_ ? oilCar_ : 0.0, frame_.sample[WARM_OIL] ? "yes" : "no");
            trace_event("MTemps", event);
        }
        return true;
    }
    void registerOil() {   // once the page has settled, like MBoost's fuel (src/cds_subscribe.h)
        bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> d;
        d.m_obj = this;
        d.m_exec = &bmw::Delegate<bool, const bmw::BasicString<unsigned short>&>::execImpl<MTemps, &MTemps::onOil>;
        bmw::BasicString<char> oil("engine.temperature");
        cds_subscribe(this, "MTemps", oil, d);
        oilRegistered_ = true;
        trace_event("MTemps", "cds_registered engine.temperature");
    }
    void registerCarData() {
        typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj = this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec = &Cds::execImpl<MTemps, &MTemps::onGear>;
        cds_subscribe(this, "MTemps", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MTemps, &MTemps::onPdc>;
        cds_subscribe(this, "MTemps", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MTemps, &MTemps::onContext>;
        cds_subscribe(this, "MTemps", context, d);
        cdsRegistered_ = true;
        trace_event("MTemps", "cds_registered gear pdc graphicalContext");
    }
    void tick() {
        HmiTraceCall scope("MTemps", "tick", this, generation_, !dash_.available());
        reap();
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        settingsTick(bd_mono_ms());
        if (!visible_) {
            dash_.tick();
            if (child_ > 0 || settings_visible_ || unit_save_pending_ || targets_save_pending_ || third_save_pending_ ||
                dash_.wantsFastTick())
                postPoll();
            return;
        }
        const uint64_t now = bd_mono_ms();
        if (!oilRegistered_ && now >= settle_until_) registerOil();
        // Full-screen: the worker starts with the page, not after the write settle (nothing is written to iDrive).
        if ((dash_.available() || now >= settle_until_) && child_ <= 0 && now >= retry_at_ && carInUse(now)) {
            char host[16];
            if (installed_gateway(kWorker, host)) {
                const char* args[] = {kWorker, "--host", host, third_diff_ ? "--third" : 0, "differential", 0};
                child_ = trace_launch("MTemps", this, args, -1);
                if (child_ > 0) {
                    backoff_.launched(now);
                    warm_frame old;   // frames from the worker before: this one may ask the other unit
                    while (recv(socket_, &old, sizeof old, 0) > 0) {}
                    frame_seen_ = false;
                }
            }
            retry_at_ = now + backoff_.pause(kWorkerRetryMs);
        }
        for (unsigned i = 0; i < 16; ++i) {   // the worker sends once a second; keep only the newest
            warm_frame next;
            const ssize_t n = recv(socket_, &next, sizeof next, 0);
            if (n <= 0) break;
            if (n != static_cast<ssize_t>(sizeof next)) continue;
            if (next.running) in_use_at_ = now;
            for (unsigned k = 0; k < WARM_COUNT; ++k) {   // a new worker has read nothing yet: keep the last value until it is stale
                if (next.sample[k] || (k == WARM_TRANS && next.differential != frame_.differential)) continue;
                next.sample[k] = frame_.sample[k];
                next.celsius[k] = frame_.celsius[k];
            }
            frame_ = next, frame_seen_ = true;
            if (oilCarSet_ && cds_oil_use(oilCar_, frame_.sample[WARM_OIL] != 0, frame_.celsius[WARM_OIL])) {
                frame_.celsius[WARM_OIL] = oilCar_;
                if (!frame_.sample[WARM_OIL]) frame_.sample[WARM_OIL] = now;
            }
        }
        if (!carInUse(now)) {   // parked: no more requests
            if (!rpm_listening_) listenRpm();
            stopChild();
        }
        if (dash_.available()) {   // full-screen: every tick, no write budget (nothing goes to iDrive)
            if (focused_) flush(now, 0u);
            dash_.tick();
        } else if (focused_ && now >= settle_until_) {
            flush(now, now < settle_until_ + kRampMs ? 1u : kMaxWritesPerTick);
        }
        postPoll();   // only after this tick's writes
    }

public:
    MTemps(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
             bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), socket_(-1), child_(-1), generation_(0),
          visible_(false), focused_(true), shown_at_(0), settle_until_(0), retry_at_(0), rpm_listening_(false), in_use_at_(0), shownGuide_(kGuideNone),
          shownBackground_(kBackgroundC), unit_(UNIT_C), unit_save_pending_(false), settings_visible_(false),
          settings_focused_(true), units_label_dirty_(true), third_diff_(false), third_save_pending_(false),
          third_label_dirty_(true), frame_seen_(false), settingsPages_(0u), targets_save_pending_(false), targets_label_dirty_(true), label_at_(0), cdsRegistered_(false), oilRegistered_(false), oilCarSet_(false), oilCar_(0), oilLogged_(0u) {
        for (unsigned i = 0; i < WARM_COUNT; ++i) {   // the layout's defaults: the default targets in Celsius
            targets_[i] = static_cast<unsigned>(kWarmDefaultTarget[i]);
            shownLabel_[i] = kTargetLabelC + (targets_[i] - 30u) / 5u;
        }
        memset(&frame_, 0, sizeof frame_);
        shownStatus_[0] = 0;
        for (unsigned i = 0; i < WARM_COUNT; ++i) {   // the layout's "--" and empty arcs
            shownCell_[kCells * i] = shownCell_[kCells * i + 1] = kGlyphHalf + kGlyphDash;   // "--degC"
            shownCell_[kCells * i + 2] = kGlyphHalf + kGlyphUnitC;
            shownCell_[kCells * i + 3] = kGlyphHalf + kGlyphBlank;
            shownBar_[i] = kBarImage;
        }
        shownGuide_ = kGuideNone;
    }
    virtual ~MTemps() {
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
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        socket_ = socket(AF_INET, SOCK_DGRAM, 0);
        if (socket_ >= 0) {
            struct sockaddr_in address;
            memset(&address, 0, sizeof address);
            address.sin_family = AF_INET;
            address.sin_port = htons(WARM_PORT);
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (fcntl(socket_, F_SETFL, O_NONBLOCK) < 0 || fcntl(socket_, F_SETFD, FD_CLOEXEC) < 0 ||
                bind(socket_, reinterpret_cast<struct sockaddr*>(&address), sizeof address) < 0) {
                close(socket_);
                socket_ = -1;
            }
        }
        typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
        Action action;
        action.m_obj = this;
        action.m_exec = &Action::execImpl<MTemps, &MTemps::visibility>;
        addHandler(100u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::focus>;
        addHandler(100u, 1u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::previewVisibility>;
        addHandler(196u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsVisibility<101u> >;
        addHandler(101u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsVisibility<102u> >;
        addHandler(102u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsVisibility<103u> >;
        addHandler(103u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsVisibility<104u> >;
        addHandler(104u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsVisibility<105u> >;
        addHandler(105u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsVisibility<106u> >;
        addHandler(106u, 11u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::settingsFocus>;
        for (unsigned page = 101u; page <= 106u; ++page) addHandler(page, 1u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::setThird<false> >;
        addHandler(kThirdGearboxAction, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::setThird<true> >;
        addHandler(kThirdDiffAction, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::defaultTargets>;
        addHandler(kTargetDefaultsAction, action);
        addTargetHandlers<200u>();
        action.m_exec = &Action::execImpl<MTemps, &MTemps::setUnit<UNIT_C> >;
        addHandler(41u, action);
        action.m_exec = &Action::execImpl<MTemps, &MTemps::setUnit<UNIT_F> >;
        addHandler(42u, action);
        unit_ = loadUnit();
        third_diff_ = loadThird();
        loadTargets();
        const bool fullscreen = dash_.init(this, kDash);
        trace_event("MTemps", fullscreen ? "build fullscreen=1" : "build fullscreen=0");
        if (fullscreen) postPoll();   // car data subscriptions from the first tick
        return true;   // nothing is written here: the layout's defaults are an empty page
    }
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key != kPoll) return PluginApp::invokeDataUpdate(key, data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation != generation_ || socket_ < 0) return true;
        tick();
        return true;
    }
};
// The end of MTemps::addTargetHandlers' recursion (actions 200-255).
template <> void MTemps::addTargetHandlers<256u>() {}

#ifndef MAPPS_SUB   // M Apps builds this app inside its own plugin (src/mapps.cpp)
extern "C" {
PluginAppInfo pluginAppInfo = {1, "MTemps", "owner-development", 1,
                               create_app<MTemps>, destroy_app};
}
#endif
