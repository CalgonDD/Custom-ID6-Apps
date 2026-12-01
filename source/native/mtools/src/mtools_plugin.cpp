// MTools: "My vehicle -> MTools" with these things:
//   - Snow on screen / Rain on screen / Meteor shower (checkboxes, one at a time; rain and meteors added
//     2026-11-27): run mtools-snow-qnx (--mode snow / rain / meteor), which draws the effect over iDrive, also over
//     the camera picture (owner 2026-11-27). The choice is kept in /var/opt/hmi/data/ID5/MTools-<mode>.on.
//   - Car picture: install mtools-picture.png from a USB stick as the My vehicle picture, or restore the
//     factory one (mtools-picture-qnx does the work).
//   - Restart iDrive: behind a confirmation page, runs the stock /opt/car/bin/OnOffDSICommander appreset.
//
// Full-screen (2026-11-27, owner-approved Previews/Fullscreen_four_2026-11-27): the pages are plain pictures with the real
// buttons at the tiles' places (package/MTools.xml, tools/make_mtools_fullscreen.py); src/dash_screen.c (installed as
// dash-screen-qnx with MTools_screen.pak) draws the tiles, the knob ring (each button's selectAction 500-509 says
// where the knob is) and the two text lines over the whole screen. Nothing is written to iDrive any more. Moving
// between MTools' own pages keeps the picture up (the hide waits a moment for the next page); it steps aside like
// the other full-screen apps (reverse, PDC, another iDrive screen, focus loss).
//
// Freeze rules (updateModel blocks until the HMI thread takes the update):
//   - handlers only record what was asked; the 250 ms tick does all the work;
//   - a page is written only after it has been visible and focused for 1.5 s;
//   - at most two model updates per tick, and only values that changed.
#include "bmw_plugin.h"
#include "mtools_spawn.h"
#include "mtools_rescue.h"   // the freeze rescue (2026-11-27: the 12:52 snow freeze)
#include "hmi_deadline.h"
#define PICTURE_GUARD_CONSTANTS_ONLY
#include "picture_guard.h"   // GUARD_HEALTHY_MS: the car picture's probation (2026-11-30)

// What src/dash_ctl.h needs from its app (the other apps have these in diagnostic_worker.h / debug_trace.h).
static pid_t trace_launch(const char* app, const void*, const char* const* args, int) {
    const pid_t child = mtools_spawn(args, 0);
    trace_event(app, child > 0 ? "launch program" : "launch program failed");
    return child;
}
static void reap_worker(pid_t& child) {
    int code;
    if (child > 0 && mtools_reap(child, &code)) child = -1;
}
#include "dash_models_MTools.h"
#include "dash_ctl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

namespace {

const char kSnowWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-snow-qnx";
const char kPictureWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-picture-qnx";
const char kSnowFlag[] = "/var/opt/hmi/data/ID5/MTools-snow.on";
const char kRainFlag[] = "/var/opt/hmi/data/ID5/MTools-rain.on";
const char kMeteorFlag[] = "/var/opt/hmi/data/ID5/MTools-meteor.on";
const char kSnowLog[] = "/dev/shmem/mtools-snow.log";
const char kPictureLog[] = "/dev/shmem/mtools-picture.log";
const char kProbation[] = "/var/opt/hmi/data/ID5/MTools-picture/probation";
const char kAutoRestored[] = "/var/opt/hmi/data/ID5/MTools-picture/auto-restored";
const char kRestartCommand[] = "/opt/car/bin/OnOffDSICommander";

const unsigned kTickKey = 0x4D544F4Cu;        // our own data-update key
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kTickMs = 250u;
const unsigned kSettleMs = 1500u;              // after a page appears, before writing to it
const unsigned kSnowStartDelayMs = 20000u;     // after iDrive starts, before snow comes back
const unsigned kSnowRetryMs = 30000u;
const unsigned kSnowMaxRetries = 5u;
const unsigned kDashTickMs = 100u;             // full-screen showing: the program hides after 1 s without "show"
const unsigned kPageGoneMs = 200u;             // no MTools page this long: the picture goes (not between our pages)
const unsigned kFocusGoneMs = 200u;            // no MTools page focused this long: it steps aside
const DashConfig kDash = {"MTools", "/var/opt/hmi/data/ID5/Plugins/MTools/dash-screen-qnx",
                          "/var/opt/hmi/data/ID5/Plugins/MTools/MTools_screen.pak", MTOOLS_SCREEN_CONTROL_PORT,
                          MTOOLS_SCREEN_STATUS_PORT, MTOOLS_SCREEN_SURFACE};

// States (pages) and events.
enum { kMainPage = 100u, kPicturePage = 200u, kRestartPage = 300u, kRestartFromPicturePage = 310u };
enum { kEventFocus = 1u, kEventVisible = 11u };
// raActions.
enum { kActionSnow = 41u, kActionRain = 42u, kActionMeteor = 43u, kActionInstall = 22u, kActionRestore = 23u, kActionRestart = 32u };
// Models the plugin writes.
enum { kModelSnowChecked = 3u, kModelRestartText = 6u, kModelPictureStatus = 8u, kModelRainChecked = 13u, kModelMeteorChecked = 15u };
// The screen effects (0 = none). One worker program draws whichever is chosen.
enum { kEffectNone = 0, kEffectSnow = 1, kEffectRain = 2, kEffectMeteor = 3, kEffectLast = 3 };
const char* const kEffectMode[] = {"", "snow", "rain", "meteor"};
const char* const kEffectFlag[] = {"", kSnowFlag, kRainFlag, kMeteorFlag};

const char kRestartText[] =
    "iDrive restarts with the stock command. Navigation, phone and music stop until it is back.";

uint64_t nowMs() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
}

bool fileExists(const char* path) {
    struct stat st;
    return lstat(path, &st) == 0;
}

const char* pictureResult(int code, bool restoring) {
    switch (code) {
    case 0:  return restoring ? "The factory picture is back. It shows after iDrive restarts."
                              : "Your picture is installed. It shows after iDrive restarts.";
    case 10: return "No mtools-picture.png in the root of the USB stick.";
    case 11: return "mtools-picture.png must be a 378 x 243 pixel PNG with transparency (8-bit RGBA).";
    case 12: return "The car picture for this model was not found. Nothing changed.";
    case 13: return "Could not save the factory picture first. Nothing changed.";
    case 14: return "The system partition could not be opened for writing. Nothing changed.";
    case 15: return "Writing failed. The old picture is still in place.";
    case 16: return "The written picture did not check out, so the factory picture was put back.";
    case 17: return "Done, but restart iDrive now to lock the system partition again.";
    case 18: return "No factory picture to restore from. Nothing changed.";
    case 19: return "The written picture did not check out and putting the factory one back failed. Choose Restore.";
    case 20: return "iDrive did not start properly after the picture change, so the factory picture was put back.";
    case 21: return "The factory picture was put back after failed iDrive starts. Restart iDrive now.";
    case 22: return "The safety check for the new picture could not be set up. Nothing changed.";
    case 23: return "The picture could not be prepared safely. Nothing changed.";
    default: return "The picture tool stopped unexpectedly. Nothing was confirmed.";
    }
}

}  // namespace

class MTools : public bmw::PluginApp {
    struct Page { bool visible, focused; uint64_t since; };
    Page main_, picture_, restart_, restartFromPicture_;

    // What the user asked for (set by handlers).
    int effectWanted_;           // kEffect*
    bool installAsked_, restoreAsked_, restartAsked_;

    // What the tick has done.
    int flagWritten_;            // which effect's flag file is on the disk
    int effectRunning_;          // which effect the running worker draws
    bool switching_;             // the worker was stopped for a different effect: restart at once, no retry pause
    pid_t snow_, picture_job_, restart_job_;
    bool pictureRestoring_;
    // The car picture's probation (src/picture_guard.h, 2026-11-30): the picture tool counts this start
    // (--started, first tick) and, after a minute, a healthy start (--healthy). They share picture_job_, so
    // Restart iDrive and Install / Restore wait for them.
    enum { kJobUser, kJobStarted, kJobHealthy };
    int pictureJobKind_;
    bool guardStartDone_, guardHealthyDone_, probationAtStart_, userPictureThisRun_;
    unsigned generation_;        // tick chain id: a second onInit (or onFinalize) retires the old chain
    unsigned snowRetries_;
    uint64_t started_, snowNextTry_;
    char brand_[8];

    // Text shown on the pages, and what was last sent.
    char pictureStatus_[160];
    char restartText_[160];
    int sentChecked_;            // snow tick-box as last sent; -1 = never sent
    int sentRain_;               // rain tick-box as last sent; -1 = never sent
    int sentMeteor_;             // meteor tick-box as last sent; -1 = never sent
    char sentPicture_[160];
    char sentRestart_[160];

    // Full-screen.
    DashCtl dash_;
    bool cdsRegistered_;
    bool dashVisible_, dashFocused_;   // what dash_ has been told
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_;                    // the tile place the knob is on (0-9)
    unsigned pageKnob_[3];             // each view's last knob place (main, car picture, restart)

    typedef bmw::Delegate<bool, const bmw::Parcel&> Handler;

    Page* page(unsigned state) {
        switch (state) {
        case kMainPage: return &main_;
        case kPicturePage: return &picture_;
        case kRestartPage: return &restart_;
        default: return &restartFromPicture_;
        }
    }
    static bool settled(const Page& p, uint64_t now) {
        return p.visible && p.focused && now - p.since >= kSettleMs;
    }

    // ---- handlers: record only ----
    template <unsigned State, unsigned Event> bool onPageEvent(const bmw::Parcel& data) {
        bool on = false;
        if (!data.readBool(on)) return false;
        Page* p = page(State);
        if (Event == kEventVisible) p->visible = on; else p->focused = on;
        p->since = nowMs();
        if (Event == kEventFocus && on) {
            // A page that takes the focus is on screen: its context change is ours, not another screen
            // (car trace 2026-11-27 19:54, MCodes). The ring: where it was on that page (first button the first time).
            dash_.pageSwitched();
            knob_ = pageKnob_[State == kMainPage ? 0 : State == kPicturePage ? 1 : 2];
        }
        dashPages(p->since, on);
        return true;
    }
    // ---- full-screen ----
    bool anyVisible() const { return main_.visible || picture_.visible || restart_.visible || restartFromPicture_.visible; }
    bool anyFocused() const {
        return (main_.visible && main_.focused) || (picture_.visible && picture_.focused) ||
               (restart_.visible && restart_.focused) || (restartFromPicture_.visible && restartFromPicture_.focused);
    }
    // Shown / focused at once; gone only after a moment, so moving between our own pages keeps the picture up.
    // focusIn: called for a page's focus-in event - only then may PDC / another screen be undone.
    void dashPages(uint64_t now, bool focusIn = false) {
        if (!dash_.available()) return;
        if (anyVisible()) {
            noPageSince_ = 0;
            if (!dashVisible_) { dash_.pageShown(); dashVisible_ = true; }
        } else if (dashVisible_) {
            if (!noPageSince_) noPageSince_ = now;
            if (now - noPageSince_ >= kPageGoneMs) { dash_.pageHidden(); dashVisible_ = false; noPageSince_ = 0; }
        }
        if (anyFocused()) {
            noFocusSince_ = 0;
            if (focusIn) dash_.focusBack();   // back after PDC / another screen; nothing on a plain page switch
            dashFocused_ = true;
        } else if (dashFocused_ && anyVisible()) {
            if (!noFocusSince_) noFocusSince_ = now;
            if (now - noFocusSince_ >= kFocusGoneMs) { dash_.focus(false); dashFocused_ = false; noFocusSince_ = 0; }
        }
    }
    // The page on screen: the visible one that has the focus (else any visible one).
    unsigned currentPage() const {
        const struct { const Page* p; unsigned id; } pages[] = {
            {&restart_, kRestartPage}, {&restartFromPicture_, kRestartFromPicturePage}, {&picture_, kPicturePage},
            {&main_, kMainPage}};
        for (unsigned i = 0; i < 4; ++i) if (pages[i].p->visible && pages[i].p->focused) return pages[i].id;
        for (unsigned i = 0; i < 4; ++i) if (pages[i].p->visible) return pages[i].id;
        return kMainPage;
    }
    // Everything the program draws, for the page on screen (sent with every "show"; nothing goes to iDrive).
    void dashValues() {
        const unsigned page = currentPage();
        const unsigned view = page == kMainPage ? 0u : page == kPicturePage ? 1u : 2u;
        const unsigned first[3] = {0u, 5u, 8u}, count[3] = {5u, 3u, 2u};
        for (unsigned v = 0; v < 3; ++v) dash_.image(kFsBgModel0 + v, v == view ? kFsBgImage0 + v : kFsBlank);
        for (unsigned k = 0; k < 10; ++k) {
            const bool here = k >= first[view] && k < first[view] + count[view];
            unsigned picture = kFsBlank;
            if (here) {
                if (k < 3) picture = kFsTileImage0 + 2u * k + (effectWanted_ == static_cast<int>(k) + 1 ? 1u : 0u);
                else picture = kFsTileImage0 + 3u + k;   // 3 -> car picture ... 8 -> back, 9 -> yes
            }
            dash_.image(kFsTileModel0 + k, picture);
            dash_.image(kFsRingModel0 + k, here && k == knob_ ? kFsRingImage[k] : kFsBlank);
        }
        dash_.text(8u, page == kPicturePage ? pictureStatus_ : "");
        dash_.text(6u, view == 2u ? restartText_ : "");
    }
    // The knob landed on tile place K (that button's selectAction): the ring moves there at once (a datagram).
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        // A previewed page's buttons report the knob too (MCodes car trace 2026-11-27 19:54): only the page on
        // screen moves the ring.
        const unsigned page = currentPage();
        const unsigned view = page == kMainPage ? 0u : page == kPicturePage ? 1u : 2u;
        const unsigned first[3] = {0u, 5u, 8u}, count[3] = {5u, 3u, 2u};
        if (K < first[view] || K >= first[view] + count[view]) return true;
        knob_ = K;
        pageKnob_[view] = K;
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
        d.m_exec = &Cds::execImpl<MTools, &MTools::onGear>;
        cdsAddPropertyChangedEventHandler(gear, 0, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onPdc>;
        cdsAddPropertyChangedEventHandler(pdc, 0, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onContext>;
        cdsAddPropertyChangedEventHandler(context, 0, d);
        cdsRegistered_ = true;
        trace_event("MTools", "cds_registered gear pdc graphicalContext");
    }
    void choose(int effect) {    // ticking one effect unticks the other; ticking it again turns it off
        effectWanted_ = effectWanted_ == effect ? kEffectNone : effect;
        snowRetries_ = 0;
        snowNextTry_ = 0;
        if (dash_.available()) { dashValues(); dash_.refresh(); }   // the tile's On / Off at once (a datagram)
    }
    bool onSnow(const bmw::Parcel&) { choose(kEffectSnow); return true; }
    bool onRain(const bmw::Parcel&) { choose(kEffectRain); return true; }
    bool onMeteor(const bmw::Parcel&) { choose(kEffectMeteor); return true; }
    bool onInstall(const bmw::Parcel&) { if (picture_job_ <= 0) installAsked_ = true; return true; }
    bool onRestore(const bmw::Parcel&) { if (picture_job_ <= 0) restoreAsked_ = true; return true; }
    bool onRestart(const bmw::Parcel&) { if (restart_job_ <= 0) restartAsked_ = true; return true; }

    template <unsigned State, unsigned Event> void listen() {
        Handler h;
        h.m_obj = this;
        h.m_exec = &Handler::execImpl<MTools, &MTools::onPageEvent<State, Event> >;
        addHandler(State, Event, h);
    }
    void action(unsigned id, bool (*exec)(void*, const bmw::Parcel&)) {
        Handler h;
        h.m_obj = this;
        h.m_exec = exec;
        addHandler(id, h);
    }

    void scheduleTick() {
        bmw::Parcel data;
        data.writeUInt32(kTickKey);
        data.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, data), dashVisible_ ? kDashTickMs : kTickMs);
    }

    // ---- the tick ----
    void tickSnow(uint64_t now) {
        int code;
        if (effectWanted_ != flagWritten_) {
            for (int e = kEffectSnow; e <= kEffectLast; ++e)
                if (e != effectWanted_) unlink(kEffectFlag[e]);
            if (effectWanted_ != kEffectNone) {
                FILE* f = fopen(kEffectFlag[effectWanted_], "w");
                if (f) { fputs("1\n", f); fclose(f); }
            }
            flagWritten_ = effectWanted_;
        }
        if (snow_ > 0 && mtools_reap(snow_, &code)) {
            snow_ = -1;
            if (effectWanted_ != kEffectNone && !switching_) snowNextTry_ = now + kSnowRetryMs;   // it died: pause
            switching_ = false;
        }
        if (snow_ > 0 && effectWanted_ != effectRunning_) {
            if (effectWanted_ != kEffectNone) switching_ = true;
            kill(snow_, SIGTERM);               // it hides itself and exits; reaped on a later tick
        } else if (effectWanted_ != kEffectNone && snow_ <= 0 && now - started_ >= kSnowStartDelayMs &&
                   now >= snowNextTry_ && snowRetries_ < kSnowMaxRetries) {
            const char* argv[] = {kSnowWorker, "--mode", kEffectMode[effectWanted_], "--flag",
                                  kEffectFlag[effectWanted_], 0};
            snow_ = mtools_spawn(argv, kSnowLog);
            effectRunning_ = effectWanted_;
            ++snowRetries_;
        }
    }

    void tickPicture() {
        int code;
        if (picture_job_ > 0) {
            if (!mtools_reap(picture_job_, &code)) return;
            picture_job_ = -1;
            if (pictureJobKind_ == kJobUser) {
                snprintf(pictureStatus_, sizeof pictureStatus_, "%s", pictureResult(code, pictureRestoring_));
            } else if (pictureJobKind_ == kJobStarted && (code == 20 || code == 21)) {
                snprintf(pictureStatus_, sizeof pictureStatus_, "%s", pictureResult(code, true));
            } else if (pictureJobKind_ == kJobStarted && code != 0) {
                snprintf(pictureStatus_, sizeof pictureStatus_,
                         "Putting the factory picture back after failed iDrive starts did not finish (code %d). "
                         "Choose Restore factory picture.", code);
            }
            return;
        }
        if (!installAsked_ && !restoreAsked_) return;
        if (restart_job_ > 0) {   // iDrive is about to restart: don't start a write it would interrupt
            installAsked_ = restoreAsked_ = false;
            snprintf(pictureStatus_, sizeof pictureStatus_, "%s", "iDrive is restarting. Try again afterwards.");
            return;
        }
        pictureRestoring_ = restoreAsked_;
        pictureJobKind_ = kJobUser;
        userPictureThisRun_ = true;   // this start no longer shows the picture it started with
        const char* argv[] = {kPictureWorker, restoreAsked_ ? "--restore" : "--install", "--brand", brand_, 0};
        installAsked_ = restoreAsked_ = false;
        picture_job_ = mtools_spawn(argv, kPictureLog);
        snprintf(pictureStatus_, sizeof pictureStatus_, "%s",
                 picture_job_ > 0 ? "Working..." : "Could not start the picture tool.");
    }

    // The probation (src/picture_guard.h): count this start on the first tick; after a minute of running, a
    // healthy start. Only when a probation file was there at this start and the picture was not changed since.
    void tickGuard(uint64_t now) {
        if (picture_job_ > 0 || installAsked_ || restoreAsked_) return;
        if (!guardStartDone_) {
            guardStartDone_ = true;
            if (fileExists(kAutoRestored)) {   // put back automatically during an earlier start: say so once
                snprintf(pictureStatus_, sizeof pictureStatus_, "%s", pictureResult(20, true));
                unlink(kAutoRestored);
            }
            if (!fileExists(kProbation)) return;
            probationAtStart_ = true;
            const char* argv[] = {kPictureWorker, "--started", "--brand", brand_, 0};
            pictureJobKind_ = kJobStarted;
            picture_job_ = mtools_spawn(argv, kPictureLog);
            trace_event("MTools", picture_job_ > 0 ? "picture probation start counted" : "picture probation spawn failed");
            return;
        }
        if (probationAtStart_ && !guardHealthyDone_ && !userPictureThisRun_ && now - started_ >= GUARD_HEALTHY_MS) {
            guardHealthyDone_ = true;
            const char* argv[] = {kPictureWorker, "--healthy", "--brand", brand_, 0};
            pictureJobKind_ = kJobHealthy;
            picture_job_ = mtools_spawn(argv, kPictureLog);
            trace_event("MTools", "picture probation healthy start");
        }
    }

    void tickRestart() {
        int code;
        if (restart_job_ > 0) {
            if (!mtools_reap(restart_job_, &code)) return;
            restart_job_ = -1;
            if (code != 0) snprintf(restartText_, sizeof restartText_,
                                    "The restart was not accepted (code %d). iDrive keeps running.", code);
            return;
        }
        if (!restartAsked_) return;
        restartAsked_ = false;
        // Never restart while the picture tool may be writing to the system partition (review 2026-11-27): a
        // restart mid-write could leave /fs/sda0 writable and a half-swapped picture behind.
        if (picture_job_ > 0 || installAsked_ || restoreAsked_) {
            snprintf(restartText_, sizeof restartText_, "%s",
                     "Not now: the car picture is still being written. Try again when the picture page says done.");
            return;
        }
        if (snow_ > 0) kill(snow_, SIGTERM);
        const char* argv[] = {kRestartCommand, "appreset", 0};
        restart_job_ = mtools_spawn(argv, 0);
        snprintf(restartText_, sizeof restartText_, "%s",
                 restart_job_ > 0 ? "Restart requested. iDrive restarts within a few seconds."
                                  : "Could not start the restart command.");
    }

    // At most two model updates, only on a settled page, only when changed.
    void tickScreen(uint64_t now) {
        unsigned budget = 2;
        const int snowOn = effectWanted_ == kEffectSnow ? 1 : 0, rainOn = effectWanted_ == kEffectRain ? 1 : 0;
        const int meteorOn = effectWanted_ == kEffectMeteor ? 1 : 0;
        if (settled(main_, now) && sentChecked_ != snowOn && budget) {
            rescue_write_begin();
            updateModel(kModelSnowChecked, snowOn != 0);
            rescue_write_end();
            sentChecked_ = snowOn;
            --budget;
        }
        if (settled(main_, now) && sentRain_ != rainOn && budget) {
            rescue_write_begin();
            updateModel(kModelRainChecked, rainOn != 0);
            rescue_write_end();
            sentRain_ = rainOn;
            --budget;
        }
        if (settled(main_, now) && sentMeteor_ != meteorOn && budget) {
            rescue_write_begin();
            updateModel(kModelMeteorChecked, meteorOn != 0);
            rescue_write_end();
            sentMeteor_ = meteorOn;
            --budget;
        }
        if (settled(picture_, now) && strcmp(sentPicture_, pictureStatus_) != 0 && budget) {
            rescue_write_begin();
            updateModel(kModelPictureStatus, bmw::BasicString<char>(pictureStatus_));
            rescue_write_end();
            snprintf(sentPicture_, sizeof sentPicture_, "%s", pictureStatus_);
            --budget;
        }
        if ((settled(restart_, now) || settled(restartFromPicture_, now)) &&
            strcmp(sentRestart_, restartText_) != 0 && budget) {
            rescue_write_begin();
            updateModel(kModelRestartText, bmw::BasicString<char>(restartText_));
            rescue_write_end();
            snprintf(sentRestart_, sizeof sentRestart_, "%s", restartText_);
            --budget;
        }
    }

public:
    MTools(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
           bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), effectWanted_(kEffectNone), installAsked_(false),
          restoreAsked_(false), restartAsked_(false), flagWritten_(kEffectNone), effectRunning_(kEffectNone),
          switching_(false), snow_(-1), picture_job_(-1),
          restart_job_(-1), pictureRestoring_(false), pictureJobKind_(kJobUser), guardStartDone_(false),
          guardHealthyDone_(false), probationAtStart_(false), userPictureThisRun_(false), generation_(0), snowRetries_(0), started_(0), snowNextTry_(0),
          sentChecked_(-1), sentRain_(-1), sentMeteor_(-1), cdsRegistered_(false), dashVisible_(false),
          dashFocused_(true), noPageSince_(0), noFocusSince_(0), knob_(0) {
        pageKnob_[0] = 0u;
        pageKnob_[1] = 5u;
        pageKnob_[2] = 8u;   // the restart pages: Back (on the left since 2026-11-30)
        memset(&main_, 0, sizeof main_);
        memset(&picture_, 0, sizeof picture_);
        memset(&restart_, 0, sizeof restart_);
        memset(&restartFromPicture_, 0, sizeof restartFromPicture_);
        brand_[0] = 0;
        sentPicture_[0] = sentRestart_[0] = 0;
        snprintf(pictureStatus_, sizeof pictureStatus_, "%s",
                 "Put mtools-picture.png (378 x 243 pixels, transparent PNG) in the root of a USB stick, "
                 "then choose Install.");
        snprintf(restartText_, sizeof restartText_, "%s", kRestartText);
    }

    virtual ~MTools() {
        rescue_stop();   // joined first: the HMI may unload this .so right after
        dash_.shutdown();
        if (snow_ > 0) kill(snow_, SIGTERM);
    }

    virtual bool onInit() {
        const char* brand = getenv("HMI_BRAND");
        snprintf(brand_, sizeof brand_, "%s", brand && *brand ? brand : "00");
        started_ = nowMs();
        effectWanted_ = flagWritten_ = fileExists(kSnowFlag) ? kEffectSnow
                                     : fileExists(kRainFlag) ? kEffectRain
                                     : fileExists(kMeteorFlag) ? kEffectMeteor : kEffectNone;

        listen<kMainPage, kEventVisible>();       listen<kMainPage, kEventFocus>();
        listen<kPicturePage, kEventVisible>();    listen<kPicturePage, kEventFocus>();
        listen<kRestartPage, kEventVisible>();    listen<kRestartPage, kEventFocus>();
        listen<kRestartFromPicturePage, kEventVisible>(); listen<kRestartFromPicturePage, kEventFocus>();
        action(kActionSnow, &Handler::execImpl<MTools, &MTools::onSnow>);
        action(kActionRain, &Handler::execImpl<MTools, &MTools::onRain>);
        action(kActionMeteor, &Handler::execImpl<MTools, &MTools::onMeteor>);
        action(kActionInstall, &Handler::execImpl<MTools, &MTools::onInstall>);
        action(kActionRestore, &Handler::execImpl<MTools, &MTools::onRestore>);
        action(kActionRestart, &Handler::execImpl<MTools, &MTools::onRestart>);
        // Full-screen knob: each tile button's selectAction (500 + its tile place).
        action(500u, &Handler::execImpl<MTools, &MTools::onKnob<0> >);
        action(501u, &Handler::execImpl<MTools, &MTools::onKnob<1> >);
        action(502u, &Handler::execImpl<MTools, &MTools::onKnob<2> >);
        action(503u, &Handler::execImpl<MTools, &MTools::onKnob<3> >);
        action(504u, &Handler::execImpl<MTools, &MTools::onKnob<4> >);
        action(505u, &Handler::execImpl<MTools, &MTools::onKnob<5> >);
        action(506u, &Handler::execImpl<MTools, &MTools::onKnob<6> >);
        action(507u, &Handler::execImpl<MTools, &MTools::onKnob<7> >);
        action(508u, &Handler::execImpl<MTools, &MTools::onKnob<8> >);
        action(509u, &Handler::execImpl<MTools, &MTools::onKnob<9> >);
        trace_event("MTools", dash_.init(this, kDash) ? "build fullscreen=1" : "build fullscreen=0");
        ++generation_;   // a repeated onInit starts one new tick chain; the old one stops at its next tick
        rescue_start();
        trace_event("MTools", "build rescue=1");
        scheduleTick();
        return true;
    }

    virtual bool onFinalize() {
        ++generation_;   // no more ticks
        rescue_stop();
        dash_.shutdown();
        if (snow_ > 0) kill(snow_, SIGTERM);
        return PluginApp::onFinalize();
    }

    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key != kTickKey) return PluginApp::invokeDataUpdate(key, data);
        unsigned generation = 0;
        // The key is the parcel's first value; the generation follows (the same layout our other apps use).
        if (!data.readUInt32(generation) || generation != generation_) return true;   // a retired chain
        const uint64_t now = nowMs();
        tickSnow(now);
        tickPicture();
        tickGuard(now);
        tickRestart();
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
        // The pages are plain pictures (package/MTools.xml): nothing is written to iDrive, with or without the
        // full-screen program (tickScreen() is the list version's, MTools_list_pages.xml).
        if (dash_.available()) {
            dashValues();
            dash_.tick();
        }
        scheduleTick();
        return true;
    }
};

extern "C" {
PluginAppInfo pluginAppInfo = {1, "MTools", "owner-development", 1, mtools_create<MTools>, mtools_destroy};
}
