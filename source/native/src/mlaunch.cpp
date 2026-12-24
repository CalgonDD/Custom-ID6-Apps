// MLaunch: acceleration timer with eight modes in two sets - MPH: 0-60, 0-100, 60-130, 100-200 mph; KM/H: 0-60,
// 0-100, 0-200, 100-200 km/h - and the best, last, previous and third time per mode. Timing logic in
// launch_timer.c. Speed comes from mlaunch-qnx = the MShift worker with --speed-only (OBD PID 0D every 40 ms), as
// drive_frame datagrams on LAUNCH_PORT.
//
// Full-screen "Split Stealth" (owner-approved 2026-11-30, tools/make_mlaunch_fullscreen.py): src/dash_screen.c draws
// the whole page from the models and texts this plugin sets (src/dash_models_MLaunch.h); the iDrive page is the plain
// picture with the four mode tiles as real buttons and is never written. Without the program and pack nothing is
// shown, like MCodes and MTools.
//  - the start tree, the 3 px state bar and the state word follow the timer's own states, so they never show a
//    launch the timer has not seen;
//  - the tiles pick the mode (ignored while a run is in progress); each tile's selectAction moves the knob ring;
//    OPTION switches the tiles between the MPH and KM/H sets, keeping the tile place;
//  - TIMING DOES NOT DEPEND ON THE TICK: every speed sample keeps the worker's own timestamp and is fed to the
//    timer in order, so a slow or skipped tick never changes a result, only when it is shown;
//  - focus lost (OPTION open) or page hidden: the worker is stopped and a run in progress is abandoned; no
//    data for DRIVE_STALE_MS also abandons it ("no data"); a dying worker is restarted with back-off;
//  - handlers change state only (a "show" datagram for the knob ring is allowed); records and the chosen mode are
//    saved from the tick, without fsync (launch_records.h).
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MLaunch"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "drive_frame.h"
#include "gauge_core.h"
#include "launch_records.h"
#include "launch_timer.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "dash_models_MLaunch.h"
#include "dash_ctl.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>

namespace {
const unsigned kPoll = 0x4C4E4348u;   // "LNCH"
const unsigned kLaunchPort = 42944u;  // 42943 MTemps; MShift keeps 42921
#ifndef MLAUNCH_WORKER   // M Apps (src/mapps.cpp) points this into its own folder
#define MLAUNCH_WORKER "/var/opt/hmi/data/ID5/Plugins/MLaunch/mlaunch-qnx"
#endif
const char kWorker[] = MLAUNCH_WORKER;
#ifndef MLAUNCH_DASH_PROGRAM   // host tests point these at files that exist
#define MLAUNCH_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MLaunch/dash-screen-qnx"
#define MLAUNCH_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MLaunch/MLaunch_screen.pak"
#endif
const DashConfig kDash = {"MLaunch", MLAUNCH_DASH_PROGRAM, MLAUNCH_DASH_PACK, MLAUNCH_SCREEN_CONTROL_PORT,
                          MLAUNCH_SCREEN_STATUS_PORT, MLAUNCH_SCREEN_SURFACE};
// Trace flood (car pull 2026-11-27 14:30: 5 apps ticking every 200 ms while hidden filled the trace in ~80 s): hidden
// ticks only while full-screen still has something to do; opening the page posts a tick itself.
const unsigned kHiddenDashPollMs = 200u;   // hidden while the full-screen program still runs / is up
// One file per lt_mode (launch_timer.h order). The first four names are the original modes' files.
const char* const kRecordFiles[LT_MODE_COUNT] = {
    "/var/opt/hmi/data/ID5/MLaunch.records", "/var/opt/hmi/data/ID5/MLaunch.60-130",
    "/var/opt/hmi/data/ID5/MLaunch.0-100", "/var/opt/hmi/data/ID5/MLaunch.100-200",
    "/var/opt/hmi/data/ID5/MLaunch.0-100mph", "/var/opt/hmi/data/ID5/MLaunch.100-200mph",
    "/var/opt/hmi/data/ID5/MLaunch.0-60kmh", "/var/opt/hmi/data/ID5/MLaunch.0-200kmh"
};
const char kModeFile[] = "/var/opt/hmi/data/ID5/MLaunch.mode";
const unsigned kTickMs = 100u;
const unsigned kHiddenPollMs = 1000u;
const unsigned kSettleMs = 1500u;
const uint64_t kWorkerRetryMs = 1500u;
// What the page says (dash_models_MLaunch.h: picture order of the words, the tree, the bar's colours).
enum { kWordWaiting, kWordReady, kWordRunning, kWordDone, kWordBest, kWordAborted, kWordNoData };
enum { kTreeOff, kTreeWaiting, kTreeReady, kTreeGo, kTreeAbort };
enum { kBarWhite, kBarGreen, kBarGold, kBarRed };
enum { kStateWhite, kStateAmber, kStateGreen, kStateGold, kStateRed, kStateNone };

int mphFromKph(int kph) { return kph < 0 ? -1 : (kph * 621371 + 500000) / 1000000; }
// The set a mode's tile is in (0 MPH, 1 KM/H) and its place there.
unsigned setOf(lt_mode mode) {
    for (unsigned k = 0; k < 4u; ++k) if (kTileModes[1][k] == static_cast<unsigned>(mode)) return 1u;
    return 0u;
}
unsigned placeOf(lt_mode mode) {
    const unsigned s = setOf(mode);
    for (unsigned k = 0; k < 4u; ++k) if (kTileModes[s][k] == static_cast<unsigned>(mode)) return k;
    return 0u;
}
}

class MLaunch : public bmw::PluginApp {
    int socket_;
    pid_t child_;
    unsigned generation_;
    bool visible_, focused_, newBest_;
    uint64_t shownAt_, settleUntil_, retryAt_;
    WorkerBackoff backoff_;
    drive_frame frame_;
    launch_timer timer_;
    LaunchRecords records_;
    uint32_t previousBest_;           // the best time before the last finished run (0 none), for the gap
    lt_mode mode_;
    int pendingMode_;                 // set by a tile or OPTION, applied by the next tick; -1 none
    unsigned knob_;                   // the tile place the knob is on (0-3); iDrive keeps it there when the page opens again
    bool live_;                       // speed data is arriving (as last composed)
    DashCtl dash_;           // full-screen (src/dash_ctl.h)
    bool cdsRegistered_;
    CarUse use_;

    void reap() {
        const bool wasRunning = child_ > 0;
        reap_worker(child_);
        if (!wasRunning || child_ > 0) return;
        const uint64_t next = backoff_.ended(bd_mono_ms(), kWorkerRetryMs, visible_ && focused_);
        if (next > retryAt_) retryAt_ = next;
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
    void postPoll(bool at_once = false) {   // at_once: the page just opened, its first turn is not a poll later (2026-12-21)
        bmw::Parcel data;
        data.writeUInt32(kPoll);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u, data), at_once ? 0u : visible_ ? kTickMs : dash_.wantsFastTick() ? kHiddenDashPollMs : kHiddenPollMs);
    }
    void resetRun() {   // state only
        memset(&frame_, 0, sizeof frame_);
        lt_set_mode(&timer_, mode_);
        newBest_ = false;
        previousBest_ = 0;
    }
    static LaunchRecords recordsFor(lt_mode mode) {
        // Times an earlier version saved under its own file names are renamed to these by the installer.
        return loadLaunchRecords(kRecordFiles[mode]);
    }
    void loadMode() {
        FILE* f = fopen(kModeFile, "r");
        int c = f ? fgetc(f) : EOF;
        if (f) fclose(f);
        mode_ = c >= '0' && c < '0' + LT_MODE_COUNT ? static_cast<lt_mode>(c - '0') : LT_0_60;
    }

    // One speed sample, in time order. Runs in the tick only (it may save the records).
    void feed(uint64_t sampleMs, int kph) {
        const int event = lt_update(&timer_, sampleMs, kph);
        if (event == LT_EV_STARTED) newBest_ = false;
        if (event != LT_EV_FINISHED) return;
        previousBest_ = records_.best_ms;
        newBest_ = lt_is_better(timer_.result_ms, records_.best_ms);
        records_ = withFinishedRun(records_, timer_.result_ms);
        if (!saveLaunchRecords(kRecordFiles[mode_], records_)) trace_event("MLaunch", "records_not_saved");
    }

    unsigned word() const {
        if (!live_) return kWordNoData;
        switch (timer_.state) {
        case LT_ARMED: return kWordReady;
        case LT_RUNNING: return kWordRunning;
        case LT_DONE: return newBest_ ? kWordBest : kWordDone;
        case LT_ABORTED: return kWordAborted;
        default: return kWordWaiting;
        }
    }
    static void seconds(uint32_t ms, char* out, size_t len) {
        char t[16];
        if (!ms) { snprintf(out, len, "--"); return; }
        lt_format_seconds(ms, t, sizeof t);
        snprintf(out, len, "%s s", t);
    }
    // Everything the program draws, as wanted now (state only: values recorded for the next "show").
    void compose(uint64_t now) {
        static const unsigned stateOf[] = {kStateAmber, kStateWhite, kStateGreen, kStateWhite, kStateGold, kStateRed, kStateNone};
        static const unsigned treeOf[] = {kTreeWaiting, kTreeReady, kTreeGo, kTreeGo, kTreeGo, kTreeAbort, kTreeOff};
        static const unsigned barOf[] = {kBarWhite, kBarWhite, kBarGreen, kBarGreen, kBarGold, kBarRed, kBarWhite};
        const unsigned w = word(), set = setOf(mode_);
        const bool kmh = set == 1u;
        const int kph = live_ ? frame_.kph : -1;
        char text[48];
        dash_.image(kMWord, kPWord0 + w);
        dash_.image(kMStateBar, stateOf[w] == kStateNone ? kPBlank : kPStateBar0 + stateOf[w]);
        dash_.image(kMTree, kPTree0 + treeOf[w]);
        unsigned steps = 0;
        if (timer_.state == LT_DONE) steps = kBarSteps;
        else if (kph > 0 && static_cast<unsigned>(kph) * 1000 > timer_.start_mkph) {
            const unsigned value = static_cast<unsigned>(kph) * 1000 - timer_.start_mkph;
            const unsigned span = timer_.finish_mkph - timer_.start_mkph;
            steps = value >= span ? kBarSteps : value * kBarSteps / span;
        }
        dash_.image(kMBar, kPBar0 + 32u * barOf[w] + steps);
        dash_.image(kMMode, kPMode0 + static_cast<unsigned>(mode_));
        dash_.image(kMUnit, kmh ? kPUnitKmh : kPUnitMph);
        // The time: white while running and after a finish, gold for a new best, the grey "0.00" picture after an abort.
        const bool aborted = timer_.state == LT_ABORTED;
        lt_format_seconds(lt_elapsed(&timer_, now), text, sizeof text);
        const bool gold = timer_.state == LT_DONE && newBest_;
        dash_.text(kTTime, aborted || gold ? "" : text);
        dash_.text(kTTimeGold, gold ? text : "");
        dash_.image(kMAbortTime, aborted ? kPAbortTime : kPBlank);
        const int speed = kmh ? kph : mphFromKph(kph);
        if (speed < 0) text[0] = 0;
        else snprintf(text, sizeof text, "%d", speed > 999 ? 999 : speed);
        dash_.text(kTSpeed, text);
        seconds(records_.best_ms, text, sizeof text); dash_.text(kTBest, text);
        seconds(records_.last_ms, text, sizeof text); dash_.text(kTLast, text);
        seconds(records_.previous_ms, text, sizeof text); dash_.text(kTPrev, text);
        seconds(records_.third_ms, text, sizeof text); dash_.text(kTThird, text);
        // The result line, after a finished run: the split (0-30 mph in 0-60 mph, 0-50 km/h in 0-100 km/h), peak
        // speed, gap to the best before.
        const bool done = timer_.state == LT_DONE;
        char t[16];
        text[0] = 0;
        if (done && (mode_ == LT_0_60 || mode_ == LT_0_100) && timer_.split30_ms) {
            lt_format_seconds(timer_.split30_ms, t, sizeof t);
            snprintf(text, sizeof text, "%s %s s", mode_ == LT_0_100 ? "0-50" : "0-30", t);
        }
        dash_.text(kTSplit, text);
        text[0] = 0;
        if (done) snprintf(text, sizeof text, tr("PEAK %d %s"), kmh ? timer_.peak_kph : mphFromKph(timer_.peak_kph), kmh ? "KM/H" : "MPH");
        dash_.text(kTPeak, text);
        char good[16] = "", bad[16] = "";
        if (done && previousBest_) {
            const uint32_t a = timer_.result_ms, b = previousBest_;
            lt_format_seconds(a < b ? b - a : a - b, t, sizeof t);
            snprintf(a < b ? good : bad, sizeof good, "%c%s s", a < b ? '-' : '+', t);
        }
        dash_.text(kTGapGood, good);
        dash_.text(kTGapBad, bad);
        for (unsigned k = 0; k < 4u; ++k) {
            const bool chosen = kTileModes[set][k] == static_cast<unsigned>(mode_);
            dash_.image(kMTile0 + k, kPTile0 + 8u * set + 2u * k + (chosen ? 1u : 0u));
            dash_.image(kMRing0 + k, TILE_RING(k, knob_) ? kPRing : kPBlank);
        }
    }

    // Events: state only.
    bool visibility(const bmw::Parcel& event) {
        HmiTraceCall callbackScope("MLaunch", "visibility", this, 0);
        bool show;
        if (!PAGE_BOOL(event, show) || show == visible_) return true;
        trace_event("MLaunch", show ? "main_shown" : "main_hidden");
        visible_ = show;
        ++generation_;
        resetRun();
        if (show) {
            const uint64_t now = bd_mono_ms();
            shownAt_ = now;
            settleUntil_ = hmi_defer_until(settleUntil_, now, kSettleMs);
            retryAt_ = 0;
            backoff_.reset();
            use_.used(now);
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
        HmiTraceCall scope("MLaunch", "preview", this, 0);
        bool shown;
        if (!PAGE_BOOL(event, shown)) return true;
        trace_event("MLaunch", shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (!visible_ && dash_.available()) { ++generation_; postPoll(); }
        return true;
    }
    bool focus(const bmw::Parcel& event) {
        HmiTraceCall callbackScope("MLaunch", "focus", this, 0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MLaunch", focused ? "main_focus_in" : "main_focus_out");
        focused_ = focused;
        dash_.focus(focused);
        if (focused) {
            settleUntil_ = hmi_defer_until(settleUntil_, bd_mono_ms(), kSettleMs);
            use_.used(bd_mono_ms());
            retryAt_ = 0;
        } else {
            stopChild();   // OPTION is open over the page: no timing behind a menu
            resetRun();
        }
        return true;
    }
    // A mode tile pushed: that tile's mode, but never in the middle of a run.
    template <unsigned Place> bool onTile(const bmw::Parcel&) {
        HmiTraceCall callbackScope("MLaunch", "tile", this, Place);
        use_.used(bd_mono_ms());
        if (timer_.state == LT_RUNNING) {
            trace_event("MLaunch", "tile_ignored_running");
            return true;
        }
        const lt_mode current = pendingMode_ >= 0 ? static_cast<lt_mode>(pendingMode_) : mode_;
        pendingMode_ = static_cast<int>(kTileModes[setOf(current)][Place]);
        return true;
    }
    // OPTION: the MPH or KM/H tiles, keeping the tile place.
    template <unsigned Set> bool onUnits(const bmw::Parcel&) {
        HmiTraceCall callbackScope("MLaunch", "units", this, Set);
        use_.used(bd_mono_ms());
        const lt_mode current = pendingMode_ >= 0 ? static_cast<lt_mode>(pendingMode_) : mode_;
        if (setOf(current) != Set) pendingMode_ = static_cast<int>(kTileModes[Set][placeOf(current)]);
        return true;
    }
    // The knob landed on tile place K (that button's selectAction): the ring moves there at once (a datagram).
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        knob_ = K;
        use_.used(bd_mono_ms());
        if (dash_.available()) {
            for (unsigned k = 0; k < 4u; ++k) dash_.image(kMRing0 + k, TILE_RING(k, knob_) ? kPRing : kPBlank);
            dash_.refresh();
        }
        return true;
    }

    // Car data for full-screen's step-aside rules (as MShift; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    void registerCarData() {
        typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj = this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec = &Cds::execImpl<MLaunch, &MLaunch::onGear>;
        cds_subscribe(this, "MLaunch", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MLaunch, &MLaunch::onPdc>;
        cds_subscribe(this, "MLaunch", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MLaunch, &MLaunch::onContext>;
        cds_subscribe(this, "MLaunch", context, d);
        cdsRegistered_ = true;
        trace_event("MLaunch", "cds_registered gear pdc graphicalContext");
    }

    void tick() {
        HmiTraceCall scope("MLaunch", "tick", this, generation_, !dash_.available());
        reap();
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        if (!visible_) { dash_.tick(); if (child_ > 0 || dash_.wantsFastTick()) postPoll(); return; }
        const uint64_t now = bd_mono_ms();
        if (pendingMode_ >= 0) {
            if (static_cast<lt_mode>(pendingMode_) != mode_) {
                mode_ = static_cast<lt_mode>(pendingMode_);
                const unsigned char digit = static_cast<unsigned char>('0' + mode_);
                if (!saveSmallFile(kModeFile, &digit, 1)) trace_event("MLaunch", "mode_not_saved");
                records_ = recordsFor(mode_);
                resetRun();
            }
            pendingMode_ = -1;
        }
        if (!use_.inUse(now)) {   // parked: no more requests, and a fresh start with the next sign of use
            use_.listen(this, "MLaunch");
            stopChild();
            retryAt_ = 0;
            backoff_.reset();
        }
        // Full-screen: the worker starts with the page, not after the write settle (nothing is written to iDrive).
        if (focused_ && (dash_.available() || now >= settleUntil_) && child_ <= 0 && now >= retryAt_ && use_.inUse(now)) {
            char host[16];
            if (installed_gateway(kWorker, host)) {
                char port[8];
                snprintf(port, sizeof port, "%u", kLaunchPort);
                const char* args[] = {kWorker, "--host", host, "--udp-port", port, "--speed-only", 0};
                child_ = trace_launch("MLaunch", this, args, -1);
                if (child_ > 0) backoff_.launched(now);
            }
            retryAt_ = now + backoff_.pause(kWorkerRetryMs);
        }
        // Every queued sample, in order, with its own timestamp: timing never depends on this tick.
        for (unsigned i = 0; i < 64; ++i) {
            drive_frame next;
            const ssize_t n = recv(socket_, &next, sizeof next, 0);
            if (n <= 0) break;
            if (n != static_cast<ssize_t>(sizeof next) || !focused_ || next.sampled_ms <= frame_.sampled_ms ||
                next.sampled_ms < shownAt_ || next.sampled_ms > now || next.kph < -1 || next.kph > 255) continue;
            if (frame_.sampled_ms && next.sampled_ms - frame_.sampled_ms >= DRIVE_STALE_MS)
                feed(frame_.sampled_ms + 1, -1);   // a gap in the data ends a run
            frame_ = next;
            if (next.kph > 0) use_.used(now);
            feed(next.sampled_ms, next.kph);
        }
        live_ = focused_ && frame_.sampled_ms && frame_.sampled_ms <= now && now - frame_.sampled_ms < DRIVE_STALE_MS;
        if (!live_ && timer_.state == LT_RUNNING) feed(now, -1);   // stalled: abandon, never guess
        if (dash_.available()) {   // full-screen: every tick (nothing goes to iDrive)
            if (focused_) compose(now);
            dash_.tick();
        }
        postPoll();
    }

public:
    MLaunch(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
               bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), socket_(-1), child_(-1), generation_(0),
          visible_(false), focused_(true), newBest_(false), shownAt_(0), settleUntil_(0), retryAt_(0),
          previousBest_(0), mode_(LT_0_60), pendingMode_(-1), knob_(0), live_(false), cdsRegistered_(false) {
        memset(&frame_, 0, sizeof frame_);
        memset(&records_, 0, sizeof records_);
        lt_set_mode(&timer_, mode_);
    }
    virtual ~MLaunch() {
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
        loadMode();
        records_ = recordsFor(mode_);
        lt_set_mode(&timer_, mode_);
        socket_ = socket(AF_INET, SOCK_DGRAM, 0);
        if (socket_ >= 0) {
            struct sockaddr_in address;
            memset(&address, 0, sizeof address);
            address.sin_family = AF_INET;
            address.sin_port = htons(kLaunchPort);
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
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::visibility>;
        addHandler(100u, 11u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::focus>;
        addHandler(100u, 1u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::previewVisibility>;
        addHandler(196u, 11u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onTile<0> >; addHandler(kTileAction0 + 0u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onTile<1> >; addHandler(kTileAction0 + 1u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onTile<2> >; addHandler(kTileAction0 + 2u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onTile<3> >; addHandler(kTileAction0 + 3u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onKnob<0> >; addHandler(kTileSelect0 + 0u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onKnob<1> >; addHandler(kTileSelect0 + 1u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onKnob<2> >; addHandler(kTileSelect0 + 2u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onKnob<3> >; addHandler(kTileSelect0 + 3u, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onUnits<0> >; addHandler(kActionUnitsMph, action);
        action.m_exec = &Action::execImpl<MLaunch, &MLaunch::onUnits<1> >; addHandler(kActionUnitsKmh, action);
        const bool fullscreen = dash_.init(this, kDash);
        trace_event("MLaunch", fullscreen ? "build fullscreen=1" : "build fullscreen=0");
        if (fullscreen) postPoll();   // car data subscriptions from the first tick
        return true;   // nothing is written here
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

#ifndef MAPPS_SUB   // M Apps builds this app inside its own plugin (src/mapps.cpp)
extern "C" {
PluginAppInfo pluginAppInfo = {1, "MLaunch", "owner-development", 1,
                               create_app<MLaunch>, destroy_app};
}
#endif
