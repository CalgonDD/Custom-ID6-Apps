// MTools: "My vehicle -> MTools" with these things:
//   - Snow on screen / Rain on screen / Meteor shower (checkboxes, one at a time; rain and meteors added
//     2026-11-27): run mtools-snow-qnx (--mode snow / rain / meteor), which draws the effect over iDrive, also over
//     the camera picture (owner 2026-11-27). The choice is kept in /var/opt/hmi/data/ID5/MTools-<mode>.on.
//   - Car picture: install mtools-picture.png from a USB stick as the My vehicle picture, or restore the
//     factory one (mtools-picture-qnx does the work).
//   - Restart iDrive: behind a confirmation page, runs the stock /opt/car/bin/OnOffDSICommander appreset.
//   - Accent colour (2026-12-07, design MTOOLS_ACCENT_COLOUR_DESIGN_2026-12-07.md 0.10-0.12, owner-approved pages
//     Previews/MTools_Accent_2026-12-07): page 400 Factory orange + 22 colours + Custom..., page 410 36 hues x 5
//     strengths. One press runs mtools-accent-qnx (--apply RRGGBB / --restore); when it reports done (0, or 17
//     partition still writable) iDrive restarts by itself (the owner: "auto restart"); any other result is shown
//     and nothing restarts. Its probation (--started / --healthy) runs like the car picture's. The accent tool and
//     the picture tool both make /fs/sda0 writable, so only one of them ever runs at a time.
//
//   - iDrive theme (2026-12-16, owner-approved Previews/MTools_Theme_2026-12-16): page 420, BMW / BMW M, done by
//     mtools-theme-qnx (src/theme_tool.c). Colour and theme never touch each other's files.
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
const char kAccentWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-accent-qnx";
const char kAccentLog[] = "/dev/shmem/mtools-accent.log";
const char kAccentColour[] = "/var/opt/hmi/data/ID5/MTools-accent/colour";
const char kAccentProbation[] = "/var/opt/hmi/data/ID5/MTools-accent/probation";
const char kAccentAutoRestored[] = "/var/opt/hmi/data/ID5/MTools-accent/auto-restored";
const char kThemeWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-theme-qnx";
const char kThemeLog[] = "/dev/shmem/mtools-theme.log";
const char kThemeProbation[] = "/var/opt/hmi/data/ID5/MTools-theme/probation";
const char kThemeAutoRestored[] = "/var/opt/hmi/data/ID5/MTools-theme/auto-restored";

const unsigned kTickKey = 0x4D544F4Cu;        // our own data-update key
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kTickMs = 250u;
const unsigned kSettleMs = 1500u;              // after a page appears, before writing to it
const unsigned kSnowStartDelayMs = 20000u;     // after iDrive starts, before snow comes back
const unsigned kSnowRetryMs = 30000u, kSnowLockRetryMs = 1000u;
const unsigned kSnowMaxRetries = 5u;
const unsigned kDashTickMs = 100u;             // full-screen showing: the program hides after 1 s without "show"
const unsigned kPageGoneMs = 200u;             // no MTools page this long: the picture goes (not between our pages)
const unsigned kFocusGoneMs = 200u;            // no MTools page focused this long: it steps aside
const DashConfig kDash = {"MTools", "/var/opt/hmi/data/ID5/Plugins/MTools/dash-screen-qnx",
                          "/var/opt/hmi/data/ID5/Plugins/MTools/MTools_screen.pak", MTOOLS_SCREEN_CONTROL_PORT,
                          MTOOLS_SCREEN_STATUS_PORT, MTOOLS_SCREEN_SURFACE};

// States (pages) and events.
enum { kMainPage = 100u, kPicturePage = 200u, kRestartPage = 300u, kRestartFromPicturePage = 310u, kAccentPage = 400u,
       kCustomPage = 410u, kThemePage = 420u };
// Full-screen views (what dash_screen draws) and knob places (tools/make_mtools_fullscreen.py, mtools_accent_pages.py).
enum { kViewMain, kViewPicture, kViewRestart, kViewColours, kViewCustom, kViewWorking, kViewTheme, kViewThemeWorking, kViews };
enum { kPlaceAccentTile = 10u, kPlaceColour0 = 11u, kPlaceCustomTile = 34u, kPlaceHue0 = 35u, kPlaceStrength0 = 71u,
       kPlaceSet = 76u, kPlaceThemeTile = 77u, kPlaceBmw = 78u, kPlaceM = 79u, kPlaces = 80u };
// The theme in use (src/theme_tool.c, --status / --started).
enum { kThemeUnknown = 0, kThemeBmw = 40, kThemeM = 41, kThemeFactoryM = 42, kThemeOtherVersion = 43 };
template <unsigned K> struct Place {};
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
    case 12: return "Could not read the car model. Nothing changed.";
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
    case 24: return "This car model is not recognised. Nothing changed.";
    case 25: return "iDrive has no car picture for this model. Nothing changed.";
    case 26: return "Car pictures are not supported for this brand. Nothing changed.";
    default: return "The picture tool stopped unexpectedly. Nothing was confirmed.";
    }
}

// src/accent_tool.c's exit codes (0 and 17 restart iDrive instead).
const char* accentResult(int code) {
    switch (code) {
    case 12: return "This iDrive's theme or one of its colour files is not supported. Nothing changed.";
    case 13: return "Could not save the factory colour files first. Nothing changed.";
    case 14: return "The system partition could not be opened for writing. Nothing changed.";
    case 15: return "Writing failed, so every file was put back to factory orange. Restart iDrive.";
    case 16: return "A written file did not check out, so factory orange was put back. Restart iDrive.";
    case 18: return "Some factory files were missing; those were left as they are. Restart iDrive.";
    case 19: return "Writing failed and putting factory orange back failed too. Choose Factory orange.";
    case 22: return "The safety check for the new colour could not be set up. Nothing changed.";
    case 30: return "The colour files on this iDrive are not ones MTools knows. Nothing changed.";
    case 31: return "A recoloured file failed its own check. Nothing changed.";
    default: return "The colour tool stopped unexpectedly. Nothing was confirmed.";
    }
}

// src/theme_tool.c's exit codes (0 and 17 restart iDrive instead).
const char* themeResult(int code) {
    switch (code) {
    case 12: return "This car's brand is not supported. Nothing changed.";
    case 13: return "Could not save the original files first. Nothing changed.";
    case 14: return "The system partition could not be opened for writing. Nothing changed.";
    case 15: return "Writing failed. The theme stays as it was.";
    case 16: return "A written file did not check out. The theme stays as it was.";
    case 18:
    case 30: return "This iDrive version is not one MTools can change. Nothing changed.";
    case 19: return "Writing failed. Don't restart iDrive. Choose BMW here, or uninstall MTools from the laptop.";
    case 22: return "The safety check for the theme could not be set up. Nothing changed.";
    default: return "The theme tool stopped unexpectedly. Choose BMW before you restart iDrive.";
    }
}

unsigned viewOfPage(unsigned page) {
    switch (page) {
    case kMainPage: return kViewMain;
    case kPicturePage: return kViewPicture;
    case kAccentPage: return kViewColours;
    case kCustomPage: return kViewCustom;
    case kThemePage: return kViewTheme;
    default: return kViewRestart;
    }
}

bool placeInView(unsigned k, unsigned view) {
    switch (view) {
    case kViewMain: return k <= 4u || k == kPlaceAccentTile || k == kPlaceThemeTile;
    case kViewPicture: return k >= 5u && k <= 7u;
    case kViewRestart: return k == 8u || k == 9u;
    case kViewColours: return k >= kPlaceColour0 && k <= kPlaceCustomTile;
    case kViewCustom: return k >= kPlaceHue0 && k <= kPlaceSet;
    case kViewTheme: return k == kPlaceBmw || k == kPlaceM;
    default: return false;
    }
}

}  // namespace

class MTools : public bmw::PluginApp {
    struct Page { bool visible, focused; uint64_t since; };
    Page main_, picture_, restart_, restartFromPicture_, accent_, custom_, themePage_;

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
    unsigned knob_;                    // the tile place the knob is on (0-76)
    unsigned pageKnob_[kViews];        // each view's last knob place (main, car picture, restart, colours, custom)

    // Accent colour (src/accent_tool.c). Colour index: 0 Factory orange, then kAccName / kAccHex.
    enum { kAccJobUser, kAccJobStarted, kAccJobHealthy };
    int accentCurrent_;                // the colour the files have (colour file); -1 = a colour not in the list
    char accentCurrentHex_[8];
    bool accentPutBack_;               // put back to factory automatically during a start: the main tile says so
    int accentAsked_;                  // colour index a press asked for, -1 = none
    int accentTarget_;                 // what the running user job sets
    pid_t accent_job_;
    int accentJobKind_;
    bool accentRestartPending_;        // done: restart iDrive as soon as nothing else writes
    bool accentRestarting_;            // the restart in restart_job_ is the accent's
    bool accentShowWorking_;           // the colours / custom page shows the working view (or its result)
    bool accentGuardStartDone_, accentGuardHealthyDone_, accentProbationAtStart_, userAccentThisRun_;
    unsigned selHue_, selStrength_;    // the custom page's choice
    char accentTitle_[80];
    char accentMsg_[128];

    // iDrive theme (src/theme_tool.c).
    enum { kThemeJobUser, kThemeJobStart, kThemeJobOpened };
    int theme_;                        // kTheme*: what the car's files said at this start
    int themeAsked_;                   // a press waiting for the tick: -1 none, 0 BMW, 1 BMW M
    int themeTarget_;
    pid_t theme_job_;
    int themeJobKind_;
    bool themeRestartPending_, themeRestarting_, themeShowWorking_, themePutBack_;
    bool themeStartDone_, themeOpenedDone_, userThemeThisRun_;
    bool themeProbationAtStart_;       // this start tests a new theme: not counted against the colour or the picture
    char themeTitle_[80];
    char themeMsg_[128];

    typedef bmw::Delegate<bool, const bmw::Parcel&> Handler;

    Page* page(unsigned state) {
        switch (state) {
        case kMainPage: return &main_;
        case kPicturePage: return &picture_;
        case kRestartPage: return &restart_;
        case kAccentPage: return &accent_;
        case kCustomPage: return &custom_;
        case kThemePage: return &themePage_;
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
            knob_ = pageKnob_[viewOfPage(State)];
            if (!accentBusy()) accentShowWorking_ = false;   // a shown result goes when its page is left
            if (!themeBusy()) themeShowWorking_ = false;
        }
        dashPages(p->since, on);
        return true;
    }
    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests on
    // the app, so opening it only has to show the picture (2026-12-15, native/src/dash_ctl.h preview()). The tick
    // always runs here, so nothing to start.
    bool onPreview(const bmw::Parcel& data) {
        bool shown = false;
        if (!data.readBool(shown)) return false;
        trace_event("MTools", shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        return true;
    }
    // ---- full-screen ----
    bool anyVisible() const {
        return main_.visible || picture_.visible || restart_.visible || restartFromPicture_.visible || accent_.visible ||
               custom_.visible || themePage_.visible;
    }
    bool anyFocused() const {
        return (main_.visible && main_.focused) || (picture_.visible && picture_.focused) ||
               (restart_.visible && restart_.focused) || (restartFromPicture_.visible && restartFromPicture_.focused) ||
               (accent_.visible && accent_.focused) || (custom_.visible && custom_.focused) ||
               (themePage_.visible && themePage_.focused);
    }
    // Shown / focused at once; gone only after a moment, so moving between our own pages keeps the picture up.
    // focusIn: called for a page's focus-in event - only then may PDC / another screen be undone.
    void dashPages(uint64_t now, bool focusIn = false) {
        if (!dash_.available()) return;
        if (anyVisible()) {
            noPageSince_ = 0;
            if (!dashVisible_) {
                dash_.pageShown();
                dashVisible_ = true;
                ++generation_;   // opened: a new tick chain from now, so the full-screen program starts at once (2026-12-13)
                scheduleTick(0u);
            }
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
            {&restart_, kRestartPage}, {&restartFromPicture_, kRestartFromPicturePage}, {&custom_, kCustomPage},
            {&accent_, kAccentPage}, {&themePage_, kThemePage}, {&picture_, kPicturePage}, {&main_, kMainPage}};
        const unsigned n = sizeof pages / sizeof pages[0];
        for (unsigned i = 0; i < n; ++i) if (pages[i].p->visible && pages[i].p->focused) return pages[i].id;
        for (unsigned i = 0; i < n; ++i) if (pages[i].p->visible) return pages[i].id;
        return kMainPage;
    }
    unsigned customIndex() const { return kAccCustom0 + selHue_ * kAccStrengths + selStrength_; }
    // The accent's own work is on: asked, running, or its restart is next / under way.
    bool accentBusy() const {
        return accentAsked_ >= 0 || (accent_job_ > 0 && accentJobKind_ == kAccJobUser) || accentRestartPending_ ||
               (accentRestarting_ && restart_job_ > 0);
    }
    bool themeBusy() const {
        return themeAsked_ >= 0 || (theme_job_ > 0 && themeJobKind_ == kThemeJobUser) || themeRestartPending_ ||
               (themeRestarting_ && restart_job_ > 0);
    }
    // Everything the program draws, for the page on screen (sent with every "show"; nothing goes to iDrive).
    void dashValues() {
        const unsigned page = currentPage();
        unsigned view = viewOfPage(page);
        if ((view == kViewColours || view == kViewCustom) && accentShowWorking_) view = kViewWorking;
        if (view == kViewTheme && themeShowWorking_) view = kViewThemeWorking;
        for (unsigned v = 0; v < 3; ++v) dash_.image(kFsBgModel0 + v, v == view ? kFsBgImage0 + v : kFsBlank);
        for (unsigned v = 0; v < 3; ++v)
            dash_.image(kAccBgModel0 + v, view == kViewColours + v ? kAccBgImage0 + v : kFsBlank);
        for (unsigned k = 0; k < 10; ++k) {
            const bool here = placeInView(k, view);
            unsigned picture = kFsBlank;
            if (here) {
                if (k < 3) picture = kFsTileImage0 + 2u * k + (effectWanted_ == static_cast<int>(k) + 1 ? 1u : 0u);
                else picture = kFsTileImage0 + 3u + k;   // 3 -> car picture ... 9 -> back
            }
            dash_.image(kFsTileModel0 + k, picture);
            dash_.image(kFsRingModel0 + k, here && k == knob_ ? kFsRingImage[k] : kFsBlank);
        }
        dash_.text(8u, page == kPicturePage ? pictureStatus_ : "");
        dash_.text(6u, view == kViewRestart ? restartText_ : "");

        // the main page's Accent colour tile: the colour the files have now
        const bool main = view == kViewMain, known = accentCurrent_ >= 0;
        dash_.image(kAccTileModel, main ? kAccTileImage : kFsBlank);
        dash_.image(kAccRingModel, main && knob_ == kPlaceAccentTile ? kAccTileRing : kFsBlank);
        dash_.image(kAccMainBar[0], main && known ? kAccMainEdge0 + accentCurrent_ : kFsBlank);
        dash_.image(kAccMainBar[1], main && known ? kAccMainBody0 + accentCurrent_ : kFsBlank);
        char name[40];
        if (accentPutBack_ && accentCurrent_ == 0) snprintf(name, sizeof name, "%s", "Factory orange (put back)");
        else if (known) snprintf(name, sizeof name, "%s", kAccName[accentCurrent_]);
        else snprintf(name, sizeof name, "#%s", accentCurrentHex_);
        dash_.text(kAccTextName, main ? name : "");

        // the colours page: the colour in use has its frame and tick (a custom one: Custom...)
        const unsigned active = !known ? kPlaceCustomTile - kPlaceColour0
                              : static_cast<unsigned>(accentCurrent_) < kAccCustom0 ? static_cast<unsigned>(accentCurrent_)
                              : kPlaceCustomTile - kPlaceColour0;
        for (unsigned k = 0; k < 24u; ++k) {
            const bool colours = view == kViewColours;
            dash_.image(kAccColourOverlay0 + k, colours && k == active ? kAccActive0 + k : kFsBlank);
            dash_.image(kAccColourRing0 + k, colours && knob_ == kPlaceColour0 + k ? kAccColourRing : kFsBlank);
        }

        // the custom page: the chosen hue and strength (white frame), the knob ring, the strength bars and preview
        const bool custom = view == kViewCustom;
        for (unsigned k = 0; k < kAccHues; ++k) {
            const bool ring = custom && knob_ == kPlaceHue0 + k, sel = custom && k == selHue_;
            dash_.image(kAccHueOverlay0 + k, ring && sel ? kAccHueBoth : ring ? kAccHueRing : sel ? kAccHueSel : kFsBlank);
        }
        for (unsigned s = 0; s < kAccStrengths; ++s) {
            const bool ring = custom && knob_ == kPlaceStrength0 + s, sel = custom && s == selStrength_;
            dash_.image(kAccStrengthBar0 + s, custom ? kAccStrengthBarImage0 + selHue_ * kAccStrengths + s : kFsBlank);
            dash_.image(kAccStrengthOverlay0 + s, ring && sel ? kAccStrBoth : ring ? kAccStrRing : sel ? kAccStrSel : kFsBlank);
        }
        dash_.image(kAccSetRing, custom && knob_ == kPlaceSet ? kAccSetRingImage : kFsBlank);
        const unsigned chosen = customIndex();
        dash_.image(kAccPreviewBar[0], custom ? kAccPreviewEdge0 + chosen : kFsBlank);
        dash_.image(kAccPreviewBar[1], custom ? kAccPreviewBody0 + chosen : kFsBlank);
        char hex[48];
        snprintf(hex, sizeof hex, "#%s  - outline %s", kAccHex[chosen], kAccExact[chosen] ? "exact" : "close match");
        dash_.text(kAccTextPreviewLabel, custom ? "ConnectedDrive Store" : "");
        dash_.text(kAccTextHex, custom ? hex : "");

        // the working view (and its result when it did not work)
        const bool working = view == kViewWorking;
        const bool themeWorking = view == kViewThemeWorking;
        const int bar = working ? accentTarget_ : themeWorking ? accentCurrent_ : -1;
        dash_.image(kAccWorkingBar[0], bar >= 0 ? kAccPreviewEdge0 + bar : kFsBlank);
        dash_.image(kAccWorkingBar[1], bar >= 0 ? kAccPreviewBody0 + bar : kFsBlank);
        dash_.text(kAccTextWorkTitle, working ? accentTitle_ : themeWorking ? themeTitle_ : "");
        dash_.text(kAccTextWorkMsg, working ? accentMsg_ : themeWorking ? themeMsg_ : "");

        // the iDrive theme: the main page's tile and the theme page
        const bool themes = view == kViewTheme, isM = theme_ == kThemeM || theme_ == kThemeFactoryM;
        const bool can = theme_ == kThemeBmw || theme_ == kThemeM;
        dash_.image(kThemeBgModel0, themes ? kThemeBgImage0 : kFsBlank);
        dash_.image(kThemeBgModel0 + 1u, themeWorking ? kThemeBgImage0 + 1u : kFsBlank);
        dash_.image(kThemeTileModel, main ? kThemeTileImage : kFsBlank);
        dash_.image(kThemeTileRing, main && knob_ == kPlaceThemeTile ? kAccTileRing : kFsBlank);
        dash_.image(kThemeTick0, themes && theme_ == kThemeBmw ? kThemeTickImage : kFsBlank);
        dash_.image(kThemeTick0 + 1u, themes && isM ? kThemeTickImage : kFsBlank);
        for (unsigned k = 0; k < 2u; ++k)
            dash_.image(kThemeRing0 + k, themes && knob_ == kPlaceBmw + k ? kThemeRingImage : kFsBlank);
        dash_.image(kThemeBar[0], themes && known ? kAccMainEdge0 + accentCurrent_ : kFsBlank);
        dash_.image(kThemeBar[1], themes && known ? kAccMainBody0 + accentCurrent_ : kFsBlank);
        dash_.text(kThemeTextName, !main ? "" : isM ? "BMW M" : theme_ != kThemeBmw ? "not available"
                                   : themePutBack_ ? "BMW (put back)" : "BMW");
        char kept[64];
        snprintf(kept, sizeof kept, "%s - kept in both themes", name);
        dash_.text(kThemeTextColour, themes ? kept : "");
        dash_.text(kThemeTextLine0, !themes ? ""
                   : can ? "Press the knob on a theme: MTools sets it and restarts iDrive by itself."
                   : theme_ == kThemeFactoryM ? "Your car already has the BMW M theme, so there is nothing to change here."
                   : "MTools can't change the theme on this iDrive version yet.");
        dash_.text(kThemeTextLine0 + 1u, themes && can
                   ? "After choosing BMW M, open MTools once to keep it. Otherwise the normal theme comes back by itself." : "");
        dash_.text(kThemeTextLine0 + 2u, themes && can
                   ? "Your car's coding is not changed. Choose BMW to go back at any time." : "");
    }
    // The knob landed on tile place K (that button's selectAction): the ring moves there at once (a datagram).
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        // A previewed page's buttons report the knob too (MCodes car trace 2026-11-27 19:54): only the page on
        // screen moves the ring.
        const unsigned view = viewOfPage(currentPage());
        if (!placeInView(K, view)) return true;
        knob_ = K;
        pageKnob_[view] = K;
        if (accentShowWorking_ && !accentBusy()) accentShowWorking_ = false;   // a result goes when the knob moves
        if (themeShowWorking_ && !themeBusy()) themeShowWorking_ = false;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    // A press on knob place K of the accent pages (raAction 600 + K).
    template <unsigned K> bool onPress(const bmw::Parcel&) {
        if (K >= kPlaceColour0 && K < kPlaceCustomTile) askAccent(static_cast<int>(K - kPlaceColour0));
        else if (K >= kPlaceHue0 && K < kPlaceStrength0) selHue_ = K - kPlaceHue0;
        else if (K >= kPlaceStrength0 && K < kPlaceSet) selStrength_ = K - kPlaceStrength0;
        else if (K == kPlaceSet) askAccent(static_cast<int>(customIndex()));
        else if (K == kPlaceBmw || K == kPlaceM) askTheme(K == kPlaceM ? 1 : 0);
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    // Every knob place's selectAction (500 + K) and the accent pages' presses (600 + K; 10, 34 and 77 open pages).
    template <unsigned K> void addPlaces(Place<K>) {
        action(500u + K, &Handler::execImpl<MTools, &MTools::onKnob<K> >);
        if (K >= kPlaceColour0 && K != kPlaceCustomTile && K != kPlaceThemeTile) action(600u + K, &Handler::execImpl<MTools, &MTools::onPress<K> >);
        addPlaces(Place<K + 1>());
    }
    void addPlaces(Place<kPlaces>) {}
    // A colour was pressed: record it (the tick runs the tool). Shown at once on the working view.
    void askAccent(int index) {
        if (accentBusy() || themeBusy() || index < 0 || index >= static_cast<int>(kAccColours)) return;
        accentTarget_ = index;
        accentShowWorking_ = true;
        // a colour again (issue 42): the tool looks, as an update may have added files still in factory colours
        if (index == accentCurrent_ && index == 0) {
            snprintf(accentTitle_, sizeof accentTitle_, "%s is already set", kAccName[index]);
            snprintf(accentMsg_, sizeof accentMsg_, "%s", "Nothing to change. Turn the knob to choose another colour.");
            return;
        }
        accentAsked_ = index;
        snprintf(accentTitle_, sizeof accentTitle_, "Setting %s...", kAccName[index]);
        snprintf(accentMsg_, sizeof accentMsg_, "%s", "iDrive restarts by itself in a few seconds.");
    }
    // A theme was pressed: as a colour (the tick runs the tool).
    const char* themeName() const { return themeTarget_ == 1 ? "BMW M" : "BMW"; }
    void askTheme(int m) {
        if (themeBusy() || accentBusy() || (theme_ != kThemeBmw && theme_ != kThemeM)) return;
        themeAsked_ = themeTarget_ = m;
        themeShowWorking_ = true;
        snprintf(themeTitle_, sizeof themeTitle_, "Setting %s...", themeName());
        snprintf(themeMsg_, sizeof themeMsg_, "%s", "iDrive restarts by itself in a few seconds.");
    }
    // Car data for full-screen's step-aside rules (as MTemps; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    // Issue 84: iDrive's own unit choices, logged as iDrive sends them so the apps can follow them once the format is known.
    bool onUnits(const bmw::BasicString<unsigned short>& value) {
        char t[200], line[230];
        dash_narrow(value, t, sizeof t);
        snprintf(line, sizeof line, "cds vehicle.units='%s'", t);
        trace_event("MTools", line);
        return true;
    }
    // Issue 82: whether iDrive reports the knob's left / right push here; the first 60 changes go to the log.
    bool onIDrive(const bmw::BasicString<unsigned short>& value) {
        static unsigned lines = 0;
        char t[200], line[230];
        if (lines >= 60u) return true;
        ++lines;
        dash_narrow(value, t, sizeof t);
        snprintf(line, sizeof line, "cds hmi.iDrive='%s'", t);
        trace_event("MTools", line);
        return true;
    }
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
        bmw::BasicString<char> units("vehicle.units");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onUnits>;
        cdsAddPropertyChangedEventHandler(units, 0, d);
        bmw::BasicString<char> idrive("hmi.iDrive");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onIDrive>;
        cdsAddPropertyChangedEventHandler(idrive, 0, d);
        cdsRegistered_ = true;
        trace_event("MTools", "cds_registered gear pdc graphicalContext units iDrive");
    }
    void choose(int effect) {    // ticking one effect unticks the other; ticking it again turns it off
        effectWanted_ = effectWanted_ == effect ? kEffectNone : effect;
        {   // issue 83: an effect that sometimes does not start - the pull shows what was pressed and what ran
            char line[64];
            snprintf(line, sizeof line, "effect pressed %s: now %s (running %s)", kEffectMode[effect],
                     effectWanted_ ? kEffectMode[effectWanted_] : "none", snow_ > 0 ? kEffectMode[effectRunning_] : "none");
            trace_event("MTools", line);
        }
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

    void scheduleTick(int delay = -1) {
        bmw::Parcel data;
        data.writeUInt32(kTickKey);
        data.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, data), delay >= 0 ? static_cast<unsigned>(delay) : dashVisible_ ? kDashTickMs : kTickMs);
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
            {   // issue 83: 3 = another effect program still running, 4/5 = libraries or screen not ready
                char line[64];
                snprintf(line, sizeof line, "effect %s exit %d%s", kEffectMode[effectRunning_], code,
                         switching_ ? " (switching)" : code == 3 ? " (lock busy, retry in 1 s)"
                         : effectWanted_ ? " (retry in 30 s)" : "");
                trace_event("MTools", line);
            }
            // 3: the program it replaced had not let go of the one-copy lock yet (car 2026-12-19: a switch then
            // stopped all effects for 30 s). Not a crash: try again shortly.
            if (effectWanted_ != kEffectNone && !switching_)
                snowNextTry_ = now + (code == 3 ? kSnowLockRetryMs : kSnowRetryMs);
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
            if (snow_ <= 0) trace_event("MTools", "effect program did not start");
            ++snowRetries_;
        }
    }

    void tickPicture() {
        int code;
        if (picture_job_ > 0) {
            if (!mtools_reap(picture_job_, &code)) return;
            picture_job_ = -1;
            {   // the result in the shared trace, so a pull shows why a picture didn't change (issue 29)
                char line[48];
                snprintf(line, sizeof line, "picture %s exit %d",
                         pictureJobKind_ == kJobStarted ? "started" : pictureJobKind_ == kJobHealthy ? "healthy"
                         : pictureRestoring_ ? "restore" : "install", code);
                trace_event("MTools", line);
            }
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
        if (accent_job_ > 0 || theme_job_ > 0) return;   // another tool has /fs/sda0: start after it (a waiting colour waits for us)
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
        if (picture_job_ > 0 || installAsked_ || restoreAsked_ || accent_job_ > 0 || accentAsked_ >= 0 ||
            theme_job_ > 0 || themeAsked_ >= 0) return;
        if (!guardStartDone_) {
            guardStartDone_ = true;
            if (fileExists(kAutoRestored)) {   // put back automatically during an earlier start: say so once
                snprintf(pictureStatus_, sizeof pictureStatus_, "%s", pictureResult(20, true));
                unlink(kAutoRestored);
            }
            if (!fileExists(kProbation) || themeProbationAtStart_) return;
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

    // The colour the files have now (the accent tool writes "factory" or RRGGBB after each change).
    void readAccentColour() {
        char line[32] = "";
        FILE* f = fopen(kAccentColour, "r");
        if (f) {
            if (!fgets(line, sizeof line, f)) line[0] = 0;
            fclose(f);
        }
        line[strcspn(line, "\r\n")] = 0;
        accentCurrentHex_[0] = 0;
        if (!line[0] || !strcmp(line, "factory")) { accentCurrent_ = 0; return; }
        snprintf(accentCurrentHex_, sizeof accentCurrentHex_, "%s", line);
        for (unsigned i = 0; accentCurrentHex_[i]; ++i)
            if (accentCurrentHex_[i] >= 'a' && accentCurrentHex_[i] <= 'f') accentCurrentHex_[i] -= 'a' - 'A';
        accentCurrent_ = -1;
        for (unsigned i = 1; i < kAccColours; ++i)
            if (!strcmp(kAccHex[i], accentCurrentHex_)) { accentCurrent_ = static_cast<int>(i); return; }
    }

    // The accent tool: a pressed colour, the probation (as the car picture's), and the restart after a change.
    // Never at the same time as the picture tool (both make /fs/sda0 writable).
    void tickAccent(uint64_t now) {
        int code;
        if (accent_job_ > 0) {
            if (!mtools_reap(accent_job_, &code)) return;
            accent_job_ = -1;
            readAccentColour();
            if (accentJobKind_ == kAccJobUser) {
                if (code == 0 || code == 17) {
                    accentPutBack_ = false;
                    accentRestartPending_ = true;   // the owner: iDrive restarts by itself after a colour is set
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", "Done. iDrive restarts now.");
                } else if (code == 4) {
                    snprintf(accentTitle_, sizeof accentTitle_, "%s is already set", kAccName[accentTarget_]);
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", "Nothing to change. Turn the knob to choose another colour.");
                } else {
                    snprintf(accentTitle_, sizeof accentTitle_, "%s was not set", kAccName[accentTarget_]);
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", accentResult(code));
                }
                trace_event("MTools", code == 0 || code == 17 ? "accent set" : "accent not set");
            } else if (accentJobKind_ == kAccJobStarted && (code == 20 || code == 21)) {
                accentPutBack_ = true;
                trace_event("MTools", "accent put back to factory after failed starts");
            }
            return;
        }
        if (accentRestartPending_) {
            if (picture_job_ > 0 || installAsked_ || restoreAsked_) return;   // after the picture tool
            accentRestartPending_ = false;
            accentRestarting_ = true;
            restartAsked_ = true;   // tickRestart() runs the stock restart next
            return;
        }
        if (picture_job_ > 0 || installAsked_ || restoreAsked_ || theme_job_ > 0) return;   // another tool has /fs/sda0
        if (accentAsked_ >= 0) {
            const int index = accentAsked_;
            accentAsked_ = -1;
            if (restart_job_ > 0) {
                snprintf(accentTitle_, sizeof accentTitle_, "%s was not set", kAccName[index]);
                snprintf(accentMsg_, sizeof accentMsg_, "%s", "iDrive is restarting. Try again afterwards.");
                return;
            }
            userAccentThisRun_ = true;
            accentJobKind_ = kAccJobUser;
            const char* apply[] = {kAccentWorker, "--apply", kAccHex[index], "--brand", brand_, 0};
            const char* restore[] = {kAccentWorker, "--restore", "--brand", brand_, 0};
            accent_job_ = mtools_spawn(index == 0 ? restore : apply, kAccentLog);
            if (accent_job_ <= 0) {
                snprintf(accentTitle_, sizeof accentTitle_, "%s was not set", kAccName[index]);
                snprintf(accentMsg_, sizeof accentMsg_, "%s", "Could not start the colour tool. Nothing changed.");
            }
            return;
        }
        if (!accentGuardStartDone_) {
            accentGuardStartDone_ = true;
            if (fileExists(kAccentAutoRestored)) { accentPutBack_ = true; unlink(kAccentAutoRestored); }
            if (!fileExists(kAccentProbation) || themeProbationAtStart_) return;
            accentProbationAtStart_ = true;
            const char* argv[] = {kAccentWorker, "--started", "--brand", brand_, 0};
            accentJobKind_ = kAccJobStarted;
            accent_job_ = mtools_spawn(argv, kAccentLog);
            trace_event("MTools", accent_job_ > 0 ? "accent probation start counted" : "accent probation spawn failed");
            return;
        }
        // healthy after a minute, or once MTools is opened: a working screen, not a failed start (quick restarts from MTools)
        if (accentProbationAtStart_ && !accentGuardHealthyDone_ && !userAccentThisRun_ &&
            (now - started_ >= GUARD_HEALTHY_MS || anyVisible())) {
            accentGuardHealthyDone_ = true;
            const char* argv[] = {kAccentWorker, "--healthy", "--brand", brand_, 0};
            accentJobKind_ = kAccJobHealthy;
            accent_job_ = mtools_spawn(argv, kAccentLog);
            trace_event("MTools", "accent probation healthy start");
        }
    }

    // The theme tool: which theme is on (at each start), a pressed theme, its probation, and the restart after a change.
    // One tool at a time, as tickAccent(). Opening MTools ends the probation: with a blank screen nobody can do that.
    void tickTheme() {
        int code;
        if (theme_job_ > 0) {
            if (!mtools_reap(theme_job_, &code)) return;
            theme_job_ = -1;
            {
                char line[48];
                snprintf(line, sizeof line, "theme %s exit %d", themeJobKind_ == kThemeJobStart ? "start"
                         : themeJobKind_ == kThemeJobOpened ? "opened" : themeTarget_ == 1 ? "on" : "off", code);
                trace_event("MTools", line);
            }
            if (themeJobKind_ == kThemeJobStart) {
                if (code >= kThemeBmw && code <= kThemeOtherVersion) theme_ = code;
                else if (code == 20 || code == 21) { theme_ = kThemeBmw; themeRestartPending_ = true; }   // put back: show it now
                else if (code > 0) theme_ = kThemeM;   // putting back failed: still on; tried again at the next start
            } else if (themeJobKind_ == kThemeJobUser) {
                if (code == 0 || code == 17) {
                    themeRestartPending_ = true;
                    snprintf(themeMsg_, sizeof themeMsg_, "%s", themeTarget_ == 1
                             ? "Done. iDrive restarts now. Open MTools once afterwards to keep this theme."
                             : "Done. iDrive restarts now.");
                } else {
                    snprintf(themeTitle_, sizeof themeTitle_, "%s %s", themeName(), code == 4 ? "is already set" : "was not set");
                    snprintf(themeMsg_, sizeof themeMsg_, "%s", code == 4 ? "Nothing to change." : themeResult(code));
                }
            }
            return;
        }
        if (picture_job_ > 0 || installAsked_ || restoreAsked_ || accent_job_ > 0 || accentAsked_ >= 0 ||
            accentRestartPending_) return;
        if (themeRestartPending_) {
            themeRestartPending_ = false;
            themeRestarting_ = true;
            restartAsked_ = true;   // tickRestart() runs the stock restart next
            return;
        }
        if (restart_job_ > 0) {
            if (themeAsked_ < 0) return;
            themeAsked_ = -1;
            snprintf(themeTitle_, sizeof themeTitle_, "%s was not set", themeName());
            snprintf(themeMsg_, sizeof themeMsg_, "%s", "iDrive is restarting. Try again afterwards.");
            return;
        }
        const char* mode = 0;
        if (!themeStartDone_) {
            themeStartDone_ = true;
            if (fileExists(kThemeAutoRestored)) { themePutBack_ = true; unlink(kThemeAutoRestored); }
            mode = fileExists(kThemeProbation) ? "--started" : "--status";
            themeJobKind_ = kThemeJobStart;
        } else if (themeAsked_ >= 0) {
            mode = themeAsked_ == 1 ? "--on" : "--off";
            themeAsked_ = -1;
            userThemeThisRun_ = true;
            themeJobKind_ = kThemeJobUser;
        } else if (!themeOpenedDone_ && !userThemeThisRun_ && anyVisible()) {
            themeOpenedDone_ = true;
            if (!fileExists(kThemeProbation)) return;
            mode = "--opened";
            themeJobKind_ = kThemeJobOpened;
        }
        if (!mode) return;
        const char* argv[] = {kThemeWorker, mode, "--brand", brand_, 0};
        theme_job_ = mtools_spawn(argv, kThemeLog);
        if (theme_job_ <= 0 && themeJobKind_ == kThemeJobUser) {
            snprintf(themeTitle_, sizeof themeTitle_, "%s was not set", themeName());
            snprintf(themeMsg_, sizeof themeMsg_, "%s", "Could not start the theme tool. Nothing changed.");
        }
    }

    void tickRestart() {
        int code;
        if (restart_job_ > 0) {
            if (!mtools_reap(restart_job_, &code)) return;
            restart_job_ = -1;
            if (code != 0) snprintf(restartText_, sizeof restartText_,
                                    "The restart was not accepted (code %d). iDrive keeps running.", code);
            if (code != 0 && accentRestarting_) {
                snprintf(accentTitle_, sizeof accentTitle_, "%s is set", kAccName[accentTarget_]);
                snprintf(accentMsg_, sizeof accentMsg_,
                         "The restart was not accepted (code %d). Choose Restart iDrive to see it.", code);
            }
            accentRestarting_ = false;
            if (code != 0 && themeRestarting_) {
                snprintf(themeTitle_, sizeof themeTitle_, "%s is set", themeName());
                snprintf(themeMsg_, sizeof themeMsg_,
                         "The restart was not accepted (code %d). Choose Restart iDrive to see it.", code);
            }
            themeRestarting_ = false;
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
        if (accent_job_ > 0 || accentAsked_ >= 0) {   // the same for the accent colour files
            snprintf(restartText_, sizeof restartText_, "%s",
                     "Not now: the accent colour is still being written. Try again in a moment.");
            return;
        }
        if (theme_job_ > 0 || themeAsked_ >= 0) {   // and for the theme's
            snprintf(restartText_, sizeof restartText_, "%s",
                     "Not now: the iDrive theme is still being written. Try again in a moment.");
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
          dashFocused_(true), noPageSince_(0), noFocusSince_(0), knob_(0), accentCurrent_(0), accentPutBack_(false),
          accentAsked_(-1), accentTarget_(-1), accent_job_(-1), accentJobKind_(kAccJobUser), accentRestartPending_(false),
          accentRestarting_(false), accentShowWorking_(false), accentGuardStartDone_(false),
          accentGuardHealthyDone_(false), accentProbationAtStart_(false), userAccentThisRun_(false), selHue_(0),
          selStrength_(kAccStrengths - 1u), theme_(kThemeUnknown), themeAsked_(-1), themeTarget_(0), theme_job_(-1),
          themeJobKind_(kThemeJobStart), themeRestartPending_(false), themeRestarting_(false), themeShowWorking_(false),
          themePutBack_(false), themeStartDone_(false), themeOpenedDone_(false), userThemeThisRun_(false), themeProbationAtStart_(false) {
        memset(pageKnob_, 0, sizeof pageKnob_);
        pageKnob_[kViewMain] = 0u;
        pageKnob_[kViewPicture] = 5u;
        pageKnob_[kViewRestart] = 8u;   // the restart pages: Back (on the left since 2026-11-30)
        pageKnob_[kViewColours] = kPlaceColour0;
        pageKnob_[kViewCustom] = kPlaceHue0;
        pageKnob_[kViewTheme] = kPlaceBmw;
        memset(&main_, 0, sizeof main_);
        memset(&picture_, 0, sizeof picture_);
        memset(&restart_, 0, sizeof restart_);
        memset(&restartFromPicture_, 0, sizeof restartFromPicture_);
        memset(&accent_, 0, sizeof accent_);
        memset(&custom_, 0, sizeof custom_);
        memset(&themePage_, 0, sizeof themePage_);
        accentCurrentHex_[0] = accentTitle_[0] = accentMsg_[0] = themeTitle_[0] = themeMsg_[0] = 0;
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
        listen<kAccentPage, kEventVisible>();     listen<kAccentPage, kEventFocus>();
        listen<kCustomPage, kEventVisible>();     listen<kCustomPage, kEventFocus>();
        listen<kThemePage, kEventVisible>();      listen<kThemePage, kEventFocus>();
        {
            Handler h;
            h.m_obj = this;
            h.m_exec = &Handler::execImpl<MTools, &MTools::onPreview>;
            addHandler(196u, kEventVisible, h);
        }
        themeProbationAtStart_ = fileExists(kThemeProbation);
        // The accent colour in use: the custom page starts with its hue and strength chosen. The knob starts on each
        // page's first tile, whatever is chosen (emulator 2026-12-16): the ring must not be drawn anywhere else.
        readAccentColour();
        if (accentCurrent_ >= static_cast<int>(kAccCustom0)) {
            selHue_ = (static_cast<unsigned>(accentCurrent_) - kAccCustom0) / kAccStrengths;
            selStrength_ = (static_cast<unsigned>(accentCurrent_) - kAccCustom0) % kAccStrengths;
        }
        action(kActionSnow, &Handler::execImpl<MTools, &MTools::onSnow>);
        action(kActionRain, &Handler::execImpl<MTools, &MTools::onRain>);
        action(kActionMeteor, &Handler::execImpl<MTools, &MTools::onMeteor>);
        action(kActionInstall, &Handler::execImpl<MTools, &MTools::onInstall>);
        action(kActionRestore, &Handler::execImpl<MTools, &MTools::onRestore>);
        action(kActionRestart, &Handler::execImpl<MTools, &MTools::onRestart>);
        // Full-screen knob: each tile button's selectAction (500 + its tile place); the accent pages' presses.
        addPlaces(Place<0>());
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
        tickAccent(now);
        tickTheme();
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
