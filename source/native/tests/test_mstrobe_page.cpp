// MStrobe's plugin (src/mstrobe.cpp) on the host: the patterns view and the owner's own buttons (plan
// 2026-12-12-mstrobe-patterns Task 6; owner 2026-12-12: "you press option you can change "button 1" and select whatever
// pattern out of the list"). The real class with a stand-in worker launch. The patterns view is a second set of
// buttons on page 100, shown / hidden from the tick (setProperty), so it works the same inside M Apps' one page.
#include "bmw_list.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

uint64_t hmi_test_now = 10000;
HmiTestWrite hmi_test_writes[4096];
unsigned hmi_test_write_count = 0;
extern "C" int hmi_test_clock_gettime(clockid_t, struct timespec* out) {
    out->tv_sec = hmi_test_now / 1000;
    out->tv_nsec = (hmi_test_now % 1000) * 1000000;
    return 0;
}
extern "C" int hmi_test_open(const char*, int, ...) { errno = ENOENT; return -1; }
void* operator new(size_t size) { void* p = malloc(size); if (!p) abort(); return p; }
void operator delete(void* p) throw() { free(p); }

// ---- the stand-in worker: every run stays "running" until the test ends it ----
static char last_mode[32];
static unsigned launches = 0, kills = 0;
static int held = -1;
static bool running = false;
static const pid_t kJob = 7300;
static int test_kill(pid_t pid, int) { if (pid == kJob) ++kills; return 0; }
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*, char (&host)[16]) { snprintf(host, sizeof host, "127.0.0.1"); return true; }
static inline void reap_worker(pid_t& child) { if (child == kJob && !running) child = -1; }
static void end_run() { if (held >= 0) { close(held); held = -1; } running = false; }
#define DEBUG_TRACE_H
static inline void trace_event(const char*, const char*) {}
static inline void trace_start(const char*) {}
static inline void trace_stop() {}
class HmiTraceCall { public: HmiTraceCall(const char*, const char*, const void*, unsigned, bool = true) {} };
#include "../src/hmi_rescue.h"
template <class V> static inline void trace_update(bmw::PluginApp* app, const char*, unsigned id, const V& value) {
    rescue_write_begin(); app->updateModel(id, value); rescue_write_end();
}
static inline pid_t trace_launch(const char*, const void*, const char* const* args, int output) {
    unsigned i = 1;
    while (args[i + 1]) ++i;   // the pattern (or mode) is the last argument
    snprintf(last_mode, sizeof last_mode, "%s", args[i]);
    ++launches;
    end_run();
    held = dup(output);
    running = true;
    return kJob;
}
#define MSTROBE_DASH_PROGRAM "build/no-such-program"
#define MSTROBE_DASH_PACK "plugin/MStrobe_screen.pak"
#define MSTROBE_BUTTONS_FILE "build/test-mstrobe-buttons"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mstrobe.cpp"
#undef class

static MStrobe* make() {
    static bmw::IDispatcher dispatcher;
    static bmw::Bundle bundle;
    MStrobe* app = static_cast<MStrobe*>(pluginAppInfo.create(dispatcher, "host-test", bundle, bundle));
    assert(app->onInit());
    return app;
}
static void tick(MStrobe* app) { hmi_test_now += 2000; app->advance(hmi_test_now); }
static void open(MStrobe* app) { app->event(100, 11, true); app->event(100, 1, true); tick(app); }
static void press(MStrobe* app, unsigned action) { app->event(0, action, true); tick(app); }
static bool shown(MStrobe* app, unsigned component) {
    const int v = app->property(component, 3), s = app->property(component, 2);
    assert(v == s);   // visible and selectable always go together
    return v == 1;
}
static void expect_view(MStrobe* app, bool patterns) {
    for (unsigned i = 0; i < kMainTiles; ++i) assert(shown(app, kMainButton[i]) == !patterns);
    assert(shown(app, kPvButton[kPvBack]) == patterns && shown(app, kPvButton[kPvStop]) == patterns);
    for (unsigned t = 0; t < kTabCount; ++t) assert(shown(app, kPvButton[kPvTab0 + t]) == patterns);
}
// PATTERNS as on the car: its action, then iDrive opens page 101 over page 100; BACK (or knob-left) closes it.
static void patterns(MStrobe* app) {
    app->event(0, kMainAction[4], true);
    app->event(100, 1, false); app->event(101, 11, true); app->event(101, 1, true); tick(app);
}
static void back(MStrobe* app) {
    app->event(101, 1, false); app->event(101, 11, false); app->event(100, 1, true);
    hmi_test_now += 3000; app->advance(hmi_test_now); tick(app);
}
static unsigned pick_grid_shown(MStrobe* app) {
    unsigned n = 0;
    for (unsigned k = 0; k < 9; ++k) if (shown(app, kPickGridButton[k])) ++n;
    return n;
}
static void put_file(const char* text) {
    FILE* f = fopen(MSTROBE_BUTTONS_FILE, "w");
    assert(f);
    fputs(text, f);
    fclose(f);
}
static void expect_file(const char* want) {
    char got[64] = "";
    FILE* f = fopen(MSTROBE_BUTTONS_FILE, "r");
    if (f) { if (!fgets(got, sizeof got, f)) got[0] = 0; fclose(f); }
    if (strcmp(got, want)) { fprintf(stderr, "buttons file: expected \"%s\", got \"%s\"\n", want, got); abort(); }
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    mkdir("build", 0755);
    unlink(MSTROBE_BUTTONS_FILE);
    MStrobe* app = make();
    // no button writes during the page transition (the 1.5 s settle rule, 2026-11 car freezes; review 2026-12-12)
    app->event(100, 11, true); app->event(100, 1, true);
    app->advance(hmi_test_now + 1000);
    assert(app->propertyCalls() == 0);
    open(app);

    // main_tiles: Button 1-4 (today's FRONT, REAR, UK COVERT, CUSTOM), PATTERNS, STOP; knob order left to right
    expect_view(app, false);
    for (unsigned i = 0; i < kPvPlaces; ++i) assert(!shown(app, kPvButton[i]));
    // Emulator v19: the knob resting on PATTERNS makes iDrive preview page 101 (shown, no action). Not an open.
    app->event(101, 11, true); tick(app);
    assert(!app->pickPage_ && app->view_ == 0u);
    app->event(101, 11, false); tick(app);
    expect_view(app, false);
    // Emulator v20: the preview's "shown" came first, so the press brings only the knob (focus) to page 101; BACK takes
    // the knob back while page 101 stays "shown" (the knob rests on PATTERNS again). The knob is what opens and closes.
    app->event(101, 11, true); tick(app);                      // resting on PATTERNS
    app->event(0, kMainAction[4], true); app->event(100, 1, false); app->event(101, 1, true); tick(app);   // press
    assert(app->pickPage_ && app->view_ == 1u && app->pick_ < 0);
    app->event(101, 1, false); app->event(100, 1, true);       // BACK: no "hidden"
    hmi_test_now += 3000; app->advance(hmi_test_now); tick(app);
    assert(!app->pickPage_ && app->view_ == 0u);
    expect_view(app, false);
    app->event(0, kMainAction[4], true); app->event(100, 1, false); app->event(101, 1, true); tick(app);   // again
    assert(app->pickPage_ && app->view_ == 1u);
    app->event(101, 1, false); app->event(100, 1, true); app->event(101, 11, false);   // BACK, knob on to STOP
    hmi_test_now += 3000; app->advance(hmi_test_now); tick(app);
    assert(!app->pickPage_);
    // ... nor long after a press whose page never came
    app->event(0, kMainAction[4], true);
    hmi_test_now += 5000;
    app->event(101, 11, true); tick(app);
    assert(!app->pickPage_);
    app->event(101, 11, false); tick(app);
    // Emulator v18: page 101 opened while page 100 still said it had the knob. Page 100's buttons must not change
    // (they hid the main tiles and showed the hidden tabs, and iDrive went back to page 100 by itself).
    app->event(0, kMainAction[4], true);
    app->event(101, 11, true);
    for (int i = 0; i < 4; ++i) tick(app);
    expect_view(app, false);
    for (unsigned i = 0; i < kPvPlaces; ++i) assert(!shown(app, kPvButton[i]));
    back(app);
    expect_view(app, false);
    assert(app->buttons_[0] == 0 && app->buttons_[1] == 1 && app->buttons_[2] == 7 && app->buttons_[3] == 9);
    for (unsigned i = 0; i < 4; ++i) assert(app->mainTileImage(i) == kMainPatternImage0 + app->buttons_[i]);
    assert(app->mainTileImage(4) == kPatternsTileImage && app->mainTileImage(5) == kStopTileImage);
    for (unsigned i = 1; i < kMainTiles; ++i) assert(kMainTileX[i] > kMainTileX[i - 1]);
    press(app, kMainAction[0]);   // Button 1: FRONT, as before
    assert(launches == 1 && !strcmp(last_mode, "0"));
    press(app, kMainAction[5]);   // STOP
    assert(kills == 1);
    end_run();

    // no_dots_in_new_tile_names, and every name fits the owner's list
    for (unsigned id = 0; id < kPatternCount; ++id) {
        assert(kPatternName[id][0] && !strstr(kPatternName[id], "...") && kPatternTab[id] < kTabCount);
    }

    // patterns_tile_opens_patterns, and opening it stops a running pattern
    press(app, kMainAction[1]);   // Button 2: REAR
    assert(launches == 2 && !strcmp(last_mode, "1"));
    patterns(app);
    assert(kills == 2);
    assert(app->view_ == 1u && app->pickPage_ && app->pick_ < 0);
    assert(app->tab_ == 0 && pick_grid_shown(app) == 5);   // CLASSIC: Front, Rear, Both, Insane, Custom

    // a pattern picked while the stopped run still hands the lamps back: said, then started once it has gone
    press(app, kPvAction[kPvTab0 + 1]);
    press(app, kPvAction[kPvGrid0 + 0]);    // EMERGENCY slot 0: Wig-wag (4)
    assert(launches == 2 && strstr(app->status_, "Wig-wag") && strstr(app->status_, "Stopping"));
    assert(app->view_ == 1u);   // page 101 stays
    end_run(); tick(app);
    assert(launches == 3 && !strcmp(last_mode, "4"));
    back(app);
    expect_view(app, false);
    press(app, kMainAction[5]);   // STOP
    end_run();
    tick(app);
    patterns(app);   // PATTERNS again (tab EMERGENCY kept)
    press(app, kPvAction[kPvTab0 + 0]);

    // tabs_switch_grid: EMERGENCY = Wig-wag .. Rear wig-wag in slots 0-4; 5-8 hidden, and pressing them does nothing
    press(app, kPvAction[kPvTab0 + 1]);
    assert(app->tab_ == 1 && pick_grid_shown(app) == 5);
    for (unsigned k = 0; k < 5; ++k) assert(app->slotPattern(k) == static_cast<int>(4 + k));
    for (unsigned k = 5; k < 9; ++k) assert(app->slotPattern(k) < 0);
    press(app, kPvAction[kPvGrid0 + 6]);
    assert(launches == 3);
    assert(app->view_ == 1u);

    // grid_press_starts_and_page_stays: QUICK slot 1 = SOS (11)
    press(app, kPvAction[kPvTab0 + 2]);
    assert(pick_grid_shown(app) == 8);
    press(app, kPvAction[kPvGrid0 + 1]);
    assert(launches == 4 && !strcmp(last_mode, "11"));
    assert(app->view_ == 1u && app->pickPage_);
    end_run();

    // last_tab_remembered: back to the patterns page, on QUICK still; also after leaving the app
    back(app);
    patterns(app);
    assert(app->tab_ == 2 && pick_grid_shown(app) == 8);
    back(app);
    expect_view(app, false);
    assert(launches == 4);
    app->event(100, 1, false); app->event(100, 11, false); tick(app);
    open(app);
    patterns(app);
    assert(app->tab_ == 2);
    back(app);

    // patterns_tile_opens_page_101 (emulator v17, owner: PATTERNS then knob-left / BACK closed the whole app): the
    // PATTERNS button's action also opens page 101, so BACK comes back to the main page. A tile there starts its
    // pattern and the page stays; BACK keeps it running.
    {
        FILE* f = fopen("plugin/MStrobe.xml", "rb");
        static char xml[1 << 20];
        const size_t n = f ? fread(xml, 1, sizeof xml - 1, f) : 0;
        if (f) fclose(f);
        xml[n] = 0;
        char want[64];
        snprintf(want, sizeof want, "<button id=\"%u\" action=\"", kMainButton[4]);
        const char* b = strstr(xml, want);
        assert(b);
        const unsigned act = static_cast<unsigned>(atoi(b + strlen(want)));
        snprintf(want, sizeof want, "<combinedAction id=\"%u\">", act);
        const char* c = strstr(xml, want);
        assert(c && "PATTERNS must be a combinedAction that opens page 101");
        const char* end = strstr(c, "</combinedAction>");
        snprintf(want, sizeof want, "<raAction id=\"%u\" />", kMainAction[4]);
        const char* ra = strstr(c, want);
        const char* page = strstr(c, "target=\"101\"");
        assert(end && ra && ra < end && page && page < end);
    }
    {
        const unsigned runs = launches, stops = kills;
        app->event(0, kMainAction[4], true);   // PATTERNS, then iDrive opens page 101 over page 100
        app->event(100, 1, false); app->event(101, 11, true); app->event(101, 1, true); tick(app);
        assert(app->pick_ < 0 && app->view_ == 1u);
        press(app, kPvAction[kPvTab0 + 1]);
        press(app, kPvAction[kPvGrid0 + 0]);    // Wig-wag (4)
        assert(launches == runs + 1 && !strcmp(last_mode, "4"));
        assert(app->view_ == 1u && app->pickPage_);   // still on page 101: iDrive's page is the patterns one
        app->event(101, 1, false); app->event(101, 11, false); app->event(100, 1, true); tick(app);   // BACK
        hmi_test_now += 3000; app->advance(hmi_test_now);
        expect_view(app, false);
        assert(kills == stops && running);   // still playing on the main page
        press(app, kMainAction[5]);   // STOP
        end_run();
        tick(app);
    }
    // review 2026-12-24: the app left from page 101 with a pattern playing, and iDrive reports page 100 hidden first.
    // The lights must not keep flashing with the app closed.
    {
        patterns(app);
        press(app, kPvAction[kPvGrid0 + 0]);
        const unsigned stops = kills;
        assert(running && app->pickPage_);
        app->event(100, 11, false); app->event(101, 1, false); app->event(101, 11, false); tick(app);
        assert(!app->pickPage_ && !app->visible_);
        assert(kills == stops + 1);
        end_run();
        tick(app);
        open(app);
    }

    // the owner's buttons: OPTION > "Button 2" opens the pattern page (101, issue 58: a page of its own closes the OPTION
    // menu). Nothing plays; the choice is saved for next time. iDrive keeps page 100 "shown" under it.
    unsigned before = launches;
    press(app, kMainAction[0]);   // something is playing: it stops
    assert(launches == ++before);
    app->event(100, 1, false);    // OPTION open
    app->event(0, kPickAction[1], true);
    const unsigned calls = app->propertyCalls();
    app->event(101, 11, true); app->event(101, 1, true);
    app->advance(hmi_test_now + 1000);
    assert(app->propertyCalls() == calls);   // the settle rule here too
    tick(app);
    end_run();
    assert(app->pick_ == 1 && app->view_ == 1u && !strcmp(app->status_, "Stopped"));
    press(app, kPvAction[kPvTab0 + 4]);   // CALM
    for (unsigned k = 0; k < 9; ++k) assert(shown(app, kPickGridButton[k]) == (app->slotPattern(k) >= 0));
    press(app, kPvAction[kPvGrid0 + 0]);  // Firefly (25)
    assert(launches == before && app->buttons_[1] == 25);
    assert(app->pick_ == 1 && app->view_ == 1u);   // still on the page: BACK leaves it
    expect_file("0 25 7 9\n");
    press(app, kPvAction[kPvGrid0 + 1]);  // changed their mind
    const unsigned other = app->buttons_[1];
    assert(other != 25 && other == static_cast<unsigned>(app->slotPattern(1)));
    press(app, kPvAction[kPvGrid0 + 0]);
    app->event(101, 1, false); app->event(101, 11, false); app->event(100, 1, true); tick(app);   // BACK
    expect_view(app, false);
    assert(app->pick_ < 0 && strstr(app->status_, "Button 2 now plays"));
    assert(app->mainTileImage(1) == kMainPatternImage0 + 25);
    press(app, kMainAction[1]);
    assert(launches == before + 1 && !strcmp(last_mode, "25"));
    end_run();
    // BACK without choosing changes nothing; also when iDrive does say page 100 went away and came back
    app->event(100, 1, false);
    app->event(0, kPickAction[3], true);
    app->event(100, 11, false); app->event(101, 11, true); app->event(101, 1, true); tick(app);
    assert(app->pick_ == 3 && app->view_ == 1u);
    app->event(101, 1, false); app->event(101, 11, false); app->event(100, 11, true); app->event(100, 1, true); tick(app);
    assert(app->pick_ < 0 && app->buttons_[3] == 9);
    expect_view(app, false);
    expect_file("0 25 7 9\n");

    // emulator 2026-12-17: M Apps opens the pattern page before MStrobe has ever had the knob (no focus event of page
    // 100 yet). After BACK iDrive is changing pages: nothing is written for 1.5 s (the car freezes of 2026-11).
    {
        MStrobe* fresh = make();
        fresh->event(100, 11, true);
        fresh->event(0, kPickAction[1], true);
        fresh->event(101, 11, true); fresh->event(101, 1, true); tick(fresh);
        assert(fresh->propsView_ != 1);   // page 100's buttons are left alone while 101 is open (emulator v18)
        fresh->event(101, 1, false); fresh->event(101, 11, false);
        fresh->ensureTick();   // full-screen always ticks
        const unsigned quiet = fresh->propertyCalls();
        fresh->advance(hmi_test_now + 2400);   // emulator 2026-12-18: 1.5 s passed by only 10-30 ms, so 2.5 s
        assert(fresh->propertyCalls() == quiet);
        hmi_test_now += 2600; fresh->advance(hmi_test_now);
        expect_view(fresh, false);
    }

    // the other copy (M Apps' MStrobe, or MStrobe from M Apps) chose: seen when the page opens again, no restart
    put_file("3 4 5 6\n");
    app->event(100, 1, false); app->event(100, 11, false); tick(app);
    assert(app->buttons_[1] == 25);   // not read while the page is away
    open(app); tick(app);
    assert(app->buttons_[0] == 3 && app->buttons_[1] == 4 && app->buttons_[2] == 5 && app->buttons_[3] == 6);
    assert(app->mainTileImage(3) == kMainPatternImage0 + 6);
    put_file("0 25 7 9\n");

    // a new start reads the file; a damaged file gives today's four
    MStrobe* again = make();
    assert(again->buttons_[1] == 25);
    put_file("0 99 x\n");
    MStrobe* damaged = make();
    assert(damaged->buttons_[0] == 0 && damaged->buttons_[1] == 1 && damaged->buttons_[2] == 7 && damaged->buttons_[3] == 9);
    unlink(MSTROBE_BUTTONS_FILE);

    printf("mstrobe page: ok (main tiles, patterns view, tabs, pick for Button 1-4)\n");
    return 0;
}
