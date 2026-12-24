// The MTools plugin (src/mtools_plugin.cpp): the accent colour (2026-12-07), the iDrive theme and the Effects page
// (2026-12-18), on the PC: the framework is the
// shared stand-in (native/tests/stubs/bmw_list.h), programs are recorded instead of started (host_include/
// mtools_spawn.h), /var/opt/hmi/data/ID5/... goes to a temp folder, and what the full-screen program would draw is
// read from the plugin's real "show" packets on the loopback port. Checks:
//   - the main page's Accent colour tile shows the colour the files have; the colours page frames it;
//   - one press: the working view at once, then mtools-accent-qnx --apply RRGGBB (Factory orange: --restore);
//   - exit 0 / 17: iDrive restarts by itself (OnOffDSICommander appreset); any other code: its message, no restart;
//   - the same colour again: the tool looks, nothing to do (4) = no restart; the custom page: hue + strength + Set gives the right colour;
//   - never at the same time as the picture tool; Restart iDrive waits for the colour tool;
//   - the probation: --started at the first tick when a probation file is there, --healthy after a minute,
//     "put back" shown after an automatic restore;
//   - Effects: a press starts mtools-snow-qnx --mode <name> --level <level> --flag <its flag>, one flag at a time;
//     another effect or level restarts it at once; Off stops it and removes the flags; an old install's
//     MTools-meteor.on comes back as Meteors; a damaged level file is Medium; the main tile says what is on.
// Build and run (from native/, MSYS2 g++): g++ -O2 -std=gnu++98 -Wall -Wextra -Werror -Wno-subobject-linkage
//   -Wno-format-truncation -Wno-restrict -fno-rtti -fno-exceptions -Dclock_gettime=hmi_test_clock_gettime
//   -Imtools/tests/host_include -Itests/stubs -Isrc -Imtools/src mtools/tests/test_mtools_accent_plugin.cpp
//   -o build/test-mtools-plugin && build/test-mtools-plugin   (make build/test-mtools-plugin)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "bmw_list.h"
#include "mtools_spawn.h"

uint64_t hmi_test_now = 10000;
HmiTestWrite hmi_test_writes[4096];
unsigned hmi_test_write_count = 0;
FakeJob fake_jobs[256];
unsigned fake_job_count = 0;
extern "C" int hmi_test_clock_gettime(clockid_t clock, struct timespec* out) {
    uint64_t now = hmi_test_now + (clock == CLOCK_REALTIME ? 1700000000000ull : 0ull);
    out->tv_sec = now / 1000;
    out->tv_nsec = (now % 1000) * 1000000;
    return 0;
}

// /var/opt/hmi/data/ID5/... -> the test's folder; the full-screen program and its pack "are installed".
static char g_root[400];
static const char* redirect(const char* path, char* buf, size_t size) {
    static const char prefix[] = "/var/opt/hmi/data/ID5/";
    if (strncmp(path, prefix, sizeof prefix - 1) != 0) return path;
    snprintf(buf, size, "%s/%s", g_root, path + sizeof prefix - 1);
    return buf;
}
static FILE* test_fopen(const char* p, const char* m) { char b[600]; return fopen(redirect(p, b, sizeof b), m); }
static int test_lstat(const char* p, struct stat* st) { char b[600]; return stat(redirect(p, b, sizeof b), st); }
static int test_unlink(const char* p) { char b[600]; return unlink(redirect(p, b, sizeof b)); }
static int test_access(const char* p, int) { return strstr(p, "Plugins/MTools/") ? 0 : -1; }
static int test_kill(pid_t, int) { return 0; }
#define fopen test_fopen
#define lstat test_lstat
#define unlink test_unlink
#define access test_access
#define kill test_kill

// The freeze rescue is not under test here.
#define MTOOLS_RESCUE_H
static unsigned trace_count = 0;
static char last_trace[200];
static char all_traces[8000];
static void trace_event(const char*, const char* text) {
    ++trace_count;
    snprintf(last_trace, sizeof last_trace, "%s", text);
    if (strlen(all_traces) + strlen(text) + 2 < sizeof all_traces) { strcat(all_traces, text); strcat(all_traces, "\n"); }
}
static void rescue_start() {}
static void rescue_stop() {}

#include "../src/mtools_plugin.cpp"

#undef fopen
#undef unlink

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

// ---- the "show" packets ----
static int control = -1, sender = -1;
static uint32_t last_packet[2048];
static unsigned last_words = 0;
static unsigned shows() {
    static uint32_t buf[2048];
    ssize_t got;
    unsigned m = 0;
    while ((got = recv(control, buf, sizeof buf, 0)) >= 16) {
        if (buf[0] != DASH_MAGIC || buf[1] != 1u) continue;
        ++m;
        memcpy(last_packet, buf, (size_t)got);
        last_words = (unsigned)got / 4u;
    }
    return m;
}
static int find(unsigned model) {
    for (unsigned at = 4, i = 0; i < last_packet[3] && at + 3 <= last_words; ++i) {
        if (last_packet[at] == model) return static_cast<int>(at);
        at += 3 + (last_packet[at + 1] == 1u ? (last_packet[at + 2] + 3u) / 4u : 0u);
    }
    return -1;
}
static unsigned image(unsigned model) {
    const int at = find(model);
    return at >= 0 && last_packet[at + 1] == 0u ? last_packet[at + 2] : 0xFFFFFFFFu;
}
static const char* text(unsigned model) {
    static char out[200];
    const int at = find(model);
    out[0] = 0;
    if (at < 0 || last_packet[at + 1] != 1u) return "(none)";
    memcpy(out, &last_packet[at + 3], last_packet[at + 2]);
    out[last_packet[at + 2]] = 0;
    return out;
}
static void status_up() {
    screen_status s;
    s.magic = SCREEN_STATUS_MAGIC;
    s.state = SCREEN_UP;
    s.seq = 0;
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(MTOOLS_SCREEN_STATUS_PORT);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(sender, &s, sizeof s, 0, reinterpret_cast<struct sockaddr*>(&to), sizeof to);
    usleep(500);
}
static int theme_code = 40;   // what the theme tool answers by itself (its check at each start); -1: the test answers
static void run(bmw::PluginApp* app, uint64_t ms) {
    const uint64_t until = hmi_test_now + ms;
    while (hmi_test_now < until) {
        for (unsigned i = 0; theme_code >= 0 && i < fake_job_count; ++i)
            if (!fake_jobs[i].done && strstr(fake_jobs[i].args, "mtools-theme-qnx")) {
                fake_jobs[i].done = true;
                fake_jobs[i].code = theme_code;
            }
        usleep(200);
        app->advance(hmi_test_now + 50 < until ? hmi_test_now + 50 : until);
    }
}
// The newest recorded program start whose command line contains `what` (index), or -1.
static int job(const char* what) {
    for (int i = static_cast<int>(fake_job_count) - 1; i >= 0; --i) if (strstr(fake_jobs[i].args, what)) return i;
    return -1;
}
static unsigned jobs(const char* what) {
    unsigned n = 0;
    for (unsigned i = 0; i < fake_job_count; ++i) if (strstr(fake_jobs[i].args, what)) ++n;
    return n;
}
static void finish(int index, int code) { fake_jobs[index].done = true; fake_jobs[index].code = code; }
static void write_file(const char* rel, const char* content) {
    char p[600];
    snprintf(p, sizeof p, "%s/%s", g_root, rel);
    FILE* f = fopen(p, "w");
    if (f) { fputs(content, f); fclose(f); }
}
static void remove_file(const char* rel) { char p[600]; snprintf(p, sizeof p, "%s/%s", g_root, rel); unlink(p); }

// Page events as iDrive sends them (11 visible, 1 focus).
static void open_page(bmw::PluginApp* app, unsigned from, unsigned to) {
    if (from) app->event(from, 1, false);
    app->event(to, 11, true);
    app->event(to, 1, true);
    if (from) app->event(from, 11, false);
}

static bmw::PluginApp* start_app() {
    static bmw::IDispatcher dispatcher;
    static bmw::Bundle bundle;
    bmw::PluginApp* app = pluginAppInfo.create(dispatcher, "host-test", bundle, bundle);
    if (!app->onInit()) { printf("onInit failed\n"); exit(1); }
    return app;
}

static const unsigned kBlue = 12u, kRed = 1u;

// The Effects page's flags: true when exactly `mode`'s flag is on the disk (0: none).
static bool only_flag(const char* mode) {
    for (int e = 1; e < kFxCount; ++e) {
        char p[600];
        struct stat st;
        snprintf(p, sizeof p, "%s/MTools-%s.on", g_root, kFxMode[e]);
        if ((stat(p, &st) == 0) != (mode && strcmp(mode, kFxMode[e]) == 0)) return false;
    }
    return true;
}
static void clear_effects() {
    for (int e = 1; e < kFxCount; ++e) { char rel[64]; snprintf(rel, sizeof rel, "MTools-%s.on", kFxMode[e]); remove_file(rel); }
    remove_file("MTools-effect-level");
}
static const char* read_file(const char* rel) {
    static char out[64];
    char p[600];
    snprintf(p, sizeof p, "%s/%s", g_root, rel);
    out[0] = 0;
    FILE* f = fopen(p, "r");
    if (f) { if (!fgets(out, sizeof out, f)) out[0] = 0; fclose(f); }
    return out;
}
static const char kWorker[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-snow-qnx";
static bool worker_args(int index, const char* mode, const char* level) {
    char want[300];
    snprintf(want, sizeof want, "%s --mode %s --level %s --flag /var/opt/hmi/data/ID5/MTools-%s.on", kWorker, mode, level, mode);
    return index >= 0 && strcmp(fake_jobs[index].args, want) == 0;
}

int main() {
    snprintf(g_root, sizeof g_root, "%s", "build_host_mtools_accent");
    mkdir(g_root, 0755);
    char d[600];
    snprintf(d, sizeof d, "%s/MTools-accent", g_root);
    mkdir(d, 0755);
    snprintf(d, sizeof d, "%s/MTools-picture", g_root);
    mkdir(d, 0755);
    remove_file("MTools-accent/colour");
    remove_file("MTools-accent/probation");
    remove_file("MTools-accent/auto-restored");
    clear_effects();

    sender = socket(AF_INET, SOCK_DGRAM, 0);
    control = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(MTOOLS_SCREEN_CONTROL_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (sender < 0 || control < 0 || bind(control, reinterpret_cast<struct sockaddr*>(&a), sizeof a) != 0 ||
        fcntl(control, F_SETFL, O_NONBLOCK) != 0) { printf("socket setup failed\n"); return 1; }
    { int big = 4 << 20; setsockopt(control, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&big), sizeof big); }

    CHECK(strcmp(kAccHex[kBlue], "0066FF") == 0 && strcmp(kAccName[kBlue], "Blue") == 0);
    CHECK(strcmp(kAccHex[kRed], "FF0000") == 0 && kAccHex[0][0] == 0);

    // ---- 1. factory: the main page's tile; no probation, nothing runs ----
    bmw::PluginApp* app = start_app();
    run(app, 1200);
    CHECK(jobs("mtools-accent-qnx") == 0);
    // 2026-12-15: resting on MTools in the iDrive list (preview, state 196) starts the program hidden; opening uses it.
    app->event(196, 11, true);
    run(app, 100);
    CHECK(jobs("--pack") == 0);
    run(app, 700);
    CHECK(jobs("--pack") == 1 && shows() == 0);
    app->event(196, 11, false);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    CHECK(jobs("--pack") == 1);
    CHECK(shows() >= 1);
    unsigned present = 0;
    for (unsigned i = 0; i < kDashModelCount; ++i) if (find(kDashModels[i]) >= 0) ++present;
    CHECK(present == kDashModelCount);   // every model fits in one "show"
    CHECK(image(kAccTileModel) == kAccTileImage && image(kAccMainBar[0]) == kAccMainEdge0 + 0u);
    CHECK(image(kAccMainBar[1]) == kAccMainBody0 + 0u && strcmp(text(kAccTextName), "Factory colour") == 0);
    CHECK(image(kAccRingModel) == kFsBlank && image(kAccBgModel0) == kFsBlank);
    app->event(0, 500u + kPlaceAccentTile, true);   // the knob onto the Accent colour tile
    CHECK(shows() == 1 && image(kAccRingModel) == kAccTileRing && image(kFsRingModel0) == kFsBlank);

    // ---- 2. the colours page: factory framed, knob on it ----
    open_page(app, kMainPage, kAccentPage);
    run(app, 300);
    shows();
    CHECK(image(kAccBgModel0) == kAccBgImage0 && image(kFsBgModel0) == kFsBlank && image(kAccTileModel) == kFsBlank);
    CHECK(image(kAccColourOverlay0) == kAccActive0 + 0u && image(kAccColourRing0) == kAccColourRing);
    CHECK(image(kAccColourOverlay0 + kBlue) == kFsBlank && strcmp(text(kAccTextName), "") == 0);
    app->event(0, 500u + kPlaceColour0 + kBlue, true);
    CHECK(shows() == 1 && image(kAccColourRing0 + kBlue) == kAccColourRing && image(kAccColourOverlay0) == kAccActive0);
    CHECK(image(kAccColourRing0) == kFsBlank && image(kAccColourOverlay0 + kBlue) == kFsBlank);

    // ---- 3. press Blue: working view at once, then --apply 0066FF; done -> iDrive restarts by itself ----
    app->event(0, 600u + kPlaceColour0 + kBlue, true);
    CHECK(shows() == 1 && image(kAccBgModel0 + 2) == kAccBgImage0 + 2 && image(kAccBgModel0) == kFsBlank);
    CHECK(strcmp(text(kAccTextWorkTitle), "Setting Blue...") == 0 && image(kAccWorkingBar[0]) == kAccPreviewEdge0 + kBlue);
    run(app, 300);
    int j = job("mtools-accent-qnx");
    CHECK(j >= 0 && strcmp(fake_jobs[j].args, "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-accent-qnx --apply 0066FF --brand 00") == 0);
    app->event(0, 600u + kPlaceColour0 + kRed, true);   // a second press while it runs: ignored
    app->event(0, 500u + kPlaceColour0, true);          // the knob moving: the working view stays
    run(app, 300);
    CHECK(jobs("mtools-accent-qnx") == 1 && jobs("appreset") == 0);
    shows();
    CHECK(image(kAccBgModel0 + 2) == kAccBgImage0 + 2);
    write_file("MTools-accent/colour", "0066FF\n");
    finish(j, 0);
    run(app, 600);
    int r = job("appreset");
    CHECK(r >= 0 && strcmp(fake_jobs[r].args, "/opt/car/bin/OnOffDSICommander appreset") == 0);
    shows();
    CHECK(strcmp(text(kAccTextWorkMsg), "Done. iDrive restarts now.") == 0);
    finish(r, 0);
    pluginAppInfo.destroy(app);

    // ---- 4. after the restart: Blue on the main tile and framed on the colours page; Blue again: no restart ----
    app = start_app();
    run(app, 1200);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kAccTextName), "Blue") == 0 && image(kAccMainBar[0]) == kAccMainEdge0 + kBlue);
    open_page(app, kMainPage, kAccentPage);
    run(app, 300);
    shows();
    // the tick on Blue, but the ring on the first tile: iDrive's knob starts there (emulator 2026-12-16)
    CHECK(image(kAccColourOverlay0 + kBlue) == kAccActive0 + kBlue && image(kAccColourRing0 + kBlue) == kFsBlank);
    CHECK(image(kAccColourOverlay0) == kFsBlank && image(kAccColourRing0) == kAccColourRing);
    app->event(0, 600u + kPlaceColour0 + kBlue, true);
    run(app, 600);
    shows();
    // issue 42: the tool runs (an update may have added files still in factory colours); 4 = nothing to do, no restart
    j = job("--apply 0066FF");
    CHECK(jobs("--apply 0066FF") == 2);
    finish(j, 4);
    run(app, 600);
    shows();
    CHECK(jobs("appreset") == 1);
    CHECK(strcmp(text(kAccTextWorkTitle), "Blue is already set") == 0);

    // ---- 5. a failure: Red, code 30 -> its message, no restart; the knob brings the page back ----
    app->event(0, 500u + kPlaceColour0 + kRed, true);
    app->event(0, 600u + kPlaceColour0 + kRed, true);
    run(app, 300);
    j = job("--apply FF0000");
    CHECK(j >= 0);
    finish(j, 30);
    run(app, 600);
    shows();
    CHECK(strcmp(text(kAccTextWorkTitle), "Red was not set") == 0);
    CHECK(strstr(text(kAccTextWorkMsg), "not ones this app knows") != 0 && jobs("appreset") == 1);
    app->event(0, 500u + kPlaceColour0, true);
    CHECK(shows() == 1 && image(kAccBgModel0) == kAccBgImage0 && image(kAccBgModel0 + 2) == kFsBlank);
    // 17 (partition stayed writable) restarts too
    app->event(0, 600u + kPlaceColour0 + kRed, true);
    run(app, 300);
    j = job("--apply FF0000");
    write_file("MTools-accent/colour", "FF0000\n");
    finish(j, 17);
    run(app, 600);
    CHECK(jobs("appreset") == 2);
    finish(job("appreset"), 0);
    run(app, 300);

    // ---- 6. the custom page: hue 20, Strong, Set -> #33BBFF; the preview says the outline is a close match ----
    open_page(app, kAccentPage, kCustomPage);
    run(app, 300);
    app->event(0, 600u + kPlaceHue0 + 20u, true);
    app->event(0, 600u + kPlaceStrength0 + 3u, true);
    app->event(0, 500u + kPlaceStrength0 + 3u, true);
    shows();
    CHECK(image(kAccBgModel0 + 1) == kAccBgImage0 + 1 && image(kAccHueOverlay0 + 20) == kAccHueSel);
    CHECK(image(kAccStrengthOverlay0 + 3) == kAccStrBoth && image(kAccStrengthBar0 + 1) == kAccStrengthBarImage0 + 20 * 5 + 1);
    CHECK(strcmp(text(kAccTextHex), "#33BBFF  - outline close match") == 0);
    CHECK(image(kAccPreviewBar[0]) == kAccPreviewEdge0 + kAccCustom0 + 20 * 5 + 3);
    app->event(0, 600u + kPlaceSet, true);
    run(app, 300);
    CHECK(job("--apply 33BBFF") >= 0);
    shows();
    CHECK(strcmp(text(kAccTextWorkTitle), "Setting Custom #33BBFF...") == 0);
    j = job("--apply 33BBFF");
    write_file("MTools-accent/colour", "33bbff\n");   // lower case read back the same
    finish(j, 0);
    run(app, 600);
    finish(job("appreset"), 0);
    run(app, 300);
    pluginAppInfo.destroy(app);

    // ---- 7. after it: the custom page opens on that hue and strength; Factory colour is --restore ----
    app = start_app();
    run(app, 1200);
    open_page(app, 0, kAccentPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(image(kAccColourOverlay0 + 23) == kAccActive0 + 23 && image(kAccColourRing0) == kAccColourRing);   // Custom... ticked, knob on the first tile
    open_page(app, kAccentPage, kCustomPage);
    run(app, 300);
    shows();
    CHECK(image(kAccHueOverlay0 + 20) == kAccHueSel && image(kAccHueOverlay0) == kAccHueRing && image(kAccStrengthOverlay0 + 3) == kAccStrSel);
    open_page(app, kCustomPage, kAccentPage);
    run(app, 300);
    app->event(0, 600u + kPlaceColour0, true);
    run(app, 300);
    j = job("mtools-accent-qnx --restore");
    CHECK(j >= 0 && strcmp(fake_jobs[j].args, "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-accent-qnx --restore --brand 00") == 0);

    // ---- 8. one tool at a time: the picture waits for the colour tool; Restart iDrive is refused meanwhile ----
    unsigned pictures = jobs("mtools-picture-qnx");
    app->event(0, kActionInstall, true);
    app->event(0, kActionRestart, true);
    run(app, 600);
    CHECK(jobs("mtools-picture-qnx") == pictures && jobs("appreset") == 3);
    write_file("MTools-accent/colour", "factory\n");
    finish(j, 0);
    run(app, 300);
    // the colour's restart waits for the picture tool that was asked first ...
    CHECK(jobs("mtools-picture-qnx") == pictures + 1 && jobs("appreset") == 3);
    finish(job("mtools-picture-qnx"), 0);
    run(app, 600);
    CHECK(strstr(all_traces, "picture install exit 0\n") != 0);   // a pull shows the picture tool's result (issue 29)
    CHECK(jobs("appreset") == 4);   // ... and then runs
    finish(job("appreset"), 0);
    run(app, 300);   // (a real restart ends everything; here the plugin keeps running)
    // a colour pressed while the picture tool runs waits for it
    const unsigned pictures2 = jobs("mtools-picture-qnx");
    app->event(0, kActionInstall, true);
    run(app, 300);
    int p = job("mtools-picture-qnx");
    CHECK(jobs("mtools-picture-qnx") == pictures2 + 1);
    const unsigned blue = jobs("--apply 0066FF");
    app->event(0, 600u + kPlaceColour0 + kBlue, true);
    run(app, 600);
    CHECK(jobs("--apply 0066FF") == blue);   // not started yet
    finish(p, 0);
    run(app, 600);
    CHECK(jobs("--apply 0066FF") == blue + 1);
    finish(job("--apply 0066FF"), 14);
    run(app, 600);
    shows();
    CHECK(strstr(text(kAccTextWorkMsg), "could not be opened for writing") != 0 && jobs("appreset") == 4);
    pluginAppInfo.destroy(app);

    // ---- 9. the probation: --started at the first tick, --healthy after a minute; "put back" after code 20 ----
    write_file("MTools-accent/probation", "x");
    app = start_app();
    run(app, 600);
    j = job("mtools-accent-qnx --started --brand 00");
    CHECK(j >= 0);
    finish(j, 0);
    run(app, 61000);
    CHECK(job("mtools-accent-qnx --healthy --brand 00") >= 0);
    finish(job("--healthy"), 0);
    pluginAppInfo.destroy(app);
    app = start_app();
    run(app, 600);
    j = job("--started");
    write_file("MTools-accent/colour", "factory\n");
    finish(j, 20);
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kAccTextName), "Factory colour (put back)") == 0);
    pluginAppInfo.destroy(app);
    // MTools opened: the screen works, so this start is healthy without the minute (quick restarts from MTools)
    app = start_app();
    run(app, 600);
    finish(job("mtools-accent-qnx --started"), 0);
    const unsigned healthy = jobs("mtools-accent-qnx --healthy");
    run(app, 600);
    CHECK(jobs("mtools-accent-qnx --healthy") == healthy);
    open_page(app, 0, kMainPage);
    run(app, 600);
    CHECK(jobs("mtools-accent-qnx --healthy") == healthy + 1);
    finish(job("mtools-accent-qnx --healthy"), 0);
    pluginAppInfo.destroy(app);
    remove_file("MTools-accent/probation");

    // ---- 10. the iDrive theme: checked at each start; BMW M -> --on, done -> restart; opened once -> kept ----
    snprintf(d, sizeof d, "%s/MTools-theme", g_root);
    mkdir(d, 0755);
    remove_file("MTools-theme/probation");
    remove_file("MTools-theme/auto-restored");
    const unsigned resets = jobs("appreset");
    app = start_app();
    run(app, 1200);
    CHECK(strcmp(fake_jobs[job("mtools-theme-qnx")].args, "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-theme-qnx --status --brand 00") == 0);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    app->event(0, 500u + kPlaceThemeTile, true);
    shows();
    CHECK(image(kThemeTileModel) == kThemeTileImage && image(kThemeTileRing) == kAccTileRing && strcmp(text(kThemeTextName), "BMW") == 0);
    open_page(app, kMainPage, kThemePage);
    run(app, 300);
    shows();
    CHECK(image(kThemeBgModel0) == kThemeBgImage0 && image(kFsBgModel0) == kFsBlank && image(kThemeTileModel) == kFsBlank);
    CHECK(image(kThemeTick0) == kThemeTickImage && image(kThemeTick0 + 1) == kFsBlank && image(kThemeRing0) == kThemeRingImage);
    CHECK(strcmp(text(kThemeTextColour), "Factory colour - kept in both themes") == 0);
    theme_code = -1;
    app->event(0, 500u + kPlaceM, true);
    app->event(0, 600u + kPlaceM, true);
    CHECK(shows() >= 1 && strcmp(text(kAccTextWorkTitle), "Setting BMW M...") == 0 && image(kThemeBgModel0 + 1) == kThemeBgImage0 + 1);
    run(app, 300);
    j = job("mtools-theme-qnx --on --brand 00");
    CHECK(j >= 0);
    // one tool at a time, and no restart while it writes
    const unsigned accents = jobs("mtools-accent-qnx"), pictures3 = jobs("mtools-picture-qnx");
    app->event(0, 600u + kPlaceColour0 + kBlue, true);
    app->event(0, kActionInstall, true);
    app->event(0, kActionRestart, true);
    app->event(0, 600u + kPlaceBmw, true);
    run(app, 600);
    CHECK(jobs("mtools-accent-qnx") == accents && jobs("mtools-picture-qnx") == pictures3 && jobs("appreset") == resets);
    CHECK(jobs("mtools-theme-qnx --off") == 0);
    write_file("MTools-theme/probation", "pending=0 healthy=0\n");
    finish(j, 0);
    run(app, 300);
    CHECK(jobs("mtools-picture-qnx") == pictures3 + 1 && jobs("appreset") == resets);
    finish(job("mtools-picture-qnx"), 0);   // the picture that waited goes first, then the restart
    run(app, 600);
    shows();
    CHECK(strstr(text(kAccTextWorkMsg), "Open this app once afterwards") != 0 && jobs("appreset") == resets + 1);
    CHECK(jobs("mtools-theme-qnx --opened") == 0);   // still the old screen: proves nothing
    finish(job("appreset"), 0);
    pluginAppInfo.destroy(app);

    app = start_app();   // after the restart: counted; only opening MTools keeps it
    run(app, 600);
    j = job("mtools-theme-qnx");
    CHECK(strstr(fake_jobs[j].args, "--started") != 0);
    finish(j, 41);
    run(app, 20000);
    CHECK(jobs("mtools-theme-qnx --opened") == 0);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    CHECK(jobs("mtools-theme-qnx --opened") == 1);
    finish(job("mtools-theme-qnx --opened"), 0);
    run(app, 300);
    shows();
    CHECK(strcmp(text(kThemeTextName), "BMW M") == 0);
    // the M theme's own factory colour is red (issue 111)
    CHECK(image(kAccMainBar[0]) == kAccMainEdge0 + 1u && image(kAccMainBar[1]) == kAccMainBody0 + 1u);
    open_page(app, kMainPage, kAccentPage);
    run(app, 300);
    shows();
    CHECK(image(kAccColourOverlay0) == kAccActive0 + 1u && image(kAccColourOverlay0 + 1u) == kFsBlank);
    open_page(app, kAccentPage, kThemePage);
    run(app, 300);
    shows();
    CHECK(image(kThemeBar[0]) == kAccMainEdge0 + 1u && image(kThemeBar[1]) == kAccMainBody0 + 1u);
    CHECK(image(kThemeTick0 + 1) == kThemeTickImage && image(kThemeTick0) == kFsBlank);
    app->event(0, 600u + kPlaceBmw, true);   // back to BMW, which fails: its message, no restart
    run(app, 300);
    finish(job("mtools-theme-qnx --off"), 15);
    run(app, 600);
    shows();
    CHECK(strcmp(text(kAccTextWorkTitle), "BMW was not set") == 0 && jobs("appreset") == resets + 1);
    CHECK(jobs("mtools-theme-qnx --opened") == 1);
    pluginAppInfo.destroy(app);

    // never opened: the tool put the normal theme back, and iDrive restarts to show it. Starts of a theme on
    // probation are the theme's: they never count against the colour or the car picture (emulator 2026-12-16)
    write_file("MTools-accent/probation", "x");
    write_file("MTools-picture/probation", "x");
    const unsigned counted = jobs("mtools-accent-qnx --started"), countedPictures = jobs("mtools-picture-qnx --started");
    app = start_app();
    run(app, 600);
    remove_file("MTools-theme/probation");   // as the tool does
    finish(job("mtools-theme-qnx"), 20);
    run(app, 600);
    CHECK(jobs("mtools-accent-qnx --started") == counted && jobs("mtools-picture-qnx --started") == countedPictures);
    remove_file("MTools-accent/probation");
    remove_file("MTools-picture/probation");
    CHECK(jobs("appreset") == resets + 2);
    pluginAppInfo.destroy(app);
    remove_file("MTools-theme/probation");
    write_file("MTools-theme/auto-restored", "1\n");
    theme_code = 40;
    app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kThemeTextName), "BMW (put back)") == 0);
    pluginAppInfo.destroy(app);

    // the explanation stays until MTools has been opened: the start above was the one that opened it
    app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kThemeTextName), "BMW") == 0);
    pluginAppInfo.destroy(app);
    write_file("MTools-theme/auto-restored", "1\n");
    app = start_app();   // MTools not opened in this start
    run(app, 5000);
    pluginAppInfo.destroy(app);
    app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kThemeTextName), "BMW (put back)") == 0);
    open_page(app, kMainPage, kThemePage);
    run(app, 300);
    shows();
    CHECK(strstr(text(kThemeTextLine0), "put back by itself") != 0 && strstr(text(kThemeTextLine0 + 1u), "Press BMW M") != 0);
    pluginAppInfo.destroy(app);

    // a start in use keeps the theme without MTools being opened (car 2026-12-20): five minutes, and the knob moved in
    // two different minutes. What the car does by itself (the reversing camera) and one short try are no proof.
    static const char list[] = "{\"graphicalContext\":{\"visibleContext\":3,\"focusIndex\":7599,\"listIndex\":%u,"
                               "\"widgetType\":\"LT_Table_ID6L_Pad_Title\",\"enabled\":\"1\"}}";
    static const char camera[] = "{\"graphicalContext\":{\"visibleContext\":692,\"focusIndex\":0,\"listIndex\":0,"
                                 "\"widgetType\":\"GFXIDENTIFIER_INVALID\",\"enabled\":\"0\"}}";
    theme_code = 41;
    for (unsigned turns = 0; turns < 3; ++turns) {
        write_file("MTools-theme/probation", "pending=2 healthy=0\n");
        const unsigned used = jobs("mtools-theme-qnx --used"), longs = jobs("mtools-theme-qnx --long");
        app = start_app();
        run(app, 600); app->advance(hmi_test_now + 39400);
        for (unsigned minute = 1; minute < 5; ++minute) {
            char now[300];
            snprintf(now, sizeof now, list, 1u);
            app->cds("hmi.graphicalContext", now);
            if (minute <= turns) {
                snprintf(now, sizeof now, list, 2u);
                app->cds("hmi.graphicalContext", now);
            }
            app->cds("hmi.graphicalContext", camera);
            app->advance(hmi_test_now + 62000);
        }
        CHECK(jobs("mtools-theme-qnx --long") == longs && jobs("mtools-theme-qnx --used") == used);
        app->advance(hmi_test_now + 18000); run(app, 2000);
        CHECK(jobs("mtools-theme-qnx --used") == used + (turns == 2u ? 1u : 0u));
        CHECK(jobs("mtools-theme-qnx --long") == longs + (turns == 2u ? 0u : 1u));
        app->advance(hmi_test_now + 600000); run(app, 300);   // once per start
        CHECK(jobs("mtools-theme-qnx --used") + jobs("mtools-theme-qnx --long") == used + longs + 1u);
        CHECK(jobs("mtools-theme-qnx --opened") == 1);
        pluginAppInfo.destroy(app);
    }
    remove_file("MTools-theme/probation");
    CHECK(strstr(all_traces, "theme trial pending=2") != 0);
    theme_code = 40;

    static const struct { int code; const char* name; const char* line; } others[] = {
        {42, "BMW M", "already has"}, {43, "not available", "can't change"}};
    for (unsigned i = 0; i < 2; ++i) {   // a factory M car, another iDrive version: shown, never changed
        theme_code = others[i].code;
        app = start_app();
        run(app, 600);
        open_page(app, 0, kMainPage);
        run(app, 600);
        status_up();
        run(app, 300);
        shows();
        CHECK(strcmp(text(kThemeTextName), others[i].name) == 0);
        open_page(app, kMainPage, kThemePage);
        const unsigned before = jobs("mtools-theme-qnx");
        app->event(0, 600u + kPlaceM, true);
        app->event(0, 600u + kPlaceBmw, true);
        run(app, 600);
        CHECK(jobs("mtools-theme-qnx") == before);
        shows();
        CHECK(strstr(text(kThemeTextLine0), others[i].line) != 0);
        pluginAppInfo.destroy(app);
    }

    // ---- Effects (2026-12-18): page 430, Off + 14 effects (places 80-94), Light / Medium / Heavy (95-97) ----
    theme_code = 40;
    clear_effects();
    CHECK(kFxCount == 15 && strcmp(kFxMode[2], "rain") == 0 && strcmp(kFxMode[13], "lights") == 0);
    app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kFxMainLine), "Off") == 0 && image(kFsTileModel0) == kFsTileImage0);
    CHECK(image(kFsTileModel0 + 1) == kFsBlank && image(kFsTileModel0 + 2) == kFsBlank && image(kFxBgModel) == kFsBlank);
    open_page(app, kMainPage, kEffectsPage);
    run(app, 300);
    shows();
    CHECK(image(kFxBgModel) == kFxBgImage && image(kFsBgModel0) == kFsBlank && strcmp(text(kFxMainLine), "") == 0);
    CHECK(image(kFxTileModel0) == kFxTileImage0 + 1u && image(kFxTileModel0 + 16) == kFxTileImage0 + 33u);   // Off, Medium
    CHECK(image(kFxRingModel0) == kFxRingImage && image(kFxRingModel0 + 2) == kFsBlank);   // the knob starts on Off
    app->event(0, 582u, true);   // the knob onto Rain, then a press
    app->event(0, 682u, true);
    CHECK(shows() >= 1 && image(kFxTileModel0 + 2) == kFxTileImage0 + 5u && image(kFxTileModel0) == kFxTileImage0);
    CHECK(image(kFxRingModel0 + 2) == kFxRingImage && image(kFxRingModel0) == kFsBlank);
    const unsigned workers = jobs(kWorker);
    run(app, 21000);   // the worker waits 20 s after iDrive starts
    int w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 1 && worker_args(w, "rain", "medium") && only_flag("rain"));
    app->event(0, 693u, true);   // Fairy lights: the worker stops, then starts again at once with lights
    run(app, 300);
    CHECK(jobs(kWorker) == workers + 1 && only_flag("lights"));
    finish(w, 0);
    run(app, 300);
    w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 2 && worker_args(w, "lights", "medium"));
    app->event(0, 697u, true);   // Heavy: the level file, and a restart at once
    run(app, 300);
    CHECK(strcmp(read_file("MTools-effect-level"), "2\n") == 0 && jobs(kWorker) == workers + 2);
    finish(w, 0);
    run(app, 300);
    w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 3 && worker_args(w, "lights", "heavy") && only_flag("lights"));
    // car 2026-12-19: right after a switch the new program can find the old one's lock not yet free and quit with
    // 3. That is not a crash: it starts again within a second or two, not after the 30 s pause.
    finish(w, 3);
    run(app, 1500);
    w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 4 && worker_args(w, "lights", "heavy") && only_flag("lights"));
    shows();
    CHECK(image(kFxTileModel0 + 13) == kFxTileImage0 + 27u && image(kFxTileModel0 + 17) == kFxTileImage0 + 35u);
    CHECK(image(kFxTileModel0 + 16) == kFxTileImage0 + 32u);
    open_page(app, kEffectsPage, kMainPage);
    run(app, 300);
    shows();
    CHECK(strcmp(text(kFxMainLine), "Fairy lights - Heavy") == 0 && image(kFxBgModel) == kFsBlank);
    open_page(app, kMainPage, kEffectsPage);
    app->event(0, 680u, true);   // Off: the flags go, nothing starts again
    run(app, 300);
    CHECK(only_flag(0));
    finish(w, 0);
    run(app, 1000);
    CHECK(jobs(kWorker) == workers + 4);
    // issue 83: Off, then another effect just as the old program ends. That is a switch, not a crash: the new
    // effect starts at once, not after the 30 s pause.
    app->event(0, 682u, true);   // Rain
    run(app, 1500);
    w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 5 && worker_args(w, "rain", "heavy"));
    app->event(0, 680u, true);   // Off
    run(app, 300);
    finish(w, 0);
    app->event(0, 693u, true);   // Fairy lights before MTools has seen the old program end
    run(app, 1500);
    w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 6 && worker_args(w, "lights", "heavy") && only_flag("lights"));
    app->event(0, 680u, true);   // Off again
    run(app, 300);
    finish(w, 0);
    run(app, 1000);
    CHECK(jobs(kWorker) == workers + 6 && only_flag(0));
    open_page(app, kEffectsPage, kMainPage);
    run(app, 300);
    shows();
    CHECK(strcmp(text(kFxMainLine), "Off") == 0);
    pluginAppInfo.destroy(app);

    // an old install (only MTools-meteor.on) with a damaged level file: Meteors at Medium, lit on the page
    clear_effects();
    write_file("MTools-meteor.on", "1\n");
    write_file("MTools-effect-level", "x\n");
    app = start_app();
    run(app, 21000);
    w = job(kWorker);
    CHECK(jobs(kWorker) == workers + 7 && worker_args(w, "meteor", "medium") && only_flag("meteor"));
    open_page(app, 0, kEffectsPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(image(kFxTileModel0 + 3) == kFxTileImage0 + 7u && image(kFxTileModel0 + 16) == kFxTileImage0 + 33u);
    pluginAppInfo.destroy(app);
    clear_effects();

    printf("%s (%u program starts recorded)\n", failures ? "FAILED" : "all MTools plugin checks passed", fake_job_count);
    return failures ? 1 : 0;
}
