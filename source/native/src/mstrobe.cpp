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
#include "cds_subscribe.h"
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
const unsigned kBackSettleMs = 2500u;   // BACK from the pattern page: 1.5 s passed the emulator by 10-30 ms (2026-12-18)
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
// The owner's buttons (2026-12-12): Button 1-4 play the pattern chosen for each in OPTION ("Button N: choose pattern"
// opens page 101 to pick it), saved here for the next start (and shared with M Apps' MStrobe).
#ifndef MSTROBE_BUTTONS_FILE
#define MSTROBE_BUTTONS_FILE "/var/opt/hmi/data/ID5/MStrobe-buttons"
#endif
const char kButtonsFile[] = MSTROBE_BUTTONS_FILE;
// The patterns view (plan 2026-12-12-mstrobe-patterns Task 6): page 100's second set of buttons - 6 tabs, a 3x3 grid,
// Back, STOP - shown instead of the main six (setProperty from the tick), so it also works on M Apps' one page.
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
    char status_[200], shownStatus_[200];   // 3x the longest English: translations are longer, UTF-8 2-3 bytes a letter
    DashCtl dash_;           // full-screen (src/dash_ctl.h)
    bool cdsRegistered_;
    unsigned knob_;          // the main tile the knob is on (0-5); iDrive keeps it there when the page opens again
    unsigned view_;          // 0 the main six tiles, 1 the patterns view
    unsigned tab_;           // the patterns view's tab (kept while the app runs)
    // OPTION > "Button N: choose pattern" opens page 101, the patterns view as a page of its own over page 100
    // (issue 58: iDrive closes the OPTION menu only for an entry that opens another page). BACK leaves it.
    bool pickPage_, pickFocused_;
    unsigned pickWanted_;    // N-1: the entry's own action comes just before the page
    int pickTab_;            // the tab that page's grid buttons are set for, -1 not set yet
    bool picked_;            // a pattern has been chosen on it
    int pick_;               // page 101 is open to choose Button pick_+1's pattern, else -1
    unsigned pvKnob_;        // the patterns view's place the knob is on, ~0u none yet
    unsigned pickKnob_;      // page 101's: iDrive opens it with the knob where it was left and reports nothing
    unsigned buttons_[4];    // the pattern each of Button 1-4 plays
    int propsView_;          // the view whose buttons iDrive shows (setProperty), -1 not set yet
    unsigned propsTab_;
    unsigned propsSeq_;
    bool stopping_;          // a stopped worker is still handing the lamps back
    int queued_;
    bool reloadWanted_;      // read the buttons file again from the tick (page shown, M Apps switch)             // the pattern picked meanwhile (started from the tick when it has gone), else -1      // M Apps' MAPPS_PROPS_SEQ when the buttons were last set
    bool saveWanted_;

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
        const bool pv = view_ == 1u;
        if (pv) {   // the patterns view: no car, no status line
            for (unsigned k = 0; k < kLayerCount; ++k) dash_.image(kLayerModel0 + k, kHintHidden);
            dash_.image(kHintModel, kHintHidden);
            dash_.text(kStatusModel, "");
        }
        dash_.image(kCarModel, pv ? kBlankImage : kCarImage);
        for (unsigned i = 0; i < kMainTiles; ++i) {
            dash_.image(kMainTileModel0 + i, pv ? kBlankImage : kMainBgImage);
            dash_.image(kMainLabelModel0 + i, pv ? kBlankImage : mainTileImage(i));
            dash_.image(kMainRingModel0 + i, !pv && TILE_RING(i, knob_) ? kMainRingImage : kBlankImage);
        }
        for (unsigned k = 0; k < kPvPlaces; ++k) {
            unsigned bg = kBlankImage, label = kBlankImage, ring = kBlankImage;
            if (pv && k < kPvGrid0) {
                bg = k == tab_ ? kTabOnBgImage : kTabBgImage; label = kTabImage0 + k; ring = kTabRingImage;
            } else if (pv && k < kPvBack) {
                const int id = slotPattern(k - kPvGrid0);
                if (id >= 0) { bg = kGridBgImage; label = kGridImage0 + static_cast<unsigned>(id); ring = kGridRingImage; }
            } else if (pv && !pickPage_) {   // page 101 has no Back or STOP: BACK leaves it
                bg = kSmallBgImage; label = k == kPvBack ? kBackImage : kSmallStopImage; ring = kSmallRingImage;
            }
            dash_.image(kPvTileModel0 + k, bg);
            dash_.image(kPvLabelModel0 + k, label);
            dash_.image(kPvRingModel0 + k, bg != kBlankImage && TILE_RING(k, pvKnob_) ? ring : kBlankImage);
        }
        char title[320] = "";
        if (pv && picked_) snprintf(title, sizeof title, tr("%s  |  Go back when done"), tr(status_));
        else if (pv && pick_ >= 0) snprintf(title, sizeof title, tr("Choose a pattern for Button %d"), pick_ + 1);
        else if (pv) snprintf(title, sizeof title, "%s", tr("Choose a pattern"));
        dash_.text(kTitleModel, title);
        if (pv) return;   // the main view's values stay as they were for the iDrive fallback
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
    // The picture over main tile I: Button 1-4's pattern, PATTERNS, STOP.
    unsigned mainTileImage(unsigned i) const {
        return i < 4u ? kMainPatternImage0 + buttons_[i] : i == 4u ? kPatternsTileImage : kStopTileImage;
    }
    // The pattern in grid slot K of the current tab (ids in order), or -1 for an empty slot.
    int slotPattern(unsigned k) const {
        unsigned n = 0;
        for (unsigned id = 0; id < kPatternCount; ++id)
            if (kPatternTab[id] == tab_ && n++ == k) return static_cast<int>(id);
        return -1;
    }
    void loadButtons() {
        unsigned b[4];
        bool ok = false;
        FILE* f = fopen(kButtonsFile, "r");
        if (f) {
            ok = fscanf(f, "%u %u %u %u", &b[0], &b[1], &b[2], &b[3]) == 4;
            fclose(f);
        }
        for (unsigned i = 0; i < 4; ++i) ok = ok && b[i] < kPatternCount;
        for (unsigned i = 0; i < 4; ++i) buttons_[i] = ok ? b[i] : kDefaultButtons[i];
    }
    void saveButtons() {   // from the tick; written whole, then renamed over the old file
        char temp[sizeof kButtonsFile + 8];
        snprintf(temp, sizeof temp, "%s.tmp", kButtonsFile);
        FILE* f = fopen(temp, "w");
        if (!f) return;
        fprintf(f, "%u %u %u %u\n", buttons_[0], buttons_[1], buttons_[2], buttons_[3]);
        if (fclose(f) != 0 || rename(temp, kButtonsFile) != 0) remove(temp);
    }
    bool propsStale() const {
        return propsView_ != static_cast<int>(view_) || (view_ == 1u && propsTab_ != tab_);
    }
    // Which buttons iDrive shows and lets the knob reach: one view's (the tick, never a handler).
    void applyView() {
        HmiTraceCall call("MStrobe", "view", this, view_);
        for (unsigned i = 0; i < kMainTiles + kPvPlaces; ++i) {
            const unsigned k = i - kMainTiles;
            const bool on = i < kMainTiles ? view_ == 0u
                          : view_ == 1u && (k < kPvGrid0 || k >= kPvBack || slotPattern(k - kPvGrid0) >= 0);
            const unsigned component = i < kMainTiles ? kMainButton[i] : kPvButton[k];
            bmw::Parcel selectable(on), visible(on);
#ifdef HMI_RESCUE
            rescue_write_begin();
#endif
            setProperty(component, 2u, selectable);
            setProperty(component, 3u, visible);
#ifdef HMI_RESCUE
            rescue_write_end();
#endif
            dash_.refresh();   // slow writes (6 s on the emulator): the program hides the picture after 1 s without one
        }
        propsView_ = static_cast<int>(view_);
        propsTab_ = tab_;
        char event[40];
        snprintf(event, sizeof event, "view=%u tab=%u pick=%d", view_, tab_, pick_);
        trace_event("MStrobe", event);
    }
    // Page 101's grid: only the places this tab has a pattern for (the tabs always show).
    void applyPickPage() {
        HmiTraceCall call("MStrobe", "pick_grid", this, tab_);
        for (unsigned k = 0; k < sizeof kPickGridButton / sizeof kPickGridButton[0]; ++k) {
            bmw::Parcel selectable(slotPattern(k) >= 0), visible(slotPattern(k) >= 0);
#ifdef HMI_RESCUE
            rescue_write_begin();
#endif
            setProperty(kPickGridButton[k], 2u, selectable);
            setProperty(kPickGridButton[k], 3u, visible);
#ifdef HMI_RESCUE
            rescue_write_end();
#endif
            dash_.refresh();
        }
        pickTab_ = static_cast<int>(tab_);
    }
    bool onPage() const { return visible_ || pickPage_; }
    void pressed() {   // state only; the tick shows it
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        ensureTick();
    }
    // PATTERNS: just before iDrive opens page 101 (its combinedAction, tools/make_mstrobe_fullscreen.py): the patterns
    // view as a page of its own, so knob-left / BACK come back here instead of leaving the app (emulator v17).
    bool openPatterns(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "openPatterns", this, 0);
        pickWanted_ = ~0u;     // no Button: a tile plays its pattern
        pvKnob_ = pickKnob_;
        MAPPS_RING_SAVE();
        return true;
    }
    // OPTION > "Button N: choose pattern" (N = Pick + 1), just before iDrive opens page 101.
    template <unsigned Pick> bool pickFor(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "pickFor", this, Pick);
        pickWanted_ = Pick;
        pvKnob_ = pickKnob_;   // before the page: the first time iDrive reports the knob's place just before it is shown
        MAPPS_RING_SAVE();
        return true;
    }
    // Page 101 is open while the knob is on it (emulator v20). iDrive's "shown" also comes when the knob only rests on
    // PATTERNS (a preview, v19) and stays after BACK, so only "hidden" counts: it always means page 101 is gone.
    void openPick() {
        trace_event("MStrobe", "pick_open");
        pickPage_ = true;
        if (busy()) { stopWorker(); lights(0); status(N_("Stopped")); }
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kSettleMs);
        view_ = 1u;
        pick_ = pickWanted_ < 4u ? static_cast<int>(pickWanted_) : -1;
        picked_ = false;
        MAPPS_RING_SET(-1);
        pickTab_ = -1;
        dash_.pageShown();
        ensureTick(0u);
    }
    void closePick() {
        trace_event("MStrobe", "pick_close");
        pickPage_ = false;
        pickFocused_ = false;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kBackSettleMs);   // iDrive is changing pages
        pickKnob_ = pvKnob_;
        MAPPS_RING_SET(g_mapps_ring_saved);   // back on the one page, the knob is where it was
        view_ = 0u;
        pick_ = -1;
        if (!visible_) { dash_.pageHidden(); stopWorker(); }   // page 100 went first: leaving the app ends any pattern
    }
    bool pickVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MStrobe", "pickVisibility", this, 0);
        bool shown;
        if (!PAGE_BOOL(event, shown)) return true;
        trace_event("MStrobe", shown ? "pick_shown" : "pick_hidden");
        if (!shown && pickPage_) closePick();
        return true;
    }
    bool pickFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MStrobe", "pickFocus", this, 0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MStrobe", focused ? "pick_focus_in" : "pick_focus_out");
        if (focused && !pickPage_) openPick();
        else if (!focused && pickPage_) closePick();
        pickFocused_ = focused;
        if (focused || !focused_) dash_.focus(focused);   // a late loss: page 100 has it back
        if (focused) { quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kSettleMs); ensureTick(); }
        return true;
    }
    template <unsigned T> bool tab(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "tab", this, T);
        if (!onPage() || view_ != 1u) return true;
        tab_ = T;
        pressed();
        return true;
    }
    // A grid tile: its pattern starts and the main view comes back, or it becomes Button pick_+1's. Empty: nothing.
    template <unsigned K> bool grid(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "grid", this, K);
        if (!onPage() || view_ != 1u) return true;
        const int id = slotPattern(K);
        if (id < 0) return true;
        if (pick_ >= 0) {   // page 101 stays open: only BACK leaves it
            buttons_[pick_] = static_cast<unsigned>(id);
            saveWanted_ = true;
            char text[200];
            snprintf(text, sizeof text, tr("Button %d now plays %s"), pick_ + 1, tr(kPatternName[id]));
            picked_ = true;
            status(text);
            pressed();
            return true;
        }
        if (pickPage_) picked_ = true;   // page 101 stays (iDrive's page): BACK goes to the main page, still playing
        else view_ = 0u;
        pressed();
        startId(static_cast<unsigned>(id));
        return true;
    }
    bool back(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "back", this, 0);
        if (!visible_) return true;
        view_ = 0u;
        pressed();
        return true;
    }
    template <unsigned N> bool playButton(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "playButton", this, N);
        if (view_ == 0u) startId(buttons_[N]);
        return true;
    }
    template <unsigned K> bool pvSelect(const bmw::Parcel&) {
        pvKnob_ = K;
        char event[24];
        snprintf(event, sizeof event, "pattern_knob=%u", K);   // issue 36: how far the knob gets on this page
        trace_event("MStrobe", event);
        if (dash_.available()) { dashValues(); dash_.refresh(); }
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
        cds_subscribe(this, "MStrobe", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MStrobe, &MStrobe::onPdc>;
        cds_subscribe(this, "MStrobe", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MStrobe, &MStrobe::onContext>;
        cds_subscribe(this, "MStrobe", context, d);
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
        if (child_ > 0) { kill(child_, SIGTERM); stopping_ = true; }
        queued_ = -1;
    }
    bool busy() { reap(); return pipe_ >= 0 || child_ > 0; }

    // Starts one worker run: mode is a pattern digit (with "--track" in Track mode) or "--stopped".
    bool spawn(Job job, const char* mode) {
        char host[16];
        if (!installed_gateway(kWorker, host)) { status(N_("Missing gateway. Run the installer again.")); return false; }
        int ends[2];
        if (pipe(ends) != 0) { status(N_("Could not start the lighting worker")); return false; }
        const char* args[] = {kWorker, "--host", host, mode, 0, 0};
        if (job == kPattern && track_) { args[3] = "--track"; args[4] = mode; }
        if (fcntl(ends[0], F_SETFL, O_NONBLOCK) >= 0 && fcntl(ends[0], F_SETFD, FD_CLOEXEC) >= 0 &&
            fcntl(ends[1], F_SETFD, FD_CLOEXEC) >= 0)
            child_ = trace_launch("MStrobe", this, args, ends[1]);
        close(ends[1]);
        if (child_ <= 0) {
            close(ends[0]);
            status(N_("Could not start the lighting worker"));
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
        startId(Pattern);
        return true;
    }
    void startId(unsigned id) {
        char event[24];
        snprintf(event, sizeof event, "pattern_button=%u", id);
        trace_event("MStrobe", event);
        if (!visible_) return;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (busy()) {   // one run at a time; Stop ends it
            if (stopping_) {   // the stopped run is still handing the lamps back: this one starts when it has gone
                queued_ = static_cast<int>(id);
                char text[200];
                snprintf(text, sizeof text, tr("Stopping, then %s"), tr(kPatternName[id]));
                status(text);
                ensureTick();
            }
            return;
        }
        char pattern[4];
        snprintf(pattern, sizeof pattern, "%u", id);
        if (!spawn(kPattern, pattern)) return;
        lights(0);
        status(!MSTROBE_GATES ? N_("Checking lighting module  |  No Park or speed check") :
               track_ ? N_("Track mode  |  Checking lighting module") : N_("Checking lighting module and vehicle status"));
    }
    // OPTION > High beam left/right test (action 26): mstrobe-qnx --high-beam-test.
    // OPTION > Rear lamp test (action 31): mstrobe-qnx --rear-test, the rear module at 0x72.
    bool rearTest(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "rearTest", this, 0);
        trace_event("MStrobe", "rear_test_button");
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (busy()) { status(N_("Press Stop first, then start the rear lamp test")); return true; }
        if (!spawn(kRear, "--rear-test")) return true;
        lights(0);
        status(N_("Rear lamp test  |  Checking rear module"));
        return true;
    }
    bool highBeamTest(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "highBeamTest", this, 0);
        trace_event("MStrobe", "high_beam_test_button");
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (busy()) { status(N_("Press Stop first, then start the high beam test")); return true; }
        if (!spawn(kHighBeam, "--high-beam-test")) return true;
        lights(0);
        status(N_("High beam test  |  Checking lighting module"));
        return true;
    }
    // OPTION > Track mode on/off. Off: at once. On: only once a speed read confirms the car is stopped.
    bool toggleTrack(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "toggleTrack", this, track_ ? 1u : 0u);
        trace_event("MStrobe", track_ ? "track_mode_off" : "track_mode_on_requested");
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        if (track_) { track_ = false; status(N_("Track mode off  |  Park and zero speed needed again")); return true; }
        if (busy()) { status(N_("Press Stop first, then turn Track mode on")); return true; }
        if (spawn(kTrackCheck, "--stopped")) status(N_("Checking that the car is stopped"));
        return true;
    }
    bool stop(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MStrobe", "stop", this, 0);
        trace_event("MStrobe", "stop_button");
        if (!visible_) return true;
        quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kQuietMs);
        stopWorker();
        lights(0);
        status(N_("Stopped"));
        return true;
    }
    // Page shown/hidden (event 11): state only. Leaving the page ends any pattern.
    bool visibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MStrobe", "visibility", this, 0);
        bool visible;
        if (!PAGE_BOOL(event, visible) || visible == visible_) return true;
        trace_event("MStrobe", visible ? "main_shown" : "main_hidden");
        visible_ = visible;
        if (pickPage_) {   // page 101 is over it: only the bookkeeping
            if (visible) { propsView_ = -1; reloadWanted_ = true; }
            return true;
        }
        if (visible) {
            quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kSettleMs);
            resting();
            view_ = 0u;
            propsView_ = -1;   // iDrive (or M Apps) may have reset the buttons: set them again
            reloadWanted_ = true;
            dash_.pageShown();
            ensureTick(0u);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        } else {
            dash_.pageHidden();
            stopWorker();
            view_ = 0u;
        }
        return true;
    }
    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MStrobe", "preview", this, 0);
        bool shown;
        if (!PAGE_BOOL(event, shown)) return true;
        trace_event("MStrobe", shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (dash_.available()) ensureTick(kHiddenDashPollMs);
        return true;
    }
    // Focus (event 1): lost while OPTION is open over the page. State only.
    bool focus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MStrobe", "focus", this, 0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MStrobe", focused ? "main_focus_in" : "main_focus_out");
        focused_ = focused;
        if (focused || !pickFocused_) dash_.focus(focused);   // a late loss: page 101 has the knob already
        if (focused) { quietUntil_ = hmi_defer_until(quietUntil_, nowMs(), kSettleMs); ensureTick(); }
        return true;
    }

    // One worker byte: state only.
    void process(unsigned char signal) {
        if (expectNrc_) {
            expectNrc_ = false;
            finished_ = true;
            lights(0);
            char text[200];
            snprintf(text, sizeof text, job_ == kRear ? tr("Rear module refused the lamp (code 0x%02X)")
                                                      : tr("Lighting module refused the per-side lamp (code 0x%02X)"), signal);
            status(text);
            return;
        }
        if (expectLayers_) {   // per-side lamps: exactly which layers are lit
            if (expectLayers_-- == 2) { layerLow_ = signal; return; }
            layers_ = (layerLow_ | (static_cast<unsigned>(signal) << 8)) & ((1u << kLayerCount) - 1u);
            return;
        }
        if (expectStep_) {
            static const char *const steps[] = {N_("1/6  High beam LEFT"), N_("2/6  High beam RIGHT"),
                                                N_("3/6  Xenon flap LEFT"), N_("4/6  Xenon flap RIGHT"),
                                                N_("5/6  Front indicator LEFT"), N_("6/6  Front indicator RIGHT"),
                                                N_("High beam, both sides")};
            static const char *const rear[] = {N_("1/6  Brake light LEFT"), N_("2/6  Brake light RIGHT"),
                                               N_("3/6  Rear indicator LEFT"), N_("4/6  Rear indicator RIGHT"),
                                               N_("5/6  Reversing light LEFT"), N_("6/6  Reversing light RIGHT")};
            char text[200];
            expectStep_ = false;
            snprintf(text, sizeof text, "%s  |  %s%s", job_ == kRear ? tr("Rear lamp test") : tr("High beam test"),
                     job_ == kRear ? (signal < 6 ? tr(rear[signal]) : "?") : signal < 7 ? tr(steps[signal]) : "?",
                     viaMost_ ? tr("  |  via MOST") : "");
            status(text);
            return;
        }
        if (signal == '#') { expectStep_ = true; return; }
        if (signal == 'Y') { expectLayers_ = 2; return; }
        if (signal == 'O') { viaMost_ = true; return; }
        if (signal == '!') { expectNrc_ = true; return; }
        if (signal == 'H') {
            status(N_("High beam test  |  Headlights ON for best results"));
            return;
        }
        if (signal == 'R') {
            status(N_("Rear lamp test  |  Brake, indicator, reversing: left, then right"));
            return;
        }
        if (job_ == kRear && (signal == 'D' || signal == 'U')) {
            finished_ = true; lights(0);
            status(signal == 'D' ? N_("Rear lamp test finished") : N_("Rear module did not answer (address 0x72)"));
            return;
        }
        if (job_ == kHighBeam && signal == 'D') {
            finished_ = true; lights(0); status(N_("High beam test finished")); return;
        }
        if (job_ == kTrackCheck) {
            finished_ = true;
            if (signal == 'Z') {
                track_ = true;
                trace_event("MStrobe", "track_mode_on");
                status(N_("Track mode ON  |  Patterns play while moving, no reversing lights"));
            } else if (signal == 'M') status(N_("Stop the car to turn Track mode on"));
            else if (signal == 'B') status(N_("Diagnostics busy  |  Track mode stays off"));
            else status(N_("Could not read the speed  |  Track mode stays off"));
            return;
        }
        if (signal <= 15) { lights(signal); return; }
        lights(0);
        finished_ = signal != 'S';
        switch (signal) {
        case 'S': status(viaMost_ ? N_("Playing exterior light pattern  |  via MOST") :
                         track_ ? N_("Playing exterior light pattern  |  Track mode") : N_("Playing exterior light pattern")); return;
        case 'D': status(N_("Pattern finished")); return;
        case 'P': status(N_("Select Park to start a light pattern")); return;
        case 'M': status(N_("Stop the vehicle to start a light pattern")); return;
        case 'T': status(N_("Could not confirm that the transmission is in Park")); return;
        case 'V': status(N_("Could not confirm that vehicle speed is zero")); return;
        case 'K': status(N_("Pattern finished  |  An unsupported lamp was skipped")); return;
        case 'L': status(N_("None of the selected lamps are supported")); return;
        case 'E': status(N_("Lighting diagnostic session unavailable")); return;
        case 'U': status(N_("No supported lighting module found")); return;
        case 'X': status(N_("Not available on this car's lighting module yet")); return;   // FRM3 per-side (multi-car)
        case 'B': status(N_("Diagnostics busy  |  Try again")); return;
        case 'G': status(N_("Lighting gateway unavailable")); return;
        default: status(N_("Lighting module did not confirm the pulse")); return;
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
            if (!finished_) { lights(0); status(N_("Lighting connection ended")); }
        }
        reap();
        if (stopping_ && !busy()) {
            stopping_ = false;
            if (queued_ >= 0 && visible_) { const unsigned id = static_cast<unsigned>(queued_); queued_ = -1; startId(id); }
        }
        if (propsSeq_ != MAPPS_PROPS_SEQ()) {   // M Apps set every app's buttons (an app switch): ours again
            propsSeq_ = MAPPS_PROPS_SEQ();
            propsView_ = -1;
            reloadWanted_ = true;
        }
        // the buttons: only once the page has settled (the 1.5 s rule after the 2026-11 car freezes)
        // never while page 101 is open: page 100's buttons stay as they are (emulator v18)
        if (visible_ && focused_ && !pickPage_ && nowMs() >= quietUntil_ && propsStale()) applyView();
        if (pickPage_ && pickFocused_ && nowMs() >= quietUntil_ && pickTab_ != static_cast<int>(tab_)) applyPickPage();
        if (saveWanted_) { saveWanted_ = false; saveButtons(); }
        // the other copy (MStrobe / M Apps' MStrobe) may have chosen since: the file is the truth when the page opens
        if (reloadWanted_ && visible_) { reloadWanted_ = false; loadButtons(); }
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        if (dash_.available()) {   // full-screen: every tick, no write budget (nothing goes to iDrive)
            dashValues();
            dash_.tick();
        } else if (visible_ && focused_ && nowMs() >= quietUntil_) {
            unsigned budget = kMaxWritesPerTick;
            while (budget) writeOne(budget);
        }
        tickRunning_ = false;   // next tick only after this one's writes
        if (busy() || (visible_ && dirty()) || (dash_.available() && onPage()) ||
            (visible_ && propsStale()) || (pickPage_ && pickTab_ != static_cast<int>(tab_)) || stopping_)
            ensureTick();
        else if (dash_.wantsFastTick()) ensureTick(kHiddenDashPollMs);
    }

public:
    MStrobe(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned major, unsigned minor,
            bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, major, minor, version, cfg, res), generation_(0), visible_(false),
          focused_(true), tickRunning_(false), quietUntil_(0), child_(-1), pipe_(-1), finished_(false),
          job_(kNoJob), expectNrc_(false), viaMost_(false), expectStep_(false), track_(false),
          expectLayers_(0), layerLow_(0), layers_(0), shownLayers_(0), hint_(kHintShown), shownHint_(kHintShown),
          cdsRegistered_(false), knob_(0), view_(0), tab_(0), pickPage_(false), pickFocused_(false), pickWanted_(0), pickTab_(-1), picked_(false), pick_(-1), pvKnob_(~0u), pickKnob_(0), propsView_(-1), propsTab_(0), propsSeq_(MAPPS_PROPS_SEQ()), stopping_(false), queued_(-1), reloadWanted_(false),
          saveWanted_(false) {
        status_[0] = shownStatus_[0] = 0;
        for (unsigned i = 0; i < 4; ++i) buttons_[i] = kDefaultButtons[i];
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
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::previewVisibility>;
        addHandler(196u, 11u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pickVisibility>;
        addHandler(kPickPage, 11u, action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pickFocus>;
        addHandler(kPickPage, 1u, action);
        loadButtons();
        // Button 1-4 (actions 20-23): the owner's chosen patterns, today's FRONT, REAR, UK COVERT, CUSTOM until chosen.
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::playButton<0> >;
        addHandler(kMainAction[0], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::playButton<1> >;
        addHandler(kMainAction[1], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::playButton<2> >;
        addHandler(kMainAction[2], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::playButton<3> >;
        addHandler(kMainAction[3], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::openPatterns>;
        addHandler(kMainAction[4], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::stop>;
        addHandler(kMainAction[5], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pickFor<0> >;
        addHandler(kPickAction[0], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pickFor<1> >;
        addHandler(kPickAction[1], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pickFor<2> >;
        addHandler(kPickAction[2], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pickFor<3> >;
        addHandler(kPickAction[3], action);
        // The patterns view: tabs, grid, Back, STOP, and where the knob is.
#define MSTROBE_PV(k, handler) action.m_exec = &Action::execImpl<MStrobe, &MStrobe::handler >; addHandler(kPvAction[k], action);
        MSTROBE_PV(0, tab<0>) MSTROBE_PV(1, tab<1>) MSTROBE_PV(2, tab<2>) MSTROBE_PV(3, tab<3>) MSTROBE_PV(4, tab<4>)
        MSTROBE_PV(5, tab<5>) MSTROBE_PV(6, grid<0>) MSTROBE_PV(7, grid<1>) MSTROBE_PV(8, grid<2>) MSTROBE_PV(9, grid<3>)
        MSTROBE_PV(10, grid<4>) MSTROBE_PV(11, grid<5>) MSTROBE_PV(12, grid<6>) MSTROBE_PV(13, grid<7>)
        MSTROBE_PV(14, grid<8>) MSTROBE_PV(15, back) MSTROBE_PV(16, stop)
#undef MSTROBE_PV
#define MSTROBE_PVS(k) action.m_exec = &Action::execImpl<MStrobe, &MStrobe::pvSelect<k> >; addHandler(kPvSelect[k], action);
        MSTROBE_PVS(0) MSTROBE_PVS(1) MSTROBE_PVS(2) MSTROBE_PVS(3) MSTROBE_PVS(4) MSTROBE_PVS(5) MSTROBE_PVS(6)
        MSTROBE_PVS(7) MSTROBE_PVS(8) MSTROBE_PVS(9) MSTROBE_PVS(10) MSTROBE_PVS(11) MSTROBE_PVS(12) MSTROBE_PVS(13)
        MSTROBE_PVS(14) MSTROBE_PVS(15) MSTROBE_PVS(16)
#undef MSTROBE_PVS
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
        // Full-screen knob: each main tile button's selectAction.
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<0> >;
        addHandler(kMainSelect[0], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<1> >;
        addHandler(kMainSelect[1], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<2> >;
        addHandler(kMainSelect[2], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<3> >;
        addHandler(kMainSelect[3], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<4> >;
        addHandler(kMainSelect[4], action);
        action.m_exec = &Action::execImpl<MStrobe, &MStrobe::knobSelect<5> >;
        addHandler(kMainSelect[5], action);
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
