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
//   - App themes (2026-12-27): the main tile dim when the car says nothing is stored; the apps page (0, 1, 15, more
//     apps, with and without the M); the themes page (1 to 140 themes, 8 a page, Next / Previous go round, dim places
//     do nothing); a press runs mtools-look-qnx --set once, every exit code has its text; what the program printed
//     is read from its log, which is deleted before each run, and never trusted; one program at a time.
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
FakeJob fake_jobs[4096];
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
    static const char hdd[] = "/mnt/data/";   // the car's hard disk -> <test folder>/hdd
    static const char ram[] = "/dev/shmem/";  // the programs' logs -> <test folder>/shmem
    if (strncmp(path, ram, sizeof ram - 1) == 0) { snprintf(buf, size, "%s/shmem/%s", g_root, path + sizeof ram - 1); return buf; }
    if (strncmp(path, hdd, sizeof hdd - 1) == 0) { snprintf(buf, size, "%s/hdd/%s", g_root, path + sizeof hdd - 1); return buf; }
    if (strncmp(path, prefix, sizeof prefix - 1) != 0) return path;
    snprintf(buf, size, "%s/%s", g_root, path + sizeof prefix - 1);
    return buf;
}
static FILE* test_fopen(const char* p, const char* m) { char b[600]; return fopen(redirect(p, b, sizeof b), m); }
static int test_lstat(const char* p, struct stat* st) { char b[600]; return stat(redirect(p, b, sizeof b), st); }
static int test_unlink(const char* p) { char b[600]; return unlink(redirect(p, b, sizeof b)); }
static int test_rename(const char* a, const char* c) { char x[600], y[600]; return rename(redirect(a, x, sizeof x), redirect(c, y, sizeof y)); }
static int test_access(const char* p, int) { return strstr(p, "Plugins/MTools/") ? 0 : -1; }
static unsigned kill_count = 0;
static int test_kill(pid_t, int) { ++kill_count; return 0; }
#define fopen test_fopen
#define lstat test_lstat
#define unlink test_unlink
#define rename test_rename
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
static bool look_auto = true; // the app themes program ends by itself, having said nothing; false: the test answers
static void run(bmw::PluginApp* app, uint64_t ms) {
    const uint64_t until = hmi_test_now + ms;
    while (hmi_test_now < until) {
        for (unsigned i = 0; theme_code >= 0 && i < fake_job_count; ++i)
            if (!fake_jobs[i].done && strstr(fake_jobs[i].args, "mtools-theme-qnx")) {
                fake_jobs[i].done = true;
                fake_jobs[i].code = theme_code;
            }
        for (unsigned i = 0; look_auto && i < fake_job_count; ++i)
            if (!fake_jobs[i].done && strstr(fake_jobs[i].args, "mtools-look-qnx")) fake_jobs[i].done = true;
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
static const char kLookFinish[] = "When you are done, go back to the first page of Tools: iDrive will be restarted to finish.";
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

// App themes: what mtools-look-qnx printed (its log) and its exit code are the test's.
static const char kLookTool[] = "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-look-qnx";
static void mkdir_under(const char* rel) { char p[600]; snprintf(p, sizeof p, "%s/%s", g_root, rel); mkdir(p, 0755); }
static bool file_there(const char* rel) { char p[600]; struct stat st; snprintf(p, sizeof p, "%s/%s", g_root, rel); return stat(p, &st) == 0; }
static bool look_log_there() { return file_there("shmem/mtools-look.log"); }
// The newest start of the program must be exactly `args` and still running: it ends with `code`, having printed `out`.
static bool look_answer(bmw::PluginApp* app, const char* args, int code, const char* out) {
    char want[300];
    snprintf(want, sizeof want, "%s %s", kLookTool, args);
    const int j = job(kLookTool);
    if (j < 0 || fake_jobs[j].done || strcmp(fake_jobs[j].args, want) != 0) return false;
    write_file("shmem/mtools-look.log", out);
    finish(j, code);
    run(app, 300);
    shows();
    return true;
}
// A fresh start with the main page open. m_names: the installer's "M look for apps" (this app's own page file says so).
static bmw::PluginApp* look_start(bool m_names) {
    write_file("Plugins/MTools/MTools.xml", m_names ? "<pluginApps>\n<pluginApp text=\"MTools\" textModel=\"1\">\n"
                                                    : "<pluginApps>\n<pluginApp text=\"Tools\" textModel=\"1\">\n");
    bmw::PluginApp* app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 600);
    shows();
    return app;
}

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
// Tools opened, and its Sport displays page: the main page, the theme page, its tile.
static const unsigned kPlaceOwn = kPlaceColour0;
static bmw::PluginApp* sport_start() {
    bmw::PluginApp* app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    open_page(app, kMainPage, kThemePage);
    run(app, 2300);
    app->event(0, 500u + kPlaceGauge, true);
    shows();
    CHECK(image(kGaugeRing) == kGaugeRingImage && strstr(text(kThemeTextLine0), "choose what BMW's Sport displays show") != 0);
    open_page(app, kThemePage, kSportPage);
    run(app, 300);
    return app;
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
    mkdir_under("shmem");
    mkdir_under("Plugins");
    mkdir_under("Plugins/MTools");
    remove_file("Plugins/MTools/MTools.xml");
    remove_file("shmem/mtools-look.log");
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
    CHECK(strcmp(text(kThemeTextColour), "Factory colour - used by BMW and BMW M") == 0);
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

    // a healthy theme stays without MTools being opened or the knob being touched (cars 2026-12-20 and 2026-12-27): iDrive
    // showed a menu item and still runs after a minute. A black screen shows none (emulator 2026-12-28): a long start only.
    static const char list[] = "{\"graphicalContext\":{\"visibleContext\":3,\"focusIndex\":1112,\"listIndex\":1,"
                               "\"widgetType\":\"LT_Table_ID6L_Pad_Title\",\"enabled\":\"1\"}}";
    static const char camera[] = "{\"graphicalContext\":{\"visibleContext\":692,\"focusIndex\":0,\"listIndex\":0,"
                                 "\"widgetType\":\"GFXIDENTIFIER_INVALID\",\"enabled\":\"0\"}}";
    theme_code = 41;
    static const char blank[] = "{\"graphicalContext\":{\"visibleContext\":3,\"focusIndex\":0,\"listIndex\":0,"
                                "\"widgetType\":\"GFXIDENTIFIER_INVALID\",\"enabled\":\"0\"}}";
    for (unsigned shown = 0; shown < 2; ++shown) {
        write_file("MTools-theme/probation", "pending=2 healthy=0\n");
        const unsigned used = jobs("mtools-theme-qnx --used"), longs = jobs("mtools-theme-qnx --long");
        app = start_app();
        run(app, 600);
        if (shown) app->cds("hmi.graphicalContext", list);   // as one car did: one item, then the start page without one
        app->cds("hmi.graphicalContext", blank);
        app->cds("hmi.graphicalContext", camera);
        app->advance(hmi_test_now + 58000); run(app, 300);
        CHECK(jobs("mtools-theme-qnx --long") == longs && jobs("mtools-theme-qnx --used") == used);   // under a minute
        app->advance(hmi_test_now + 2000); run(app, 2000);
        CHECK(jobs("mtools-theme-qnx --used") == used + shown);
        app->advance(hmi_test_now + 236000); run(app, 300);
        CHECK(jobs("mtools-theme-qnx --long") == longs);
        app->advance(hmi_test_now + 4000); run(app, 2000);
        CHECK(jobs("mtools-theme-qnx --long") == longs + (shown ? 0u : 1u));
        app->advance(hmi_test_now + 600000); run(app, 300);   // once per start
        CHECK(jobs("mtools-theme-qnx --used") + jobs("mtools-theme-qnx --long") == used + longs + 1u);
        CHECK(jobs("mtools-theme-qnx --opened") == 1);
        pluginAppInfo.destroy(app);
    }
    remove_file("MTools-theme/probation");
    CHECK(strstr(all_traces, "theme trial pending=2") != 0);
    theme_code = 40;

    // ---- our five themes (2026-12-26): packs on the car's hard disk, places 98-102, --theme <pack> ----
    snprintf(d, sizeof d, "%s/hdd", g_root);
    mkdir(d, 0755);
    snprintf(d, sizeof d, "%s/hdd/ID6Themes", g_root);
    mkdir(d, 0755);
    write_file("hdd/ID6Themes/tokyo.pack", "x");
    write_file("hdd/ID6Themes/vice.pack", "x");
    remove_file("MTools-theme/chosen-pack");
    theme_code = 40;
    app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    open_page(app, kMainPage, kThemePage);
    run(app, 2300);
    app->event(0, 500u + kPlaceOurs0 + 4u, true);   // Christmas: not on the car
    shows();
    CHECK(image(kThemeOurDim0 + 4) == kThemeOurDimImage0 + 4 && image(kThemeOurDim0 + 3) == kFsBlank && image(kThemeOurDim0) == kFsBlank);
    CHECK(image(kThemeOurDim0 + 1) == kThemeOurDimImage0 + 1 && image(kThemeOurRing0 + 4) == kThemeOurRingImage);
    CHECK(strcmp(text(kThemeTextLine0), "Christmas is not on this car yet.") == 0 && strstr(text(kThemeTextLine0 + 1u), "installer") != 0);
    {
        const unsigned before = jobs("mtools-theme-qnx");
        app->event(0, 600u + kPlaceOurs0 + 4u, true);
        run(app, 600);
        CHECK(jobs("mtools-theme-qnx") == before);
    }
    theme_code = -1;
    app->event(0, 500u + kPlaceOurs0 + 3u, true);   // Tokyo
    app->event(0, 600u + kPlaceOurs0 + 3u, true);
    CHECK(shows() >= 1 && strcmp(text(kAccTextWorkTitle), "Setting Tokyo...") == 0 && strstr(text(kAccTextWorkMsg), "minute or two") != 0);
    run(app, 300);
    j = job("mtools-theme-qnx --theme");
    CHECK(j >= 0 && strcmp(fake_jobs[j].args, "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-theme-qnx --theme /mnt/data/ID6Themes/tokyo.pack --brand 00") == 0);
    finish(j, 33);
    run(app, 600);
    shows();
    CHECK(strcmp(text(kAccTextWorkTitle), "Tokyo was not set") == 0 && strstr(text(kAccTextWorkMsg), "200 MB") != 0);
    pluginAppInfo.destroy(app);
    // the tool says one of ours is on and its note names the pack: ticked on the page, named on the main tile
    write_file("MTools-theme/chosen-pack", "/mnt/data/ID6Themes/vice.pack\n");
    theme_code = 44;
    app = start_app();
    run(app, 600);
    open_page(app, 0, kMainPage);
    run(app, 600);
    status_up();
    run(app, 300);
    shows();
    CHECK(strcmp(text(kThemeTextName), "Vice") == 0);
    CHECK(strcmp(text(kCopyText), "(c) CalgonDD - free at github.com/CalgonDD/Custom-ID6-Apps") == 0);   // on the main page only
    open_page(app, kMainPage, kThemePage);
    run(app, 300);
    shows();
    CHECK(strcmp(text(kCopyText), "") == 0);   // not on the theme page
    CHECK(image(kThemeOurTick0) == kThemeOurTickImage && image(kThemeOurTick0 + 3) == kFsBlank && image(kThemeTick0) == kFsBlank);
    pluginAppInfo.destroy(app);
    remove_file("MTools-theme/chosen-pack");
    theme_code = 40;

    // ---- Sport displays (2026-12-27): the theme page's place 103 opens page 460: a colour, and the Dyno switch ----
    remove_file("MTools-accent/probation");
    write_file("MTools-accent/colour", "factory\n");
    app = sport_start();
    app->event(0, 500u + kPlaceOwn + 1u, true);       // Same as accent, without an accent colour
    shows();
    CHECK(strcmp(text(kLookTitle), "SPORT DISPLAYS") == 0 && image(kSportBgModel) == kSportBgImage && image(kAccBgModel0) == kFsBlank);
    CHECK(image(kAccColourOverlay0) != kFsBlank && image(kAccColourOverlay0 + 1u) == kFsBlank && image(kAccColourRing0 + 1u) != kFsBlank);
    CHECK(strcmp(text(kSportLine0), "Choose an accent colour first.") == 0);
    CHECK(image(kSportTilesModel) == kSportTiles0 + 2u && image(kSportRingModel) == kFsBlank);   // no Drive on the car
    {
        const unsigned before = jobs("mtools-accent-qnx"), restarts = jobs("OnOffDSICommander");
        app->event(0, 600u + kPlaceOwn + 1u, true);
        app->event(0, 500u + kPlaceDyno, true);
        shows();
        CHECK(strcmp(text(kSportLine0), "This needs MDrive. Add it with the installer first.") == 0 && image(kSportRingModel) == kSportRing0);
        for (unsigned i = 0; i < 2u; ++i) {               // Top hp, Top torque: the same
            app->event(0, 500u + kPlaceTop0 + i, true);
            app->event(0, 600u + kPlaceTop0 + i, true);
            run(app, 300);
            shows();
            CHECK(strcmp(text(kSportLine0), "This needs MDrive. Add it with the installer first.") == 0 && image(kSportRingModel) == kSportRing0 + 1u + i);
            CHECK(image(kSportTilesModel) == kSportTiles0 + 2u && !*text(kSportTopText0 + i) && !file_there("MDrive-sport-top"));
        }
        app->event(0, 600u + kPlaceDyno, true);
        run(app, 600);
        CHECK(jobs("mtools-accent-qnx") == before && jobs("OnOffDSICommander") == restarts && !file_there("MDrive-sport"));
    }
    pluginAppInfo.destroy(app);
    {   // each choice from the one before it: tile, the program's word, its answer, what it leaves in the file
        char pink[8], white[8];
        snprintf(pink, sizeof pink, "%s\n", kAccHex[18]);
        snprintf(white, sizeof white, "%s\n", kAccHex[22]);
        const struct { unsigned tile; const char* arg; int code; const char* file; const char* title; } steps[] = {
            {19u, kAccHex[18], 0, pink, ""}, {1u, "on", 0, "1\n", ""}, {23u, kAccHex[22], 17, white, ""}, {0u, "off", 0, "", ""},
            {0u, "off", 4, "", "BMW's own colour is already set"}, {1u, "on", 30, "", "Accent colour was not set"}};
        unsigned used = 0;
        write_file("MTools-accent/colour", "0066FF\n");
        for (unsigned s = 0; s < sizeof steps / sizeof steps[0]; ++s) {
            const unsigned at = 500u + kPlaceOwn + steps[s].tile;
            char want[200], title[80];
            app = sport_start();
            app->event(0, at, true);
            shows();
            for (unsigned k = 0; k < 24u; ++k) CHECK((image(kAccColourOverlay0 + k) != kFsBlank) == (k == used));
            CHECK(image(kSportBar[0]) == kAccMainEdge0 + kBlue && strstr(text(kSportLine0), steps[s].tile == 0u ? "BMW's own colour comes back"
                  : steps[s].tile == 1u ? "follow the accent colour" : "take this colour") != 0);
            CHECK(strncmp(text(kSportLine0 + 1u), "iDrive will be restarted.", 25) == 0);
            const unsigned restarts = jobs("OnOffDSICommander"), before = jobs("--gauge");
            app->event(0, at + 100u, true);
            app->event(0, at + 100u, true);           // twice: one job
            app->event(0, 600u + kPlaceDyno, true);
            snprintf(title, sizeof title, "Setting %s...", steps[s].tile == 0u ? "BMW's own colour" : steps[s].tile == 1u ? "Accent colour" : kAccName[steps[s].tile - 1u]);
            CHECK(shows() >= 1 && strcmp(text(kAccTextWorkTitle), title) == 0 && image(kSportBgModel) == kFsBlank);
            run(app, 300);
            j = job("--gauge");
            snprintf(want, sizeof want, "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-accent-qnx --gauge %s", steps[s].arg);
            CHECK(j >= 0 && jobs("--gauge") == before + 1u && strcmp(fake_jobs[j].args, want) == 0);
            app->event(0, 600u + kPlaceBmw, true);    // a theme waits for it: refused
            app->event(0, at + 1u, true);
            shows();
            CHECK(strcmp(text(kAccTextWorkTitle), title) == 0);   // stays up while it works
            if (steps[s].file[0]) write_file("MTools-accent/gauge", steps[s].file); else remove_file("MTools-accent/gauge");
            finish(j, steps[s].code);
            run(app, 600);
            const bool done = steps[s].code == 0 || steps[s].code == 17;
            CHECK(jobs("OnOffDSICommander") == restarts + (done ? 1u : 0u));
            shows();
            if (!done) CHECK(strcmp(text(kAccTextWorkTitle), steps[s].title) == 0 && strstr(text(kAccTextWorkMsg), steps[s].code == 4 ? "Nothing to change" : "stay as they are") != 0);
            used = steps[s].file[0] ? steps[s].tile : 0u;
            pluginAppInfo.destroy(app);
        }
        write_file("MTools-accent/gauge", "123456\n");   // a colour that has no tile: nothing is framed
        app = sport_start();
        shows();
        for (unsigned k = 0; k < 24u; ++k) CHECK(image(kAccColourOverlay0 + k) == kFsBlank);
        pluginAppInfo.destroy(app);
        remove_file("MTools-accent/gauge");
    }
    // The Dyno switch: Drive's own file, one restart each way; Drive's reasons for switching it off are shown.
    mkdir_under("Plugins"); mkdir_under("Plugins/MDrive");
    write_file("Plugins/MDrive/MDrive.manifest", "x");
    for (unsigned turn = 0; turn < 4u; ++turn) {
        if (turn >= 2u) write_file("MDrive-sport", turn == 2u ? "-1\n" : "-2\n");
        app = sport_start();
        app->event(0, 500u + kPlaceDyno, true);
        shows();
        CHECK(image(kSportTilesModel) == kSportTiles0 + (turn == 1u ? 1u : 0u));
        CHECK(strstr(text(kSportLine0), turn == 1u ? "the car's own values again" : "the Dyno's hp and torque") != 0);
        CHECK(turn < 2u ? strcmp(text(kSportLine0 + 1u), "iDrive will be restarted.") == 0 : strstr(text(kSportLine0 + 1u), turn == 2u ? "not possible on this iDrive version" : "Switched off by itself") != 0);
        const unsigned restarts = jobs("OnOffDSICommander"), before = jobs("mtools-accent-qnx");
        app->event(0, 600u + kPlaceDyno, true);
        CHECK(shows() >= 1 && strcmp(text(kAccTextWorkTitle), "Setting Dyno figures...") == 0);
        run(app, 600);
        CHECK(jobs("OnOffDSICommander") == restarts + 1u && jobs("mtools-accent-qnx") == before);
        CHECK(turn == 1u ? !file_there("MDrive-sport") : strcmp(read_file("MDrive-sport"), "1 0 0\n") == 0);
        CHECK(!file_there("MDrive-sport.tmp"));
        pluginAppInfo.destroy(app);
    }
    {   // Top hp and Top torque: every press is the next step, kept in Drive's file, never a restart
        const unsigned restarts = jobs("OnOffDSICommander");
        write_file("MDrive-sport", "1 0 0\n");
        write_file("MDrive-sport-top", "650 5000\n");          // the steps' own range only: 5000 Nm is not one
        app = sport_start();
        app->event(0, 500u + kPlaceTop0, true);
        shows();
        CHECK(strcmp(text(kSportTopText0), "650 hp") == 0 && strcmp(text(kSportTopText0 + 1u), "Automatic") == 0);
        CHECK(image(kSportTilesModel) == kSportTiles0 + 1u && image(kSportRingModel) == kSportRing0 + 1u);
        pluginAppInfo.destroy(app);
        remove_file("MDrive-sport-top");
        for (unsigned i = 0; i < 2u; ++i) {
            const unsigned first = i ? 400u : 300u, last = i ? 1200u : 1000u;
            app = sport_start();
            app->event(0, 500u + kPlaceTop0 + i, true);
            shows();
            CHECK(strcmp(text(kSportTopText0 + i), "Automatic") == 0 && strstr(text(kSportLine0), i ? "400 to 1200 Nm" : "300 to 1000 hp") != 0);
            CHECK(strncmp(text(kSportLine0 + 1u), "Automatic: BMW's own top", 24) == 0);
            for (unsigned want = first; ; want += 100u) {
                char shown[24], file[24];
                const bool round = want > last;                 // after the last one: Automatic, and no file
                app->event(0, 600u + kPlaceTop0 + i, true);
                run(app, 300);
                shows();
                snprintf(shown, sizeof shown, i ? "%u Nm" : "%u hp", want);
                snprintf(file, sizeof file, i ? "0 %u\n" : "%u 0\n", want);
                CHECK(strcmp(text(kSportTopText0 + i), round ? "Automatic" : shown) == 0 && strcmp(text(kSportTopText0 + 1u - i), "Automatic") == 0);
                CHECK(round ? !file_there("MDrive-sport-top") : strcmp(read_file("MDrive-sport-top"), file) == 0);
                CHECK(round || strstr(text(kSportLine0 + 1u), "No restart needed") != 0);
                if (round) break;
            }
            app->event(0, 600u + kPlaceTop0 + i, true);         // two presses before the next look: two steps
            app->event(0, 600u + kPlaceTop0 + i, true);
            run(app, 300);
            CHECK(strcmp(read_file("MDrive-sport-top"), i ? "0 500\n" : "400 0\n") == 0 && !file_there("MDrive-sport-top.tmp"));
            pluginAppInfo.destroy(app);
            remove_file("MDrive-sport-top");
        }
        remove_file("MDrive-sport");                            // Dyno figures off: kept for later, and the page says so
        app = sport_start();
        app->event(0, 500u + kPlaceTop0, true);
        app->event(0, 600u + kPlaceTop0, true);
        run(app, 300);
        shows();
        CHECK(strcmp(text(kSportTopText0), "300 hp") == 0 && strcmp(text(kSportLine0 + 1u), "Used while Dyno figures is on.") == 0);
        CHECK(strcmp(read_file("MDrive-sport-top"), "300 0\n") == 0 && jobs("OnOffDSICommander") == restarts);
        pluginAppInfo.destroy(app);
        remove_file("MDrive-sport-top");
    }
    remove_file("MDrive-sport"); remove_file("Plugins/MDrive/MDrive.manifest");
    write_file("MTools-accent/colour", "factory\n");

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
    CHECK(image(kFsTileModel0 + 1) == kLookMainTile && image(kFxBgModel) == kFsBlank);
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

    // ---- App themes (2026-12-27): the apps' looks on the hard disk, switched per app by mtools-look-qnx ----
    look_auto = false;
    clear_effects();
    {
        static const char* const ids[17] = {"MBoost", "MShift", "MTemps", "MLaunch", "MStrobe", "MCodes", "MDrive", "MTyres", "MxDrive",
                                            "MDPF", "MHybrid", "MService", "MApps", "SaveDiag", "MTools", "Extra16", "Extra17"};
        static const char* const with_m[15] = {"MBoost", "MShift", "MTemps", "MLaunch", "MStrobe", "MCodes", "MDrive", "MTyres", "MxDrive",
                                               "MDPF", "MHybrid", "MService", "M Apps", "Save Diag", "MTools"};
        static const char* const plain[15] = {"Boost", "Shift", "Temps", "Launch", "Strobe", "Codes", "Drive", "Tyres", "xDrive",
                                              "DPF", "Hybrid", "Service", "Apps page", "Save Diag", "Tools"};
        static const char* const uses[3] = {" Current - Standard", " Easy_Read Neon Easy Read", " ? -"};
        static const char* const subs[3] = {"Standard", "Easy Read", "not known"};
        static char out[70000];

        // the main page's tile: lit until the program has said there is no hard disk or nothing stored; asked once
        static const struct { const char* out; int code; bool dim; } status[] = {
            {"disk=yes apps=3\n", 0, false}, {"disk=yes apps=15\n", 0, false}, {"disk=yes apps=0\n", 0, true},
            {"disk=no apps=0\n", 0, true}, {"disk=notready apps=0\n", 0, true}, {"", -1, false},
            {"rubbish\n\x01\xff apps=0\nxdisk=no apps=0\n", 0, false}, {"disk=no apps=0", 0, false}, {"disk=yes apps=3\n", -1, false}};
        for (unsigned i = 0; i < sizeof status / sizeof status[0]; ++i) {
            const unsigned before = jobs(kLookTool);
            write_file("shmem/mtools-look.log", "disk=no apps=0\n");   // an old answer must never be read
            app = look_start(true);
            CHECK(jobs(kLookTool) == before + 1u && !look_log_there());
            CHECK(image(kFsTileModel0 + 1) == kLookMainTile && image(kFsTileModel0) == kFsTileImage0);
            CHECK(look_answer(app, "--status", status[i].code, status[i].out));
            CHECK(image(kFsTileModel0 + 1) == (status[i].dim ? kLookMainTileDim : kLookMainTile));
            app->event(0, 501u, true);
            shows();
            CHECK(image(kFsRingModel0 + 1) == kFsRingImage[1] && image(kFsRingModel0) == kFsBlank);
            open_page(app, kMainPage, kEffectsPage);
            run(app, 300);
            open_page(app, kEffectsPage, kMainPage);
            run(app, 600);
            CHECK(jobs(kLookTool) == before + 1u);
            pluginAppInfo.destroy(app);
        }

        // the apps page: 0, 1, 15 and more than 15 apps, with and without the M
        static const unsigned counts[] = {0u, 1u, 15u, 17u};
        for (unsigned i = 0; i < 8u; ++i) {
            const unsigned n = counts[i / 2u], shown = n < 15u ? n : 15u;
            const bool m = i % 2u == 0u;
            app = look_start(m);
            CHECK(look_answer(app, "--status", 0, "disk=yes apps=1\n"));
            const unsigned before = jobs(kLookTool);
            write_file("shmem/mtools-look.log", "app MBoost Current - Standard\n");
            open_page(app, kMainPage, kLookAppsPage);
            run(app, 600);
            shows();
            CHECK(jobs(kLookTool) == before + 1u && !look_log_there());
            CHECK(image(kFxTileModel0) == kLookTileDim && strcmp(text(kThemeTextLine0), "") == 0);   // not known yet
            out[0] = 0;
            for (unsigned a = 0; a < n; ++a) { strcat(out, "app "); strcat(out, ids[a]); strcat(out, uses[a % 3u]); strcat(out, "\n"); }
            CHECK(look_answer(app, "--list", n ? 0 : i < 1u ? 50 : 51, out));
            CHECK(strcmp(text(kLookTitle), "APP THEMES") == 0 && image(kFxBgModel) == kFsBlank && image(kFxRingModel0) == kFxRingImage);
            for (unsigned c = 0; c < 15u; ++c) {
                CHECK(image(kFxTileModel0 + c) == (c < shown ? kLookTileLit : kLookTileDim));
                CHECK(strcmp(text(kLookName0 + c), c < shown ? (m ? with_m : plain)[c] : "") == 0);
                CHECK(strcmp(text(kLookSub0 + c), c < shown ? subs[c % 3u] : "") == 0);
            }
            for (unsigned c = 15u; c < 18u; ++c) CHECK(image(kFxTileModel0 + c) == kFsBlank);   // the Effects page's levels
            CHECK(strcmp(text(kThemeTextLine0), n ? "Press the knob on an app to choose its theme." : "No themes on this car yet.") == 0);
            CHECK(strcmp(text(kThemeTextLine0 + 1u), n ? "" : "Add them with the installer.") == 0);
            CHECK(strcmp(text(kLookText0), "") == 0 && strcmp(text(kLookNote), "") == 0 && strcmp(text(kFxMainLine), "") == 0);
            // an empty place: the themes page opens (the page file's button) but nothing is asked or shown
            if (shown < 15u) {
                app->event(0, 500u + kPlaceEffect0 + 14u, true);
                shows();
                CHECK(image(kFxRingModel0 + 14) == kFxRingImage);
                open_page(app, kLookAppsPage, kLooksPage);
                run(app, 600);
                shows();
                CHECK(jobs(kLookTool) == before + 1u && strcmp(text(kLookTitle), "APP THEMES") == 0);
                for (unsigned c = 0; c < 10u; ++c)
                    CHECK(image(kFxTileModel0 + c) == (c == kLookCellNext ? kLookNextDim : c == kLookCellPrev ? kLookPrevDim : kLookTileDim));
                for (unsigned c = 0; c < 10u; ++c) app->event(0, 600u + kPlaceEffect0 + c, true);
                run(app, 600);
                CHECK(jobs(kLookTool) == before + 1u);
                open_page(app, kLooksPage, kLookAppsPage);
                run(app, 300);
                CHECK(look_answer(app, "--list", n ? 0 : 51, out));
            }
            open_page(app, kLookAppsPage, kMainPage);
            run(app, 300);
            shows();
            CHECK(image(kFsTileModel0 + 1) == (n ? kLookMainTile : kLookMainTileDim) && image(kFxTileModel0) == kFsBlank);
            CHECK(strcmp(text(kLookTitle), "") == 0 && strcmp(text(kLookName0), "") == 0);
            pluginAppInfo.destroy(app);
        }

        // what the program printed is never trusted: other lines, bad names, far too much of it
        app = look_start(true);
        CHECK(look_answer(app, "--status", 0, "disk=yes apps=1\n"));
        open_page(app, kMainPage, kLookAppsPage);
        run(app, 600);
        memset(out, 'A', 60000);
        strcpy(out + 60000, "\napp MBoost Current - Standard\n");
        CHECK(look_answer(app, "--list", 0, out));
        CHECK(image(kFxTileModel0) == kLookTileDim && strcmp(text(kLookName0), "") == 0);   // past what is read: not there
        open_page(app, kLookAppsPage, kMainPage);
        run(app, 300);
        open_page(app, kMainPage, kLookAppsPage);
        run(app, 600);
        strcpy(out, "app\napp \napp  Current - x\napps MBoost Current - Standard\napp M/../x Current - Standard\napp MBoost\n"
                    "app MBoost Current\napp MShift Cur/rent - Standard\napp ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 Current - Standard\n"
                    "look Current * Standard\n\napp MDrive Neon - ");
        { const size_t at = strlen(out); memset(out + at, 'n', 300); out[at + 300] = 0; }
        strcat(out, "\napp MTemps Easy_Read -\napp MCodes Current - Stan\x01" "dard\napp MTyres Current - Standard");
        CHECK(look_answer(app, "--list", 0, out));
        CHECK(strcmp(text(kLookName0), "MDrive") == 0 && strlen(text(kLookSub0)) == 39u && text(kLookSub0)[38] == 'n');
        CHECK(strcmp(text(kLookName0 + 1), "MTemps") == 0 && strcmp(text(kLookSub0 + 1), "Easy Read") == 0);   // no name given: its id
        CHECK(strcmp(text(kLookName0 + 2), "MCodes") == 0 && strcmp(text(kLookSub0 + 2), "Stan") == 0);
        CHECK(image(kFxTileModel0 + 2) == kLookTileLit && image(kFxTileModel0 + 3) == kLookTileDim);   // the last line is not whole
        pluginAppInfo.destroy(app);

        // the themes page: 1, 8, 9, 35, 100 and more themes than there can be; 8 a page, Next and Previous go round
        static const unsigned look_counts[] = {1u, 8u, 9u, 35u, 100u, 140u};
        for (unsigned i = 0; i < 12u; ++i) {
            const unsigned sent = look_counts[i / 2u], n = sent < 128u ? sent : 128u, pages = (n + 7u) / 8u, mark = n / 2u;
            const bool m = i % 2u == 0u;
            char line[200];
            app = look_start(m);
            CHECK(look_answer(app, "--status", 0, "disk=yes apps=15\n"));
            open_page(app, kMainPage, kLookAppsPage);
            run(app, 600);
            out[0] = 0;
            for (unsigned a = 0; a < 15u; ++a) { strcat(out, "app "); strcat(out, ids[a]); strcat(out, uses[a % 3u]); strcat(out, "\n"); }
            CHECK(look_answer(app, "--list", 0, out));
            app->event(0, 500u + kPlaceEffect0 + 6u, true);   // Drive
            const unsigned before = jobs(kLookTool);
            open_page(app, kLookAppsPage, kLooksPage);
            run(app, 600);
            CHECK(jobs(kLookTool) == before + 1u);
            out[0] = 0;
            for (unsigned k = 0; k < sent; ++k) {
                if (k) snprintf(line, sizeof line, "look L%u %s Look %u\n", k, k == mark ? "*" : "-", k);
                else snprintf(line, sizeof line, "look Current %s Standard\n", mark == 0u ? "*" : "-");
                strcat(out, line);
            }
            CHECK(look_answer(app, "--list MDrive", 0, out));
            CHECK(strcmp(text(kLookTitle), m ? "MDRIVE THEMES" : "DRIVE THEMES") == 0 && image(kFxRingModel0) == kFxRingImage);
            CHECK(strcmp(text(kThemeTextLine0), "Press the knob on a theme to use it for this app.") == 0);
            CHECK(strcmp(text(kThemeTextLine0 + 1u), kLookFinish) == 0);
            CHECK(strcmp(text(kLookName0), "") == 0 && strcmp(text(kLookSub0), "") == 0);
            for (unsigned p = 0; p <= pages; ++p) {   // one more press than pages: round to the first
                snprintf(line, sizeof line, "Page %u of %u", p % pages + 1u, pages);
                CHECK(strcmp(text(kLookNote), line) == 0);
                for (unsigned k = 0; k < 8u; ++k) {
                    const unsigned at = (p % pages) * 8u + k;
                    snprintf(line, sizeof line, "Look %u", at);
                    CHECK(image(kFxTileModel0 + kLookCell[k]) == (at >= n ? kLookTileDim : at == mark ? kLookTileTick : kLookTileLit));
                    CHECK(strcmp(text(kLookText0 + k), at >= n ? "" : at ? line : "Standard") == 0);
                }
                CHECK(image(kFxTileModel0 + kLookCellNext) == (pages > 1u ? kLookNext : kLookNextDim));
                CHECK(image(kFxTileModel0 + kLookCellPrev) == (pages > 1u ? kLookPrev : kLookPrevDim));
                for (unsigned c = 10u; c < 18u; ++c) CHECK(image(kFxTileModel0 + c) == kFsBlank);
                app->event(0, 500u + kPlaceEffect0 + kLookCellNext, true);
                app->event(0, 600u + kPlaceEffect0 + kLookCellNext, true);
                shows();
                CHECK(image(kFxRingModel0 + kLookCellNext) == kFxRingImage);
            }
            app->event(0, 600u + kPlaceEffect0 + kLookCellNext, true);   // (now on page 2 of several, or still on the only one)
            app->event(0, 500u + kPlaceEffect0 + kLookCellPrev, true);
            app->event(0, 600u + kPlaceEffect0 + kLookCellPrev, true);
            app->event(0, 600u + kPlaceEffect0 + kLookCellPrev, true);
            app->event(0, 600u + kPlaceEffect0 + kLookCellPrev, true);   // from the first page back to the last
            shows();
            snprintf(line, sizeof line, "Page %u of %u", pages, pages);
            CHECK(strcmp(text(kLookNote), line) == 0);
            // a dim place does nothing; nor does any of this start the program or an effect
            const unsigned last = (pages - 1u) * 8u;
            for (unsigned k = 0; k < 8u; ++k) if (last + k >= n) app->event(0, 600u + kPlaceEffect0 + kLookCell[k], true);
            run(app, 600);
            shows();
            CHECK(jobs(kLookTool) == before + 1u && strcmp(text(kAccTextWorkTitle), "") == 0 && only_flag(0));
            // coming back to the page asks again and starts on its first page
            open_page(app, kLooksPage, kLookAppsPage);
            run(app, 300);
            CHECK(look_answer(app, "--list", 0, "app MDrive Current - Standard\napp MTools L1 - Look 1\n"));
            app->event(0, 500u + kPlaceEffect0 + 1u, true);
            open_page(app, kLookAppsPage, kLooksPage);
            run(app, 600);
            CHECK(look_answer(app, "--list MTools", 0, "look Current - Standard\nlook L1 * Look 1\n"));
            CHECK(strcmp(text(kLookTitle), m ? "MTOOLS THEMES" : "TOOLS THEMES") == 0 && strcmp(text(kLookNote), "Page 1 of 1") == 0);
            CHECK(strcmp(text(kThemeTextLine0 + 1u), kLookFinish) == 0 && image(kFxTileModel0 + 1) == kLookTileTick);
            pluginAppInfo.destroy(app);
        }

        // a theme is pressed: the working view at once, the program once, and every answer it can give
        static const char kNotChanged[] = "The theme could not be changed. Nothing changed.";
        static const char kOtherVersion[] = "These themes were made for another version of the app. Add them again with the installer. Nothing changed.";
        static const char kPartly[] = "The theme was only partly changed. Choose it again.";
        static const char kNone[] = "No themes on this car yet.";
        static const char kFull[] = "The app storage on the iDrive is full. Remove an app with the installer. Nothing changed.";
        static const struct { int code; const char* msg; } codes[] = {
            {0, 0}, {4, "Nothing to change."}, {36, kFull}, {50, kNone}, {51, kNone}, {52, kNotChanged}, {53, kOtherVersion},
            {54, kNotChanged}, {55, kOtherVersion}, {56, kOtherVersion}, {57, kNotChanged}, {58, kNotChanged}, {59, kNotChanged},
            {60, kNotChanged}, {61, kPartly}, {62, kPartly}, {63, kNotChanged}, {64, kOtherVersion}, {2, kNotChanged}, {1, kNotChanged},
            {99, kNotChanged}, {255, kNotChanged}, {-1, kNotChanged}, {-1, 0}};
        static const struct { unsigned place; const char* id; const char* name; } pressed[] = {
            {6u, "MDrive", "MDrive"}, {14u, "MTools", "MTools"}, {12u, "MApps", "M Apps"}};
        mkdir_under("MTools-accent/apps");
        for (unsigned a = 0; a < 3u; ++a) {
            char line[200], want[200], copy[2][120];
            snprintf(line, sizeof line, "MTools-accent/apps/%s", pressed[a].id);
            mkdir_under(line);
            snprintf(copy[0], sizeof copy[0], "MTools-accent/apps/%s/%s_screen.pak", pressed[a].id, pressed[a].id);
            snprintf(copy[1], sizeof copy[1], "MTools-accent/apps/%s/%s_%s", pressed[a].id, pressed[a].id, a == 2u ? "MStrobe_screen.pak" : "ALL_Images.zip");
            app = look_start(true);
            CHECK(look_answer(app, "--status", 0, "disk=yes apps=15\n"));
            open_page(app, kMainPage, kLookAppsPage);
            run(app, 600);
            out[0] = 0;
            for (unsigned k = 0; k < 15u; ++k) { strcat(out, "app "); strcat(out, ids[k]); strcat(out, uses[0]); strcat(out, "\n"); }
            CHECK(look_answer(app, "--list", 0, out));
            app->event(0, 500u + kPlaceEffect0 + pressed[a].place, true);
            open_page(app, kLookAppsPage, kLooksPage);
            run(app, 600);
            snprintf(line, sizeof line, "--list %s", pressed[a].id);
            CHECK(look_answer(app, line, 0, "look Current * Standard\nlook Easy_Read - Easy Read\nlook Neon - Neon\n"));
            for (unsigned c = 0; c < sizeof codes / sizeof codes[0] * 2u; ++c) {
                const int code = codes[c / 2u].code;
                const char* msg = codes[c / 2u].msg;
                const bool standard = c % 2u == 1u;   // Easy Read, then back to Standard
                const unsigned cell = standard ? 0u : 1u, sets = jobs("--set"), recolours = jobs("mtools-accent-qnx --apps");
                const unsigned mark_before = image(kFxTileModel0) == kLookTileTick ? 0u : 1u;
                write_file(copy[0], "x");
                write_file(copy[1], "x");
                write_file("shmem/mtools-look.log", "look Neon * Neon\n");
                app->event(0, 500u + kPlaceEffect0 + cell, true);
                app->event(0, 600u + kPlaceEffect0 + cell, true);
                CHECK(shows() >= 1 && strcmp(text(kAccTextWorkTitle), standard ? "Setting Standard..." : "Setting Easy Read...") == 0);
                CHECK(strcmp(text(kAccTextWorkMsg), "Changing the theme. Please wait.") == 0 && strcmp(text(kLookNote), "") == 0);
                for (unsigned t = 0; t < 10u; ++t) CHECK(image(kFxTileModel0 + t) == kFsBlank && image(kFxRingModel0 + t) == kFsBlank);
                snprintf(want, sizeof want, "%s THEMES", a == 0u ? "MDRIVE" : a == 1u ? "MTOOLS" : "M APPS");
                CHECK(strcmp(text(kLookTitle), want) == 0 && strcmp(text(kThemeTextLine0), "") == 0);
                run(app, 300);
                CHECK(jobs("--set") == sets + 1u && !look_log_there());
                // pressed again, another theme, Next page, a colour, a theme of iDrive: nothing more starts, then or later
                const unsigned all = fake_job_count;
                for (unsigned t = 0; t < 10u; ++t) app->event(0, 600u + kPlaceEffect0 + t, true);
                app->event(0, 600u + kPlaceColour0 + kRed, true);
                app->event(0, 600u + kPlaceM, true);
                run(app, 300);
                shows();
                CHECK(fake_job_count == all && strcmp(text(kAccTextWorkMsg), "Changing the theme. Please wait.") == 0);
                snprintf(line, sizeof line, "--set %s %s", pressed[a].id, standard ? "Current" : "Easy_Read");
                CHECK(look_answer(app, line, code, code == 61 ? "MDrive: the change stopped part way\nnew: a\nold: b\n" : ""));
                CHECK(fake_job_count == all + (code == -1 || (code == 0 && standard) ? 1u : 0u));   // the list again / the colour tool
                bool done = code == 0;
                if (code == -1) {   // the car did not say how it ended: the list is read again and shows which theme is in use
                    CHECK(strcmp(text(kAccTextWorkMsg), "Changing the theme. Please wait.") == 0);
                    done = msg == 0 || mark_before == cell;   // (the theme that was in use anyway: it is in use)
                    snprintf(line, sizeof line, "--list %s", pressed[a].id);
                    const bool now_standard = done ? standard : mark_before == 0u;
                    CHECK(look_answer(app, line, 0, now_standard ? "look Current * Standard\nlook Easy_Read - Easy Read\nlook Neon - Neon\n"
                                                                  : "look Current - Standard\nlook Easy_Read * Easy Read\nlook Neon - Neon\n"));
                }
                const unsigned mark = done ? cell : mark_before;
                if (done) {
                    snprintf(want, sizeof want, "Done. %s now uses %s.", pressed[a].name, standard ? "Standard" : "Easy Read");
                    CHECK(strcmp(text(kThemeTextLine0), want) == 0 && strcmp(text(kAccTextWorkTitle), "") == 0);
                    CHECK(strcmp(text(kThemeTextLine0 + 1u), kLookFinish) == 0);
                    CHECK(image(kFxRingModel0 + cell) == kFxRingImage);
                } else {
                    snprintf(want, sizeof want, code == 4 ? "%s is already set" : "%s was not set", standard ? "Standard" : "Easy Read");
                    CHECK(strcmp(text(kAccTextWorkTitle), want) == 0);
                    CHECK(strcmp(text(kAccTextWorkMsg), msg) == 0);
                    CHECK(image(kFxTileModel0) == kFsBlank);
                    app->event(0, 500u + kPlaceEffect0 + 2u, true);   // it stays until the knob is turned
                    shows();
                    CHECK(strcmp(text(kAccTextWorkTitle), "") == 0 && strcmp(text(kThemeTextLine0), "Press the knob on a theme to use it for this app.") == 0);
                }
                CHECK(image(kFxTileModel0 + mark) == kLookTileTick && image(kFxTileModel0 + 1u - mark) == kLookTileLit && image(kFxTileModel0 + 2) == kLookTileLit);
                // the colour tool's saved standard pictures: gone with another theme, used again (--apps) with the standard one
                run(app, 300);
                CHECK(file_there(copy[0]) == !(done && !standard) && file_there(copy[1]) == !(done && !standard));
                CHECK(jobs("mtools-accent-qnx --apps") == recolours + (done && standard ? 1u : 0u));
                if (done && standard) {
                    const int j2 = job("mtools-accent-qnx --apps");
                    CHECK(strcmp(fake_jobs[j2].args, "/var/opt/hmi/data/ID5/Plugins/MTools/mtools-accent-qnx --apps") == 0);
                }
                CHECK(fake_job_count == all + (code == -1 ? 1u : 0u) + (done && standard ? 1u : 0u));
                for (unsigned t = all; t < fake_job_count; ++t) if (!fake_jobs[t].done) finish(static_cast<int>(t), 0);
                run(app, 300);
                shows();
            }
            pluginAppInfo.destroy(app);
        }

        // iDrive keeps each app's still pictures as it read them at its start, so a changed theme needs one restart: not
        // while choosing, not on another page, once on Tools' first page, after every write; none when nothing changed
        for (unsigned way = 0; way < 4u; ++way) {   // 0 changed; 1 already set; 2 back on the first page before it ended; 3 left Tools
            app = look_start(true);
            CHECK(look_answer(app, "--status", 0, "disk=yes apps=15\n"));
            const unsigned restarts = jobs("appreset");
            open_page(app, kMainPage, kLookAppsPage);
            run(app, 600);
            CHECK(look_answer(app, "--list", 0, "app MDrive Current - Standard\napp MTemps Current - Standard\n"));
            app->event(0, 500u + kPlaceEffect0, true);
            open_page(app, kLookAppsPage, kLooksPage);
            run(app, 600);
            CHECK(look_answer(app, "--list MDrive", 0, "look Current * Standard\nlook Neon - Neon\n"));
            app->event(0, 500u + kPlaceEffect0 + 1u, true);
            app->event(0, 600u + kPlaceEffect0 + 1u, true);
            run(app, 300);
            if (way == 2u) {
                open_page(app, kLooksPage, kMainPage);
                run(app, 3000);
                CHECK(jobs("appreset") == restarts);
            }
            CHECK(look_answer(app, "--set MDrive Neon", way == 1u ? 4 : 0, ""));
            if (way != 2u) {
                run(app, 3000);
                CHECK(jobs("appreset") == restarts);
                open_page(app, kLooksPage, kLookAppsPage);
                run(app, 3000);
                CHECK(jobs("appreset") == restarts);
                look_answer(app, "--list", 0, "app MDrive Neon - Neon\n");
                if (way == 3u) {
                    app->event(kLookAppsPage, 1, false);
                    app->event(kLookAppsPage, 11, false);
                    run(app, 5000);
                    CHECK(jobs("appreset") == restarts);
                    app->event(kMainPage, 11, true);
                    app->event(kMainPage, 1, true);
                } else open_page(app, kLookAppsPage, kMainPage);
            }
            // the page says that iDrive restarts, and why, seconds before it does
            run(app, 3000);
            shows();
            CHECK(jobs("appreset") == restarts);
            CHECK(strcmp(text(kAccTextWorkTitle), way == 1u ? "" : "iDrive restarts now") == 0);
            CHECK(strcmp(text(kAccTextWorkMsg), way == 1u ? "" : "This is normal: your new app themes need it. The screen goes black and comes back by itself.") == 0);
            CHECK(strcmp(text(kLookTitle), way == 1u ? "" : "APP THEMES") == 0);
            CHECK((image(kFsTileModel0) == kFsBlank) == (way != 1u));
            if (way == 0u) {   // off to another page while it says so: no restart there, and it is said again afterwards
                open_page(app, kMainPage, kAccentPage);
                run(app, 9000);
                shows();
                CHECK(jobs("appreset") == restarts && strcmp(text(kAccTextWorkTitle), "") == 0);
                open_page(app, kAccentPage, kMainPage);
                run(app, 3000);
                shows();
                CHECK(jobs("appreset") == restarts && strcmp(text(kAccTextWorkTitle), "iDrive restarts now") == 0);
            }
            run(app, 4000);
            shows();
            CHECK(jobs("appreset") == restarts + (way == 1u ? 0u : 1u));
            CHECK(strcmp(text(kAccTextWorkTitle), way == 1u ? "" : "iDrive restarts now") == 0);   // until the screen goes
            if (way == 3u) {   // iDrive refused: said, and the page is back when the knob moves
                finish(job("appreset"), 7);
                run(app, 300);
                shows();
                CHECK(strcmp(text(kAccTextWorkTitle), "iDrive did not restart") == 0 && strstr(text(kAccTextWorkMsg), "code 7") != 0);
                app->event(0, 501u, true);
                shows();
                CHECK(strcmp(text(kAccTextWorkTitle), "") == 0 && image(kFsTileModel0) != kFsBlank);
            } else if (way != 1u) finish(job("appreset"), 0);
            run(app, 9000);
            CHECK(jobs("appreset") == restarts + (way == 1u ? 0u : 1u));
            pluginAppInfo.destroy(app);
        }

        // one program at a time: nothing of this starts while a colour is being written, or just before iDrive restarts
        app = look_start(true);
        CHECK(look_answer(app, "--status", 0, "disk=yes apps=15\n"));
        open_page(app, kMainPage, kAccentPage);
        run(app, 300);
        app->event(0, 600u + kPlaceColour0 + kRed, true);
        run(app, 300);
        j = job("mtools-accent-qnx --apply");
        CHECK(j >= 0 && !fake_jobs[j].done);
        {
            const unsigned before = jobs(kLookTool);
            open_page(app, kAccentPage, kMainPage);
            open_page(app, kMainPage, kLookAppsPage);
            run(app, 900);
            CHECK(jobs(kLookTool) == before);
            finish(j, 30);
            run(app, 600);
            CHECK(jobs(kLookTool) == before + 1u);
            CHECK(look_answer(app, "--list", 0, "app MDrive Current - Standard\n"));
            open_page(app, kLookAppsPage, kLooksPage);
            run(app, 600);
            CHECK(look_answer(app, "--list MDrive", 0, "look Current * Standard\nlook Neon - Neon\n"));
            app->event(0, kActionRestart, true);
            run(app, 300);
            j = job("OnOffDSICommander appreset");
            CHECK(j >= 0 && !fake_jobs[j].done);
            const unsigned sets0 = jobs("--set"), pics = jobs("mtools-picture-qnx --install");
            app->event(0, 500u + kPlaceEffect0 + 1u, true);
            app->event(0, 600u + kPlaceEffect0 + 1u, true);
            run(app, 600);
            shows();
            CHECK(jobs("--set") == sets0 && strcmp(text(kAccTextWorkTitle), "Neon was not set") == 0);
            CHECK(strcmp(text(kAccTextWorkMsg), "iDrive is restarting. Try again afterwards.") == 0);
            finish(j, 1);   // the restart was not accepted
            run(app, 600);
            // the car picture waits for a theme being changed
            app->event(0, 500u + kPlaceEffect0, true);
            app->event(0, 500u + kPlaceEffect0 + 1u, true);
            app->event(0, 600u + kPlaceEffect0 + 1u, true);
            run(app, 300);
            app->event(0, kActionInstall, true);
            run(app, 900);
            CHECK(jobs("--set") == sets0 + 1u && jobs("mtools-picture-qnx --install") == pics);
            CHECK(look_answer(app, "--set MDrive Neon", 0, ""));
            run(app, 300);
            CHECK(jobs("mtools-picture-qnx --install") == pics + 1u);
            finish(job("mtools-picture-qnx --install"), 10);
            run(app, 600);
            // a program that never ends is stopped after two minutes, so nothing waits for it for ever
            const unsigned sets = jobs("--set"), kills = kill_count;
            app->event(0, 500u + kPlaceEffect0, true);
            app->event(0, 500u + kPlaceEffect0 + 1u, true);
            app->event(0, 600u + kPlaceEffect0 + 1u, true);
            run(app, 600);
            CHECK(jobs("--set") == sets + 1u);
            app->event(0, kActionRestart, true);
            app->advance(hmi_test_now + 110000); run(app, 2000);
            CHECK(kill_count == kills && job("OnOffDSICommander appreset") == j);
            app->advance(hmi_test_now + 9000); run(app, 2000);
            CHECK(kill_count == kills + 1u && job("OnOffDSICommander appreset") == j);
            app->advance(hmi_test_now + 60000); run(app, 2000);
            CHECK(kill_count == kills + 1u);
            CHECK(look_answer(app, "--set MDrive Neon", -1, ""));
            CHECK(look_answer(app, "--list MDrive", 0, "look Current * Standard\nlook Neon - Neon\n"));
            CHECK(strcmp(text(kAccTextWorkTitle), "Neon was not set") == 0 && job("OnOffDSICommander appreset") > j);
        }
        pluginAppInfo.destroy(app);
    }
    look_auto = true;

    printf("%s (%u program starts recorded)\n", failures ? "FAILED" : "all MTools plugin checks passed", fake_job_count);
    return failures ? 1 : 0;
}
