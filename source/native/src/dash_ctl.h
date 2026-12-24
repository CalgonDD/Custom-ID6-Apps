// dash_ctl.h: the plugin side of the full-screen MTemps, MBoost and MLaunch (2026-11-27, step 2 of the owner-approved
// FULLSCREEN_DESIGN_2026-11-26.md). Included by src/mtemps.cpp, src/mboost.cpp and src/mlaunch.cpp after
// their trace / worker helpers and after their generated src/dash_models_<App>.h (kDashModels).
//
// The app's main page is now the plain page (tools/make_dash_pack.py), never written. What the plugin used to write
// to it - each image model's picture, each label's text - is recorded here instead (image() / text()) and sent to the
// full-screen program (src/dash_screen.c) with every "show", 10 times a second while showing is allowed. The rules
// are MShift's and MHDLive's, car-tested: the picture steps aside at once (a UDP datagram from the handler, never an
// iDrive write) for reverse gear, park distance control switching on, another iDrive screen, focus loss, the app's
// settings pages and a hidden page; it comes back 100 ms (was 300, 2026-12-13) after the page has the focus again (1.5 s after reverse /
// PDC end). PDC (owner 2026-11-27): switching on hides it; it does not hold it down while PDC stays reported on. A
// program that stops while its picture is up gets "--restore". Each held-back reason is traced once (screen_wait).
#ifndef DASH_CTL_H
#define DASH_CTL_H

#include "lang.h"
#include "screen_control.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <time.h>

struct DashConfig {
    const char* app;          // trace tag and --app
    const char* program;      // dash-screen-qnx
    const char* pack;         // <App>_screen.pak
    unsigned short control, status;
    unsigned surface;
};

class DashCtl {
public:
    enum { kOwnPageMs = 400u, kOwnGraceMs = 60u, kShowMs = 100u, kWarmMs = 150u, kLingerMs = 1000u, kSettleMs = 1500u, kReverseGear = 2, kPdcActive = 1, kTextMax = 127 };   // = DV_TEXT_MAX (src/dash_view.h)

    DashCtl() : app_(0), available_(false), child_(-1), control_(-1), status_(-1), state_(SCREEN_DOWN), seq_(0),
                asked_(false), quitting_(false), blocked_(false), pdc_held_(false), settings_(false), visible_(false),
                focused_(true), preview_(false), pages_(false), at_(0),
#ifdef MAPPS_SUB
                focus_in_at_(0),
#endif
                retry_at_(0), own_until_(0), blocked_at_(0), keep_at_(0), warm_at_(0), linger_until_(0), gear_(-1), pdc_(-1), vc_(-1), vc_shown_(-1), context_lines_(0) {
        memset(&cfg_, 0, sizeof cfg_);
        memset(kind_, 0, sizeof kind_);
        memset(image_, 0, sizeof image_);
        memset(text_, 0, sizeof text_);
        gear_raw_[0] = pdc_raw_[0] = wait_why_[0] = 0;
    }

    // Program and pack installed: full-screen on, the iDrive page never written. Called from onInit().
    bool init(bmw::PluginApp* app, const DashConfig& cfg) {
        shutdown();
        app_ = app;
        cfg_ = cfg;
        available_ = access(cfg.program, X_OK) == 0 && access(cfg.pack, R_OK) == 0;
        if (!available_) return false;
        control_ = socket(AF_INET, SOCK_DGRAM, 0);
        if (control_ >= 0 && (fcntl(control_, F_SETFL, O_NONBLOCK) < 0 || fcntl(control_, F_SETFD, FD_CLOEXEC) < 0)) {
            close(control_);
            control_ = -1;
        }
        status_ = socket(AF_INET, SOCK_DGRAM, 0);
        if (status_ >= 0) {
            struct sockaddr_in a;
            memset(&a, 0, sizeof a);
            a.sin_family = AF_INET;
            a.sin_port = htons(cfg.status);
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (fcntl(status_, F_SETFL, O_NONBLOCK) < 0 || fcntl(status_, F_SETFD, FD_CLOEXEC) < 0 ||
                bind(status_, reinterpret_cast<struct sockaddr*>(&a), sizeof a) < 0) {
                close(status_);
                status_ = -1;
            }
        }
        return true;
    }
    bool available() const { return available_; }
    // A model of the app's main page (the ones full-screen draws).
    static bool owns(unsigned model) { return index(model) >= 0; }
    unsigned state() const { return state_; }

    // ---- the page's values ----
    void image(unsigned model, unsigned picture) {
        const int i = index(model);
        if (i < 0) return;
        kind_[i] = 1;
        image_[i] = picture;
    }
    void text(unsigned model, const char* value, bool translate = true) {   // false: a name, shown as it is
        const int i = index(model);
        if (i < 0) return;
        kind_[i] = 2;
        if (!value) value = "";
        lang_copy(text_[i], sizeof text_[i], translate ? tr(value) : value);   /* the chosen language (src/lang.h) */
    }

    // ---- page events (state only; a hide is a datagram, allowed in every handler) ----
    void pageShown() {
        visible_ = true;
        linger_until_ = 0;
        context_lines_ = 0;
#ifdef MAPPS_SUB   // M Apps: visible is not enough - only the focus (or a strip press) gives this app the window
        if (now() - focus_in_at_ > kMAppsFocusPairMs) focused_ = false;
#endif
        at_ = hmi_defer_until(at_, now(), kShowMs);
        blocked_ = false;
        pdc_held_ = false;
        retry_at_ = 0;
    }
    void pageHidden() {
        visible_ = false;
        hide("page_hidden");
        stop();
    }
    void focus(bool in) {
        focused_ = in;
        if (in) {
#ifdef MAPPS_SUB   // M Apps: the page really has the knob - the one window draws this app from now on
            focus_in_at_ = now();
            if (visible_) mapps_screen_active(cfg_.control);
#endif
            at_ = hmi_defer_until(at_, now(), kShowMs);
            blocked_ = false;
            pdc_held_ = false;
        } else {
            hide("focus_lost");
        }
    }
    // A page of the app got the focus while the picture is meant to be up (apps with several full-screen pages,
    // MTools / MCodes 2026-11-27, which only pass a focus LOSS on after a moment so moving between their own pages
    // does not blink): brings it back after PDC / another screen exactly as focus(true) does, and otherwise changes
    // nothing (no 300 ms gap on a page switch).
    void focusBack() {
        if (!focused_ || blocked_ || pdc_held_) focus(true);
    }
    // One of the app's own pages has just taken the focus (MTools / MCodes). iDrive reports every page as its own
    // "visibleContext" (car trace 2026-11-27 19:54: MCodes pages 50037 / 50038 / 50040 / 50041; the change comes
    // within ~10 ms of the page's focus-in, before or after it), so a context change within kOwnPageMs of an own
    // page's focus-in is that page, not another iDrive screen: adopted, not hidden (a real other screen - BACK to
    // the list, a popup - has no focus-in of ours next to it).
    void pageSwitched() {
        const uint64_t t = now();
        pages_ = true;
        own_until_ = t + kOwnPageMs;
        if (blocked_ && t - blocked_at_ <= kOwnPageMs) {   // the change came just before this focus-in
            blocked_ = false;
            vc_shown_ = vc_;
            event("context_own vc=%d (just before the page's focus)", vc_);
        }
    }
    // The app's preview in the iDrive list (2026-12-15, owner's video: half a second of empty page before the
    // picture): while the knob rests on the app, the program starts hidden after kWarmMs (not for every app scrolled
    // past), so opening the page only has to show the picture. Left without opening: ended kLingerMs later (a press
    // hides the preview just before the page opens).
    void preview(bool shown) {
        preview_ = shown;
        if (shown) { warm_at_ = now() + kWarmMs; linger_until_ = 0; }
        else linger_until_ = now() + kLingerMs;
    }
    void settings(bool shown) {   // the app's own settings pages: no full-screen while one is open
        settings_ = shown;
        if (shown) hide("settings");
    }

    // ---- car data (the plugin's CDS handlers pass the text on) ----
    void onGear(const char* text) {
        const int gear = firstNumber(text);
        if (gear == gear_) return;
        const bool was_reverse = gear_ == kReverseGear;
        gear_ = gear;
        snprintf(gear_raw_, sizeof gear_raw_, "%.40s", text);
        if (visible_ || was_reverse || gear == kReverseGear)   // closed: no write to the car's storage at every shift
            event("cds driving.gear='%.120s' gear=%d", text, gear);
        if (gear == kReverseGear) hide("reverse");
        else if (was_reverse) at_ = hmi_defer_until(at_, now(), kSettleMs);
    }
    void onPdc(const char* text) {
        const int pdc = firstNumber(text);
        if (pdc == pdc_) return;
        const bool was_active = pdc_ == kPdcActive;
        pdc_ = pdc;
        snprintf(pdc_raw_, sizeof pdc_raw_, "%.40s", text);
        event("cds sensors.PDCStatus='%.120s' pdc=%d", text, pdc);
        if (pdc == kPdcActive) { pdc_held_ = true; hide("park_distance_control"); }
        else if (was_active) { if (pdc_held_) at_ = hmi_defer_until(at_, now(), kSettleMs); pdc_held_ = false; }   // only if PDC was still holding it back (no blink)
    }
    void onContext(const char* text) {
        const int vc = intField(text, "visibleContext");
        if (vc == vc_) {
            // Issue 49: resting a finger on a memory button shows iDrive's preview bar under our picture and no signal
            // for it is known. The same screen's context changes while the picture is up go into the log to find it.
            if (asked_ && context_lines_ < 40u) {
                ++context_lines_;
                event("context_same %.200s", strncmp(text, "{\"graphicalContext\":", 20) ? text : text + 20);
            }
            return;
        }
        vc_ = vc;
        event("cds hmi.graphicalContext visibleContext=%d text='%.140s'", vc, text);
        if (vc_shown_ >= 0 && vc != vc_shown_ && now() < own_until_) {
            event("context_own vc=%d (the app's own page)", vc);
            vc_shown_ = vc;
            return;
        }
        if (screen_context_other(vc_shown_, vc)) {
            blocked_ = true;
            blocked_at_ = now();
            // An app with pages of its own: iDrive may name the next page ~1 ms BEFORE its focus-in (car trace
            // 2026-12-18), so the hide waits kOwnGraceMs for that focus-in (tick()) instead of a blink on every switch.
            if (!pages_) hide("other_idrive_screen");
        } else if (vc_shown_ >= 0) {
            vc_shown_ = vc;
        }
    }

    // ---- every tick ----
    void tick() {
        if (!available_ || control_ < 0) return;
        const uint64_t t = now();
        for (unsigned i = 0; status_ >= 0 && i < 16; ++i) {
            screen_status s;
            const ssize_t n = recv(status_, &s, sizeof s, 0);
            if (n <= 0) break;
            if (n != sizeof s || s.magic != SCREEN_STATUS_MAGIC || s.state > SCREEN_FAILED || s.state == state_) continue;
            event("screen_state=%u seq=%u", s.state, s.seq);
            if (s.state == SCREEN_FAILED) asked_ = false;
            state_ = s.state;
        }
        reap();
        if (!visible_ && !preview_ && linger_until_ && t >= linger_until_) {   // moved on without opening it
            linger_until_ = 0;
            stop();
        }
        if ((visible_ || (preview_ && t >= warm_at_)) && child_ <= 0 && state_ != SCREEN_FAILED && t >= retry_at_) {
            char port[8], status[8], surface[8];
            snprintf(port, sizeof port, "%u", static_cast<unsigned>(cfg_.control));
            snprintf(status, sizeof status, "%u", static_cast<unsigned>(cfg_.status));
            snprintf(surface, sizeof surface, "%u", cfg_.surface);
            const char* args[] = {cfg_.program, "--app", cfg_.app, "--pack", cfg_.pack, "--port", port,
                                  "--status", status, "--surface", surface, 0};
#ifdef MAPPS_SUB   // M Apps v2: one window program for all five apps, started once by the plugin
            (void)args;
            child_ = mapps_screen_launch(app_);
#else
            child_ = trace_launch(cfg_.app, app_, args, -1);
#endif
            retry_at_ = t + 5000u;
        }
        waitTrace(t);
        if (blocked_ && pages_ && asked_ && t >= blocked_at_ + kOwnGraceMs) hide("other_idrive_screen");
        if (allowed(t) && child_ > 0) {
            if (!asked_) {
                vc_shown_ = vc_;
                event("screen_show vc=%d gear=%d pdc=%d", vc_, gear_, pdc_);
            }
            sendShow();
            asked_ = true;
        } else if (asked_ || state_ == SCREEN_UP) {
            hide(asked_ ? "not_allowed" : "still_up");
        } else if ((visible_ || preview_ || linger_until_) && child_ > 0 && t >= keep_at_) {
            // Hidden while the app is still open (OPTION, settings, reverse): an empty packet keeps the program from
            // its 5 s idle exit, which made the picture come back 5 s late (issue 20).
            const uint32_t w[4] = {DASH_MAGIC, 0u, seq_, 0u};
            command(w, sizeof w);
            keep_at_ = t + 1000u;
        }
    }
    // Sends the page's values now if the picture is up or wanted (MStrobe's knob ring, 2026-11-27): a datagram, so
    // allowed from any handler; the next tick would send it anyway.
    void refresh() {
        if (available_ && asked_ && allowed(now())) sendShow();
    }
    // The plugin's tick period while this wants one.
    bool wantsFastTick() const { return available_ && (visible_ || preview_ || child_ > 0 || asked_ || state_ == SCREEN_UP); }

    void shutdown() {
        visible_ = false;
        hide("shutdown");
        stop();
        if (control_ >= 0) { close(control_); control_ = -1; }
        if (status_ >= 0) { close(status_); status_ = -1; }
    }

private:
    bmw::PluginApp* app_;
    DashConfig cfg_;
    bool available_;
    pid_t child_;
    int control_, status_;
    unsigned state_, seq_;
    bool asked_, quitting_, blocked_, pdc_held_, settings_, visible_, focused_, preview_, pages_;   // pages_: the app has pages of its own (pageSwitched)
    uint64_t at_,
#ifdef MAPPS_SUB
        focus_in_at_,   // M Apps: when the page last got the focus
#endif
        retry_at_, own_until_, blocked_at_, keep_at_, warm_at_, linger_until_;
    int gear_, pdc_, vc_, vc_shown_;
    unsigned context_lines_;
    char gear_raw_[48], pdc_raw_[48], wait_why_[64];
    unsigned char kind_[sizeof kDashModels / sizeof kDashModels[0]];   // 0 nothing yet, 1 picture, 2 text
    unsigned image_[sizeof kDashModels / sizeof kDashModels[0]];
    char text_[sizeof kDashModels / sizeof kDashModels[0]][kTextMax + 1];

    static uint64_t now() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
    }
    static int index(unsigned model) {
        for (unsigned i = 0; i < kDashModelCount; ++i)
            if (kDashModels[i] == model) return static_cast<int>(i);
        return -1;
    }
    void event(const char* fmt, ...) const __attribute__((format(printf, 2, 3)));
    void eventImpl(const char* text) const { trace_event(cfg_.app ? cfg_.app : "Dash", text); }
    void eventDef(const char* fmt, va_list ap) const {
        char text[240];
        vsnprintf(text, sizeof text, fmt, ap);
        eventImpl(text);
    }
    void command(const void* data, size_t size) {
        if (control_ < 0) return;
        struct sockaddr_in to;
        memset(&to, 0, sizeof to);
        to.sin_family = AF_INET;
        to.sin_port = htons(cfg_.control);
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sendto(control_, data, size, 0, reinterpret_cast<struct sockaddr*>(&to), sizeof to);
    }
    void sendShow() {
        static uint32_t w[2048];
        unsigned at = 4, n = 0;
        w[0] = DASH_MAGIC;
        w[1] = 1u;
        w[2] = ++seq_;
        for (unsigned i = 0; i < kDashModelCount; ++i) {
            if (kind_[i] == 1) {
                if (at + 3 > 2048u) break;
                w[at++] = kDashModels[i];
                w[at++] = 0u;
                w[at++] = image_[i];
                ++n;
            } else if (kind_[i] == 2) {
                const unsigned len = static_cast<unsigned>(strlen(text_[i])), words = (len + 3u) / 4u;
                if (at + 3 + words > 2048u) break;
                w[at++] = kDashModels[i];
                w[at++] = 1u;
                w[at++] = len;
                memset(&w[at], 0, words * 4u);
                memcpy(&w[at], text_[i], len);
                at += words;
                ++n;
            }
        }
#ifdef MAPPS_RING_MODEL0   // M Apps (2026-12-07, src/mapps.cpp): the knob ring on the left strip, in every "show"
        for (unsigned k = 0; k < MAPPS_STRIP_N && at + 3 <= 2048u; ++k, ++n) {
            w[at++] = MAPPS_RING_MODEL0 + k;
            w[at++] = 0u;
            w[at++] = mapps_ring() == static_cast<int>(k) ? MAPPS_RING_ON : MAPPS_RING_OFF;
        }
#endif
        w[3] = n;
        command(w, at * 4u);
    }
    void hide(const char* why) {
        if (!asked_ && state_ != SCREEN_UP) return;
        uint32_t w[4] = {DASH_MAGIC, 2u, ++seq_, 0u};
#ifdef MAPPS_SUB   // M Apps v2: right after a strip button press the page's own hides are "soft" (the window stays)
        if (mapps_screen_soft(why)) {
            w[3] = 1u;
            state_ = SCREEN_DOWN;   // the window is the next app's now
        }
#endif
        command(w, sizeof w);
        if (asked_) event("screen_hide why=%s", why);
        asked_ = false;
        vc_shown_ = -1;
    }
    void stop() {
#ifdef MAPPS_SUB   // M Apps v2: the window is shared - never ended by one app (the plugin ends it, src/mapps.cpp)
        child_ = -1;
        quitting_ = false;
        asked_ = false;
        return;
#endif
        if (child_ > 0) {
            uint32_t w[4] = {DASH_MAGIC, 3u, ++seq_, 0u};
            command(w, sizeof w);
            kill(child_, SIGTERM);   // it takes the layer off on SIGTERM too
            quitting_ = true;
        }
        asked_ = false;
    }
    void reap() {
        if (child_ <= 0) return;
#ifdef MAPPS_SUB
        mapps_screen_reap(child_);
#else
        reap_worker(child_);
#endif
        if (child_ > 0) return;
        if (quitting_) {
            quitting_ = false;
            retry_at_ = 0;
        } else {
            if (state_ == SCREEN_UP) {
                event("screen_died_while_up");
                char surface[8];
                snprintf(surface, sizeof surface, "%u", cfg_.surface);
                const char* args[] = {cfg_.program, "--surface", surface, "--restore", 0};
                trace_launch(cfg_.app, app_, args, -1);
            }
            retry_at_ = now() + 5000u;   // stopped by itself: a 5 s pause before the next start
        }
        if (state_ != SCREEN_FAILED) state_ = SCREEN_DOWN;
    }
    bool allowed(uint64_t t) const {
        return state_ != SCREEN_FAILED && visible_ && focused_ && !settings_ && t >= at_ && gear_ != kReverseGear &&
               !pdc_held_ && (!blocked_ || (pages_ && t < blocked_at_ + kOwnGraceMs));
    }
    void waitTrace(uint64_t t) {
        char why[64] = "";
        if (visible_ && !allowed(t))
            snprintf(why, sizeof why, "%s%s%s%s%s%s", gear_ == kReverseGear ? "reverse " : "", pdc_held_ ? "pdc " : "",
                     !focused_ ? "no_focus " : "", blocked_ ? "other_screen " : "", settings_ ? "settings " : "",
                     state_ == SCREEN_FAILED ? "failed " : "");
        if (!strcmp(why, wait_why_)) return;
        snprintf(wait_why_, sizeof wait_why_, "%s", why);
        if (!why[0]) return;   // only the 0.3 s show delay (or nothing) left
        event("screen_wait why=%sgear=%d pdc=%d focus=%d blocked=%d state=%u gear_raw='%s' pdc_raw='%s'", why, gear_,
              pdc_, focused_ ? 1 : 0, blocked_ ? 1 : 0, state_, gear_raw_, pdc_raw_);
    }
    static int firstNumber(const char* text) {
        for (const char* p = text; *p; ++p)
            if (*p >= '0' && *p <= '9') return atoi(p);
        return -1;
    }
    static int intField(const char* text, const char* key) {
        char pattern[40];
        snprintf(pattern, sizeof pattern, "\"%s\"", key);
        const char* p = strstr(text, pattern);
        if (!p) return -1;
        p += strlen(pattern);
        while (*p == ' ' || *p == ':') ++p;
        return (*p == '-' || (*p >= '0' && *p <= '9')) ? atoi(p) : -1;
    }
};

inline void DashCtl::event(const char* fmt, ...) const {
    va_list ap;
    va_start(ap, fmt);
    eventDef(fmt, ap);
    va_end(ap);
}

// For the plugin's CDS handlers: the car's UTF-16 value as ASCII text.
static inline void dash_narrow(const bmw::BasicString<unsigned short>& value, char* text, size_t size) {
    size_t n = 0;
    const unsigned short* p = value.raw();
    while (p && p[n] && n < size - 1) { text[n] = p[n] < 0x80 ? static_cast<char>(p[n]) : '?'; ++n; }
    text[n] = 0;
}

#endif
