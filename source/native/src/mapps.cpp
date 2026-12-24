// M Apps (2026-12-07, owner-approved MAPPS_DESIGN_2026-12-07.md): MShift, MBoost, MTemps, MLaunch and MStrobe as one
// iDrive app, a strip of five labelled buttons on the left of each app's page.
//
// The five apps' own sources are compiled here unchanged, each in its own namespace, on a stand-in for the plugin
// base class (bmw::SubApp, below) instead of bmw::PluginApp. The stand-in passes everything an app does to this
// plugin with the app's ids moved into its own range (src/mapps_ids.h, tools/make_mapps.py: MShift +6000, MBoost +0,
// MTemps +7000, MLaunch +8000, MStrobe +9000), so the merged plugin/MApps.xml and the apps agree:
//   - addHandler(state, event) / addHandler(action): registered with the id moved up;
//   - updateModel: the model moved up, and only for models the merged pages have (picture ids are translated to the
//     merged zip's; anything else is dropped - full-screen apps write nothing to their main page anyway);
//   - car data (CDS): one subscription per property for the whole plugin, each change handed to every app that asked
//     (five plugins each had their own before; one plugin registering the same property five times is unproven);
//   - post(): passed on; the five apps' poll keys are all different, so each data update goes back to its own app.
// Each app keeps its own worker, its own full-screen control port and its own visibility / focus rules: only the
// app whose page is open shows anything. Since v2 the five share one full-screen window (below). The packs (plugin/MApps_<App>_screen.pak) draw the strip; this plugin
// says which strip button has the knob ring (g_mapps_ring, sent with every "show": src/dash_ctl.h, src/mshift.cpp).
// The entry opens MShift (owner, 2026-12-07: "Always MShift").
//
// Single page (2026-12-08, owner: "it should all be one app"): the car trace showed iDrive previewing the page behind a
// strip button while the knob rested on it (the knob then jumped back up the strip) and keeping every page a strip
// button opened in its BACK history. So M Apps is now ONE iDrive page (kMAppsState). The strip buttons are plain
// raActions: the plugin switches the app itself - the one page's visibility / focus go to the active app only (the
// old one is told its page closed, the new one that it opened), the page's picture becomes the new app's and only
// the new app's own buttons (MLaunch's tiles, MStrobe's buttons) are shown and selectable (setProperty). BACK leaves
// M Apps like any other page.
#define MAPPS_SUB 1
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MApps"
#endif
#ifndef MAPPS_DIR
#define MAPPS_DIR "/var/opt/hmi/data/ID5/Plugins/MApps/"
#endif

#include "plugin_factory.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "mapps_ids.h"
#include "lang.h"   /* before the apps' namespaces: one tr() for all five (src/lang.h) */

class MApps;

// The strip button with the knob ring, -1 = none. Read by every app's full-screen "show".
static int g_mapps_ring = -1;
static int g_mapps_ring_saved = -1;   // the strip's ring while MStrobe's pattern page is open
static inline int mapps_ring() { return g_mapps_ring; }
static unsigned g_mapps_props_seq = 0;   // + 1 each applyPage: MStrobe sets its own view's buttons again after it
static inline unsigned mapps_props_seq() { return g_mapps_props_seq; }

// A page event the plugin hands to an app itself (src/plugin_factory.h PAGE_BOOL): no Parcel is built for it (whether
// one the plugin writes can be read back is unproven) - the app's read of this one placeholder gives the value.
static const bmw::Parcel* g_mapps_fake = 0;
static bool g_mapps_fake_value = false;
static inline bool mapps_read_bool(const bmw::Parcel& p, bool& v) {
    if (&p == g_mapps_fake) {
        v = g_mapps_fake_value;
        return true;
    }
    return p.readBool(v);
}

namespace bmw {
// The stand-in base class: what the five apps use of bmw::PluginApp, passed to the M Apps plugin.
class SubApp {
public:
    SubApp(IDispatcher&, BasicString<char>, unsigned, unsigned, RHMIInterfaceVersion, const Bundle&, const Bundle&);
    virtual ~SubApp() {}
    virtual bool onInit() { return true; }
    virtual bool onFinalize() { return true; }
    virtual bool invokeDataUpdate(unsigned, const Parcel&) { return false; }   // not this app's key
    void updateModel(unsigned model, const BasicString<char>& value);
    void updateModel(unsigned model, const ImageID& image);
    void updateModel(unsigned model, bool value);
    void setProperty(unsigned component, unsigned property, const Parcel& value);   // MStrobe's two views
    void addHandler(unsigned action, const Delegate<bool, const Parcel&>& delegate);
    void addHandler(unsigned state, unsigned event, const Delegate<bool, const Parcel&>& delegate);
    void cdsAddPropertyChangedEventHandler(BasicString<char>& property, unsigned id,
                                           const Delegate<bool, const BasicString<unsigned short>&>& delegate);
    void post(const Message& message, unsigned delay);
    unsigned mappsIndex() const { return index_; }

private:
    bool hasModel(unsigned model) const;
    ::MApps* host_;
    unsigned index_;
};
}

#define PluginApp SubApp
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "cds_oil.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "small_file.h"
#include "gauge_core.h"
#include "screen_control.h"
#include "drive_frame.h"
#include "shift_assets.h"
#include "warm_frame.h"
#include "warm_progress.h"
#include "dial_scales.h"
#include "boost_prefs.h"
#include "launch_records.h"
#include "launch_timer.h"

// ---- M Apps v2 (2026-12-07, owner-approved MAPPS_V2_DESIGN_2026-12-07.md): one full-screen window for all five ----
// mapps-screen-qnx (src/mapps_screen.c) listens on every app's own control port and draws whichever app is in front,
// so the five apps' controllers (src/mshift.cpp, src/dash_ctl.h) keep their rules and only these hooks change under
// MAPPS_SUB: the program is started once here (not per app), never ended by one app, told which app is in front the
// moment a strip button is pressed or a page opens, and a page's own hides right after a strip press are "soft" so the
// window stays up while iDrive moves to the next page. Reverse and park distance control always take it down at once.
#ifndef MAPPS_SCREEN_PROGRAM
#define MAPPS_SCREEN_PROGRAM MAPPS_DIR "mapps-screen-qnx"
#endif
static const unsigned kMAppsSwitchMs = 1500u;   // a strip press: the old page's hides are soft for this long
// Car trace 2026-11-29 20:45: a real page open is "main_shown" then "main_focus_in" 1 ms later. Owner 2026-12-07: the
// knob resting on the MBoost strip button opened and closed the window. So inside M Apps a page that is made visible
// without getting the focus within this long (focus first counts too) never takes the window.
static const unsigned kMAppsFocusPairMs = 100u;
static pid_t g_mapps_screen = -1;
static int g_mapps_screen_fd = -1;
static uint64_t g_mapps_switch_until = 0;

static uint64_t mapps_now() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
}
// A datagram to the window program: never blocks, no iDrive write, so allowed in every handler.
static void mapps_screen_send(const char* text) {
    if (g_mapps_screen_fd < 0) {
        g_mapps_screen_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (g_mapps_screen_fd >= 0) fcntl(g_mapps_screen_fd, F_SETFD, FD_CLOEXEC);
        if (g_mapps_screen_fd < 0) return;
    }
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(MAPPS_SCREEN_HOST_PORT);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(g_mapps_screen_fd, text, strlen(text), 0, reinterpret_cast<struct sockaddr*>(&to), sizeof to);
}
// The window program, started once for all five apps; its pid is what each app keeps as its full-screen "child".
static pid_t mapps_screen_launch(const void* who) {
    if (g_mapps_screen > 0) reap_worker(g_mapps_screen);
    if (g_mapps_screen <= 0) {
        const char* args[] = {MAPPS_SCREEN_PROGRAM, "--dir", MAPPS_DIR, 0};
        g_mapps_screen = trace_launch("MApps", who, args, -1);
    }
    return g_mapps_screen;
}
// An app's reap: the program has ended (or was replaced) -> the app's copy of the pid goes.
static void mapps_screen_reap(pid_t& child) {
    if (g_mapps_screen > 0) reap_worker(g_mapps_screen);
    if (child > 0 && child != g_mapps_screen) child = -1;
}
static int mapps_screen_index(unsigned control_port) {
    const unsigned ports[kMAppsCount] = {SCREEN_CONTROL_PORT, MBOOST_SCREEN_CONTROL_PORT, MTEMPS_SCREEN_CONTROL_PORT,
                                         MLAUNCH_SCREEN_CONTROL_PORT, MSTROBE_SCREEN_CONTROL_PORT};
    for (unsigned k = 0; k < kMAppsCount; ++k)
        if (ports[k] == control_port) return static_cast<int>(k);
    return -1;
}
static void mapps_screen_front(unsigned k) {
    char text[24];
    snprintf(text, sizeof text, "active %u", k);
    mapps_screen_send(text);
}
// An app's page has opened (its control port names it).
static void mapps_screen_active(unsigned control_port) {
    const int k = mapps_screen_index(control_port);
    if (k >= 0) mapps_screen_front(static_cast<unsigned>(k));
}
// Is this hide one of the old page's own, right after a strip press? Never for reverse or park distance control.
static bool mapps_screen_soft(const char* why) {
    return mapps_now() < g_mapps_switch_until && strcmp(why, "reverse") != 0 && strcmp(why, "park_distance_control") != 0;
}
static void mapps_screen_quit() {
    mapps_screen_send("quit");
    if (g_mapps_screen > 0) kill(g_mapps_screen, SIGTERM);   // it takes the layer off on SIGTERM too
    g_mapps_screen = -1;
}

// ---- the five apps, unchanged, each in its own namespace ----
#define MSHIFT_WORKER MAPPS_DIR "mshift-qnx"
#define MSHIFT_SCREEN_PROGRAM MAPPS_SCREEN_PROGRAM
#define MSHIFT_SCREEN_PACK MAPPS_DIR "MApps_MShift_screen.pak"
namespace mapps_mshift {
#include "mshift.cpp"
}
#undef HMI_FAST_DRAW

#define MBOOST_WORKER MAPPS_DIR "mboost-collector-qnx"
#define MBOOST_DASH_PROGRAM MAPPS_SCREEN_PROGRAM
#define MBOOST_DASH_PACK MAPPS_DIR "MApps_MBoost_screen.pak"
namespace mapps_mboost {
#include "mboost.cpp"
}
#undef HMI_FAST_DRAW
#undef DASH_CTL_H

#define MTEMPS_WORKER MAPPS_DIR "mtemp-qnx"
#define MTEMPS_DASH_PROGRAM MAPPS_SCREEN_PROGRAM
#define MTEMPS_DASH_PACK MAPPS_DIR "MApps_MTemps_screen.pak"
namespace mapps_mtemps {
#include "mtemps.cpp"
}
#undef DASH_CTL_H

#define MLAUNCH_WORKER MAPPS_DIR "mlaunch-qnx"
#define MLAUNCH_DASH_PROGRAM MAPPS_SCREEN_PROGRAM
#define MLAUNCH_DASH_PACK MAPPS_DIR "MApps_MLaunch_screen.pak"
namespace mapps_mlaunch {
#include "mlaunch.cpp"
}
#undef DASH_CTL_H

#define MSTROBE_WORKER MAPPS_DIR "mstrobe-qnx"
#define MSTROBE_DASH_PROGRAM MAPPS_SCREEN_PROGRAM
#define MSTROBE_DASH_PACK MAPPS_DIR "MApps_MStrobe_screen.pak"
namespace mapps_mstrobe {
#include "mstrobe.cpp"
}
#undef PluginApp

// ---- the M Apps plugin ----
namespace {
MApps* g_building = 0;          // set while a sub-app is constructed: its SubApp base picks it up
unsigned g_building_index = 0;

typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> CdsHandler;

// An app's own button on the page with a selectAction (MLaunch's tiles, MStrobe's buttons): the knob is off the strip.
// The knob landing on another app's (hidden) button means iDrive did not hide it: traced, so the car shows it.
int g_mapps_active = 0;
// Room for every app's own buttons (issues 36, 65: 16 was too few, so the ring stayed on the strip on MStrobe's page).
#define MAPPS_ALL(what) ((sizeof kMAppsMShift##what + sizeof kMAppsMBoost##what + sizeof kMAppsMTemps##what + \
                          sizeof kMAppsMLaunch##what + sizeof kMAppsMStrobe##what) / sizeof(unsigned))
struct SelectThunk {
    Action inner;
    unsigned app;
    static bool exec(void* self, const bmw::Parcel& p) {
        SelectThunk* t = static_cast<SelectThunk*>(self);
        g_mapps_ring = -1;
        if (static_cast<int>(t->app) != g_mapps_active) {
            char event[48];
            snprintf(event, sizeof event, "knob_on_hidden app=%u active=%d", t->app, g_mapps_active);
            trace_event("MApps", event);
            return true;   // not the shown app's button: nothing happens
        }
        return t->inner.m_exec(t->inner.m_obj, p);
    }
};
SelectThunk g_select_thunks[MAPPS_ALL(Selects)];
unsigned g_select_count = 0;
// An app's own button pressed: only the shown app's do anything.
struct PressThunk {
    Action inner;
    unsigned app;
    static bool exec(void* self, const bmw::Parcel& p) {
        PressThunk* t = static_cast<PressThunk*>(self);
        if (static_cast<int>(t->app) != g_mapps_active) {
            char event[48];
            snprintf(event, sizeof event, "press_on_hidden app=%u active=%d", t->app, g_mapps_active);
            trace_event("MApps", event);
            return true;
        }
        return t->inner.m_exec(t->inner.m_obj, p);
    }
};
PressThunk g_press_thunks[MAPPS_ALL(Presses)];
unsigned g_press_count = 0;

// Gear / PDC as the apps see them (driving.gear, sensors.PDCStatus): the page closing for reverse or PDC is not
// leaving M Apps, so it comes back on the same app.
const int kMAppsReverseGear = 2, kMAppsPdcActive = 1;
int g_mapps_gear = -1, g_mapps_pdc = -1;
bool g_mapps_page_visible = false, g_mapps_page_focused = false;
bool g_mapps_keep = false;   // the page's next opening keeps the active app (settings, reverse, PDC) - else MShift
// The page's picture / buttons are only written while the screen is calm: the page open and focused, and no page open,
// focus gain or iDrive screen change (hmi.graphicalContext visibleContext) in the last kMAppsSettleMs. Car freeze
// 2026-12-08 01:47: the picture write ran 0.9 s after OPTION began opening and iDrive never answered it.
int mapps_first_number(const unsigned short* text);
uint64_t g_mapps_calm_at = 0;
int g_mapps_vc = -1;
// "visibleContext":N in the graphicalContext JSON (UTF-16), or -1.
int mapps_visible_context(const unsigned short* text) {
    static const char key[] = "visibleContext";
    if (!text) return -1;
    for (; *text; ++text) {
        unsigned i = 0;
        while (key[i] && text[i] == static_cast<unsigned char>(key[i])) ++i;
        if (!key[i]) return mapps_first_number(text + i);
    }
    return -1;
}
int mapps_first_number(const unsigned short* text) {
    if (!text) return -1;
    for (; *text; ++text)
        if (*text >= '0' && *text <= '9') {
            int v = 0;
            for (; *text >= '0' && *text <= '9'; ++text) v = v * 10 + (*text - '0');
            return v;
        }
    return -1;
}

// One car-data property: every app's handler for it.
struct CdsFan {
    char name[64];
    CdsHandler handlers[kMAppsCount * 2];
    unsigned count;
    unsigned short* last;        // the newest value, for an app that joins later (0: none yet)
    void keep(const unsigned short* text) {
        size_t n = 0;
        while (text && text[n]) ++n;
        unsigned short* copy = text ? static_cast<unsigned short*>(malloc((n + 1u) * sizeof *copy)) : 0;
        if (copy) memcpy(copy, text, (n + 1u) * sizeof *copy);
        free(last);
        last = copy;
    }
    static bool exec(void* self, const bmw::BasicString<unsigned short>& value) {
        CdsFan* f = static_cast<CdsFan*>(self);
        f->keep(value.raw());
        if (!strcmp(f->name, "driving.gear")) g_mapps_gear = mapps_first_number(value.raw());
        else if (!strcmp(f->name, "sensors.PDCStatus")) g_mapps_pdc = mapps_first_number(value.raw());
        else if (!strcmp(f->name, "hmi.graphicalContext")) {
            const int vc = mapps_visible_context(value.raw());
            if (vc != g_mapps_vc) {
                g_mapps_vc = vc;
                g_mapps_calm_at = mapps_now();
            }
        }
        if (!g_mapps_page_visible && (g_mapps_gear == kMAppsReverseGear || g_mapps_pdc == kMAppsPdcActive))
            g_mapps_keep = true;
        for (unsigned i = 0; i < f->count; ++i) f->handlers[i].m_exec(f->handlers[i].m_obj, value);
        return true;
    }
};
CdsFan g_cds[16];
unsigned g_cds_count = 0;

// The OPTION menu (tools/make_mapps.py): an act-at-once entry (MLaunch's units, MStrobe's patterns and tests) is the
// raAction alias kMAppsOptionAlias: the plugin switches to that app, as for a strip press, and runs the entry's own
// action kMAppsOptionRunMs later from a posted tick, so the app's own rules - MStrobe only acts with its page open -
// are unchanged. A settings entry runs its alias (kMAppsSettingsAlias) just before iDrive opens the settings page:
// coming back to the page then keeps the app it was on.
const unsigned kMAppsOptionKey = 0x4D415050u;   // "MAPP": run the waiting OPTION entry
const unsigned kMAppsPageKey = 0x4D415052u;     // "MAPR": the page's picture and buttons follow the active app
// The page's buttons go out a few per tick (full review M1): 54 writes in one callback held up the apps' own ticks, so
// the picture got no "show", hid after 1 s and quit after 5 s (13 s blank on the emulator). MStrobe writes 2 per tick.
const unsigned kMAppsButtonsPerTick = 4u, kMAppsSweepGapMs = 20u;
const unsigned kMAppsOptionRunMs = 700u, kMAppsOptionWaitMs = 5000u;
// HMI rule (car freezes 2026-11): no iDrive writes until 1.5 s after a page opens. The page's picture / buttons are
// written that long after it opens, at once on a switch while it is open (no transition then).
const unsigned kMAppsSettleMs = 1500u;
MApps* g_host = 0;
struct OptionThunk {
    Action inner;
    unsigned app, action;
    bool page;   // the entry also opens a page of the app's own (kMAppsPageAlias: MStrobe's pattern page)
    static bool exec(void* self, const bmw::Parcel&);
};
OptionThunk g_option_thunks[(sizeof kMAppsOptionAlias + sizeof kMAppsPageAlias) / sizeof kMAppsOptionAlias[0]];
unsigned g_option_count = 0;
const OptionThunk* g_option_pending = 0;
uint64_t g_option_deadline = 0;

const unsigned* const kModels[kMAppsCount] = {kMAppsMShiftModels, kMAppsMBoostModels, kMAppsMTempsModels,
                                              kMAppsMLaunchModels, kMAppsMStrobeModels};
const unsigned kModelCount[kMAppsCount] = {
    sizeof kMAppsMShiftModels / sizeof kMAppsMShiftModels[0], sizeof kMAppsMBoostModels / sizeof kMAppsMBoostModels[0],
    sizeof kMAppsMTempsModels / sizeof kMAppsMTempsModels[0], sizeof kMAppsMLaunchModels / sizeof kMAppsMLaunchModels[0],
    sizeof kMAppsMStrobeModels / sizeof kMAppsMStrobeModels[0]};
const unsigned (* const kImages[kMAppsCount])[2] = {kMAppsMShiftImages, kMAppsMBoostImages, kMAppsMTempsImages,
                                                    kMAppsMLaunchImages, kMAppsMStrobeImages};
const unsigned kImageCount[kMAppsCount] = {
    sizeof kMAppsMShiftImages / sizeof kMAppsMShiftImages[0], sizeof kMAppsMBoostImages / sizeof kMAppsMBoostImages[0],
    sizeof kMAppsMTempsImages / sizeof kMAppsMTempsImages[0], sizeof kMAppsMLaunchImages / sizeof kMAppsMLaunchImages[0],
    sizeof kMAppsMStrobeImages / sizeof kMAppsMStrobeImages[0]};
const unsigned* const kSelects[kMAppsCount] = {kMAppsMShiftSelects, kMAppsMBoostSelects, kMAppsMTempsSelects,
                                               kMAppsMLaunchSelects, kMAppsMStrobeSelects};
const unsigned kSelectCount[kMAppsCount] = {
    sizeof kMAppsMShiftSelects / sizeof kMAppsMShiftSelects[0], sizeof kMAppsMBoostSelects / sizeof kMAppsMBoostSelects[0],
    sizeof kMAppsMTempsSelects / sizeof kMAppsMTempsSelects[0], sizeof kMAppsMLaunchSelects / sizeof kMAppsMLaunchSelects[0],
    sizeof kMAppsMStrobeSelects / sizeof kMAppsMStrobeSelects[0]};
const unsigned* const kButtons[kMAppsCount] = {kMAppsMShiftButtons, kMAppsMBoostButtons, kMAppsMTempsButtons,
                                               kMAppsMLaunchButtons, kMAppsMStrobeButtons};
const unsigned kButtonCount[kMAppsCount] = {
    sizeof kMAppsMShiftButtons / sizeof kMAppsMShiftButtons[0], sizeof kMAppsMBoostButtons / sizeof kMAppsMBoostButtons[0],
    sizeof kMAppsMTempsButtons / sizeof kMAppsMTempsButtons[0], sizeof kMAppsMLaunchButtons / sizeof kMAppsMLaunchButtons[0],
    sizeof kMAppsMStrobeButtons / sizeof kMAppsMStrobeButtons[0]};
const unsigned char* const kButtonShown[kMAppsCount] = {kMAppsMShiftButtonShown, kMAppsMBoostButtonShown,
                                                        kMAppsMTempsButtonShown, kMAppsMLaunchButtonShown,
                                                        kMAppsMStrobeButtonShown};
const unsigned* const kPresses[kMAppsCount] = {kMAppsMShiftPresses, kMAppsMBoostPresses, kMAppsMTempsPresses,
                                               kMAppsMLaunchPresses, kMAppsMStrobePresses};
const unsigned kPressCount[kMAppsCount] = {
    sizeof kMAppsMShiftPresses / sizeof kMAppsMShiftPresses[0], sizeof kMAppsMBoostPresses / sizeof kMAppsMBoostPresses[0],
    sizeof kMAppsMTempsPresses / sizeof kMAppsMTempsPresses[0], sizeof kMAppsMLaunchPresses / sizeof kMAppsMLaunchPresses[0],
    sizeof kMAppsMStrobePresses / sizeof kMAppsMStrobePresses[0]};
const char* const kNames[kMAppsCount] = {"MShift", "MBoost", "MTemps", "MLaunch", "MStrobe"};
}

class MApps : public bmw::PluginApp {
public:
    MApps(bmw::IDispatcher& dispatcher, bmw::BasicString<char> name, unsigned major, unsigned minor,
          bmw::RHMIInterfaceVersion rhmi, const bmw::Bundle& config, const bmw::Bundle& resources)
        : bmw::PluginApp(dispatcher, name, major, minor, rhmi, config, resources), applied_(0),
          page_tick_(false), sweep_app_(-1), sweep_pos_(0), sweep_shown_(0), sweep_hidden_(0) {
        memset(main_, 0, sizeof main_);
        g_host = this;
        g_mapps_active = 0;
        g_building = this;
        g_building_index = 0;
        sub_[0] = new mapps_mshift::MShift(dispatcher, name, major, minor, rhmi, config, resources);
        g_building_index = 1;
        sub_[1] = new mapps_mboost::MBoost(dispatcher, name, major, minor, rhmi, config, resources);
        g_building_index = 2;
        sub_[2] = new mapps_mtemps::MTemps(dispatcher, name, major, minor, rhmi, config, resources);
        g_building_index = 3;
        sub_[3] = new mapps_mlaunch::MLaunch(dispatcher, name, major, minor, rhmi, config, resources);
        g_building_index = 4;
        sub_[4] = new mapps_mstrobe::MStrobe(dispatcher, name, major, minor, rhmi, config, resources);
        g_building = 0;
    }
    virtual ~MApps() {
        for (unsigned k = kMAppsCount; k-- > 0;) delete sub_[k];
        if (g_host == this) g_host = 0;
    }
    virtual bool onInit() {
        g_mapps_ring = -1;
        g_mapps_active = 0;
        g_mapps_page_visible = g_mapps_page_focused = g_mapps_keep = false;
        applied_ = 0;   // the page as described: MShift's picture, every app's own buttons hidden
        sweep_app_ = -1;
        Action a;
        a.m_obj = this;
        a.m_exec = &Action::execImpl<MApps, &MApps::pageVisibility>;
        addHandler(kMAppsState, 11u, a);
        a.m_exec = &Action::execImpl<MApps, &MApps::pageFocus>;
        addHandler(kMAppsState, 1u, a);
        a.m_exec = &MApps::settingsAlias;
        for (unsigned i = 0; i < sizeof kMAppsSettingsAlias / sizeof kMAppsSettingsAlias[0]; ++i)
            addHandler(kMAppsSettingsAlias[i], a);
        addStrip<0>();
        for (unsigned k = 0; k < kMAppsCount; ++k) sub_[k]->onInit();
        return true;
    }
    virtual bool onFinalize() {
        for (unsigned k = kMAppsCount; k-- > 0;) sub_[k]->onFinalize();
        mapps_screen_quit();
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key == kMAppsPageKey) {   // the page's picture and buttons for the active app
            page_tick_ = false;
            applyPage();
            return true;
        }
        if (key == kMAppsOptionKey) {   // an OPTION entry of the app now shown
            const OptionThunk* t = g_option_pending;
            g_option_pending = 0;
            if (t && mapps_now() < g_option_deadline && static_cast<int>(t->app) == g_mapps_active) {
                char event[48];
                snprintf(event, sizeof event, "option_run app=%u action=%u", t->app, t->action);
                trace_event("MApps", event);
                bmw::Parcel none;
                t->inner.m_exec(t->inner.m_obj, none);
            }
            return true;
        }
        for (unsigned k = 0; k < kMAppsCount; ++k)
            if (sub_[k]->invokeDataUpdate(key, data)) return true;
        return bmw::PluginApp::invokeDataUpdate(key, data);
    }

    // From the stand-in (an app's ids already moved into its range).
    void subSetProperty(unsigned component, unsigned property, const bmw::Parcel& value) {   // bmw::SubApp
        setProperty(component, property, value);
    }
    void subHandler(unsigned app, unsigned action, const Action& delegate) {
        const unsigned options = sizeof kMAppsOptionAlias / sizeof kMAppsOptionAlias[0];
        for (unsigned i = 0; i < sizeof g_option_thunks / sizeof g_option_thunks[0]; ++i) {
            const bool page = i >= options;
            const unsigned* row = page ? kMAppsPageAlias[i - options] : kMAppsOptionAlias[i];
            if (row[1] != action || g_option_count >= sizeof g_option_thunks / sizeof g_option_thunks[0]) continue;
            OptionThunk& t = g_option_thunks[g_option_count++];
            t.inner = delegate;
            t.app = app;
            t.action = action;
            t.page = page;
            Action alias;
            alias.m_obj = &t;
            alias.m_exec = &OptionThunk::exec;
            addHandler(row[0], alias);
            if (page) return;   // no button of its own has this action
        }
        for (unsigned i = 0; i < kSelectCount[app]; ++i) {
            if (kSelects[app][i] != action || g_select_count >= sizeof g_select_thunks / sizeof g_select_thunks[0])
                continue;
            SelectThunk& t = g_select_thunks[g_select_count++];
            t.inner = delegate;
            t.app = app;
            Action wrapped;
            wrapped.m_obj = &t;
            wrapped.m_exec = &SelectThunk::exec;
            addHandler(action, wrapped);
            return;
        }
        if (isButtonAction(app, action) && g_press_count < sizeof g_press_thunks / sizeof g_press_thunks[0]) {
            PressThunk& t = g_press_thunks[g_press_count++];
            t.inner = delegate;
            t.app = app;
            Action wrapped;
            wrapped.m_obj = &t;
            wrapped.m_exec = &PressThunk::exec;
            addHandler(action, wrapped);
            return;
        }
        addHandler(action, delegate);
    }
    // An app's main-page visibility (11) / focus (1): the one page's go to it while it is the active app.
    void subMainHandler(unsigned app, unsigned event, const Action& delegate) {
        main_[app][event == 1u ? 1 : 0] = delegate;
    }
    void subCds(bmw::BasicString<char>& property, unsigned id, const CdsHandler& delegate) {
        const char* name = property.raw();
        for (unsigned i = 0; i < g_cds_count; ++i) {
            if (strcmp(g_cds[i].name, name)) continue;
            if (g_cds[i].count >= sizeof g_cds[i].handlers / sizeof g_cds[i].handlers[0]) return;
            g_cds[i].handlers[g_cds[i].count++] = delegate;
            // iDrive gives the current value once, at the first registration (emulator 2026-12-17: only MStrobe got the gear).
            if (g_cds[i].last) {
                const bmw::BasicString<unsigned short> value(g_cds[i].last);
                delegate.m_exec(delegate.m_obj, value);
            }
            return;
        }
        if (g_cds_count >= sizeof g_cds / sizeof g_cds[0] || strlen(name) >= sizeof g_cds[0].name) return;
        CdsFan& f = g_cds[g_cds_count++];
        snprintf(f.name, sizeof f.name, "%s", name);
        f.handlers[0] = delegate;
        f.count = 1;
        CdsHandler fan;
        fan.m_obj = &f;
        fan.m_exec = &CdsFan::exec;
        cdsAddPropertyChangedEventHandler(property, id, fan);
    }

    // App K is shown from now on (a strip press, an OPTION entry): the old app is told its page closed, the new one
    // that it opened (as iDrive would have, in the same order), then the page follows (posted tick).
    void switchTo(unsigned k, const char* why) {
        const int old = g_mapps_active;
        char event[64];
        if (static_cast<int>(k) == old) {
            snprintf(event, sizeof event, "switch app=%s why=%s already", kNames[k], why);
            trace_event("MApps", event);
            return;
        }
        g_mapps_switch_until = mapps_now() + kMAppsSwitchMs;   // the old app's hides are soft: the window stays
        mapps_screen_front(k);
        if (g_mapps_page_focused) deliver(static_cast<unsigned>(old), 1u, false);
        if (g_mapps_page_visible) deliver(static_cast<unsigned>(old), 11u, false);
        g_mapps_active = static_cast<int>(k);
        if (g_mapps_page_visible) deliver(k, 11u, true);
        if (g_mapps_page_focused) deliver(k, 1u, true);
        snprintf(event, sizeof event, "switch from=%s to=%s why=%s", kNames[old], kNames[k], why);
        trace_event("MApps", event);
        if (g_mapps_page_visible) postPage(mapps_now());
    }

private:
    static bool isButtonAction(unsigned app, unsigned action) {
        for (unsigned i = 0; i < kPressCount[app]; ++i)
            if (kPresses[app][i] && kPresses[app][i] == action) return true;
        return false;
    }

    // A page event to app K's own main-page handler (the bool travels beside the placeholder Parcel).
    void deliver(unsigned k, unsigned event, bool value) {
        const Action& a = main_[k][event == 1u ? 1 : 0];
        if (!a.m_exec) return;
        bmw::Parcel placeholder;
        g_mapps_fake = &placeholder;
        g_mapps_fake_value = value;
        a.m_exec(a.m_obj, placeholder);
        g_mapps_fake = 0;
    }
    // The one page opened / closed. A fresh opening (not back from settings, reverse or PDC) starts on MShift.
    bool pageVisibility(const bmw::Parcel& event) {
        bool show;
        if (!event.readBool(show) || show == g_mapps_page_visible) return true;
        if (show) {
            if (!g_mapps_keep && g_mapps_active != 0) {   // apps were all told closed when the page closed
                g_mapps_active = 0;
                mapps_screen_front(0);
            }
            g_mapps_keep = false;
            g_mapps_page_visible = true;
            g_mapps_calm_at = mapps_now();
            char text[48];
            snprintf(text, sizeof text, "page_shown app=%s", kNames[g_mapps_active]);
            trace_event("MApps", text);
            deliver(static_cast<unsigned>(g_mapps_active), 11u, true);
            postPage(g_mapps_calm_at + kMAppsSettleMs);
        } else {
            g_mapps_page_visible = false;
            if (g_mapps_gear == kMAppsReverseGear || g_mapps_pdc == kMAppsPdcActive) g_mapps_keep = true;
            trace_event("MApps", g_mapps_keep ? "page_hidden keep" : "page_hidden");
            deliver(static_cast<unsigned>(g_mapps_active), 11u, false);
        }
        return true;
    }
    bool pageFocus(const bmw::Parcel& event) {
        bool focused;
        if (!event.readBool(focused)) return true;
        g_mapps_page_focused = focused;
        deliver(static_cast<unsigned>(g_mapps_active), 1u, focused);
        if (focused) {   // back from OPTION / another screen: the page follows the active app once calm again
            g_mapps_calm_at = mapps_now();
            if (g_mapps_page_visible) postPage(g_mapps_calm_at + kMAppsSettleMs);
        }
        return true;
    }
    // A settings entry from OPTION: the page closes for that settings page and comes back on the same app.
    static bool settingsAlias(void*, const bmw::Parcel&) {
        g_mapps_keep = true;
        trace_event("MApps", "option_settings");
        return true;
    }
    // The page's picture and buttons follow the active app - from a posted tick, never in a handler, never sooner than
    // kMAppsSettleMs after the page opened.
    void postPage(uint64_t at) {
        if (page_tick_) return;
        page_tick_ = true;
        const uint64_t t = mapps_now();
        bmw::Parcel data;
        data.writeUInt32(kMAppsPageKey);
        post(bmw::Message(0x40000003u, data), at > t ? static_cast<unsigned>(at - t) : 0u);
    }
    void applyPage() {
        if (!g_mapps_page_visible) return;
        const unsigned k = static_cast<unsigned>(g_mapps_active);
        if (applied_ == static_cast<int>(k)) { sweep_app_ = -1; return; }
        if (!g_mapps_page_focused) {   // OPTION or another screen has the knob: wait for the focus to come back
            trace_event("MApps", "page_set_deferred why=no_focus");
            return;
        }
        const uint64_t t = mapps_now();
        if (t < g_mapps_calm_at + kMAppsSettleMs) {
            postPage(g_mapps_calm_at + kMAppsSettleMs);
            return;
        }
        if (sweep_app_ != static_cast<int>(k)) {   // a new app: its picture first, then the buttons a few per tick
            // Every write goes through the traced path, so the trace shows it and the freeze rescue covers it.
            {   // as trace_update() (debug_trace.h), which takes the apps' stand-in type in this file
                HmiTraceCall call("MApps", "model", this, kMAppsPlainModel);
#ifdef HMI_RESCUE
                rescue_write_begin();
#endif
                updateModel(kMAppsPlainModel, bmw::ImageID(kMAppsPlainImage[k]));
#ifdef HMI_RESCUE
                rescue_write_end();
#endif
            }
            sweep_app_ = static_cast<int>(k);
            sweep_pos_ = sweep_shown_ = sweep_hidden_ = 0;
        }
        {
            HmiTraceCall call("MApps", "props", this, k);
            unsigned budget = kMAppsButtonsPerTick, pos = 0;
            for (unsigned a = 0; a < kMAppsCount; ++a)
                for (unsigned i = 0; i < kButtonCount[a]; ++i, ++pos) {
                    if (pos < sweep_pos_ || !kButtons[a][i]) continue;
                    if (!budget) {   // the rest from the next tick
                        sweep_pos_ = pos;
                        postPage(mapps_now() + kMAppsSweepGapMs);
                        return;
                    }
                    --budget;
                    const bool on = a == k && kButtonShown[a][i];   // MStrobe's patterns view: its own to show
                    bmw::Parcel value(on);
                    bmw::Parcel value2(on);
#ifdef HMI_RESCUE
                    rescue_write_begin();
#endif
                    setProperty(kButtons[a][i], 2u, value);   // selectable
                    setProperty(kButtons[a][i], 3u, value2);  // visible
#ifdef HMI_RESCUE
                    rescue_write_end();
#endif
                    ++(on ? sweep_shown_ : sweep_hidden_);
                }
        }
        sweep_app_ = -1;
        applied_ = static_cast<int>(k);
        ++g_mapps_props_seq;
        char text[64];
        snprintf(text, sizeof text, "page_set app=%s buttons_shown=%u hidden=%u", kNames[k], sweep_shown_, sweep_hidden_);
        trace_event("MApps", text);
    }

    // The strip: a knob landing on button K shows the ring there; nothing switches.
    template <unsigned K> bool stripSelect(const bmw::Parcel&) {
        g_mapps_ring = static_cast<int>(K);
        char event[32];
        snprintf(event, sizeof event, "strip_knob on=%u", K);
        trace_event("MApps", event);
        return true;
    }
    // Strip button K pressed: that app is shown, in the same window, on the same page.
    template <unsigned K> bool stripPress(const bmw::Parcel&) {
        g_mapps_ring = static_cast<int>(K);
        char event[32];
        snprintf(event, sizeof event, "strip_press to=%u", K);
        trace_event("MApps", event);
        switchTo(K, "strip");
        return true;
    }
    template <unsigned K> void addStrip() {
        Action a;
        a.m_obj = this;
        a.m_exec = &Action::execImpl<MApps, &MApps::stripSelect<K> >;
        addHandler(kMAppsStripSelect0 + K, a);
        a.m_exec = &Action::execImpl<MApps, &MApps::stripPress<K> >;
        addHandler(kMAppsStripPress0 + K, a);
        addStrip<K + 1u>();
    }

    bmw::SubApp* sub_[kMAppsCount];
    Action main_[kMAppsCount][2];   // each app's main-page visibility [0] / focus [1] handler
    int applied_;                   // the app whose picture / buttons the page has
    bool page_tick_;                // a page tick is posted
    int sweep_app_;                 // the app whose buttons are being written, a few per tick (-1: none)
    unsigned sweep_pos_, sweep_shown_, sweep_hidden_;   // the next button (flat index) and the counts so far
};
template <> void MApps::addStrip<kMAppsCount>() {}

// ---- the stand-in's calls ----
namespace bmw {
SubApp::SubApp(IDispatcher&, BasicString<char>, unsigned, unsigned, RHMIInterfaceVersion, const Bundle&, const Bundle&)
    : host_(g_building), index_(g_building_index) {}

bool SubApp::hasModel(unsigned model) const {
    for (unsigned i = 0; i < kModelCount[index_]; ++i)
        if (kModels[index_][i] == model) return true;
    return false;
}
void SubApp::updateModel(unsigned model, const BasicString<char>& value) {
    model += kMAppsOffset[index_];
    if (hasModel(model)) host_->updateModel(model, value);
}
void SubApp::updateModel(unsigned model, const ImageID& image) {
    model += kMAppsOffset[index_];
    if (!hasModel(model)) return;
    for (unsigned i = 0; i < kImageCount[index_]; ++i)
        if (kImages[index_][i][0] == image.id) {
            host_->updateModel(model, ImageID(kImages[index_][i][1]));
            return;
        }
}
void SubApp::updateModel(unsigned model, bool value) {
    model += kMAppsOffset[index_];
    if (hasModel(model)) host_->updateModel(model, value);
}
// Only the shown app's own buttons, and never while another app is shown (its buttons are M Apps' to hide).
void SubApp::setProperty(unsigned component, unsigned property, const Parcel& value) {
    component += kMAppsOffset[index_];
    if (static_cast<int>(index_) != g_mapps_active) return;
    host_->subSetProperty(component, property, value);
}
void SubApp::addHandler(unsigned action, const Delegate<bool, const Parcel&>& delegate) {
    host_->subHandler(index_, action + kMAppsOffset[index_], delegate);
}
void SubApp::addHandler(unsigned state, unsigned event, const Delegate<bool, const Parcel&>& delegate) {
    if (state == 100u && (event == 11u || event == 1u)) {   // the app's main page is the one M Apps page now
        host_->subMainHandler(index_, event, delegate);
        return;
    }
    host_->addHandler(state + kMAppsOffset[index_], event, delegate);
}
void SubApp::cdsAddPropertyChangedEventHandler(BasicString<char>& property, unsigned id,
                                               const Delegate<bool, const BasicString<unsigned short>&>& delegate) {
    host_->subCds(property, id, delegate);
}
void SubApp::post(const Message& message, unsigned delay) { host_->post(message, delay); }
}

// ---- OPTION thunks ----
namespace {
bool OptionThunk::exec(void* self, const bmw::Parcel& p) {
    OptionThunk* t = static_cast<OptionThunk*>(self);
    char event[48];
    snprintf(event, sizeof event, "option_press app=%u action=%u", t->app, t->action);
    trace_event("MApps", event);
    if (!g_host) return true;
    if (t->page) g_mapps_keep = true;   // as a settings entry: coming back stays on this app
    g_host->switchTo(t->app, "option");
    if (t->page) return t->inner.m_exec(t->inner.m_obj, p);   // state only, and iDrive opens the page right after this
    g_option_pending = t;
    g_option_deadline = mapps_now() + kMAppsOptionWaitMs;
    bmw::Parcel data;   // a posted tick, not work in this handler
    data.writeUInt32(kMAppsOptionKey);
    g_host->post(bmw::Message(0x40000003u, data), kMAppsOptionRunMs);
    return true;
}
}

extern "C" {
PluginAppInfo pluginAppInfo = {1, "MApps", "owner-development", 1, create_app<MApps>, destroy_app};
}
