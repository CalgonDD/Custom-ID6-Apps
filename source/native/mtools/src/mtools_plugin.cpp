// MTools: "My vehicle -> MTools" with these things:
//   - Effects (2026-12-18): the main page's Effects tile
//     opens page 430: Off + 14 screen effects (one at a time) and Light / Medium / Heavy. mtools-snow-qnx (--mode
//     <name> --level light|medium|heavy) draws the effect over iDrive, also over the camera picture (since
//     2026-11-27). The choice is kept in /var/opt/hmi/data/ID5/MTools-<mode>.on, the level in MTools-effect-level.
//   - Car picture: install mtools-picture.png from a USB stick as the My vehicle picture, or restore the
//     factory one (mtools-picture-qnx does the work).
//   - Restart iDrive: behind a confirmation page, runs the stock /opt/car/bin/OnOffDSICommander appreset.
//   - Accent colour (2026-12-07):
//     page 400 Factory colour + 22 colours + Custom..., page 410 36 hues x 5
//     strengths. One press runs mtools-accent-qnx (--apply RRGGBB / --restore); when it reports done (0, or 17
//     partition still writable) iDrive restarts by itself; any other result is shown
//     and nothing restarts. Its probation (--started / --healthy) runs like the car picture's. The accent tool and
//     the picture tool both make /fs/sda0 writable, so only one of them ever runs at a time.
//
//   - iDrive theme (2026-12-16): page 420, BMW / BMW M, done by
//     mtools-theme-qnx (src/theme_tool.c). Colour and theme never touch each other's files.
//     Five more themes (2026-12-26): knob places 98-102, each a pack
//     file the installer puts on the car's hard disk (kThemePacks); --theme <pack> unpacks the chosen one.
//   - App themes (2026-12-27): pages 440 (the installed apps
//     that have themes stored on the car's hard disk) and 450 (one app's themes, 8 a page). mtools-look-qnx
//     (src/look_tool.c) does everything on the hard disk: --status, --list, --list <App>, --set <App> <Look>. This
//     plugin only reads what it printed (its log on the RAM disk) and never touches the hard disk itself. One program at
//     a time with the colour, theme and picture tools: that program has no lock of its own. iDrive
//     restarts once, when Tools' first page is back on screen after a change (each app's still pictures, lookFinish()).
//
// Full-screen (2026-11-27): the pages are plain pictures with the real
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

#include <ctype.h>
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
const char kAccentGauge[] = "/var/opt/hmi/data/ID5/MTools-accent/gauge";   // Sport displays: "1" the accent colour, or RRGGBB; no file: BMW's own
const char kDynoFile[] = "/var/opt/hmi/data/ID5/MDrive-sport";             // Drive's (native/src/sport_gauge.h SgTrial)
const char kTopFile[] = "/var/opt/hmi/data/ID5/MDrive-sport-top";          // the dials' full scale, "hp Nm"; 0 or no file: automatic
const char kDriveApp[] = "/var/opt/hmi/data/ID5/Plugins/MDrive/MDrive.manifest";
const char kAccentProbation[] = "/var/opt/hmi/data/ID5/MTools-accent/probation";
const char kAccentAutoRestored[] = "/var/opt/hmi/data/ID5/MTools-accent/auto-restored";
const char kThemeWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-theme-qnx";
const char kThemeLog[] = "/dev/shmem/mtools-theme.log";
const char kThemeProbation[] = "/var/opt/hmi/data/ID5/MTools-theme/probation";
const char kThemeAutoRestored[] = "/var/opt/hmi/data/ID5/MTools-theme/auto-restored";
const char kThemeChosen[] = "/var/opt/hmi/data/ID5/MTools-theme/chosen-pack";   // written by the tool: the pack in use
const char kThemePacks[] = "/mnt/data/ID6Themes";                               // + /<kThemeOurFile>.pack
const unsigned kTopFirst[2] = {300u, 400u}, kTopLast[2] = {1000u, 1200u}, kTopStep = 100u;   // hp, Nm
enum { kDynoNotHere = -1, kDynoFailed = -2 };   // SgTrial's kSgNotHere and kSgFailed
const unsigned kThemeOurs = 5u, kThemePacksCheckMs = 2000u;
const char kLookWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-look-qnx";
const char kLookLog[] = "/dev/shmem/mtools-look.log";           // what the program printed; deleted before each run
const char kLookOwnPage[] = "/var/opt/hmi/data/ID5/Plugins/MTools/MTools.xml";   // "MTools" in it: the apps have their M
const char kAccentApps[] = "/var/opt/hmi/data/ID5/MTools-accent/apps";           // the colour tool's saved standard pictures
const unsigned kLookNoticeMs = 5000u;         // "iDrive restarts now" is up this long first: time to read it
const unsigned kLookMaxMs = 120000u;           // a program still running after this is stopped: nothing waits for ever

const unsigned kTickKey = 0x4D544F4Cu;        // our own data-update key
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kTickMs = 250u;
const unsigned kSnowStartDelayMs = 20000u;     // after iDrive starts, before snow comes back
const unsigned kSnowRetryMs = 30000u, kSnowLockRetryMs = 1000u;
const unsigned kSnowMaxRetries = 5u;
const unsigned kDashTickMs = 100u;             // full-screen showing: the program hides after 1 s without "show"
const unsigned kPageGoneMs = 200u;             // no MTools page this long: the picture goes (not between our pages)
const unsigned kThemeGoodMs = 60000u, kThemeLongMs = 300000u;    // a new theme's trial: a good start, a long one
const unsigned kFocusGoneMs = 200u;            // no MTools page focused this long: it steps aside
const DashConfig kDash = {"MTools", "/var/opt/hmi/data/ID5/Plugins/MTools/dash-screen-qnx",
                          "/var/opt/hmi/data/ID5/Plugins/MTools/MTools_screen.pak", MTOOLS_SCREEN_CONTROL_PORT,
                          MTOOLS_SCREEN_STATUS_PORT, MTOOLS_SCREEN_SURFACE};

// States (pages) and events.
enum { kMainPage = 100u, kPicturePage = 200u, kRestartPage = 300u, kRestartFromPicturePage = 310u, kAccentPage = 400u,
       kCustomPage = 410u, kThemePage = 420u, kEffectsPage = 430u, kLookAppsPage = 440u, kLooksPage = 450u,
       kSportPage = 460u };
// Full-screen views (what dash_screen draws) and knob places (tools/make_mtools_fullscreen.py, mtools_accent_pages.py).
enum { kViewMain, kViewPicture, kViewRestart, kViewColours, kViewCustom, kViewWorking, kViewTheme, kViewThemeWorking,
       kViewEffects, kViewLookApps, kViewLooks, kViewSport, kViews };
enum { kPlaceAccentTile = 10u, kPlaceColour0 = 11u, kPlaceCustomTile = 34u, kPlaceHue0 = 35u, kPlaceStrength0 = 71u,
       kPlaceSet = 76u, kPlaceThemeTile = 77u, kPlaceBmw = 78u, kPlaceM = 79u, kPlaceEffect0 = 80u, kPlaceLevel0 = 95u,
       kPlaceFxEnd = 98u, kPlaceOurs0 = 98u, kPlaceGauge = 103u, kPlaceDyno = 104u, kPlaceTop0 = 105u, kPlaces = 107u };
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

// src/accent_tool.c --gauge.
const char* gaugeResult(int code) {
    switch (code) {
    case 5:  return N_("Choose an accent colour first.");
    case 15:
    case 16: return N_("The Sport displays pictures could not be written. BMW's own were put back.");
    case 30: return N_("The Sport displays pictures on this iDrive are not ones this app knows. They stay as they are.");
    default: return accentResult(code);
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
    case 31: return N_("This car's own theme files are not the ones this theme was made for. Nothing changed.");
    case 32: return N_("This theme's file is missing or damaged. Add it again with the installer. Nothing changed.");
    case 33: return N_("Not enough free space on the iDrive (200 MB needed). Nothing changed.");
    case 34: return N_("Not enough free space on the iDrive for this theme. The BMW theme shows after the next restart.");
    case 35: return N_("Writing failed. The BMW theme shows after the next restart.");
    case 36: return N_("The app storage on the iDrive is full. Remove an app with the installer. Nothing changed.");
    default: return N_("The theme tool stopped unexpectedly. Choose BMW before you restart iDrive.");
    }
}

// src/look_tool.c's exit codes (0 is done, 4 already so).
const char* lookResult(int code) {
    switch (code) {
    case 36: return N_("The app storage on the iDrive is full. Remove an app with the installer. Nothing changed.");
    case 50:
    case 51: return N_("No themes on this car yet.");
    case 53:
    case 55:
    case 56:
    case 64: return N_("These themes were made for another version of the app. Add them again with the installer. Nothing changed.");
    case 61:
    case 62: return N_("The theme was only partly changed. Choose it again.");
    default: return N_("The theme could not be changed. Nothing changed.");
    }
}

// One word of the look program's output (a name it would accept itself: letters, digits, _ and -), then a space or the
// end of the line. false: not one, or longer than fits.
bool lookWord(const char*& s, char* out, size_t size) {
    size_t n = 0;
    while (isalnum(static_cast<unsigned char>(*s)) || *s == '_' || *s == '-') {
        if (n + 1u >= size) return false;
        out[n++] = *s++;
    }
    out[n] = 0;
    if (!n || (*s && *s != ' ')) return false;
    if (*s == ' ') ++s;
    return true;
}
// The name to show that ends a line: as much as fits, up to the first byte that is not plain text; none: the id, _ as a space.
void lookShown(const char* s, const char* id, char* out, size_t size) {
    size_t n = 0;
    while (n + 1u < size && static_cast<unsigned char>(s[n]) >= 0x20u && s[n] != 0x7f) { out[n] = s[n]; ++n; }
    out[n] = 0;
    if (n) return;
    snprintf(out, size, "%s", id);
    for (n = 0; out[n]; ++n) if (out[n] == '_') out[n] = ' ';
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
    case kLookAppsPage: return kViewLookApps;
    case kLooksPage: return kViewLooks;
    case kSportPage: return kViewSport;
    default: return kViewRestart;
    }
}

bool placeInView(unsigned k, unsigned view) {
    switch (view) {
    case kViewMain: return k <= 1u || k == 3u || k == 4u || k == kPlaceAccentTile || k == kPlaceThemeTile;
    case kViewPicture: return k >= 5u && k <= 7u;
    case kViewRestart: return k == 8u || k == 9u;
    case kViewColours: return k >= kPlaceColour0 && k <= kPlaceCustomTile;
    case kViewSport: return (k >= kPlaceColour0 && k <= kPlaceCustomTile) || (k >= kPlaceDyno && k < kPlaces);   // the colours page's places
    case kViewCustom: return k >= kPlaceHue0 && k <= kPlaceSet;
    case kViewTheme: return k == kPlaceBmw || k == kPlaceM || (k >= kPlaceOurs0 && k <= kPlaceGauge);
    case kViewEffects: return k >= kPlaceEffect0 && k < kPlaceFxEnd;
    case kViewLookApps: return k >= kPlaceEffect0 && k < kPlaceEffect0 + kLookCells;   // the Effects page's places
    case kViewLooks: return k >= kPlaceEffect0 && k <= kPlaceEffect0 + kLookCellPrev;
    default: return false;
    }
}

}  // namespace

class MTools : public bmw::PluginApp {
    struct Page { bool visible, focused; uint64_t since; };
    Page main_, picture_, restart_, restartFromPicture_, accent_, custom_, themePage_, effects_, lookApps_, looks_, sportPage_;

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
    enum { kAccJobUser, kAccJobStarted, kAccJobHealthy, kAccJobApps, kAccJobGauge };
    int accentCurrent_;                // the colour the files have (colour file); -1 = a colour not in the list
    char accentCurrentHex_[8];
    bool accentPutBack_;               // put back to factory automatically during a start: the main tile says so
    int accentAsked_;                  // colour index a press asked for, -1 = none
    int accentTarget_;                 // what the running user job sets
    pid_t accent_job_;
    int accentJobKind_;
    // Sport displays (page 460). The colour, as its page's tiles: 0 BMW's own, 1 the accent colour, 1 + i colour i.
    int gauge_, gaugeAsked_;           // in use (-1: not one of the tiles) / a press waiting for the tick, -1 = none
    int dyno_;                         // Drive's file: 1 on, 0 off, or why Drive switched it off (kSgNotHere, kSgFailed)
    bool dynoAsked_, driveHere_;
    unsigned top_[2];                  // the dials' full scale, hp and Nm; 0 = automatic
    bool topAsked_, topFailed_;        // changed, waiting for the tick / the last one was not saved
    uint64_t sportChecked_;
    bool accentRestartPending_;        // done: restart iDrive as soon as nothing else writes
    bool accentRestarting_;            // the restart in restart_job_ is the accent's
    bool accentShowWorking_;           // the colours / custom page shows the working view (or its result)
    bool accentGuardStartDone_, accentGuardHealthyDone_, accentProbationAtStart_, userAccentThisRun_;
    unsigned selHue_, selStrength_;    // the custom page's choice
    int gaugeTarget_;                  // what the running Sport displays job sets
    char accentTitle_[144];
    char accentMsg_[144];

    // iDrive theme (src/theme_tool.c).
    enum { kThemeJobUser, kThemeJobStart, kThemeJobOpened, kThemeJobLong, kThemeJobUsed };
    int theme_;                        // kTheme*: what the car's files said at this start
    int themeAsked_;                   // a press waiting for the tick: -1 none, 0 BMW, 1 BMW M, 2 + i our theme i
    int ours_;                         // our theme in use (theme_ == kThemeOther and the tool's note names its pack), or -1
    bool ourHave_[kThemeOurs];         // its pack is on the hard disk
    uint64_t oursChecked_;
    char themePack_[96];
    int themeTarget_;
    pid_t theme_job_;
    int themeJobKind_;
    bool themeRestartPending_, themeRestarting_, themeShowWorking_, themePutBack_;
    bool themeStartDone_, themeOpenedDone_, userThemeThisRun_;
    bool themeProbationAtStart_;       // this start tests a new theme: not counted against the colour or the picture
    bool themeLongDone_;               // this start has been reported as good or long
    bool themeShown_;                  // iDrive has shown a highlighted menu item in this start
    char themeTitle_[144];
    char themeMsg_[144];

    // App themes (src/look_tool.c).
    enum { kLookJobStatus, kLookJobApps, kLookJobLooks, kLookJobSet };
    enum { kLookMaxLooks = 128, kLookWaiting = -2 };
    struct LookApp { char id[33], use[40]; };       // use: its theme's name to show, "" when not known
    struct LookItem { char id[33], shown[40]; };
    pid_t look_job_;
    int lookJobKind_;
    uint64_t lookJobSince_;
    char lookJobApp_[33];              // the app the running --list <App> is for
    bool lookJobStopped_;
    bool lookStatusDone_, lookStatusAsked_, lookAppsAsked_, lookLooksAsked_, lookSetAsked_;
    bool lookNone_;                    // the car said so: no hard disk, or nothing stored (the main tile is dim)
    bool lookPlain_;                   // the apps are named without their M (the installer's "M look for apps" off)
    LookApp lookApps_list_[15];        // the apps page, in the program's order
    unsigned lookAppCount_;
    int lookAppsCode_;                 // how the apps list ended (kLookWaiting: not yet)
    char lookAppId_[33];               // the app whose themes show; "" none (an empty place was opened)
    LookItem lookItems_[kLookMaxLooks];
    unsigned lookCount_, lookPage_;
    int lookInUse_;                    // index of the theme in use, -1 not known
    int lookListCode_;
    char lookTargetApp_[33], lookTargetId_[33], lookTargetShown_[40];   // what the last press asked for
    bool lookShowWorking_;             // the themes page shows the working view (or why it did not work)
    bool lookCheck_;                   // the car did not say how the change ended: the list is being read again
    bool lookRestart_;                 // a theme was changed: iDrive restarts once Tools' first page is on screen
    uint64_t lookNotice_;              // since when that page says so (0: it does not), kLookNoticeMs before the restart
    bool lookDone_;                    // the list shows "Done..." until the knob moves
    bool accentAppsAsked_;             // an app is back on its standard look: the colour tool recolours it (--apps)
    char lookTitle_[144];
    char lookMsg_[144];
    char lookDoneLine_[144];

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
        case kLookAppsPage: return &lookApps_;
        case kLooksPage: return &looks_;
        case kSportPage: return &sportPage_;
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
            if (!themeBusy() && !accentBusy()) themeShowWorking_ = false;
            if (!lookBusy()) lookShowWorking_ = false;
            lookDone_ = false;
            if (State == kSportPage) sportChecked_ = 0;   // the next tick reads it
            // App themes: the tick asks the program (never here). The app is the one the knob was on when its
            // themes page opened; an empty place has none.
            if (State == kLookAppsPage) {
                lookAppsAsked_ = true;
                if (!lookAppCount_) lookAppsCode_ = kLookWaiting;
            }
            if (State == kLooksPage && !lookBusy()) {
                const unsigned at = pageKnob_[kViewLookApps] - kPlaceEffect0;
                snprintf(lookAppId_, sizeof lookAppId_, "%s", at < lookAppCount_ ? lookApps_list_[at].id : "");
                lookCount_ = lookPage_ = 0;
                lookInUse_ = -1;
                lookListCode_ = kLookWaiting;
                lookLooksAsked_ = lookAppId_[0] != 0;
            }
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
               custom_.visible || themePage_.visible || effects_.visible || lookApps_.visible || looks_.visible ||
               sportPage_.visible;
    }
    bool anyFocused() const {
        return (main_.visible && main_.focused) || (picture_.visible && picture_.focused) ||
               (restart_.visible && restart_.focused) || (restartFromPicture_.visible && restartFromPicture_.focused) ||
               (accent_.visible && accent_.focused) || (custom_.visible && custom_.focused) ||
               (themePage_.visible && themePage_.focused) || (effects_.visible && effects_.focused) ||
               (lookApps_.visible && lookApps_.focused) || (looks_.visible && looks_.focused) ||
               (sportPage_.visible && sportPage_.focused);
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
            {&accent_, kAccentPage}, {&sportPage_, kSportPage}, {&themePage_, kThemePage}, {&effects_, kEffectsPage}, {&looks_, kLooksPage},
            {&lookApps_, kLookAppsPage}, {&picture_, kPicturePage}, {&main_, kMainPage}};
        const unsigned n = sizeof pages / sizeof pages[0];
        for (unsigned i = 0; i < n; ++i) if (pages[i].p->visible && pages[i].p->focused) return pages[i].id;
        for (unsigned i = 0; i < n; ++i) if (pages[i].p->visible) return pages[i].id;
        return kMainPage;
    }
    unsigned customIndex() const { return kAccCustom0 + selHue_ * kAccStrengths + selStrength_; }
    // The accent's own work is on: asked, running, or its restart is next / under way.
    bool accentBusy() const {
        return accentAsked_ >= 0 || gaugeAsked_ >= 0 || dynoAsked_ || (accent_job_ > 0 && (accentJobKind_ == kAccJobUser || accentJobKind_ == kAccJobGauge)) || accentRestartPending_ ||
               (accentRestarting_ && restart_job_ > 0);
    }
    bool themeBusy() const {
        return themeAsked_ >= 0 || (theme_job_ > 0 && themeJobKind_ == kThemeJobUser) || themeRestartPending_ ||
               (themeRestarting_ && restart_job_ > 0);
    }
    // An app's theme is being changed: asked, running, or the list is being read to see how it ended.
    bool lookBusy() const { return lookSetAsked_ || (look_job_ > 0 && lookJobKind_ == kLookJobSet) || lookCheck_; }
    // An app as the car names it: with its M when the installer's "M look for apps" was on. Names, not translated.
    void lookAppName(const char* id, char* out, size_t size) const {
        if (!strcmp(id, "MApps")) snprintf(out, size, "%s", lookPlain_ ? "Apps page" : "M Apps");
        else if (!strcmp(id, "SaveDiag")) snprintf(out, size, "%s", "Save Diag");
        else snprintf(out, size, "%s", lookPlain_ && id[0] == 'M' && id[1] ? id + 1 : id);
    }
    // An app's screen has its new theme when it is opened again, but the still picture behind it (tools/page_stills.py)
    // is iDrive's, read once when iDrive starts (seen on video 2026-12-27): one restart, after the last choice.
    static const char* lookFinish() { return N_("When you are done, go back to the first page of Tools: iDrive will be restarted to finish."); }
    unsigned lookPages() const { return (lookCount_ + kLookPerPage - 1u) / kLookPerPage; }
    // The picture of grid cell i on the apps page / the themes page: an empty place is a dim tile.
    unsigned lookTile(unsigned i, bool apps) const {
        if (apps) return i < lookAppCount_ ? kLookTileLit : kLookTileDim;
        if (i == kLookCellNext) return lookPages() > 1u ? kLookNext : kLookNextDim;
        if (i == kLookCellPrev) return lookPages() > 1u ? kLookPrev : kLookPrevDim;
        for (unsigned k = 0; k < kLookPerPage; ++k)
            if (kLookCell[k] == i) {
                const unsigned at = lookPage_ * kLookPerPage + k;
                return at >= lookCount_ ? kLookTileDim : static_cast<int>(at) == lookInUse_ ? kLookTileTick : kLookTileLit;
            }
        return kFsBlank;
    }
    // Everything the program draws, for the page on screen (sent with every "show"; nothing goes to iDrive).
    void dashValues() {
        const unsigned page = currentPage();
        unsigned view = viewOfPage(page);
        if ((view == kViewColours || view == kViewCustom) && accentShowWorking_) view = kViewWorking;
        if (view == kViewTheme && themeShowWorking_) view = kViewThemeWorking;
        const bool notice = view == kViewMain && lookNotice_;   // "iDrive restarts now", on the App themes page's picture
        if (notice) view = kViewLooks;
        const bool lookApps = view == kViewLookApps, lookWork = view == kViewLooks && (lookShowWorking_ || notice);
        const bool lookList = view == kViewLooks && !lookWork;
        const bool sport = view == kViewSport && !accentShowWorking_, sportWork = view == kViewSport && accentShowWorking_;
        for (unsigned v = 0; v < 3; ++v) dash_.image(kFsBgModel0 + v, v == view ? kFsBgImage0 + v : kFsBlank);
        for (unsigned v = 0; v < 3; ++v)
            dash_.image(kAccBgModel0 + v, view == kViewColours + v ? kAccBgImage0 + v : kFsBlank);
        for (unsigned k = 0; k < 10; ++k) {
            if (k == 2u) continue;   // unused: no models
            const bool here = placeInView(k, view);
            unsigned picture = kFsBlank;
            if (here) {
                picture = k == 0 ? kFsTileImage0 : k == 1 ? (lookNone_ ? kLookMainTileDim : kLookMainTile)
                        : kFsTileImage0 + 3u + k;   // 0 Effects; 1 App themes; 3 -> car picture ... 9 -> back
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
        for (unsigned i = 0; i < kPlaceFxEnd - kPlaceEffect0; ++i) {
            const int chosen = i < kPlaceLevel0 - kPlaceEffect0 ? effectWanted_ : level_ + static_cast<int>(kPlaceLevel0 - kPlaceEffect0);
            // the App themes pages use the same tiles and rings (the first 15 places) with their own pictures
            const bool look = (lookApps || lookList) && i < kLookCells;
            dash_.image(kFxTileModel0 + i, fx ? kFxTileImage0 + 2u * i + (chosen == static_cast<int>(i) ? 1u : 0u)
                                           : look ? lookTile(i, lookApps) : kFsBlank);
            dash_.image(kFxRingModel0 + i, (fx || look) && knob_ == kPlaceEffect0 + i ? kFxRingImage : kFsBlank);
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
            const bool colours = view == kViewColours, used = sport && gauge_ == static_cast<int>(k);
            dash_.image(kAccColourOverlay0 + k, colours && k == active ? kAccActive0 + accentBar(k)
                                                : used ? kAccActive0 + accentBar(k == 1u ? active : k ? k - 1u : 0u) : kFsBlank);
            dash_.image(kAccColourRing0 + k, (colours || sport) && knob_ == kPlaceColour0 + k ? kAccColourRing : kFsBlank);
        }

        // the Sport displays page: the accent colour's bar, the three switches, and two lines for the tile the knob is on
        dash_.image(kSportBgModel, sport ? kSportBgImage : kFsBlank);
        dash_.image(kSportBar[0], sport && known ? kAccMainEdge0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.image(kSportBar[1], sport && known ? kAccMainBody0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.image(kSportTilesModel, !sport ? kFsBlank : kSportTiles0 + (!driveHere_ ? 2u : dyno_ == 1 ? 1u : 0u));
        dash_.image(kSportRingModel, sport && knob_ >= kPlaceDyno ? kSportRing0 + knob_ - kPlaceDyno : kFsBlank);
        for (unsigned i = 0; i < 2u; ++i) {
            char value[24];
            snprintf(value, sizeof value, i ? "%u Nm" : "%u hp", top_[i]);
            dash_.text(kSportTopText0 + i, !sport || !driveHere_ ? "" : top_[i] ? value : N_("Automatic"));
        }
        {
            const char *line = "", *more = "";
            char needs[144], drive[48];
            if (!sport) {
            } else if (knob_ >= kPlaceDyno && !driveHere_) {
                lookAppName("MDrive", drive, sizeof drive);
                snprintf(needs, sizeof needs, tr("This needs %s. Add it with the installer first."), drive);
                line = needs;
            } else if (knob_ == kPlaceDyno) {
                line = dyno_ == 1 ? N_("Press the knob: the needles show the car's own values again.")
                                  : N_("Press the knob: the needles show the Dyno's hp and torque.");
                more = dyno_ == kDynoNotHere ? N_("Switched off: not possible on this iDrive version.")
                       : dyno_ == kDynoFailed ? N_("Switched off by itself, because iDrive had restarted.") : N_("iDrive will be restarted.");
            } else if (knob_ >= kPlaceTop0) {
                line = knob_ == kPlaceTop0 ? N_("Press the knob: 300 to 1000 hp, then Automatic again.")
                                           : N_("Press the knob: 400 to 1200 Nm, then Automatic again.");
                more = topFailed_ ? N_("The setting could not be saved. Nothing changed.")
                       : dyno_ != 1 ? N_("Used while Dyno figures is on.")
                       : top_[knob_ - kPlaceTop0] ? N_("No restart needed. It shows while the engine is running.")
                                                  : N_("Automatic: BMW's own top, or more if the Dyno measured more.");
            } else if (knob_ == kPlaceColour0 + 1u && accentCurrent_ == 0) {
                line = N_("Choose an accent colour first.");
            } else {
                line = knob_ == kPlaceColour0 ? N_("Press the knob: BMW's own colour comes back.")
                       : knob_ == kPlaceColour0 + 1u ? N_("Press the knob: the Sport displays follow the accent colour.")
                                                     : N_("Press the knob: the Sport displays take this colour.");
                more = N_("iDrive will be restarted. Only for the BMW and BMW M themes.");
            }
            dash_.text(kSportLine0, line);
            dash_.text(kSportLine0 + 1u, more);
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
        const int bar = working || sportWork ? accentBar(accentTarget_) : themeWorking || lookWork ? accentBar(accentCurrent_) : -1;
        dash_.image(kAccWorkingBar[0], bar >= 0 ? kAccPreviewEdge0 + bar : kFsBlank);
        dash_.image(kAccWorkingBar[1], bar >= 0 ? kAccPreviewBody0 + bar : kFsBlank);
        dash_.text(kAccTextWorkTitle, working || sportWork ? accentTitle_ : themeWorking ? themeTitle_ : lookWork ? lookTitle_ : "");
        dash_.text(kAccTextWorkMsg, working || sportWork ? accentMsg_ : themeWorking ? themeMsg_ : lookWork ? lookMsg_ : "");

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
        for (unsigned k = 0; k < kThemeOurs; ++k) {
            dash_.image(kThemeOurDim0 + k, themes && !ourHave_[k] ? kThemeOurDimImage0 + k : kFsBlank);
            dash_.image(kThemeOurTick0 + k, themes && ours_ == static_cast<int>(k) ? kThemeOurTickImage : kFsBlank);
            dash_.image(kThemeOurRing0 + k, themes && knob_ == kPlaceOurs0 + k ? kThemeOurRingImage : kFsBlank);
        }
        const int hover = themes && knob_ >= kPlaceOurs0 && knob_ < kPlaceGauge ? static_cast<int>(knob_ - kPlaceOurs0) : -1;
        const bool gauge = themes && knob_ == kPlaceGauge;
        dash_.image(kGaugeRing, gauge ? kGaugeRingImage : kFsBlank);
        const bool missing = hover >= 0 && !ourHave_[hover] && can;
        char notHere[144];
        snprintf(notHere, sizeof notHere, tr("%s is not on this car yet."), hover >= 0 ? kThemeOurName[hover] : "");
        dash_.image(kThemeBar[0], themes && known ? kAccMainEdge0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.image(kThemeBar[1], themes && known ? kAccMainBody0 + accentBar(accentCurrent_) : kFsBlank);
        dash_.text(kThemeTextName, !main ? "" : isM ? "BMW M" : ours_ >= 0 ? kThemeOurName[ours_] : theme_ == kThemeOther ? N_("other theme") : theme_ != kThemeBmw ? N_("not available")
                                   : themePutBack_ ? N_("BMW (put back)") : "BMW");
        char kept[288];
        snprintf(kept, sizeof kept, tr("%s - used by BMW and BMW M"), name);
        dash_.text(kThemeTextColour, themes ? kept : "");
        const bool back = themePutBack_ && theme_ == kThemeBmw;
        dash_.text(kThemeTextLine0, !themes ? "" : missing ? notHere
                   : gauge ? N_("Press the knob: choose what BMW's Sport displays show, and in which colour.")
                   : back ? N_("BMW was put back by itself: iDrive ran for less than a minute twice in a row after the theme was set.")
                   : can ? N_("Press the knob on a theme: it is set and iDrive will be restarted.")
                   : theme_ == kThemeFactoryM ? N_("Your car already has the BMW M theme, so there is nothing to change here.")
                   : N_("This app can't change the theme on this iDrive version yet."));
        dash_.text(kThemeTextLine0 + 1u, !themes || !can || gauge ? "" : missing ? N_("Add it with the installer: Tools, iDrive themes.")
                   : back ? N_("Press BMW M to set it again. After the restart, open this app once and it stays.")
                   : N_("After choosing a theme, open this app once to keep it. If the screen stays black, BMW comes back by itself."));
        dash_.text(kThemeTextLine0 + 2u, themes && can && !missing && !gauge
                   ? N_("Your car's coding is not changed. Choose BMW to go back at any time.") : "");

        // App themes: the apps page (each app and its theme), one app's themes (8 a page), and their lines, which are
        // the theme page's three. Apps' and themes' names are shown as they are.
        char lookName[48], lookTitle[144];
        lookAppName(lookAppId_, lookName, sizeof lookName);
        for (unsigned i = 0; lookName[i]; ++i) lookName[i] = static_cast<char>(toupper(static_cast<unsigned char>(lookName[i])));
        snprintf(lookTitle, sizeof lookTitle, tr("%s THEMES"), lookName);
        dash_.text(kLookTitle, view == kViewSport ? N_("SPORT DISPLAYS") : lookApps || (view == kViewLooks && (notice || !lookAppId_[0])) ? N_("APP THEMES") : view == kViewLooks ? lookTitle : "");
        for (unsigned c = 0; c < kLookCells; ++c) {
            const bool here = lookApps && c < lookAppCount_;
            if (here) lookAppName(lookApps_list_[c].id, lookName, sizeof lookName);
            dash_.text(kLookName0 + c, here ? lookName : "", false);
            if (here && !lookApps_list_[c].use[0]) dash_.text(kLookSub0 + c, N_("not known"));
            else dash_.text(kLookSub0 + c, here ? lookApps_list_[c].use : "", false);
        }
        for (unsigned k = 0; k < kLookPerPage; ++k) {
            const unsigned at = lookPage_ * kLookPerPage + k;
            dash_.text(kLookText0 + k, lookList && at < lookCount_ ? lookItems_[at].shown : "", false);
        }
        char lookNote[144];
        snprintf(lookNote, sizeof lookNote, tr("Page %d of %d"), static_cast<int>(lookPage_) + 1, static_cast<int>(lookPages()));
        dash_.text(kLookNote, lookList && lookCount_ ? lookNote : "");
        if (lookApps || view == kViewLooks) {
            const int code = lookApps ? lookAppsCode_ : lookListCode_;
            const bool some = lookApps ? lookAppCount_ > 0u : lookCount_ > 0u;
            const bool none = code == 0 || code == 50 || code == 51, other = code == 53 || code == 55 || code == 56 || code == 64;
            const char* line0 = "";
            const char* line1 = "";
            if (lookWork || (!lookApps && !lookAppId_[0])) {}
            else if (lookDone_ && lookList) { line0 = lookDoneLine_; line1 = lookFinish(); }
            else if (some && lookApps) line0 = N_("Press the knob on an app to choose its theme.");
            else if (some) { line0 = N_("Press the knob on a theme to use it for this app."); line1 = lookFinish(); }
            else if (none) { line0 = lookResult(51); line1 = N_("Add them with the installer."); }
            else if (other) line0 = lookResult(code);
            dash_.text(kThemeTextLine0, line0);
            dash_.text(kThemeTextLine0 + 1u, line1);
            dash_.text(kThemeTextLine0 + 2u, "");
        }

        // Whose work this is, where every photo of this page shows it (2026-12-26); a name, so not translated
        dash_.text(kCopyText, main ? "(c) CalgonDD - free at github.com/CalgonDD/Custom-ID6-Apps" : "");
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
        if (themeShowWorking_ && !themeBusy() && !accentBusy()) themeShowWorking_ = false;
        if (lookShowWorking_ && !lookBusy()) lookShowWorking_ = false;
        lookDone_ = false;
        if (!lookRestart_ && !restartAsked_ && restart_job_ <= 0) lookNotice_ = 0;   // the restart was not accepted: read
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    // A press on knob place K of the accent pages (raAction 600 + K).
    template <unsigned K> bool onPress(const bmw::Parcel&) {
        if (K >= kPlaceColour0 && K <= kPlaceCustomTile && currentPage() == kSportPage) askGauge(static_cast<int>(K - kPlaceColour0));
        else if (K >= kPlaceColour0 && K < kPlaceCustomTile) askAccent(static_cast<int>(K - kPlaceColour0));
        else if (K >= kPlaceHue0 && K < kPlaceStrength0) selHue_ = K - kPlaceHue0;
        else if (K >= kPlaceStrength0 && K < kPlaceSet) selStrength_ = K - kPlaceStrength0;
        else if (K == kPlaceSet) askAccent(static_cast<int>(customIndex()));
        else if (K == kPlaceBmw || K == kPlaceM) askTheme(K == kPlaceM ? 1 : 0);
        else if (K == kPlaceDyno) askDyno();
        else if (K >= kPlaceTop0) askTop(K - kPlaceTop0);
        else if (K >= kPlaceOurs0) askTheme(2 + static_cast<int>(K - kPlaceOurs0));
        else if (K >= kPlaceEffect0 && K < kPlaceFxEnd && currentPage() == kLooksPage) lookPress(K - kPlaceEffect0);   // its places are the Effects page's
        else if (K >= kPlaceEffect0 && K < kPlaceLevel0) choose(static_cast<int>(K - kPlaceEffect0), level_);
        else if (K >= kPlaceLevel0 && K < kPlaceFxEnd) choose(effectWanted_, static_cast<int>(K - kPlaceLevel0));
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    // Every knob place's selectAction (500 + K) and the accent pages' presses (600 + K; 10, 77 and 103 open pages, 34 too on the colours page).
    template <unsigned K> void addPlaces(Place<K>) {
        action(500u + K, &Handler::execImpl<MTools, &MTools::onKnob<K> >);
        if (K >= kPlaceColour0 && K != kPlaceThemeTile && K != kPlaceGauge) action(600u + K, &Handler::execImpl<MTools, &MTools::onPress<K> >);
        addPlaces(Place<K + 1>());
    }
    void addPlaces(Place<kPlaces>) {}
    // The themes page's cell was pressed: Next / Previous page (round, nothing with one page), or a theme: record it (the
    // tick runs the program), the working view at once. A dim place does nothing.
    void lookPress(unsigned cell) {
        if (lookBusy() || accentBusy() || themeBusy()) return;
        const unsigned pages = lookPages();
        if (cell == kLookCellNext || cell == kLookCellPrev) {
            if (pages > 1u) lookPage_ = (lookPage_ + (cell == kLookCellNext ? 1u : pages - 1u)) % pages;
            return;
        }
        for (unsigned k = 0; k < kLookPerPage; ++k) {
            const unsigned at = lookPage_ * kLookPerPage + k;
            if (kLookCell[k] != cell || at >= lookCount_) continue;
            snprintf(lookTargetApp_, sizeof lookTargetApp_, "%s", lookAppId_);
            snprintf(lookTargetId_, sizeof lookTargetId_, "%s", lookItems_[at].id);
            snprintf(lookTargetShown_, sizeof lookTargetShown_, "%s", lookItems_[at].shown);
            lookSetAsked_ = lookShowWorking_ = true;
            lookDone_ = false;
            snprintf(lookTitle_, sizeof lookTitle_, tr("Setting %s..."), lookTargetShown_);
            snprintf(lookMsg_, sizeof lookMsg_, "%s", N_("Changing the theme. Please wait."));
        }
    }
    // A colour was pressed: record it (the tick runs the tool). Shown at once on the working view.
    void askAccent(int index) {
        if (accentBusy() || themeBusy() || lookBusy() || index < 0 || index >= static_cast<int>(kAccColours)) return;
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
        snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("iDrive will be restarted in a few seconds."));
    }
    // The Sport displays page: a colour, or the Dyno switch, was pressed (the tick does it). Where it is not possible the
    // page says so instead.
    static const char* gaugeName(int tile) { return tile == 0 ? N_("BMW's own colour") : tile == 1 ? N_("Accent colour") : kAccName[tile - 1]; }
    void sportWorking(const char* what) {
        accentShowWorking_ = true;
        snprintf(accentTitle_, sizeof accentTitle_, tr("Setting %s..."), tr(what));
        snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("iDrive will be restarted in a few seconds."));
    }
    void askGauge(int tile) {
        if (accentBusy() || themeBusy() || lookBusy() || (tile == 1 && accentCurrent_ == 0)) return;
        gaugeAsked_ = gaugeTarget_ = tile;
        accentTarget_ = tile == 0 ? 0 : tile == 1 ? accentCurrent_ : tile - 1;
        sportWorking(gaugeName(tile));
    }
    void askDyno() {
        if (accentBusy() || themeBusy() || lookBusy() || !driveHere_) return;
        dynoAsked_ = true;
        accentTarget_ = accentCurrent_;
        sportWorking(N_("Dyno figures"));
    }
    void readSport(uint64_t now) {
        sportChecked_ = now;
        driveHere_ = fileExists(kDriveApp);
        dyno_ = 0;
        FILE* f = fopen(kDynoFile, "r");
        if (f) { if (fscanf(f, "%d", &dyno_) != 1) dyno_ = 0; fclose(f); }
        top_[0] = top_[1] = 0;
        f = fopen(kTopFile, "r");
        if (f) { if (fscanf(f, "%4u %4u", &top_[0], &top_[1]) != 2) top_[0] = top_[1] = 0; fclose(f); }
        for (unsigned i = 0; i < 2u; ++i) if (top_[i] < kTopFirst[i] || top_[i] > kTopLast[i]) top_[i] = 0;
    }
    // Top hp, Top torque: the next step. Drive reads the file while it runs: no restart.
    void askTop(unsigned i) {
        if (accentBusy() || themeBusy() || lookBusy() || !driveHere_) return;
        top_[i] = top_[i] == 0 ? kTopFirst[i] : top_[i] >= kTopLast[i] ? 0u : top_[i] + kTopStep;
        topAsked_ = true;
    }
    // One of Drive's two small files, written whole as Drive does it; no text: the file goes.
    static bool saveFile(const char* path, const char* text) {
        char tmp[80];
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        if (!text) { unlink(path); return !fileExists(path); }
        FILE* f = fopen(tmp, "w");
        if (!f) return false;
        const bool ok = fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
        if (fclose(f) == 0 && ok && rename(tmp, path) == 0) return true;
        unlink(tmp);
        return false;
    }
    // A theme was pressed: as a colour (the tick runs the tool).
    const char* themeName() const { return themeTarget_ >= 2 ? kThemeOurName[themeTarget_ - 2] : themeTarget_ == 1 ? "BMW M" : "BMW"; }
    // Which of our packs are on the hard disk, and which one is in use (the tool's note; only read while one of ours shows).
    // disk false: only the note on the flash (at iDrive's start nothing of ours touches the hard disk on the HMI thread).
    void checkOurs(uint64_t now, bool disk = true) {
        char path[96], note[96] = "";
        if (disk) oursChecked_ = now;
        if (theme_ == kThemeOther) {
            FILE* f = fopen(kThemeChosen, "r");
            if (f) { if (!fgets(note, sizeof note, f)) note[0] = 0; fclose(f); }
            note[strcspn(note, "\r\n")] = 0;
        }
        ours_ = -1;
        for (unsigned i = 0; i < kThemeOurs; ++i) {
            snprintf(path, sizeof path, "%s/%s.pack", kThemePacks, kThemeOurFile[i]);
            if (disk) ourHave_[i] = fileExists(path);
            if (!strcmp(note, path)) ours_ = static_cast<int>(i);
        }
    }
    void askTheme(int m) {
        if (themeBusy() || accentBusy() || lookBusy() || (theme_ != kThemeBmw && theme_ != kThemeM && theme_ != kThemeOther)) return;
        if (m >= 2) {
            checkOurs(nowMs());
            if (!ourHave_[m - 2]) return;   // the page says where to get it
        }
        themeAsked_ = themeTarget_ = m;
        themeShowWorking_ = true;
        snprintf(themeTitle_, sizeof themeTitle_, tr("Setting %s..."), themeName());
        snprintf(themeMsg_, sizeof themeMsg_, "%s", m >= 2 ? N_("The first time takes a minute or two. iDrive will be restarted.")
                 : N_("iDrive will be restarted in a few seconds."));
    }
    // Car data for full-screen's step-aside rules (as MTemps; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); themeSeen(t); return true; }
    // A new theme on trial: a screen that stays black highlights no menu item, and iDrive stops within seconds (emulator
    // 2026-12-28). A healthy car can show one item only and then none (log of 2026-12-27), so one is enough.
    void themeSeen(const char* text) {
        const char* at = strstr(text, "\"focusIndex\":");
        if (at && atoi(at + 13) > 0 && !strstr(text, "GFXIDENTIFIER_INVALID")) themeShown_ = true;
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
        if (accent_job_ > 0 || theme_job_ > 0 || look_job_ > 0) return;   // another tool has /fs/sda0: start after it (a waiting colour waits for us)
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
            theme_job_ > 0 || themeAsked_ >= 0 || look_job_ > 0) return;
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
        gauge_ = fileExists(kAccentGauge) ? 1 : 0;
        if (gauge_ && (f = fopen(kAccentGauge, "r")) != 0) {
            char own[32] = "";
            if (!fgets(own, sizeof own, f)) own[0] = 0;
            fclose(f);
            own[strcspn(own, "\r\n")] = 0;
            if (strlen(own) == 6u) {
                gauge_ = -1;
                for (unsigned i = 1; i < kAccCustom0; ++i) if (!strcmp(kAccHex[i], own)) gauge_ = static_cast<int>(i) + 1;
            }
        }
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
        if (topAsked_) {
            char both[24];
            topAsked_ = false;
            snprintf(both, sizeof both, "%u %u\n", top_[0], top_[1]);
            topFailed_ = !saveFile(kTopFile, top_[0] || top_[1] ? both : 0);
            sportChecked_ = 0;   // shown as it is in the file
        }
        if (sportPage_.visible && (!sportChecked_ || now - sportChecked_ >= kThemePacksCheckMs)) readSport(now);
        if (accent_job_ > 0) {
            if (!mtools_reap(accent_job_, &code)) return;
            accent_job_ = -1;
            readAccentColour();
            if (accentJobKind_ == kAccJobUser) {
                if (code == 0 || code == 17) {
                    accentPutBack_ = false;
                    accentRestartPending_ = true;   // iDrive restarts by itself after a colour is set
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Done. iDrive restarts now."));
                } else if (code == 4) {
                    snprintf(accentTitle_, sizeof accentTitle_, tr("%s is already set"), accName(accentTarget_));
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Nothing to change. Turn the knob to choose another colour."));
                } else {
                    snprintf(accentTitle_, sizeof accentTitle_, tr("%s was not set"), accName(accentTarget_));
                    snprintf(accentMsg_, sizeof accentMsg_, "%s", accentResult(code));
                }
                trace_event("MTools", code == 0 || code == 17 ? "accent set" : "accent not set");
            } else if (accentJobKind_ == kAccJobGauge) {
                const bool done = code == 0 || code == 17;
                accentRestartPending_ = done;
                if (!done) snprintf(accentTitle_, sizeof accentTitle_, code == 4 ? tr("%s is already set") : tr("%s was not set"), tr(gaugeName(gaugeTarget_)));
                snprintf(accentMsg_, sizeof accentMsg_, "%s", done ? N_("Done. iDrive restarts now.")
                         : code == 4 ? N_("Nothing to change. Turn the knob to choose another colour.") : gaugeResult(code));
                trace_event("MTools", done ? "sport displays set" : "sport displays not set");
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
        if (picture_job_ > 0 || installAsked_ || restoreAsked_ || theme_job_ > 0 || look_job_ > 0) return;   // another tool has /fs/sda0
        if (accentAppsAsked_) {   // an app went back to its standard look: its buttons follow the colour again (as after an install)
            if (restart_job_ > 0) return;
            accentAppsAsked_ = false;
            const char* argv[] = {kAccentWorker, "--apps", 0};
            accentJobKind_ = kAccJobApps;
            accent_job_ = mtools_spawn(argv, kAccentLog);
            return;
        }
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
        if (gaugeAsked_ >= 0) {
            if (restart_job_ > 0) return;
            userAccentThisRun_ = true;
            accentJobKind_ = kAccJobGauge;
            const char* argv[] = {kAccentWorker, "--gauge", gaugeAsked_ == 0 ? "off" : gaugeAsked_ == 1 ? "on" : kAccHex[gaugeAsked_ - 1], 0};
            gaugeAsked_ = -1;
            accent_job_ = mtools_spawn(argv, kAccentLog);
            if (accent_job_ <= 0) {
                snprintf(accentTitle_, sizeof accentTitle_, tr("%s was not set"), tr(gaugeName(gaugeTarget_)));
                snprintf(accentMsg_, sizeof accentMsg_, "%s", N_("Could not start the colour tool. Nothing changed."));
            }
            return;
        }
        if (dynoAsked_) {
            if (restart_job_ > 0) return;
            dynoAsked_ = false;
            accentJobKind_ = kAccJobGauge;
            const bool on = dyno_ != 1;
            accentRestartPending_ = saveFile(kDynoFile, on ? "1 0 0\n" : 0);   // Drive reads it at the next iDrive start
            readSport(now);
            if (!accentRestartPending_) snprintf(accentTitle_, sizeof accentTitle_, "%s", N_("Dyno figures"));
            snprintf(accentMsg_, sizeof accentMsg_, "%s", accentRestartPending_ ? N_("Done. iDrive restarts now.")
                     : N_("The setting could not be saved. Nothing changed."));
            trace_event("MTools", !accentRestartPending_ ? "sport displays dyno not saved" : on ? "sport displays dyno on" : "sport displays dyno off");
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
    // So do two good starts: iDrive showed a menu item and ran for a minute (theme_tool.c, --used).
    void tickTheme(uint64_t now) {
        int code;
        if (themePage_.visible && now - oursChecked_ >= kThemePacksCheckMs) checkOurs(now);
        if (theme_job_ > 0) {
            if (!mtools_reap(theme_job_, &code)) return;
            theme_job_ = -1;
            {
                char line[48];
                snprintf(line, sizeof line, "theme %s exit %d", themeJobKind_ == kThemeJobStart ? "start"
                         : themeJobKind_ == kThemeJobOpened ? "opened" : themeJobKind_ == kThemeJobLong ? "long start"
                         : themeJobKind_ == kThemeJobUsed ? "good start" : themeTarget_ >= 2 ? kThemeOurFile[themeTarget_ - 2] : themeTarget_ == 1 ? "on" : "off", code);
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
                checkOurs(now, false);
            } else if (themeJobKind_ == kThemeJobUser) {
                if (code == 0 || code == 17) {
                    themeRestartPending_ = true;
                    snprintf(themeMsg_, sizeof themeMsg_, "%s", themeTarget_ >= 1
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
            accentRestartPending_ || look_job_ > 0) return;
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
            mode = themeAsked_ >= 2 ? "--theme" : themeAsked_ == 1 ? "--on" : "--off";
            if (themeAsked_ >= 2) snprintf(themePack_, sizeof themePack_, "%s/%s.pack", kThemePacks, kThemeOurFile[themeAsked_ - 2]);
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
                   now - started_ >= (themeShown_ ? kThemeGoodMs : kThemeLongMs)) {
            themeLongDone_ = true;
            if (!fileExists(kThemeProbation)) return;
            mode = themeShown_ ? "--used" : "--long";
            themeJobKind_ = themeShown_ ? kThemeJobUsed : kThemeJobLong;
        }
        if (!mode) return;
        const bool pack = !strcmp(mode, "--theme");
        const char* argv[] = {kThemeWorker, mode, pack ? themePack_ : "--brand", pack ? "--brand" : brand_, pack ? brand_ : 0, 0};
        theme_job_ = mtools_spawn(argv, kThemeLog);
        if (theme_job_ <= 0 && themeJobKind_ == kThemeJobUser) {
            snprintf(themeTitle_, sizeof themeTitle_, tr("%s was not set"), themeName());
            snprintf(themeMsg_, sizeof themeMsg_, "%s", N_("Could not start the theme tool. Nothing changed."));
        }
    }

    // The look program (src/look_tool.c): what is stored (once, when the main page first shows), the apps, one app's
    // themes, a pressed theme. One program at a time, as tickAccent(); what it printed is read from its log.
    void tickLook(uint64_t now) {
        int code;
        if (!lookStatusDone_ && main_.visible) lookStatusDone_ = lookStatusAsked_ = true;
        if (look_job_ > 0) {
            if (!lookJobStopped_ && now - lookJobSince_ >= kLookMaxMs) {   // every file is a whole old or a whole new one
                lookJobStopped_ = true;
                kill(look_job_, SIGKILL);
                trace_event("MTools", "look program stopped after two minutes");
            }
            if (!mtools_reap(look_job_, &code)) return;
            look_job_ = -1;
            lookFinished(code);
            return;
        }
        if (!lookStatusAsked_ && !lookAppsAsked_ && !lookLooksAsked_ && !lookSetAsked_) return;
        if (picture_job_ > 0 || installAsked_ || restoreAsked_ || accent_job_ > 0 || accentAsked_ >= 0 || accentAppsAsked_ ||
            accentRestartPending_ || theme_job_ > 0 || themeAsked_ >= 0 || themeRestartPending_) return;
        if (restart_job_ > 0) {   // iDrive is about to restart: nothing is started
            if (lookSetAsked_) lookNotSet(N_("iDrive is restarting. Try again afterwards."));
            lookSetAsked_ = false;
            return;
        }
        const char* argv[5] = {kLookWorker, "--list", 0, 0, 0};
        if (lookSetAsked_) {
            lookSetAsked_ = false;
            lookJobKind_ = kLookJobSet;
            argv[1] = "--set"; argv[2] = lookTargetApp_; argv[3] = lookTargetId_;
        } else if (lookLooksAsked_) {
            lookLooksAsked_ = false;
            lookJobKind_ = kLookJobLooks;
            snprintf(lookJobApp_, sizeof lookJobApp_, "%s", lookAppId_);
            argv[2] = lookJobApp_;
        } else if (lookAppsAsked_) {
            lookAppsAsked_ = false;
            lookJobKind_ = kLookJobApps;
        } else {
            lookStatusAsked_ = false;
            lookJobKind_ = kLookJobStatus;
            argv[1] = "--status";
        }
        unlink(kLookLog);   // only this run's answer is ever read
        lookJobSince_ = now;
        lookJobStopped_ = false;
        look_job_ = mtools_spawn(argv, kLookLog);
        if (look_job_ <= 0 && lookJobKind_ == kLookJobSet) lookNotSet(lookResult(-1));
    }
    void lookNotSet(const char* why) {
        lookCheck_ = false;
        snprintf(lookTitle_, sizeof lookTitle_, tr("%s was not set"), lookTargetShown_);
        snprintf(lookMsg_, sizeof lookMsg_, "%s", why);
    }
    // The theme was changed: back on the list with the line that says so; the colour tool's saved pictures follow.
    void lookSet() {
        char name[48];
        lookCheck_ = lookShowWorking_ = false;
        lookDone_ = lookRestart_ = true;
        lookAppName(lookTargetApp_, name, sizeof name);
        snprintf(lookDoneLine_, sizeof lookDoneLine_, tr("Done. %s now uses %s."), name, lookTargetShown_);
        if (!strcmp(lookTargetApp_, lookAppId_))
            for (unsigned i = 0; i < lookCount_; ++i) if (!strcmp(lookItems_[i].id, lookTargetId_)) lookInUse_ = static_cast<int>(i);
        for (unsigned i = 0; i < lookAppCount_; ++i)
            if (!strcmp(lookApps_list_[i].id, lookTargetApp_))
                snprintf(lookApps_list_[i].use, sizeof lookApps_list_[i].use, "%s", lookTargetShown_);
        // The colour tool keeps each app's standard pictures (MTools-accent/apps/<App>/) to recolour them. Back on the
        // standard look it does that again (--apps, as after an install); with another look those copies must go, or it
        // could take that look for its own work and put the standard pictures over it (install.go reapplyAccent).
        if (!strcmp(lookTargetId_, "Current")) { accentAppsAsked_ = true; return; }
        static const char* const names[] = {"screen.pak", "ALL_Images.zip", "MShift_screen.pak", "MBoost_screen.pak",
                                            "MTemps_screen.pak", "MLaunch_screen.pak", "MStrobe_screen.pak"};
        for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
            char path[200];
            snprintf(path, sizeof path, "%s/%s/%s_%s", kAccentApps, lookTargetApp_, lookTargetApp_, names[i]);
            unlink(path);
        }
    }
    // The program ended: read what it printed (bounded; only whole lines of the expected form count).
    void lookFinished(int code) {
        static char out[16384];
        size_t n = 0;
        FILE* f = fopen(kLookLog, "r");
        if (f) { n = fread(out, 1, sizeof out - 1u, f); fclose(f); }
        out[n] = 0;
        if (lookJobKind_ == kLookJobSet) {
            char line[120];
            snprintf(line, sizeof line, "look %s %s exit %d", lookTargetApp_, lookTargetId_, code);
            trace_event("MTools", line);
            if (code == 0) lookSet();
            else if (code == 4) {
                snprintf(lookTitle_, sizeof lookTitle_, tr("%s is already set"), lookTargetShown_);
                snprintf(lookMsg_, sizeof lookMsg_, "%s", N_("Nothing to change."));
            } else if (code == -1 && !strcmp(lookTargetApp_, lookAppId_)) {
                lookCheck_ = lookLooksAsked_ = true;   // not said how it ended (mtools_reap): the list shows which theme is in use
            } else lookNotSet(lookResult(code));
            return;
        }
        if (lookJobKind_ == kLookJobLooks && strcmp(lookJobApp_, lookAppId_) != 0) return;   // another app's page by now
        unsigned apps = 0, looks = 0;
        int inUse = -1, stored = -1;
        for (char* at = out; ; ) {
            char* end = strchr(at, '\n');
            if (!end) break;   // a line that is not whole is not read
            *end = 0;
            const char* s = at;
            at = end + 1;
            if (lookJobKind_ == kLookJobStatus) {   // "disk=yes|no|notready apps=<n>"
                char disk[16];
                int count = 0;
                if (sscanf(s, "disk=%15[a-z] apps=%d", disk, &count) == 2) stored = !strcmp(disk, "yes") && count > 0 ? 1 : 0;
            } else if (lookJobKind_ == kLookJobApps && !strncmp(s, "app ", 4) && apps < kLookCells) {
                LookApp a;   // "app <App> <Look or ?> <pending Look or -> [the look's name to show]"
                char use[33], pending[33];
                s += 4;
                if (!lookWord(s, a.id, sizeof a.id)) continue;
                const bool known = !(s[0] == '?' && s[1] == ' ');
                if (!known) s += 2;
                else if (!lookWord(s, use, sizeof use)) continue;
                if (!lookWord(s, pending, sizeof pending)) continue;
                a.use[0] = 0;
                if (known) lookShown(s, use, a.use, sizeof a.use);
                lookApps_list_[apps++] = a;
            } else if (lookJobKind_ == kLookJobLooks && !strncmp(s, "look ", 5) && looks < static_cast<unsigned>(kLookMaxLooks)) {
                LookItem& l = lookItems_[looks];   // "look <Look> <* in use, or -> <its name to show>"
                s += 5;
                if (!lookWord(s, l.id, sizeof l.id) || (s[0] != '*' && s[0] != '-') || s[1] != ' ') continue;
                if (s[0] == '*') inUse = static_cast<int>(looks);
                lookShown(s + 2, l.id, l.shown, sizeof l.shown);
                ++looks;
            }
        }
        if (lookJobKind_ == kLookJobStatus) {
            if (stored >= 0) lookNone_ = stored == 0;   // no answer: the tile stays as it is
        } else if (lookJobKind_ == kLookJobApps) {
            lookAppCount_ = apps;
            lookAppsCode_ = code;
            if (apps) lookNone_ = false;
            else if (code == 0 || code == 50 || code == 51) lookNone_ = true;
        } else {
            lookCount_ = looks;
            lookInUse_ = inUse;
            lookListCode_ = code;
            if (lookPage_ >= lookPages()) lookPage_ = 0;
            if (!lookCheck_) return;
            if (inUse >= 0 && !strcmp(lookItems_[inUse].id, lookTargetId_)) lookSet();
            else lookNotSet(lookResult(-1));
        }
    }

    void tickRestart() {
        int code;
        if (restart_job_ > 0) {
            if (!mtools_reap(restart_job_, &code)) return;
            restart_job_ = -1;
            if (code != 0) snprintf(restartText_, sizeof restartText_,
                                    tr("The restart was not accepted (code %d). iDrive keeps running."), code);
            if (code != 0 && lookNotice_) {   // stays until the page is left or the knob moves
                snprintf(lookTitle_, sizeof lookTitle_, "%s", N_("iDrive did not restart"));
                snprintf(lookMsg_, sizeof lookMsg_, tr("The restart was not accepted (code %d). Choose Restart iDrive to see it."), code);
            }
            if (code != 0 && accentRestarting_) {
                if (accentJobKind_ == kAccJobGauge) snprintf(accentTitle_, sizeof accentTitle_, "%s", N_("iDrive did not restart"));
                else snprintf(accentTitle_, sizeof accentTitle_, tr("%s is set"), accName(accentTarget_));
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
        // Only there: on any other page (another app, the reversing camera) a restart would come out of nowhere.
        // The page says so first, so nobody takes the black screen for a crash (2026-12-27).
        if (!main_.visible || !main_.focused) lookNotice_ = 0;
        else if (lookRestart_ && !lookBusy() && !accentAppsAsked_ && accent_job_ <= 0 && accentAsked_ < 0 && theme_job_ <= 0 &&
                 themeAsked_ < 0 && picture_job_ <= 0 && !installAsked_ && !restoreAsked_) {
            const uint64_t now = nowMs();
            if (!lookNotice_) {
                lookNotice_ = now;
                snprintf(lookTitle_, sizeof lookTitle_, "%s", N_("iDrive restarts now"));
                snprintf(lookMsg_, sizeof lookMsg_, "%s", N_("This is normal: your new app themes need it. The screen goes black and comes back by itself."));
            } else if (now - lookNotice_ >= kLookNoticeMs) {
                lookRestart_ = false;
                restartAsked_ = true;
            }
        }
        if (!restartAsked_) return;
        // An app's theme is being changed, or its buttons recoloured afterwards: the restart waits for it (seconds).
        if (look_job_ > 0 || lookBusy() || accentAppsAsked_ || (accent_job_ > 0 && accentJobKind_ == kAccJobApps)) return;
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
          accentAsked_(-1), accentTarget_(-1), accent_job_(-1), accentJobKind_(kAccJobUser), gauge_(0), gaugeAsked_(-1), dyno_(0), dynoAsked_(false), driveHere_(false), topAsked_(false), topFailed_(false), sportChecked_(0), accentRestartPending_(false),
          accentRestarting_(false), accentShowWorking_(false), accentGuardStartDone_(false),
          accentGuardHealthyDone_(false), accentProbationAtStart_(false), userAccentThisRun_(false), selHue_(0),
          selStrength_(kAccStrengths - 1u), theme_(kThemeUnknown), themeAsked_(-1), ours_(-1), ourHave_(), oursChecked_(0), themeTarget_(0), theme_job_(-1),
          themeJobKind_(kThemeJobStart), themeRestartPending_(false), themeRestarting_(false), themeShowWorking_(false),
          themePutBack_(false), themeStartDone_(false), themeOpenedDone_(false), userThemeThisRun_(false), themeProbationAtStart_(false),
          themeLongDone_(false), themeShown_(false), look_job_(-1), lookJobKind_(kLookJobStatus),
          lookJobSince_(0), lookJobStopped_(false), lookStatusDone_(false), lookStatusAsked_(false), lookAppsAsked_(false),
          lookLooksAsked_(false), lookSetAsked_(false), lookNone_(false), lookPlain_(false), lookAppCount_(0),
          lookAppsCode_(kLookWaiting), lookCount_(0), lookPage_(0), lookInUse_(-1), lookListCode_(kLookWaiting),
          lookShowWorking_(false), lookCheck_(false), lookRestart_(false), lookNotice_(0), lookDone_(false), accentAppsAsked_(false) {
        lookJobApp_[0] = lookAppId_[0] = lookTargetApp_[0] = lookTargetId_[0] = lookTargetShown_[0] = 0;
        lookTitle_[0] = lookMsg_[0] = lookDoneLine_[0] = 0;
        memset(pageKnob_, 0, sizeof pageKnob_);
        pageKnob_[kViewMain] = 0u;
        pageKnob_[kViewPicture] = 5u;
        pageKnob_[kViewRestart] = 8u;   // the restart pages: Back (on the left since 2026-11-30)
        pageKnob_[kViewColours] = pageKnob_[kViewSport] = kPlaceColour0;
        pageKnob_[kViewCustom] = kPlaceHue0;
        pageKnob_[kViewTheme] = kPlaceBmw;
        pageKnob_[kViewEffects] = kPlaceEffect0;
        pageKnob_[kViewLookApps] = pageKnob_[kViewLooks] = kPlaceEffect0;
        memset(&main_, 0, sizeof main_);
        memset(&picture_, 0, sizeof picture_);
        memset(&restart_, 0, sizeof restart_);
        memset(&restartFromPicture_, 0, sizeof restartFromPicture_);
        memset(&accent_, 0, sizeof accent_);
        memset(&custom_, 0, sizeof custom_);
        memset(&themePage_, 0, sizeof themePage_);
        memset(&effects_, 0, sizeof effects_);
        memset(&lookApps_, 0, sizeof lookApps_);
        memset(&looks_, 0, sizeof looks_);
        memset(&sportPage_, 0, sizeof sportPage_);
        gaugeTarget_ = 0;
        top_[0] = top_[1] = 0;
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
        listen<kLookAppsPage, kEventVisible>();   listen<kLookAppsPage, kEventFocus>();
        listen<kLooksPage, kEventVisible>();      listen<kLooksPage, kEventFocus>();
        listen<kSportPage, kEventVisible>();      listen<kSportPage, kEventFocus>();
        {
            Handler h;
            h.m_obj = this;
            h.m_exec = &Handler::execImpl<MTools, &MTools::onPreview>;
            addHandler(196u, kEventVisible, h);
        }
        themeProbationAtStart_ = fileExists(kThemeProbation);
        {   // App themes names the apps as the car does: the installer takes the M out of this app's own page file too
            static char page[8192];
            size_t n = 0;
            FILE* f = fopen(kLookOwnPage, "r");
            if (f) { n = fread(page, 1, sizeof page - 1u, f); fclose(f); }
            page[n] = 0;
            lookPlain_ = n > 0u && !strstr(page, "text=\"MTools\"");
        }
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
        tickLook(now);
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
