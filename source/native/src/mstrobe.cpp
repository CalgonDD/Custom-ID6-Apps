// MStrobe: exterior light patterns. No Park or speed check in the installer build (MSTROBE_GATES=0, owner 2026-11-18);
// multi-car since 2026-12-09: the worker finds the car's lighting module family itself (mstrobe_worker.c detect()).
// mstrobe-qnx (src/mstrobe_worker.c) drives the lighting module and reports one byte per event on a pipe.
//
// Screen writes follow this project's freeze rules (Diagnostics/Crash_analysis_work/FINDINGS_HMI_freeze),
// never writing from the button and visibility handlers (the 10:54 freeze
// pattern), wrote two models for every status message and one per worker byte at 20 Hz. Here:
//  - only tick() writes; buttons and page events change state only;
//  - nothing until kSettleMs after the page appears or focus returns, and kQuietMs after a button press;
//  - at most kMaxWritesPerTick per tick, and only models that differ from what the screen shows
//    (layout defaults until our first write), so opening the page writes nothing;
//  - several worker bytes in one tick collapse into one write of the latest state;
//  - the HMI freeze rescue (hmi_rescue.h) times every write via trace_update().
//
// Track mode (OPTION > "Track mode on/off", owner's request, for track use): patterns also play while
// moving, without the reversing lights (mstrobe-qnx --track). It can only be turned on while a one-off
// DME speed read (--stopped) confirms the car is stationary, and it is off every time the app starts.
#ifndef HMI_RESCUE_APP   // freeze rescue trace tag (host tests may have set it already)
#define HMI_RESCUE_APP "MStrobe"
#endif
#include "plugin_factory.h"
// MSTROBE_GATES: see src/mstrobe_worker.c. 0 (current default): no Park/speed gate in the worker, so
// Track mode has no purpose - its OPTION entry is gone from MStrobe.xml and its handler is not added.
#ifndef MSTROBE_GATES
#define MSTROBE_GATES 0
#endif
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "hmi_deadline.h"
#include "dash_models_MStrobe.h"
#include "dash_ctl.h"

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x4d535452u;     // "MSTR"
#ifndef MSTROBE_WORKER   // M Apps (src/mapps.cpp) points this into its own folder
#define MSTROBE_WORKER "/var/opt/hmi/data/ID5/Plugins/MStrobe/mstrobe-qnx"
#endif
const char kWorker[] = MSTROBE_WORKER;
const unsigned kTickMs = 100u;          // while a pattern runs or something waits to be shown
const unsigned kSettleMs = 1500u;       // page transition / focus back
const unsigned kQuietMs = 400u;         // after a button press
const unsigned kMaxWritesPerTick = 2u;
// Full-screen (2026-11-27, owner-approved Previews/Fullscreen_four_2026-11-27): src/dash_screen.c draws the cars, the
// lamp layers, the hint / status line and the five tiles (tools/make_mstrobe_fullscreen.py); the iDrive page is the
// plain picture plus the five real buttons. Each button's selectAction (its action + 400) says the knob is on it:
// the blue ring layer over that tile (models 240-244) is switched on and sent at once. Without the program and pack,
// the page works as before.
const unsigned kHiddenDashPollMs = 200u;  // hidden while the full-screen program still runs / is up
#ifndef MSTROBE_DASH_PROGRAM   // host tests point these at files that exist
#define MSTROBE_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MStrobe/dash-screen-qnx"
#define MSTROBE_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MStrobe/MStrobe_screen.pak"
#endif
const DashConfig kDash = {"MStrobe", MSTROBE_DASH_PROGRAM, MSTROBE_DASH_PACK, MSTROBE_SCREEN_CONTROL_PORT,
                          MSTROBE_SCREEN_STATUS_PORT, MSTROBE_SCREEN_SURFACE};
const unsigned kTileCount = 5u, kRingModel0 = 240u, kRingImage = 55978u, kRingBlank = 55979u;
// Layout (MStrobe.xml): model 50 the car picture (57600, all lamps off, never rewritten), 51 the status line, 66 the
// "Select a light pattern" hint, 70-85 the 16 lamp layers over the car (owner's design, 2026-11-19): layer N shows
// image 57600+N when lit, the blank 57625 when not.
const unsigned kStatusModel = 51u, kHintModel = 66u;
const unsigned kLayerModel0 = 70u, kLayerCount = 16u, kLayerImage0 = 57601u;
const unsigned kHintShown = 57626u, kHintHidden = 57625u;
// D542 lamp-function bits (worker) -> layers: fog 7, high beam 1+2, position 8+15 (angel eyes, tail), reverse 16.
const unsigned kFogLayers = 1u << 6, kHighLayers = 3u, kPositionLayers = (1u << 7) | (1u << 14),
               kReverseLayers = 1u << 15;
}

class MStrobe : public bmw::PluginApp {
    unsigned generation_;
    bool visible_, focused_, tickRunning_;
    uint64_t quietUntil_;
    pid_t child_;
    int pipe_;
    bool finished_;          // the worker sent its result byte
    enum Job { kNoJob, kPattern, kTrackCheck, kHighBeam, kRear } job_;
    bool expectNrc_;         // the worker sent '!': the next byte is the lighting module's refusal code
    bool viaMost_;           // the worker sent 'O': this run goes through the MOST tunnel (no OBD)
    bool expectStep_;        // the worker sent '#': the next byte is the high beam test step
    bool track_;             // Track mode: off at every start (constructor)
    unsigned expectLayers_;  // the worker sent 'Y': this many layer-mask bytes still to come (low, then high)
    unsigned layerLow_;
    // Wanted on screen, and what the screen shows now (layout defaults until our first write).
    unsigned layers_, shownLayers_;   // bit N-1 = lamp layer N lit
    unsigned hint_, shownHint_;
    char status_[96], shownStatus_[96];
    DashCtl dash_;           // full-screen (src/dash_ctl.h)
    bool cdsRegistered_;
    unsigned knob_;          // the tile the knob is on (0-4)

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
    }
    void postEvent(unsigned delay) {
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u, data), delay);
    }
    // Full-screen: the whole page's values for the program (every tick; nothing is written to iDrive).
    void dashValues() {
        for (unsigned k = 0; k < kLayerCount; ++k)
            dash_.image(kLayerModel0 + k, (layers_ & (1u << k)) ? kLayerImage0 + k : kHintHidden);
        dash_.image(kHintModel, hint_);
        dash_.text(kStatusModel, status_);
        for (unsigned i = 0; i < kTileCount; ++i) dash_.image(kRingModel0 + i, TILE_RING(i, knob_) ? kRingImage : kRingBlank);
        shownLayers_ = layers_;
        shownHint_ = hint_;
        snprintf(shownStatus_, sizeof shownStatus_, "%s", status_);
    }
    // The knob landed on tile I (its button's selectAction): the ring moves there at once.
    template <unsigned I> bool knobSelect(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "knobSelect", this, 0);
        char event[24];
        snprintf(event, sizeof event, "knob_select=%u", I);
        trace_event("MStrobe", event);
        knob_ = I;
        if (dash_.available()) {
            dashValues();
            dash_.refresh();
        }
        return true;
    }
    // Car data for full-screen's step-aside rules (as MTemps; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    void registerCarData() {
        typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj = this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec = &Cds::execImpl<MStrobe, &MStrobe::onGear>;
        cdsAddPropertyChangedEventHandler(gear, 0, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MStrobe, &MStrobe::onPdc>;
        cdsAddPropertyChangedEventHandler(pdc, 0, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MStrobe, &MStrobe::onContext>;
        cdsAddPropertyChangedEventHandler(context, 0, d);
        cdsRegistered_ = true;
        trace_event("MStrobe", "cds_registered gear pdc graphicalContext");
    }
    void ensureTick(unsigned delay = kTickMs) {
        if (tickRunning_) return;
        tickRunning_ = true;
        postEvent(delay);
    }
    bool dirty() const {
        return layers_ != shownLayers_ || hint_ != shownHint_ || strcmp(status_, shownStatus_) != 0;
    }
    // State only: the tick writes it.
    void lights(unsigned mask) {   // the D542 patterns' lamp-function bits
        layers_ = ((mask & 1u) ? kFogLayers : 0u) | ((mask & 2u) ? kHighLayers : 0u) |
                  ((mask & 4u) ? kPositionLayers : 0u) | ((mask & 8u) ? kReverseLayers : 0u);
    }
    void status(const char* text) {
        snprintf(status_, sizeof status_, "%s", text);
        hint_ = *text ? kHintHidden : kHintShown;
        ensureTick();
    }
    void resting() {   // what the page shows when nothing has happened: the layout's own defaults
        layers_ = 0;
        hint_ = kHintShown;
        status_[0] = 0;
    }

    void reap() { reap_worker(child_); }
    void closePipe() { if (pipe_ >= 0) { close(pipe_); pipe_ = -1; } }
    // SIGTERM: the worker stops between steps and puts the lighting module back in its default session.
    void stopWorker() {
        closePipe();
        reap();
        if (child_ > 0) kill(child_, SIGTERM);
    }
    bool busy() { reap(); return pipe_ >= 0 || child_ > 0; }

    // Starts one worker run: mode is a pattern digit (with "--track" in Track mode) or "--stopped".
    bool spawn(Job job, const char* mode) {
        char host[16];
        if (!installed_gateway(kWorker, host)) { status("Missing gateway. Run the installer again."); return false; }
        int ends[2];
        if (pipe(ends) != 0) { status("Could not start the lighting worker"); return false; }
        const char* args[] = {kWorker, "--host", host, mode, 0, 0};
        if (job == kPattern && track_) { args[3] = "--track"; args[4] = mode; }
        if (fcntl(ends[0], F_SETFL, O_NONBLOCK) >= 0 && fcntl(ends[0], F_SETFD, FD_CLOEXEC) >= 0 &&
            fcntl(ends[1], F_SETFD, FD_CLOEXEC) >= 0)
            child_ = trace_launch("MStrobe", this, args, ends[1]);
        close(ends[1]);
        if (child_ <= 0) {
            close(ends[0]);
            status("Could not start the lighting worker");
            return false;
        }
        pipe_ = ends[0];
        finished_ = false;
        expectNrc_ = false;
        viaMost_ = false;
        expectStep_ = false;
        expectLayers_ = 0;
        job_ = job;
        return true;
    }
    template <unsigned Pattern> bool start(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "start", this, Pattern);
        char event[24];
        snprintf(event, sizeof event, "pattern_button=%u", Pattern);
        trace_event("MStrobe", event);
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (busy()) return true;   // one run at a time; Stop ends it
        const char pattern[] = {static_cast<char>('0' + Pattern), 0};
        if (!spawn(kPattern, pattern)) return true;
        lights(0);
        status(!MSTROBE_GATES ? "Checking lighting module  |  No Park or speed check" :
               track_ ? "Track mode  |  Checking lighting module" : "Checking lighting module and vehicle status");
        return true;
    }
    // OPTION > High beam left/right test (action 26): mstrobe-qnx --high-beam-test.
    // OPTION > Rear lamp test (action 31): mstrobe-qnx --rear-test, the rear module at 0x72.
    bool rearTest(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "rearTest", this, 0);
        trace_event("MStrobe", "rear_test_button");
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (busy()) { status("Press Stop first, then start the rear lamp test"); return true; }
        if (!spawn(kRear, "--rear-test")) return true;
        lights(0);
        status("Rear lamp test  |  Checking rear module");
        return true;
    }
    bool highBeamTest(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "highBeamTest", this, 0);
        trace_event("MStrobe", "high_beam_test_button");
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (busy()) { status("Press Stop first, then start the high beam test"); return true; }
        if (!spawn(kHighBeam, "--high-beam-test")) return true;
        lights(0);
        status("High beam test  |  Checking lighting module");
        return true;
    }
    // OPTION > Track mode on/off. Off: at once. On: only once a speed read confirms the car is stopped.
    bool toggleTrack(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "toggleTrack", this, track_ ? 1u : 0u);
        trace_event("MStrobe", track_ ? "track_mode_off" : "track_mode_on_requested");
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (track_) { track_ = false; status("Track mode off  |  Park and zero speed needed again"); return true; }
        if (busy()) { status("Press Stop first, then turn Track mode on"); return true; }
        if (spawn(kTrackCheck, "--stopped")) status("Checking that the car is stopped");
        return true;
    }
    bool stop(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "stop", this, 0);
        trace_event("MStrobe", "stop_button");
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        stopWorker();
        lights(0);
        status("Stopped");
        return true;
    }
    // Page shown/hidden (event 11): state only. Leaving the page ends any pattern.
    bool visibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MStrobe", "visibility", this, 0);
        bool visible;
        if (!PAGE_BOOL(event, visible) || visible == visible_) return true;
        trace_event("MStrobe", visible ? "main_shown" : "main_hidden");
        visible_ = visible;
        if (visible) {
            quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kSettleMs);
            resting();
            knob_ = 0;   // iDrive puts the knob on the first button when the page opens
            dash_.pageShown();
            ensureTick();
        } else {
            dash_.pageHidden();
            stopWorker();
        }
        return true;
    }
    // Focus (event 1): lost while OPTION is open over the page. State only.
    bool focus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MStrobe", "focus", this, 0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MStrobe", focused ? "main_focus_in" : "main_focus_out");
        focused_ = focused;
        dash_.focus(focused);
        if (focused) { quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kSettleMs); ensureTick(); }
        return true;
    }

    // One worker byte: state only.
    void process(unsigned char signal) {
        if (expectNrc_) {
            expectNrc_ = false;
            finished_ = true;
            lights(0);
            char text[96];
            snprintf(text, sizeof text, job_ == kRear ? "Rear module refused the lamp (code 0x%02X)"
                                                      : "Lighting module refused the per-side lamp (code 0x%02X)", signal);
            status(text);
            return;
        }
        if (expectLayers_) {   // per-side lamps: exactly which layers are lit
            if (expectLayers_-- == 2) { layerLow_ = signal; return; }
            layers_ = (layerLow_ | (static_cast<unsigned>(signal) << 8)) & ((1u << kLayerCount) - 1u);
            return;
        }
        if (expectStep_) {
            static const char *const steps[] = {"1/6  High beam LEFT", "2/6  High beam RIGHT",
                                                "3/6  Xenon flap LEFT", "4/6  Xenon flap RIGHT",
                                                "5/6  Front indicator LEFT", "6/6  Front indicator RIGHT"};
            static const char *const rear[] = {"1/6  Brake light LEFT", "2/6  Brake light RIGHT",
                                               "3/6  Rear indicator LEFT", "4/6  Rear indicator RIGHT",
                                               "5/6  Reversing light LEFT", "6/6  Reversing light RIGHT"};
            char text[96];
            expectStep_ = false;
            snprintf(text, sizeof text, "%s  |  %s%s", job_ == kRear ? "Rear lamp test" : "High beam test",
                     signal < 6 ? (job_ == kRear ? rear : steps)[signal] : "?", viaMost_ ? "  |  via MOST" : "");
            status(text);
            return;
        }
        if (signal == '#') { expectStep_ = true; return; }
        if (signal == 'Y') { expectLayers_ = 2; return; }
        if (signal == 'O') { viaMost_ = true; return; }
        if (signal == '!') { expectNrc_ = true; return; }
        if (signal == 'H') {
            status("High beam test  |  Headlights ON for best results");
            return;
        }
        if (signal == 'R') {
            status("Rear lamp test  |  Brake, indicator, reversing: left, then right");
            return;
        }
        if (job_ == kRear && (signal == 'D' || signal == 'U')) {
            finished_ = true; lights(0);
            status(signal == 'D' ? "Rear lamp test finished" : "Rear module did not answer (address 0x72)");
            return;
        }
        if (job_ == kHighBeam && signal == 'D') {
            finished_ = true; lights(0); status("High beam test finished"); return;
        }
        if (job_ == kTrackCheck) {
            finished_ = true;
            if (signal == 'Z') {
                track_ = true;
                trace_event("MStrobe", "track_mode_on");
                status("Track mode ON  |  Patterns play while moving, no reversing lights");
            } else if (signal == 'M') status("Stop the car to turn Track mode on");
            else if (signal == 'B') status("Diagnostics busy  |  Track mode stays off");
            else status("Could not read the speed  |  Track mode stays off");
            return;
        }
        if (signal <= 15) { lights(signal); return; }
        lights(0);
        finished_ = signal != 'S';
        switch (signal) {
        case 'S': status(viaMost_ ? "Playing exterior light pattern  |  via MOST" :
                         track_ ? "Playing exterior light pattern  |  Track mode" : "Playing exterior light pattern"); return;
        case 'D': status("Pattern finished"); return;
        case 'P': status("Select Park to start a light pattern"); return;
        case 'M': status("Stop the vehicle to start a light pattern"); return;
        case 'T': status("Could not confirm that the transmission is in Park"); return;
        case 'V': status("Could not confirm that vehicle speed is zero"); return;
        case 'K': status("Pattern finished  |  An unsupported lamp was skipped"); return;
        case 'L': status("None of the selected lamps are supported"); return;
        case 'E': status("Lighting diagnostic session unavailable"); return;
        case 'U': status("No supported lighting module found"); return;
        case 'X': status("Not available on this car's lighting module yet"); return;   // FRM3 per-side (multi-car)
        case 'B': status("Diagnostics busy  |  Try again"); return;
        case 'G': status("Lighting gateway unavailable"); return;
        default: status("Lighting module did not confirm the pulse"); return;
        }
    }
    void writeOne(unsigned& budget) {
        if (layers_ != shownLayers_) {   // one layer per write, lowest first
            const unsigned diff = layers_ ^ shownLayers_;
            unsigned k = 0;
            while (!(diff & (1u << k))) ++k;
            shownLayers_ ^= 1u << k;
            trace_update(this, "MStrobe", kLayerModel0 + k,
                         bmw::ImageID((layers_ & (1u << k)) ? kLayerImage0 + k : kHintHidden));
        } else if (hint_ != shownHint_) {
            shownHint_ = hint_;
            trace_update(this, "MStrobe", kHintModel, bmw::ImageID(hint_));
        } else if (strcmp(status_, shownStatus_) != 0) {
            snprintf(shownStatus_, sizeof shownStatus_, "%s", status_);
            trace_update(this, "MStrobe", kStatusModel, bmw::BasicString<char>(shownStatus_));
        } else {
            budget = 0;
            return;
        }
        --budget;
    }
    // The only place that writes to the screen.
    void tick() {
        HmiTraceCall scope("MStrobe", "tick", this, generation_, !dash_.available());
        tickRunning_ = true;
        for (unsigned i = 0; pipe_ >= 0 && i < 64; ++i) {
            unsigned char signal;
            const ssize_t n = read(pipe_, &signal, 1);
            if (n == 1) { process(signal); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
            closePipe();   // worker gone
            if (!finished_) { lights(0); status("Lighting connection ended"); }
        }
        reap();
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        if (dash_.available()) {   // full-screen: every tick, no write budget (nothing goes to iDrive)
            dashValues();
            dash_.tick();
        } else if (visible_ && focused_ && nowMs() >= quietUntil_) {
            unsigned budget = kMaxWritesPerTick;
            while (budget) writeOne(budget);
        }
        tickRunning_ = false;   // next tick only after this one's writes
        if (busy() || (visible_ && dirty()) || (dash_.available() && visible_)) ensureTick();
        else if (dash_.wantsFastTick()) ensureTick(kHiddenDashPollMs);
    }

public:
    MStrobe(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned major, unsigned minor,
            bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, major, minor, version, cfg, res), generation_(0), visible_(false),
          focused_(true), tickRunning_(false), quietUntil_(0), child_(-1), pipe_(-1), finished_(false),
          job_(kNoJob), expectNrc_(false), viaMost_(false), expectStep_(false), track_(false),
          expectLayers_(0), layerLow_(0), layers_(0), shownLayers_(0), hint_(kHintShown), shownHint_(kHintShown),
          cdsRegistered_(false), knob_(0) {
        status_[0] = shownStatus_[0] = 0;
    }
    // The rescue watcher is stopped (joined) first: the HMI may unload this .so right after.
    virtual ~MStrobe() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        dash_.shutdown();
        stopWorker(); trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        visible_ = false;
        ++generation_;
        tickRunning_ = false;
        dash_.shutdown();
        stopWorker();
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
        Action action;
        action.m_obj = this;
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::visibility>;
        addHandler(100u, 11u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::focus>;
        addHandler(100u, 1u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<0> >;
        addHandler(20u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<1> >;
        addHandler(21u, action);
        // Owner's layout (2026-11-19): button 3 = UK Covert (pattern 7), button 4 = Custom (pattern 9: Wig-wag and
        // Side chase together). Both / Insane (worker patterns 2 / 3) have no button now.
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<7> >;
        addHandler(22u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<9> >;
        addHandler(23u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::stop>;
        addHandler(24u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::highBeamTest>;
        addHandler(26u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::rearTest>;
        addHandler(31u, action);
        // OPTION > left/right patterns (worker patterns 4-6, per-side outputs).
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<4> >;
        addHandler(27u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<5> >;
        addHandler(28u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<6> >;
        addHandler(29u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<7> >;   // UK Covert X (owner's pattern)
        addHandler(30u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::start<8> >;   // Rear wig-wag (rear module 0x72)
        addHandler(32u, action);
#if MSTROBE_GATES
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::toggleTrack>;
        addHandler(25u, action);
#endif
        // Full-screen knob: each tile button's selectAction (action + 400).
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<0> >;
        addHandler(420u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<1> >;
        addHandler(421u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<2> >;
        addHandler(422u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<3> >;
        addHandler(423u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<4> >;
        addHandler(424u, action);
        const bool fullscreen = dash_.init(this, kDash);
        trace_event("MStrobe", fullscreen ? "build fullscreen=1" : "build fullscreen=0");
        if (fullscreen) ensureTick();   // car data subscriptions from the first tick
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

#ifndef MAPPS_SUB   // M Apps builds this app inside its own plugin (src/mapps.cpp)
extern "C" {
PluginAppInfo pluginAppInfo = {1, "MStrobe", "owner-development", 1,
                               create_app<MStrobe>, destroy_app};
}
#endif
