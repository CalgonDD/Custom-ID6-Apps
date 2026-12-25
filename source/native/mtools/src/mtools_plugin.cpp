// MTools: "My vehicle -> MTools" with these things:
//   - Effects (2026-12-18, docs/superpowers/specs/2026-12-18-mtools-effects-design.md): the main page's Effects tile
//     opens page 430: Off + 14 screen effects (one at a time) and Light / Medium / Heavy. mtools-snow-qnx (--mode
//     <name> --level light|medium|heavy) draws the effect over iDrive, also over the camera picture (owner
//     2026-11-27). The choice is kept in /var/opt/hmi/data/ID5/MTools-<mode>.on, the level in MTools-effect-level.
//   - Car picture: install mtools-picture.png from a USB stick as the My vehicle picture, or restore the
//     factory one (mtools-picture-qnx does the work).
//   - Restart iDrive: behind a confirmation page, runs the stock /opt/car/bin/OnOffDSICommander appreset.
//   - Accent colour (2026-12-07, design MTOOLS_ACCENT_COLOUR_DESIGN_2026-12-07.md 0.10-0.12, owner-approved pages
//     Previews/MTools_Accent_2026-12-07): page 400 Factory colour + 22 colours + Custom..., page 410 36 hues x 5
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
#include "cds_subscribe.h"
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
#include "lang.h"   // N_() in the generated tables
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
const char kFlagPrefix[] = "/var/opt/hmi/data/ID5/MTools-";   // + <mode>.on
const char kLevelFile[] = "/var/opt/hmi/data/ID5/MTools-effect-level";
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
const unsigned kSnowStartDelayMs = 20000u;     // after iDrive starts, before snow comes back
const unsigned kSnowRetryMs = 30000u, kSnowLockRetryMs = 1000u;
const unsigned kSnowMaxRetries = 5u;
const unsigned kDashTickMs = 100u;             // full-screen showing: the program hides after 1 s without "show"
const unsigned kPageGoneMs = 200u;             // no MTools page this long: the picture goes (not between our pages)
const unsigned kThemeLongMs = 300000u, kThemeUsedMinutes = 2u;   // a new theme's trial: a long start, one in use
const unsigned kFocusGoneMs = 200u;            // no MTools page focused this long: it steps aside
const DashConfig kDash = {"MTools", "/var/opt/hmi/data/ID5/Plugins/MTools/dash-screen-qnx",
                          "/var/opt/hmi/data/ID5/Plugins/MTools/MTools_screen.pak", MTOOLS_SCREEN_CONTROL_PORT,
                          MTOOLS_SCREEN_STATUS_PORT, MTOOLS_SCREEN_SURFACE};

// States (pages) and events.
enum { kMainPage = 100u, kPicturePage = 200u, kRestartPage = 300u, kRestartFromPicturePage = 310u, kAccentPage = 400u,
       kCustomPage = 410u, kThemePage = 420u, kEffectsPage = 430u };
// Full-screen views (what dash_screen draws) and knob places (tools/make_mtools_fullscreen.py, mtools_accent_pages.py).
enum { kViewMain, kViewPicture, kViewRestart, kViewColours, kViewCustom, kViewWorking, kViewTheme, kViewThemeWorking,
       kViewEffects, kViews };
enum { kPlaceAccentTile = 10u, kPlaceColour0 = 11u, kPlaceCustomTile = 34u, kPlaceHue0 = 35u, kPlaceStrength0 = 71u,
       kPlaceSet = 76u, kPlaceThemeTile = 77u, kPlaceBmw = 78u, kPlaceM = 79u, kPlaceEffect0 = 80u, kPlaceLevel0 = 95u,
       kPlaces = 98u };
// The theme in use (src/theme_tool.c, --status / --started).
enum { kThemeUnknown = 0, kThemeBmw = 40, kThemeM = 41, kThemeFactoryM = 42, kThemeOtherVersion = 43, kThemeOther = 44 };
template <unsigned K> struct Place {};
enum { kEventFocus = 1u, kEventVisible = 11u };
// raActions.
enum { kActionInstall = 22u, kActionRestore = 23u, kActionRestart = 32u };
// The screen effects: 0 none, 1-14 kFxMode (dash_models_MTools.h). One worker program draws whichever is chosen.
enum { kEffectNone = 0, kLevelMedium = 1 };
void flagPath(int effect, char* out, size_t size) { snprintf(out, size, "%s%s.on", kFlagPrefix, kFxMode[effect]); }

const char kRestartText[] =
    N_("iDrive restarts with the stock command. Navigation, phone and music stop until it is back.");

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
    case 0:  return restoring ? N_("The factory picture is back. It shows after iDrive restarts.")
                              : N_("Your picture is installed. It shows after iDrive restarts.");
    case 10: return N_("No mtools-picture.png in the root of the USB stick.");
    case 11: return N_("mtools-picture.png must be a 378 x 243 pixel PNG with transparency (8-bit RGBA).");
    case 12: return N_("Could not read the car model. Nothing changed.");
    case 13: return N_("Could not save the factory picture first. Nothing changed.");
    case 14: return N_("The system partition could not be opened for writing. Nothing changed.");
    case 15: return N_("Writing failed. The old picture is still in place.");
    case 16: return N_("The written picture did not check out, so the factory picture was put back.");
    case 17: return N_("Done, but restart iDrive now to lock the system partition again.");
    case 18: return N_("No factory picture to restore from. Nothing changed.");
    case 19: return N_("The written picture did not check out and putting the factory one back failed. Choose Restore.");
    case 20: return N_("iDrive did not start properly after the picture change, so the factory picture was put back.");
    case 21: return N_("The factory picture was put back after failed iDrive starts. Restart iDrive now.");
    case 22: return N_("The safety check for the new picture could not be set up. Nothing changed.");
    case 23: return N_("The picture could not be prepared safely. Nothing changed.");
    case 24: return N_("This car model is not recognised. Nothing changed.");
    case 25: return N_("iDrive has no car picture for this model. Nothing changed.");
    case 26: return N_("Car pictures are not supported for this brand. Nothing changed.");
    default: return N_("The picture tool stopped unexpectedly. Nothing was confirmed.");
    }
}

// src/accent_tool.c's exit codes (0 and 17 restart iDrive instead).
const char* accentResult(int code) {
    switch (code) {
    case 12: return N_("This iDrive's theme or one of its colour files is not supported. Nothing changed.");
    case 13: return N_("Could not save the factory colour files first. Nothing changed.");
    case 14: return N_("The system partition could not be opened for writing. Nothing changed.");
    case 15: return N_("Writing failed, so every file was put back to the factory colour. Restart iDrive.");
    case 16: return N_("A written file did not check out, so the factory colour was put back. Restart iDrive.");
    case 18: return N_("Some factory files were missing; those were left as they are. Restart iDrive.");
    case 19: return N_("Writing failed and putting the factory colour back failed too. Choose Factory colour.");
    case 22: return N_("The safety check for the new colour could not be set up. Nothing changed.");
    case 30: return N_("The colour files on this iDrive are not ones this app knows. Nothing changed.");
    case 31: return N_("A recoloured file failed its own check. Nothing changed.");
    default: return N_("The colour tool stopped unexpectedly. Nothing was confirmed.");
    }
}

// src/theme_tool.c's exit codes (0 and 17 restart iDrive instead).
const char* themeResult(int code) {
    switch (code) {
    case 12: return N_("This car's brand is not supported. Nothing changed.");
    case 13: return N_("Could not save the original files first. Nothing changed.");
    case 14: return N_("The system partition could not be opened for writing. Nothing changed.");
    case 15: return N_("Writing failed. The theme stays as it was.");
    case 16: return N_("A written file did not check out. The theme stays as it was.");
    case 18:
    case 30: return N_("This iDrive version is not one this app can change. Nothing changed.");
    case 19: return N_("Writing failed. Don't restart iDrive. Choose BMW here, or uninstall this app from the laptop.");
    case 22: return N_("The safety check for the theme could not be set up. Nothing changed.");
    default: return N_("The theme tool stopped unexpectedly. Choose BMW before you restart iDrive.");
    }
}

// A colour's name in the chosen language; the 180 custom ones share one text, "Custom #RRGGBB".
const char* accName(int i) {
    static char custom[64];
    if (i < static_cast<int>(kAccCustom0)) return tr(kAccName[i]);
    snprintf(custom, sizeof custom, tr("Custom #%s"), kAccHex[i]);
    return custom;
}

unsigned viewOfPage(unsigned page) {
    switch (page) {
    case kMainPage: return kViewMain;
    case kPicturePage: return kViewPicture;
    case kAccentPage: return kViewColours;
    case kCustomPage: return kViewCustom;
    case kThemePage: return kViewTheme;
    case kEffectsPage: return kViewEffects;
    default: return kViewRestart;
    }
}

bool placeInView(unsigned k, unsigned view) {
    switch (view) {
    case kViewMain: return k == 0u || k == 3u || k == 4u || k == kPlaceAccentTile || k == kPlaceThemeTile;
    case kViewPicture: return k >= 5u && k <= 7u;
    case kViewRestart: return k == 8u || k == 9u;
    case kViewColours: return k >= kPlaceColour0 && k <= kPlaceCustomTile;
    case kViewCustom: return k >= kPlaceHue0 && k <= kPlaceSet;
    case kViewTheme: return k == kPlaceBmw || k == kPlaceM;
    case kViewEffects: return k >= kPlaceEffect0 && k < kPlaces;
    default: return false;
    }
}

}  // namespace

class MTools : public bmw::PluginApp {
    struct Page { bool visible, focused; uint64_t since; };
    Page main_, picture_, restart_, restartFromPicture_, accent_, custom_, themePage_, effects_;

    // What the user asked for (set by handlers).
    int effectWanted_;           // 0 none, 1-14 kFxMode
    int level_;                  // 0 Light, 1 Medium, 2 Heavy (every effect)
    bool installAsked_, restoreAsked_, restartAsked_;

    // What the tick has done.
    int flagWritten_;            // which effect's flag file is on the disk
    int effectRunning_;          // which effect the running worker draws
    int levelWritten_;           // the level in the level file
    int levelRunning_;           // the running worker's level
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

    // Full-screen.
    DashCtl dash_;
    bool cdsRegistered_;
    bool dashVisible_, dashFocused_;   // what dash_ has been told
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_;                    // the tile place the knob is on (0-97)
    unsigned pageKnob_[kViews];        // each view's last knob place (main, car picture, restart, colours, custom)

    // Accent colour (src/accent_tool.c). Colour index: 0 Factory colour, then kAccName / kAccHex.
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
    char accentTitle_[144];
    char accentMsg_[144];

    // iDrive theme (src/theme_tool.c).
    enum { kThemeJobUser, kThemeJobStart, kThemeJobOpened, kThemeJobLong, kThemeJobUsed };
    int theme_;                        // kTheme*: what the car's files said at this start
    int themeAsked_;                   // a press waiting for the tick: -1 none, 0 BMW, 1 BMW M
    int themeTarget_;
    pid_t theme_job_;
    int themeJobKind_;
    bool themeRestartPending_, themeRestarting_, themeShowWorking_, themePutBack_;
    bool themeStartDone_, themeOpenedDone_, userThemeThisRun_;
    bool themeProbationAtStart_;       // this start tests a new theme: not counted against the colour or the picture
    bool themeLongDone_;               // this start has been reported as long or in use
    int themeFocus_[3];                // the last highlighted item (screen, item, line); -1 none
    unsigned themeUsedMinutes_, themeUsedMinute_;   // different minutes in which the knob moved, and the last of them
    char themeTitle_[144];
    char themeMsg_[144];

    typedef bmw::Delegate<bool, const bmw::Parcel&> Handler;

    Page* page(unsigned state) {
        switch (state) {
        case kMainPage: return &main_;
        case kPicturePage: return &picture_;
        case kRestartPage: return &restart_;
        case kAccentPage: return &accent_;
        case kCustomPage: return &custom_;
        case kThemePage: return &themePage_;
        case kEffectsPage: return &effects_;
        default: return &restartFromPicture_;
        }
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
               custom_.visible || themePage_.visible || effects_.visible;
    }
    bool anyFocused() const {
        return (main_.visible && main_.focused) || (picture_.visible && picture_.focused) ||
               (restart_.visible && restart_.focused) || (restartFromPicture_.visible && restartFromPicture_.focused) ||
               (accent_.visible && accent_.focused) || (custom_.visible && custom_.focused) ||
               (themePage_.visible && themePage_.focused) || (effects_.visible && effects_.focused);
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
            {&accent_, kAccentPage}, {&themePage_, kThemePage}, {&effects_, kEffectsPage}, {&picture_, kPicturePage}, {&main_, kMainPage}};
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
                picture = k == 0 ? kFsTileImage0 : kFsTileImage0 + 3u + k;   // 0 Effects; 3 -> car picture ... 9 -> back
            }
            dash_.image(kFsTileModel0 + k, picture);
            dash_.image(kFsRingModel0 + k, here && k == knob_ ? kFsRingImage[k] : kFsBlank);
        }
        dash_.text(8u, page == kPicturePage ? pictureStatus_ : "");
        dash_.text(6u, view == kViewRestart ? restartText_ : "");

        // the main page's Effects line, and the Effects page: the chosen effect and level framed, the knob ring
        const bool main = view == kViewMain, fx = view == kViewEffects;
        char line[144];
        if (effectWanted_ == kEffectNone) snprintf(line, sizeof line, "%s", N_("Off"));
        else snprintf(line, sizeof line, "%s - %s", tr(kFxName[effectWanted_]), tr(kFxLevelName[level_]));
        dash_.text(kFxMainLine, main ? line : "");
        dash_.image(kFxBgModel, fx ? kFxBgImage : kFsBlank);
        for (unsigned i = 0; i < kPlaces - kPlaceEffect0; ++i) {
            const int chosen = i < kPlaceLevel0 - kPlaceEffect0 ? effectWanted_ : level_ + static_cast<int>(kPlaceLevel0 - kPlaceEffect0);
            dash_.image(kFxTileModel0 + i, fx ? kFxTileImage0 + 2u * i + (chosen == static_cast<int>(i) ? 1u : 0u) : kFsBlank);
            dash_.image(kFxRingModel0 + i, fx && knob_ == kPlaceEffect0 + i ? kFxRingImage : kFsBlank);
        }

        // the main page's Accent colour tile: the colour the files have now
        const bool known = accentCurrent_ >= 0;
        dash_.image(kAccTileModel, main ? kAccTileImage : kFsBlank);
        dash_.image(kAccRingModel, main && knob_ == kPlaceAccentTile ? kAccTileRing : kFsBlank);
        dash_.image(kAccMainBar[0], main && known ? kAccMainEdge0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.image(kAccMainBar[1], main && known ? kAccMainBody0 + accentBar(accentCurrent_) : kFsBlank);
        char name[144];   // translated here: kept below inserts it
        if (accentPutBack_ && accentCurrent_ == 0) snprintf(name, sizeof name, "%s", tr("Factory colour (put back)"));
        else if (known) snprintf(name, sizeof name, "%s", accName(accentCurrent_));
        else snprintf(name, sizeof name, "#%s", accentCurrentHex_);
        dash_.text(kAccTextName, main ? name : "");

        // the colours page: the colour in use has its frame and tick (a custom one: Custom...)
        const unsigned active = !known ? kPlaceCustomTile - kPlaceColour0
                              : static_cast<unsigned>(accentCurrent_) < kAccCustom0 ? static_cast<unsigned>(accentCurrent_)
                              : kPlaceCustomTile - kPlaceColour0;
        for (unsigned k = 0; k < 24u; ++k) {
            const bool colours = view == kViewColours;
            dash_.image(kAccColourOverlay0 + k, colours && k == active ? kAccActive0 + accentBar(k) : kFsBlank);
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
        char hex[144];
        snprintf(hex, sizeof hex, tr("#%s  - outline %s"), kAccHex[chosen], kAccExact[chosen] ? tr("exact") : tr("close match"));
        dash_.text(kAccTextPreviewLabel, custom ? "ConnectedDrive Store" : "");
        dash_.text(kAccTextHex, custom ? hex : "");

        // the working view (and its result when it did not work)
        const bool working = view == kViewWorking;
        const bool themeWorking = view == kViewThemeWorking;
        const int bar = working ? accentBar(accentTarget_) : themeWorking ? accentBar(accentCurrent_) : -1;
        dash_.image(kAccWorkingBar[0], bar >= 0 ? kAccPreviewEdge0 + bar : kFsBlank);
        dash_.image(kAccWorkingBar[1], bar >= 0 ? kAccPreviewBody0 + bar : kFsBlank);
        dash_.text(kAccTextWorkTitle, working ? accentTitle_ : themeWorking ? themeTitle_ : "");
        dash_.text(kAccTextWorkMsg, working ? accentMsg_ : themeWorking ? themeMsg_ : "");

        // the iDrive theme: the main page's tile and the theme page
        const bool themes = view == kViewTheme, isM = theme_ == kThemeM || theme_ == kThemeFactoryM;
        const bool can = theme_ == kThemeBmw || theme_ == kThemeM || theme_ == kThemeOther;
        dash_.image(kThemeBgModel0, themes ? kThemeBgImage0 : kFsBlank);
        dash_.image(kThemeBgModel0 + 1u, themeWorking ? kThemeBgImage0 + 1u : kFsBlank);
        dash_.image(kThemeTileModel, main ? kThemeTileImage : kFsBlank);
        dash_.image(kThemeTileRing, main && knob_ == kPlaceThemeTile ? kAccTileRing : kFsBlank);
        dash_.image(kThemeTick0, themes && theme_ == kThemeBmw ? kThemeTickImage : kFsBlank);
        dash_.image(kThemeTick0 + 1u, themes && isM ? kThemeTickImage : kFsBlank);
        for (unsigned k = 0; k < 2u; ++k)
            dash_.image(kThemeRing0 + k, themes && knob_ == kPlaceBmw + k ? kThemeRingImage : kFsBlank);
        dash_.image(kThemeBar[0], themes && known ? kAccMainEdge0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.image(kThemeBar[1], themes && known ? kAccMainBody0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.text(kThemeTextName, !main ? "" : isM ? "BMW M" : theme_ == kThemeOther ? N_("other theme") : theme_ != kThemeBmw ? N_("not available")
                                   : themePutBack_ ? N_("BMW (put back)") : "BMW");
        char kept[288];
        snprintf(kept, sizeof kept, tr("%s - kept in both themes"), name);
        dash_.text(kThemeTextColour, themes ? kept : "");
        const bool back = themePutBack_ && theme_ == kThemeBmw;
        dash_.text(kThemeTextLine0, !themes ? ""
                   : back ? N_("BMW was put back by itself: this app was not opened after BMW M was set, and iDrive was hardly used.")
                   : can ? N_("Press the knob on a theme: it is set and iDrive restarts by itself.")
                   : theme_ == kThemeFactoryM ? N_("Your car already has the BMW M theme, so there is nothing to change here.")
                   : N_("This app can't change the theme on this iDrive version yet."));
        dash_.text(kThemeTextLine0 + 1u, !themes || !can ? ""
                   : back ? N_("Press BMW M to set it again. After the restart, open this app once and it stays.")
                   : N_("After choosing BMW M, open this app once to keep it. If the screen stays black, BMW comes back by itself."));
        dash_.text(kThemeTextLine0 + 2u, themes && can
                   ? N_("Your car's coding is not changed. Choose BMW to go back at any time.") : "");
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
        else if (K >= kPlaceEffect0 && K < kPlaceLevel0) choose(static_cast<int>(K - kPlaceEffect0), level_);
        else if (K >= kPlaceLevel0 && K < kPlaces) choose(effectWanted_, static_cast<int>(K - kPlaceLevel0));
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
            snprintf(accentTitle_, sizeof accentTitle_, tr("%s is already set"), accName(index));
            snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Nothing to change. Turn the knob to choose another colour."));
            return;
        }
        accentAsked_ = index;
        snprintf(accentTitle_, sizeof accentTitle_, tr("Setting %s..."), accName(index));
        snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("iDrive restarts by itself in a few seconds."));
    }
    // A theme was pressed: as a colour (the tick runs the tool).
    const char* themeName() const { return themeTarget_ == 1 ? "BMW M" : "BMW"; }
    void askTheme(int m) {
        if (themeBusy() || accentBusy() || (theme_ != kThemeBmw && theme_ != kThemeM && theme_ != kThemeOther)) return;
        themeAsked_ = themeTarget_ = m;
        themeShowWorking_ = true;
        snprintf(themeTitle_, sizeof themeTitle_, tr("Setting %s..."), themeName());
        snprintf(themeMsg_, sizeof themeMsg_, "%s", N_("iDrive restarts by itself in a few seconds."));
    }
    // Car data for full-screen's step-aside rules (as MTemps; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); themeUse(t); return true; }
    // A new theme on trial: is the owner using iDrive? Only the highlight moving on one and the same screen counts: the
    // car changes screens by itself (the reversing camera, car log 2026-12-20).
    void themeUse(const char* text) {
        if (!themeProbationAtStart_ || userThemeThisRun_ || themeOpenedDone_ || themeLongDone_) return;
        static const char* const names[3] = {"\"visibleContext\":", "\"focusIndex\":", "\"listIndex\":"};
        int now[3];
        bool good = strstr(text, "GFXIDENTIFIER_INVALID") == 0;
        for (unsigned i = 0; i < 3u; ++i) {
            const char* at = strstr(text, names[i]);
            now[i] = at ? atoi(at + strlen(names[i])) : -1;
            good = good && now[i] >= 0;
        }
        const bool moved = good && now[0] == themeFocus_[0] && (now[1] != themeFocus_[1] || now[2] != themeFocus_[2]);
        for (unsigned i = 0; i < 3u; ++i) themeFocus_[i] = good ? now[i] : -1;
        const unsigned minute = static_cast<unsigned>((nowMs() - started_) / 60000u) + 1u;
        if (!moved || minute == themeUsedMinute_) return;
        themeUsedMinute_ = minute;
        ++themeUsedMinutes_;
    }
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
        cds_subscribe(this, "MTools", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onPdc>;
        cds_subscribe(this, "MTools", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onContext>;
        cds_subscribe(this, "MTools", context, d);
        bmw::BasicString<char> units("vehicle.units");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onUnits>;
        cds_subscribe(this, "MTools", units, d);
        bmw::BasicString<char> idrive("hmi.iDrive");
        d.m_exec = &Cds::execImpl<MTools, &MTools::onIDrive>;
        cds_subscribe(this, "MTools", idrive, d);
        cdsRegistered_ = true;
        trace_event("MTools", "cds_registered gear pdc graphicalContext units iDrive");
    }
    // The Effects page (onPress shows it at once): one effect at a time, Off stops it; the level is for every effect.
    void choose(int effect, int level) {
        effectWanted_ = effect;
        level_ = level;
        {   // issue 83: an effect that sometimes does not start - the pull shows what was pressed and what ran
            char line[80];
            snprintf(line, sizeof line, "effect pressed %s %s (running %s)", effect ? kFxMode[effect] : "off",
                     kFxLevelName[level], snow_ > 0 ? kFxMode[effectRunning_] : "none");
            trace_event("MTools", line);
        }
        snowRetries_ = 0;
        snowNextTry_ = 0;
    }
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
            char flag[80];
            for (int e = 1; e < kFxCount; ++e)
                if (e != effectWanted_) { flagPath(e, flag, sizeof flag); unlink(flag); }
            if (effectWanted_ != kEffectNone) {
                flagPath(effectWanted_, flag, sizeof flag);
                FILE* f = fopen(flag, "w");
                if (f) { fputs("1\n", f); fclose(f); }
            }
            flagWritten_ = effectWanted_;
        }
        if (level_ != levelWritten_) {
            FILE* f = fopen(kLevelFile, "w");
            if (f) { fprintf(f, "%d\n", level_); fclose(f); }
            levelWritten_ = level_;
        }
        if (snow_ > 0 && mtools_reap(snow_, &code)) {
            snow_ = -1;
            {   // issue 83: 3 = another effect program still running, 4/5 = libraries or screen not ready
                char line[64];
                snprintf(line, sizeof line, "effect %s exit %d%s", kFxMode[effectRunning_], code,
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
        if (snow_ > 0 && (effectWanted_ != effectRunning_ || level_ != levelRunning_)) {
            switching_ = true;   // Off too (issue 83): an effect picked just as it ends starts at once, not after the 30 s crash pause
            kill(snow_, SIGTERM);               // it hides itself and exits; reaped on a later tick
        } else if (effectWanted_ != kEffectNone && snow_ <= 0 && now - started_ >= kSnowStartDelayMs &&
                   now >= snowNextTry_ && snowRetries_ < kSnowMaxRetries) {
            char flag[80];
            flagPath(effectWanted_, flag, sizeof flag);
            const char* argv[] = {kSnowWorker, "--mode", kFxMode[effectWanted_], "--level", kFxLevel[level_],
                                  "--flag", flag, 0};
            snow_ = mtools_spawn(argv, kSnowLog);
            effectRunning_ = effectWanted_;
            levelRunning_ = level_;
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
                         tr("Putting the factory picture back after failed iDrive starts did not finish (code %d). "
                            "Choose Restore factory picture."), code);
            }
            return;
        }
        if (!installAsked_ && !restoreAsked_) return;
        if (accent_job_ > 0 || theme_job_ > 0) return;   // another tool has /fs/sda0: start after it (a waiting colour waits for us)
        if (restart_job_ > 0) {   // iDrive is about to restart: don't start a write it would interrupt
            installAsked_ = restoreAsked_ = false;
            snprintf(pictureStatus_, sizeof pictureStatus_, "%s", N_("iDrive is restarting. Try again afterwards."));
            return;
        }
        pictureRestoring_ = restoreAsked_;
        pictureJobKind_ = kJobUser;
        userPictureThisRun_ = true;   // this start no longer shows the picture it started with
        const char* argv[] = {kPictureWorker, restoreAsked_ ? "--restore" : "--install", "--brand", brand_, 0};
        installAsked_ = restoreAsked_ = false;
        picture_job_ = mtools_spawn(argv, kPictureLog);
        snprintf(pictureStatus_, sizeof pictureStatus_, "%s",
                 picture_job_ > 0 ? N_("Working...") : N_("Could not start the picture tool."));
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

    // The picture number of a colour's bar: the BMW M theme's own factory colour is red (issue 111).
    int accentBar(int colour) const {
        return colour == 0 && (theme_ == kThemeM || theme_ == kThemeFactoryM) ? 1 : colour;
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
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Done. iDrive restarts now."));
                } else if (code == 4) {
                    snprintf(accentTitle_, sizeof accentTitle_, tr("%s is already set"), accName(accentTarget_));
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Nothing to change. Turn the knob to choose another colour."));
                } else {
                    snprintf(accentTitle_, sizeof accentTitle_, tr("%s was not set"), accName(accentTarget_));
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
                snprintf(accentTitle_, sizeof accentTitle_, tr("%s was not set"), accName(index));
                snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("iDrive is restarting. Try again afterwards."));
                return;
            }
            userAccentThisRun_ = true;
            accentJobKind_ = kAccJobUser;
            const char* apply[] = {kAccentWorker, "--apply", kAccHex[index], "--brand", brand_, 0};
            const char* restore[] = {kAccentWorker, "--restore", "--brand", brand_, 0};
            accent_job_ = mtools_spawn(index == 0 ? restore : apply, kAccentLog);
            if (accent_job_ <= 0) {
                snprintf(accentTitle_, sizeof accentTitle_, tr("%s was not set"), accName(index));
                snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Could not start the colour tool. Nothing changed."));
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
    // So do two starts in which the owner used iDrive (theme_tool.c, --used).
    void tickTheme(uint64_t now) {
        int code;
        if (theme_job_ > 0) {
            if (!mtools_reap(theme_job_, &code)) return;
            theme_job_ = -1;
            {
                char line[48];
                snprintf(line, sizeof line, "theme %s exit %d", themeJobKind_ == kThemeJobStart ? "start"
                         : themeJobKind_ == kThemeJobOpened ? "opened" : themeJobKind_ == kThemeJobLong ? "long start"
                         : themeJobKind_ == kThemeJobUsed ? "used" : themeTarget_ == 1 ? "on" : "off", code);
                trace_event("MTools", line);
                char trial[64] = "";
                FILE* f = fopen(kThemeProbation, "r");
                if (f) { if (!fgets(trial, sizeof trial, f)) trial[0] = 0; fclose(f); }
                trial[strcspn(trial, "\r\n")] = 0;
                char state[120];
                if (trial[0]) snprintf(state, sizeof state, "theme trial %s (put back at pending=4, kept at healthy=2)", trial);
                else if (code == 0 && themeJobKind_ > kThemeJobStart) snprintf(state, sizeof state, "%s", "theme kept");
                else state[0] = 0;
                if (state[0]) trace_event("MTools", state);
            }
            if (themeJobKind_ == kThemeJobStart) {
                if (code >= kThemeBmw && code <= kThemeOther) theme_ = code;
                else if (code == 20 || code == 21) { theme_ = kThemeBmw; themeRestartPending_ = true; }   // put back: show it now
                else if (code > 0) theme_ = kThemeM;   // putting back failed: still on; tried again at the next start
            } else if (themeJobKind_ == kThemeJobUser) {
                if (code == 0 || code == 17) {
                    themeRestartPending_ = true;
                    snprintf(themeMsg_, sizeof themeMsg_, "%s", themeTarget_ == 1
                             ? N_("Done. iDrive restarts now. Open this app once afterwards to keep this theme.")
                             : N_("Done. iDrive restarts now."));
                } else {
                    snprintf(themeTitle_, sizeof themeTitle_, code == 4 ? tr("%s is already set") : tr("%s was not set"), themeName());
                    snprintf(themeMsg_, sizeof themeMsg_, "%s", code == 4 ? N_("Nothing to change.") : themeResult(code));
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
            snprintf(themeTitle_, sizeof themeTitle_, tr("%s was not set"), themeName());
            snprintf(themeMsg_, sizeof themeMsg_, "%s", N_("iDrive is restarting. Try again afterwards."));
            return;
        }
        const char* mode = 0;
        if (!themeStartDone_) {
            themeStartDone_ = true;
            themePutBack_ = fileExists(kThemeAutoRestored);   // said until MTools has been opened
            mode = fileExists(kThemeProbation) ? "--started" : "--status";
            themeJobKind_ = kThemeJobStart;
        } else if (themeAsked_ >= 0) {
            mode = themeAsked_ == 1 ? "--on" : "--off";
            themeAsked_ = -1;
            userThemeThisRun_ = true;
            themePutBack_ = false;
            themeJobKind_ = kThemeJobUser;
        } else if (!themeOpenedDone_ && !userThemeThisRun_ && anyVisible()) {
            themeOpenedDone_ = true;
            unlink(kThemeAutoRestored);
            if (!fileExists(kThemeProbation)) return;
            mode = "--opened";
            themeJobKind_ = kThemeJobOpened;
        } else if (themeProbationAtStart_ && !themeLongDone_ && !themeOpenedDone_ && !userThemeThisRun_ &&
                   now - started_ >= kThemeLongMs) {
            themeLongDone_ = true;
            if (!fileExists(kThemeProbation)) return;
            const bool used = themeUsedMinutes_ >= kThemeUsedMinutes;
            mode = used ? "--used" : "--long";
            themeJobKind_ = used ? kThemeJobUsed : kThemeJobLong;
        }
        if (!mode) return;
        const char* argv[] = {kThemeWorker, mode, "--brand", brand_, 0};
        theme_job_ = mtools_spawn(argv, kThemeLog);
        if (theme_job_ <= 0 && themeJobKind_ == kThemeJobUser) {
            snprintf(themeTitle_, sizeof themeTitle_, tr("%s was not set"), themeName());
            snprintf(themeMsg_, sizeof themeMsg_, "%s", N_("Could not start the theme tool. Nothing changed."));
        }
    }

    void tickRestart() {
        int code;
        if (restart_job_ > 0) {
            if (!mtools_reap(restart_job_, &code)) return;
            restart_job_ = -1;
            if (code != 0) snprintf(restartText_, sizeof restartText_,
                                    tr("The restart was not accepted (code %d). iDrive keeps running."), code);
            if (code != 0 && accentRestarting_) {
                snprintf(accentTitle_, sizeof accentTitle_, tr("%s is set"), accName(accentTarget_));
                snprintf(accentMsg_, sizeof accentMsg_,
                         tr("The restart was not accepted (code %d). Choose Restart iDrive to see it."), code);
            }
            accentRestarting_ = false;
            if (code != 0 && themeRestarting_) {
                snprintf(themeTitle_, sizeof themeTitle_, tr("%s is set"), themeName());
                snprintf(themeMsg_, sizeof themeMsg_,
                         tr("The restart was not accepted (code %d). Choose Restart iDrive to see it."), code);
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
                     N_("Not now: the car picture is still being written. Try again when the picture page says done."));
            return;
        }
        if (accent_job_ > 0 || accentAsked_ >= 0) {   // the same for the accent colour files
            snprintf(restartText_, sizeof restartText_, "%s",
                     N_("Not now: the accent colour is still being written. Try again in a moment."));
            return;
        }
        if (theme_job_ > 0 || themeAsked_ >= 0) {   // and for the theme's
            snprintf(restartText_, sizeof restartText_, "%s",
                     N_("Not now: the iDrive theme is still being written. Try again in a moment."));
            return;
        }
        if (snow_ > 0) kill(snow_, SIGTERM);
        const char* argv[] = {kRestartCommand, "appreset", 0};
        restart_job_ = mtools_spawn(argv, 0);
        snprintf(restartText_, sizeof restartText_, "%s",
                 restart_job_ > 0 ? N_("Restart requested. iDrive restarts within a few seconds.")
                                  : N_("Could not start the restart command."));
    }

public:
    MTools(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
           bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), effectWanted_(kEffectNone), level_(kLevelMedium),
          installAsked_(false), restoreAsked_(false), restartAsked_(false), flagWritten_(kEffectNone), effectRunning_(kEffectNone), levelWritten_(kLevelMedium), levelRunning_(kLevelMedium),
          switching_(false), snow_(-1), picture_job_(-1),
          restart_job_(-1), pictureRestoring_(false), pictureJobKind_(kJobUser), guardStartDone_(false),
          guardHealthyDone_(false), probationAtStart_(false), userPictureThisRun_(false), generation_(0), snowRetries_(0), started_(0), snowNextTry_(0),
          cdsRegistered_(false), dashVisible_(false),
          dashFocused_(true), noPageSince_(0), noFocusSince_(0), knob_(0), accentCurrent_(0), accentPutBack_(false),
          accentAsked_(-1), accentTarget_(-1), accent_job_(-1), accentJobKind_(kAccJobUser), accentRestartPending_(false),
          accentRestarting_(false), accentShowWorking_(false), accentGuardStartDone_(false),
          accentGuardHealthyDone_(false), accentProbationAtStart_(false), userAccentThisRun_(false), selHue_(0),
          selStrength_(kAccStrengths - 1u), theme_(kThemeUnknown), themeAsked_(-1), themeTarget_(0), theme_job_(-1),
          themeJobKind_(kThemeJobStart), themeRestartPending_(false), themeRestarting_(false), themeShowWorking_(false),
          themePutBack_(false), themeStartDone_(false), themeOpenedDone_(false), userThemeThisRun_(false), themeProbationAtStart_(false),
          themeLongDone_(false), themeUsedMinutes_(0), themeUsedMinute_(0) {
        themeFocus_[0] = themeFocus_[1] = themeFocus_[2] = -1;
        memset(pageKnob_, 0, sizeof pageKnob_);
        pageKnob_[kViewMain] = 0u;
        pageKnob_[kViewPicture] = 5u;
        pageKnob_[kViewRestart] = 8u;   // the restart pages: Back (on the left since 2026-11-30)
        pageKnob_[kViewColours] = kPlaceColour0;
        pageKnob_[kViewCustom] = kPlaceHue0;
        pageKnob_[kViewTheme] = kPlaceBmw;
        pageKnob_[kViewEffects] = kPlaceEffect0;
        memset(&main_, 0, sizeof main_);
        memset(&picture_, 0, sizeof picture_);
        memset(&restart_, 0, sizeof restart_);
        memset(&restartFromPicture_, 0, sizeof restartFromPicture_);
        memset(&accent_, 0, sizeof accent_);
        memset(&custom_, 0, sizeof custom_);
        memset(&themePage_, 0, sizeof themePage_);
        memset(&effects_, 0, sizeof effects_);
        accentCurrentHex_[0] = accentTitle_[0] = accentMsg_[0] = themeTitle_[0] = themeMsg_[0] = 0;
        brand_[0] = 0;
        snprintf(pictureStatus_, sizeof pictureStatus_, "%s",
                 N_("Put mtools-picture.png (378 x 243 pixels, transparent PNG) in the root of a USB stick, "
                    "then choose Install."));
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
        for (int e = 1; e < kFxCount && effectWanted_ == kEffectNone; ++e) {
            char flag[80];
            flagPath(e, flag, sizeof flag);
            if (fileExists(flag)) effectWanted_ = e;
        }
        flagWritten_ = -1;   // the first tick tidies: only the chosen effect's flag stays
        {
            char line[8] = "";
            FILE* f = fopen(kLevelFile, "r");
            if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
            const bool ok = line[0] >= '0' && line[0] <= '2' && (line[1] == 0 || line[1] == '\n' || line[1] == '\r');
            level_ = levelWritten_ = ok ? line[0] - '0' : kLevelMedium;   // missing or damaged: Medium
        }

        listen<kMainPage, kEventVisible>();       listen<kMainPage, kEventFocus>();
        listen<kPicturePage, kEventVisible>();    listen<kPicturePage, kEventFocus>();
        listen<kRestartPage, kEventVisible>();    listen<kRestartPage, kEventFocus>();
        listen<kRestartFromPicturePage, kEventVisible>(); listen<kRestartFromPicturePage, kEventFocus>();
        listen<kAccentPage, kEventVisible>();     listen<kAccentPage, kEventFocus>();
        listen<kCustomPage, kEventVisible>();     listen<kCustomPage, kEventFocus>();
        listen<kThemePage, kEventVisible>();      listen<kThemePage, kEventFocus>();
        listen<kEffectsPage, kEventVisible>();    listen<kEffectsPage, kEventFocus>();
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
        tickTheme(now);
        tickPicture();
        tickGuard(now);
        tickRestart();
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
        // The pages are plain pictures (package/MTools.xml): nothing is written to iDrive, with or without the
        // full-screen program (MTools_list_pages.xml is the old list version, kept for reference).
        if (dash_.available()) {
            if (dashVisible_) dashValues();   // no page open: nothing is sent, so nothing is built
            dash_.tick();
        }
        scheduleTick();
        return true;
    }
};

extern "C" {
PluginAppInfo pluginAppInfo = {1, "MTools", "owner-development", 1, mtools_create<MTools>, mtools_destroy};
}
