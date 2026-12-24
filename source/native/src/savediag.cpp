// Save Diagnostics: one button saves a diagnostics snapshot on the car; the installer's next diagnostics pull collects
// it (design docs/superpowers/specs/2026-12-12-save-diagnostics-design.md). The snapshot is taken by
// savediag-snapshot.sh (generated from the installer's pull sections, savediag.go); this plugin only starts it, reads
// its lines on a pipe, and lists the saved snapshots.
//
// Full-screen only, the M Memory way (tools/make_savediag.py, tools/tune_app.py): page 100 is the plain picture plus
// one real button; src/dash_screen.c draws everything. Nothing is written to iDrive.
// Rules (lessons from earlier apps, spec section "Lessons from earlier apps"):
//   - Handlers only note presses; tick() acts on them, one per tick, and only while the page is showing.
//   - One save at a time. Leaving the page does not stop a save. The plugin's destroy closes the pipe, so the script
//     ends at its next status line (SIGPIPE); the .part it leaves is deleted by the next save, its stale lock taken over.
//   - The script is checked with reap_worker (diagnostic_worker.h: kill(pid, 0) on QNX, issue 4) and the pipe's end.
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "SaveDiag"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "hmi_deadline.h"
#include "dash_models_SaveDiag.h"
#include "dash_ctl.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace {
const unsigned kTick = 0x53444147u;      // "SDAG"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
#ifndef SAVEDIAG_DASH_PROGRAM
#define SAVEDIAG_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/SaveDiag/dash-screen-qnx"
#define SAVEDIAG_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/SaveDiag/SaveDiag_screen.pak"
#endif
#ifndef SAVEDIAG_SNAP_DIR
#define SAVEDIAG_SNAP_DIR "/var/opt/hmi/data/ID5/SaveDiag/snapshots"
#endif
const DashConfig kDash = {"SaveDiag", SAVEDIAG_DASH_PROGRAM, SAVEDIAG_DASH_PACK, SAVEDIAG_SCREEN_CONTROL_PORT,
                          SAVEDIAG_SCREEN_STATUS_PORT, SAVEDIAG_SCREEN_SURFACE};
const char kScript[] = "/var/opt/hmi/data/ID5/Plugins/SaveDiag/savediag-snapshot.sh";
const unsigned kTextSize = 144u, kSnaps = 5u;   // > DashCtl::kTextMax: an over-long translation is cut there, between letters
// raAction ids and text models (tools/make_savediag.py)
enum { kSave = 50u, kPressIds = 51u };
enum { kTStatus = 60u, kTStep = 61u, kTButton = 62u, kTSnap0 = 63u };
template <unsigned K> struct Place {};

struct Name { const char* key; const char* text; };
// What the user reads for the script's section keys and workers (unknown ones are shown as sent; the workers are app names).
const Name kSections[] = {
    {"syslog", N_("system log")}, {"trace", N_("app trace")}, {"most", N_("MOST log")}, {"airplayrx", N_("AirPlay log")},
    {"processes", N_("running apps")}, {"carplaypic", N_("CarPlay screen")}, {"carpic", N_("car picture")}, {"system", N_("system")}, {"network", N_("network")},
    {"watchdog", N_("crash reports")}, {"deps", N_("app libraries")}, {"mcodes", "MCodes"}, {"mserviceapp", "MService"},
    {"tuneapps", N_("BM3 and MG Flasher")}, {"mmemory", "M Memory"}, {"lighting", N_("lighting module")},
    {"mhybrid", N_("hybrid battery")}, {"modules", N_("module scan")}, {"vehicle", N_("MOST engine data")},
    {"mtyres", N_("tyre data")}, {"mdrive", "MDrive"}, {"mxdrive", "MxDrive"}, {"mdpf", "MDPF"}};
const Name kWorkers[] = {
    {"mboost-collector-qnx", "MBoost"}, {"mshift-qnx", "MShift"}, {"mhdlive-qnx", "MHD Live"},
    {"mcodes-qnx", "MCodes"}, {"mstrobe-qnx", "MStrobe"}, {"mtemp-qnx", "MTemps"}, {"mlaunch-qnx", "MLaunch"},
    {"mservice-qnx", "MService"}, {"bm3-qnx", "BM3"}, {"mgflasher-qnx", "MG Flasher"}, {"mhybrid-qnx", "MHybrid"},
    {"mmemory-qnx", "M Memory"},
    {"mtyres-qnx", N_("MDrive tyres")}, {"mxdrive-qnx", "MxDrive"}, {"mdpf-qnx", "MDPF"}, {"mdrive-health-qnx", "MDrive"}};
template <size_t N> const char* lookup(const Name (&names)[N], const char* key) {
    for (size_t i = 0; i < N; ++i)
        if (!strcmp(names[i].key, key)) return names[i].text;
    return key;
}

class SaveDiag : public bmw::PluginApp {
    pid_t child_;
    int pipe_;
    unsigned generation_;
    char line_[160];
    size_t used_;
    bool overlong_;

    bool saving_, done_, low_, full_, listWanted_, skipped_;   // skipped_: step_ says the module checks were skipped
    char saved_[8];              // "14:32" from the DONE line
    char result_[kTextSize];     // the status once a save has ended ("" before the first)
    char step_[kTextSize];       // what the script is doing, or what it skipped
    char error_[kTextSize];
    char snaps_[kSnaps][kTextSize];

    unsigned presses_[kPressIds];
    unsigned firstPress_;

    bool tickRunning_;
    DashCtl dash_;
    bool dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, lastPage_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_;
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
        trace_event("SaveDiag", event);
    }
    __attribute__((format(printf, 3, 4))) void put(unsigned model, const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text_[model - kFirstText], kTextSize, fmt, ap);
        va_end(ap);
    }

    // ---- the saved snapshots: snapshot-YYYYMMDD-HHMMSS.txt, newest first ----
    static bool snapName(const char* name) {
        unsigned digits = 0;
        if (strncmp(name, "snapshot-", 9) || strlen(name) != 28 || strcmp(name + 24, ".txt") || name[17] != '-') return false;
        for (unsigned i = 9; i < 24; ++i) digits += name[i] >= '0' && name[i] <= '9';
        return digits == 14;
    }
    void listSnapshots() {
        char names[kSnaps][32];
        unsigned n = 0;
        memset(names, 0, sizeof names);
        DIR* dir = opendir(SAVEDIAG_SNAP_DIR);
        if (dir) {
            while (struct dirent* e = readdir(dir)) {
                if (!snapName(e->d_name)) continue;
                // keep the five newest: names sort by time
                unsigned at = n;
                while (at > 0 && strcmp(e->d_name, names[at - 1]) > 0) --at;
                if (at >= kSnaps) continue;
                for (unsigned i = (n < kSnaps ? n : kSnaps - 1u); i > at; --i) memcpy(names[i], names[i - 1], sizeof names[i]);
                snprintf(names[at], sizeof names[at], "%s", e->d_name);
                if (n < kSnaps) ++n;
            }
            closedir(dir);
        }
        static const char* const kMonth[] = {N_("Jan"), N_("Feb"), N_("Mar"), N_("Apr"), N_("May"), N_("Jun"),
                                             N_("Jul"), N_("Aug"), N_("Sep"), N_("Oct"), N_("Nov"), N_("Dec")};
        memset(snaps_, 0, sizeof snaps_);
        for (unsigned i = 0; i < n; ++i) {
            const char* s = names[i] + 9;   // YYYYMMDD-HHMMSS
            const int month = (s[4] - '0') * 10 + (s[5] - '0'), day = (s[6] - '0') * 10 + (s[7] - '0');
            char path[160];
            snprintf(path, sizeof path, "%s/%s", SAVEDIAG_SNAP_DIR, names[i]);
            struct stat st;
            const double mb = stat(path, &st) == 0 ? static_cast<double>(st.st_size) / 1048576.0 : 0.0;
            snprintf(snaps_[i], sizeof snaps_[i], "%.2s:%.2s  %d %s  %.1f MB", s + 9, s + 11, day,
                     month >= 1 && month <= 12 ? tr(kMonth[month - 1]) : "?", mb < 0.1 ? 0.1 : mb);
        }
        if (!n) snprintf(snaps_[0], sizeof snaps_[0], "%s", N_("No snapshots saved yet"));
    }

    // ---- the script ----
    void startSave() {
        reap_worker(child_);
        if (saving_ || child_ > 0) return;
        int channel[2];
        if (pipe(channel) < 0) return;
        const char* args[] = {"/bin/sh", kScript, 0};
        if (fcntl(channel[0], F_SETFL, O_NONBLOCK) >= 0 && fcntl(channel[0], F_SETFD, FD_CLOEXEC) >= 0 &&
            fcntl(channel[1], F_SETFD, FD_CLOEXEC) >= 0)
            child_ = trace_launch("SaveDiag", this, args, channel[1]);
        close(channel[1]);
        if (child_ <= 0) { close(channel[0]); child_ = -1; snprintf(result_, sizeof result_, "%s", N_("Could not start saving")); return; }
        pipe_ = channel[0];
        used_ = 0;
        saving_ = true;
        overlong_ = done_ = low_ = full_ = skipped_ = false;
        result_[0] = step_[0] = error_[0] = saved_[0] = 0;
        trace("save pid=%d", child_);
    }
    void onLine(const char* line) {
        if (!strncmp(line, "P ", 2) || !strncmp(line, "W ", 2) || !strncmp(line, "K ", 2)) skipped_ = line[0] == 'K';
        if (!strncmp(line, "P ", 2)) snprintf(step_, sizeof step_, tr("Now saving: %s"), tr(lookup(kSections, line + 2)));
        else if (!strncmp(line, "W ", 2)) snprintf(step_, sizeof step_, tr("Waiting for %s to stop..."), tr(lookup(kWorkers, line + 2)));
        else if (!strncmp(line, "K ", 2))
            snprintf(step_, sizeof step_, tr("Module checks skipped: %s was running"), tr(lookup(kWorkers, line + 2)));
        else if (!strcmp(line, "L")) low_ = true;
        else if (!strcmp(line, "F")) full_ = true;
        else if (!strncmp(line, "DONE snapshot-", 14) && strlen(line) >= 29) {
            done_ = true;
            snprintf(saved_, sizeof saved_, "%.2s:%.2s", line + 14 + 9, line + 14 + 11);
        } else if (!strcmp(line, "E space")) snprintf(error_, sizeof error_, "%s", N_("Not enough space on the iDrive"));
        else if (!strcmp(line, "E busy")) snprintf(error_, sizeof error_, "%s", N_("Already saving"));
        else if (!strncmp(line, "E ", 2)) snprintf(error_, sizeof error_, "%s", N_("Could not write on the iDrive"));
    }
    void ended() {
        close(pipe_);
        pipe_ = -1;
        saving_ = false;
        if (error_[0]) snprintf(result_, sizeof result_, "%s", error_);
        else if (done_) snprintf(result_, sizeof result_, low_ ? tr("Saved %s (stopped early: the iDrive is low on space)")
                                 : full_ ? tr("Saved %s (3 MB limit reached)") : tr("Saved %s"), saved_);
        else snprintf(result_, sizeof result_, "%s", N_("Could not save"));
        if (!done_ || !skipped_) step_[0] = 0;
        listWanted_ = true;
        trace("ended done=%d", done_);
    }
    void readPipe() {
        for (unsigned chunk = 0; chunk < 8u && pipe_ >= 0; ++chunk) {
            char buf[256];
            const ssize_t n = read(pipe_, buf, sizeof buf);
            if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) { ended(); return; }
            if (n < 0) return;
            for (ssize_t i = 0; i < n; ++i) {
                if (buf[i] == '\n') {
                    line_[used_] = 0;
                    if (!overlong_) onLine(line_);
                    used_ = 0;
                    overlong_ = false;
                } else if (used_ < sizeof line_ - 1) line_[used_++] = buf[i];
                else overlong_ = true;
            }
        }
    }

    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("SaveDiag", "press", this, Id);
        if (presses_[Id] < 1000u) ++presses_[Id];
        if (!firstPress_) firstPress_ = Id;
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        knob_ = K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("SaveDiag", "pageVisibility", this, 100u);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page100_%s", visible ? "shown" : "hidden");
        if (visible && !visibleMask_) listWanted_ = true;   // read the folder in tick, not here
        visibleMask_ = visible ? 1u : 0u;
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(), visible);
        return true;
    }
    bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("SaveDiag", "pageFocus", this, 100u);
        bool focused;
        if (!event.readBool(focused)) return true;
        focusMask_ = focused ? 1u : 0u;
        if (focused) { lastPage_ = 100u; dash_.pageSwitched(); }
        ensureTick();
        dashPages(nowMs(), focused);
        return true;
    }
    void applyPresses() {
        const unsigned id = firstPress_;
        firstPress_ = 0;
        memset(presses_, 0, sizeof presses_);
        if (id != kSave) return;
        if (!visibleMask_) { trace("press ignored: page not showing"); return; }
        startSave();
    }

    void fillTexts() {
        memset(text_, 0, sizeof text_);
        if (saving_) put(kTStatus, "%s", N_("Saving... (about 2 minutes)"));
        else put(kTStatus, "%s", result_[0] ? result_ : N_("Press Save diagnostics straight after a problem."));
        put(kTStep, "%s", step_);
        put(kTButton, "%s", saving_ ? N_("Saving...") : N_("Save diagnostics"));
        for (unsigned i = 0; i < kSnaps; ++i) put(kTSnap0 + i, "%s", snaps_[i]);
    }
    void dashValues() {
        const bool here = lastPage_ == 100u;
        dash_.image(kFsBgModel0, here ? kFsBgImage0 : kFsBlank);
        for (unsigned k = 0; k < kFsPlaces; ++k) {
            dash_.image(kFsTileModel0 + k, here ? kFsTileImage0 + k : kFsBlank);
            dash_.image(kFsRingModel0 + k, here && k == knob_ ? kFsRingImage[k] : kFsBlank);
        }
        fillTexts();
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

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("SaveDiag","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("SaveDiag",shown ? "preview_shown" : "preview_hidden");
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
        HmiTraceCall scope("SaveDiag", "tick", this, generation_, !dash_.available());
        tickRunning_ = true;
        reap_worker(child_);
        applyPresses();
        readPipe();
        if (listWanted_) { listWanted_ = false; listSnapshots(); }
        dashPages(nowMs());
        if (dash_.available()) { dashValues(); dash_.tick(); }
        tickRunning_ = false;
        if (dashVisible_ || dash_.wantsFastTick()) ensureTick(kDashTickMs);
        else if (saving_ || child_ > 0 || visibleMask_ || firstPress_) ensureTick();
    }
    void shutdown() {
        ++generation_;
        tickRunning_ = false;
        visibleMask_ = 0;
        child_ = -1;   // not killed: closing the pipe ends the script at its next status line
        if (pipe_ >= 0) { close(pipe_); pipe_ = -1; }
        saving_ = false;
        dash_.shutdown();
    }

    typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec = &Action::execImpl<SaveDiag, &SaveDiag::onKnob<K> >;
        addHandler(kFsSelect0 + K, action);
        addKnobs(action, Place<K + 1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}

public:
    SaveDiag(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
             bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), child_(-1), pipe_(-1), generation_(0), used_(0),
          overlong_(false), saving_(false), done_(false), low_(false), full_(false), listWanted_(true), skipped_(false), firstPress_(0),
          tickRunning_(false), dashVisible_(false), dashFocused_(true), visibleMask_(0), focusMask_(0), lastPage_(0),
          noPageSince_(0), noFocusSince_(0), knob_(0) {
        saved_[0] = result_[0] = step_[0] = error_[0] = 0;
        memset(snaps_, 0, sizeof snaps_);
        memset(presses_, 0, sizeof presses_);
        memset(text_, 0, sizeof text_);
    }
    virtual ~SaveDiag() {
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
        // No trace_start: its sink is "<worker> --hmi-trace" and this app's worker is the snapshot script itself.
#ifdef HMI_RESCUE
        rescue_start();
#endif
        Action action;
        action.m_obj = this;
        action.m_exec = &Action::execImpl<SaveDiag, &SaveDiag::onPress<kSave> >;
        addHandler(kSave, action);
        action.m_exec = &Action::execImpl<SaveDiag, &SaveDiag::pageVisibility>;
        addHandler(100u, 11u, action);
        action.m_exec=&Action::execImpl<SaveDiag,&SaveDiag::previewVisibility>; addHandler(196u,11u,action);
        action.m_exec = &Action::execImpl<SaveDiag, &SaveDiag::pageFocus>;
        addHandler(100u, 1u, action);
        addKnobs(action, Place<0u>());
        const bool fullscreen = dash_.init(this, kDash);
        trace_event("SaveDiag", fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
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
PluginAppInfo pluginAppInfo = {1, "SaveDiag", "owner-development", 1, create_app<SaveDiag>, destroy_app};
}
