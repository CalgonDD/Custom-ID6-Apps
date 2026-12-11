// M Memory (preview): records what the head unit reports about M Drive, for F-series M car testers (design
// docs/superpowers/specs/2026-12-11-mmemory-design.md, Phase 1: read-only). Every MOST message is sent by mmemory-qnx
// (src/mmemory_worker.c); this plugin only starts it, reads its lines on a pipe and shows them.
//
// Full-screen only, the MHybrid way (tools/make_mmemory.py, tools/tune_app.py): page 100 is the plain picture plus
// one real button, Record/Stop; src/dash_screen.c draws everything. Nothing is written to iDrive.
// Rules:
//   - Only Record starts a recording (one at a time, 300 s). Record while recording = Stop (SIGTERM; the worker still
//     sends its Notification Clear). Leaving the page does not stop it; the plugin's destroy does.
//   - Handlers only note presses; tick() acts on them (one per tick).
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MMemory"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "hmi_deadline.h"
#include "mm_record.h"
#include "dash_models_MMemory.h"
#include "dash_ctl.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace {
const unsigned kTick = 0x4D4D454Du;      // "MMEM"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const uint64_t kRecordMs = 300000u;
#ifndef MMEM_DASH_PROGRAM
#define MMEM_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MMemory/dash-screen-qnx"
#define MMEM_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MMemory/MMemory_screen.pak"
#endif
const DashConfig kDash = {"MMemory", MMEM_DASH_PROGRAM, MMEM_DASH_PACK, MMEM_SCREEN_CONTROL_PORT,
                          MMEM_SCREEN_STATUS_PORT, MMEM_SCREEN_SURFACE};
const char kWorker[] = "/var/opt/hmi/data/ID5/Plugins/MMemory/mmemory-qnx";
const unsigned kTextSize = 96u, kFns = 7u;
const unsigned kFkt[kFns] = {0xC72u, 0xCF3u, 0xC73u, 0xC74u, 0xC79u, 0xCF2u, 0xD05u};
const char* const kFnName[kFns] = {"M_DriveTwo", "M_DriveTwo2", "VehicleDynamic", "VehicleDynamicConfig",
                                   "VehicleDynamicConfigExt", "MSystems", "StateMDriveButtonMiko"};
// raAction ids and text models (tools/make_mmemory.py)
enum { kRecord = 50u, kPressIds = 51u };
enum { kTStatus = 60u, kTButton = 61u, kTFn0 = 62u, kTM1 = 69u, kTM2 = 70u };
template <unsigned K> struct Place {};

class MMemory : public bmw::PluginApp {
    pid_t child_;
    int pipe_;
    unsigned generation_;
    char line_[160];
    size_t used_;
    bool overlong_;

    bool recording_, stopping_, done_;
    uint64_t endsAt_;
    char result_[kTextSize];     // the status once a recording has ended ("" before the first)
    char error_[kTextSize];      // an "E" line, or the M none message
    char fnHex_[kFns][kTextSize];
    mm_setup setup_[2];
    bool haveSetup_[2];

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
        trace_event("MMemory", event);
    }
    __attribute__((format(printf, 3, 4))) void put(unsigned model, const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text_[model - kFirstText], kTextSize, fmt, ap);
        va_end(ap);
    }

    // ---- the worker ----
    void startRecording() {
        reap_worker(child_);
        if (recording_ || child_ > 0) return;
        int channel[2];
        if (pipe(channel) < 0) return;
        const char* args[] = {kWorker, "--record", "300", 0};
        if (fcntl(channel[0], F_SETFL, O_NONBLOCK) >= 0 && fcntl(channel[0], F_SETFD, FD_CLOEXEC) >= 0 &&
            fcntl(channel[1], F_SETFD, FD_CLOEXEC) >= 0)
            child_ = trace_launch("MMemory", this, args, channel[1]);
        close(channel[1]);
        if (child_ <= 0) { close(channel[0]); child_ = -1; snprintf(result_, sizeof result_, "Could not start the recorder"); return; }
        pipe_ = channel[0];
        used_ = 0;
        recording_ = true;
        overlong_ = stopping_ = done_ = false;
        endsAt_ = nowMs() + kRecordMs;
        result_[0] = error_[0] = 0;
        memset(fnHex_, 0, sizeof fnHex_);
        haveSetup_[0] = haveSetup_[1] = false;
        trace("record pid=%d", child_);
    }
    void stopRecording() {
        reap_worker(child_);
        if (child_ > 0 && !stopping_) { kill(child_, SIGTERM); trace("stop pid=%d", child_); }
        stopping_ = true;
    }
    static int hexValue(char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    }
    void onLine(const char* line) {
        if (!strcmp(line, "DONE")) done_ = true;
        else if (!strcmp(line, "M none")) snprintf(error_, sizeof error_, "This car does not report M Drive values");
        else if (!strncmp(line, "E ", 2)) snprintf(error_, sizeof error_, "%s", line + 2);
        else if (!strncmp(line, "A ", 2)) {
            char* hex;
            const unsigned long fkt = strtoul(line + 2, &hex, 16);
            if (*hex != ' ') return;
            ++hex;
            uint8_t bytes[64];
            size_t n = 0;
            while (n < sizeof bytes && hexValue(hex[2 * n]) >= 0 && hexValue(hex[2 * n + 1]) >= 0) {
                bytes[n] = static_cast<uint8_t>(hexValue(hex[2 * n]) * 16 + hexValue(hex[2 * n + 1]));
                ++n;
            }
            for (unsigned i = 0; i < kFns; ++i) {
                if (kFkt[i] != fkt) continue;
                size_t used = 0;
                for (size_t b = 0; b < n && used + 4 < kTextSize; ++b)   // shortcut: long replies cut at ~30 bytes, the log has them whole
                    used += static_cast<size_t>(snprintf(fnHex_[i] + used, kTextSize - used, b ? " %02X" : "%02X", bytes[b]));
            }
            mm_setup s;
            if (mm_setup_decode(static_cast<unsigned>(fkt), bytes, n, &s) && (s.index == 1 || s.index == 2)) {
                setup_[s.index - 1] = s;
                haveSetup_[s.index - 1] = true;
            }
        }
    }
    void ended() {
        close(pipe_);
        pipe_ = -1;
        recording_ = stopping_ = false;
        if (error_[0]) snprintf(result_, sizeof result_, "%s", error_);
        else if (done_) snprintf(result_, sizeof result_, "Recording saved. Use Pull diagnostics to send it.");
        else snprintf(result_, sizeof result_, "Recording ended early. Use Pull diagnostics to send what was saved.");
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
        HmiTraceCall callback_scope("MMemory", "press", this, Id);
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
        HmiTraceCall callback_scope("MMemory", "pageVisibility", this, 100u);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page100_%s", visible ? "shown" : "hidden");
        visibleMask_ = visible ? 1u : 0u;
        ensureTick();
        dashPages(nowMs(), visible);
        return true;
    }
    bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MMemory", "pageFocus", this, 100u);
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
        if (id != kRecord) return;
        if (recording_) stopRecording();
        else startRecording();
    }

    void fillTexts() {
        memset(text_, 0, sizeof text_);
        const uint64_t now = nowMs();
        if (recording_ && stopping_) put(kTStatus, "%s", "Stopping...");
        else if (recording_) {
            const unsigned left = now >= endsAt_ ? 0u : static_cast<unsigned>((endsAt_ - now + 999u) / 1000u);
            put(kTStatus, "Recording: %u:%02u left", left / 60u, left % 60u);
        } else put(kTStatus, "%s", result_[0] ? result_ : "Press Record, then follow the steps below.");
        put(kTButton, "%s", recording_ ? "Stop" : "Record");
        for (unsigned i = 0; i < kFns; ++i)
            put(kTFn0 + i, "%03X %s: %s", kFkt[i], kFnName[i], fnHex_[i][0] ? fnHex_[i] : "no answer");
        for (unsigned m = 0; m < 2u; ++m) {
            if (haveSetup_[m]) put(kTM1 + m, "M%u: engine %d, chassis %d, steering %d", m + 1u, setup_[m].engine,
                                   setup_[m].chassis, setup_[m].steering);
            else put(kTM1 + m, "M%u: --", m + 1u);
        }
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

    void ensureTick(unsigned delay = kTickMs) {
        if (tickRunning_) return;
        tickRunning_ = true;
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u, data), delay);
    }
    void tick() {
        HmiTraceCall scope("MMemory", "tick", this, generation_, !dash_.available());
        tickRunning_ = true;
        reap_worker(child_);
        applyPresses();
        readPipe();
        dashPages(nowMs());
        if (dash_.available()) { dashValues(); dash_.tick(); }
        tickRunning_ = false;
        if (dashVisible_ || dash_.wantsFastTick()) ensureTick(kDashTickMs);
        else if (recording_ || child_ > 0 || visibleMask_ || firstPress_) ensureTick();
    }
    void shutdown() {
        ++generation_;
        tickRunning_ = false;
        visibleMask_ = 0;
        if (recording_) stopRecording();
        child_ = -1;
        if (pipe_ >= 0) { close(pipe_); pipe_ = -1; }
        recording_ = false;
        dash_.shutdown();
    }

    typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec = &Action::execImpl<MMemory, &MMemory::onKnob<K> >;
        addHandler(kFsSelect0 + K, action);
        addKnobs(action, Place<K + 1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}

public:
    MMemory(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
            bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), child_(-1), pipe_(-1), generation_(0), used_(0),
          overlong_(false), recording_(false), stopping_(false), done_(false), endsAt_(0), firstPress_(0),
          tickRunning_(false), dashVisible_(false), dashFocused_(true), visibleMask_(0), focusMask_(0), lastPage_(0),
          noPageSince_(0), noFocusSince_(0), knob_(0) {
        result_[0] = error_[0] = 0;
        memset(fnHex_, 0, sizeof fnHex_);
        memset(setup_, 0, sizeof setup_);
        haveSetup_[0] = haveSetup_[1] = false;
        memset(presses_, 0, sizeof presses_);
        memset(text_, 0, sizeof text_);
    }
    virtual ~MMemory() {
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
        Action action;
        action.m_obj = this;
        action.m_exec = &Action::execImpl<MMemory, &MMemory::onPress<kRecord> >;
        addHandler(kRecord, action);
        action.m_exec = &Action::execImpl<MMemory, &MMemory::pageVisibility>;
        addHandler(100u, 11u, action);
        action.m_exec = &Action::execImpl<MMemory, &MMemory::pageFocus>;
        addHandler(100u, 1u, action);
        addKnobs(action, Place<0u>());
        const bool fullscreen = dash_.init(this, kDash);
        trace_event("MMemory", fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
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
PluginAppInfo pluginAppInfo = {1, "MMemory", "owner-development", 1, create_app<MMemory>, destroy_app};
}
