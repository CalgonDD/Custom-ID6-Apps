/* mhdlive-screen-qnx: MHDLive full-screen (2026-11-27). Draws
 * all nine MHD controls on one page over the whole 1280x480 panel, from MHDLive_screen.pak
 * (tools/make_mhd_fullscreen.py): the MHD Tuning logo, the tiles with the DME's "Active" ones, the knob's blue ring
 * and the status line. It only draws: the plugin does every MHD request, on the knob push, exactly as before.
 *
 *   mhdlive-screen-qnx [--pack PATH]   run (started by the MHDLive plugin while its page is open)
 *   mhdlive-screen-qnx --restore       take the layer off (the plugin runs this if the program died)
 *
 * The plugin sends, to MHD_SCREEN_CONTROL_PORT (src/screen_control.h), one per packet:
 *   "show <focus 0-9> <map 0-4> <exhaust 0-3> <cooling 0-2> <seq> <status text>[<tab><readings>]"   while showing
 *   is allowed (the readings, V2 look only: "14.2 V  OIL: 92\xb0C ...", drawn where its pack says)
 *   "hide <seq>" / "quit"
 * and gets the 12-byte screen_status back on MHD_SCREEN_STATUS_PORT. As MShift's program: it hides by itself
 * with no "show" for 1 s, and takes the layer off and exits with no message for 5 s or on SIGTERM. Hiding posts a
 * see-through frame first. Every step goes to the HMI trace as "MHDLive screen ...". It talks to no vehicle module. */
#define _XOPEN_SOURCE 600
#define _QNX_SOURCE 1
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "hmi_trace_protocol.h"
#include "memory_buttons.h"
#include "screen_control.h"
#include "screen_layer.h"
#include "screen_pack.h"
#include "mhd_view.h"
#include "map_names.h"

#define DEFAULT_PACK "/var/opt/hmi/data/ID5/Plugins/MHDLive/MHDLive_screen.pak"
#define DEFAULT_NAMES "/var/opt/hmi/data/ID5/Plugins/MHDLive/MHDLive-map-names"   /* the installer writes it (V2 look) */

static volatile sig_atomic_t g_stop = 0;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* ---- trace (the shared writer the plugins use) ---- */
static int g_trace_fd = -1;
static void trace_text(const char *text) {
    char line[HMI_TRACE_PACKET];
    struct timespec wall;
    struct sockaddr_in a;
    int n;
    clock_gettime(CLOCK_REALTIME, &wall);
    n = snprintf(line, sizeof line, "wall=%lld.%03ld mono=%llu pid=%ld MHDLive screen %s\n", (long long)wall.tv_sec,
                 (long)(wall.tv_nsec / 1000000), (unsigned long long)now_ms(), (long)getpid(), text);
    if (n <= 0) return;
    if ((size_t)n >= sizeof line) n = (int)sizeof line - 1;
    if (getenv("MHD_SCREEN_STDERR")) fputs(line, stderr);
    if (g_trace_fd < 0 && (g_trace_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(HMI_TRACE_PORT);
    sendto(g_trace_fd, line, (size_t)n, 0, (struct sockaddr *)&a, sizeof a);
}
static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...) {
    char text[HMI_TRACE_PACKET - 96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    trace_text(text);
}

static int bind_udp(unsigned port) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    if (fd < 0) return -1;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((uint16_t)port);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int g_status_fd = -1;
static void send_status(unsigned state, unsigned seq) {
    struct screen_status s;
    struct sockaddr_in a;
    if (g_status_fd < 0 && (g_status_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return;
    s.magic = SCREEN_STATUS_MAGIC;
    s.state = state;
    s.seq = seq;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(MHD_SCREEN_STATUS_PORT);
    sendto(g_status_fd, &s, sizeof s, 0, (struct sockaddr *)&a, sizeof a);
}

/* ---- control from the plugin ---- */
typedef struct {
    int fd;
    int want;                 /* last command was "show" */
    unsigned focus, map, exhaust, cooling, seq;
    char text[MV_TEXT_MAX + 1], readings[MV_TEXT_MAX + 1];
    uint64_t last_show, last_msg;
    int quit;
} control;

/* Reads every queued command. Returns 1 if the layer must come down now (a "hide" or "quit" arrived). */
static int read_control(control *c, uint64_t now) {
    char msg[400];
    ssize_t got;
    int down = 0;
    while ((got = recv(c->fd, msg, sizeof msg - 1, 0)) > 0) {
        unsigned f, m, e, k, s;
        int used = 0;
        msg[got] = 0;
        c->last_msg = now;
        if (sscanf(msg, "show %u %u %u %u %u%n", &f, &m, &e, &k, &s, &used) == 5) {
            const char *text = msg + used;
            if (*text == ' ') ++text;
            c->want = 1;
            c->focus = f <= MV_FOCUS_NONE ? f : MV_FOCUS_NONE;
            c->map = m <= 4u ? m : 0u;
            c->exhaust = e <= 3u ? e : 0u;
            c->cooling = k <= 2u ? k : 0u;
            c->seq = s;
            const char *tab = strchr(text, '\t');
            snprintf(c->text, sizeof c->text, "%.*s", tab ? (int)(tab - text) : MV_TEXT_MAX, text);
            snprintf(c->readings, sizeof c->readings, "%s", tab ? tab + 1 : "");
            c->last_show = now;
        } else if (sscanf(msg, "hide %u", &s) == 1) {
            c->want = 0;
            c->seq = s;
            down = 1;
        } else if (!strncmp(msg, "quit", 4)) {
            c->want = 0;
            c->quit = 1;
            down = 1;
        }
    }
    return down;
}

static int stop_check(void *arg) {
    control *c = (control *)arg;
    return g_stop || read_control(c, now_ms());
}

#ifndef __QNX__
#include "screen_fake.h"   /* host tests: Screen and LayerManagerControl stand-ins that write the frames to files */
#endif

/* Everything the picture depends on, to post only when something changed. */
typedef struct { unsigned focus, map, exhaust, cooling; char text[MV_TEXT_MAX + 1], readings[MV_TEXT_MAX + 1]; } drawn;

static char g_names[MV_MAPS][MV_NAME_MAX + 1];   /* the user's map names (V2 look), read once at start */

static void draw(const sp_pack *pack, const control *c, sl_layer *layer) {
    uint32_t image[SP_MAX_MODEL];
    uint32_t *dst = sl_back(layer);
    memcpy(image, pack->defaults, sizeof image);
    mv_models(image, c->focus, c->map, c->exhaust, c->cooling, sp_find(pack, MV_RING + 1) != 0);
    sp_compose(pack, image, dst, SL_W, SL_W, SL_H);
    mv_names(pack, g_names[0], dst, SL_W, SL_W, SL_H);
    mv_text(pack, c->text, c->readings, dst, SL_W, SL_W, SL_H);
    sl_post(layer);
}

int main(int argc, char **argv) {
    const char *pack_path = DEFAULT_PACK, *names_path = DEFAULT_NAMES;
    sl_api api;
    sl_layer layer;
    memory_buttons buttons;
    sp_pack pack;
    control ctl;
    drawn posted;
    int i, rc, failed = 0, restore_only = 0;
    unsigned posts = 0;
    uint64_t start;

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--pack") && i + 1 < argc) pack_path = argv[++i];
        else if (!strcmp(argv[i], "--names") && i + 1 < argc) names_path = argv[++i];
        else if (!strcmp(argv[i], "--restore")) restore_only = 1;
        else return 64;
    }
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    memset(&layer, 0, sizeof layer);
    memset(&api, 0, sizeof api);
    layer.api = &api;
    layer.run = sl_popen_runner;
    layer.log = trace_text;
    layer.surface = MHD_SCREEN_SURFACE;
#ifndef __QNX__
    fake_setup(&layer);
#endif
    if (restore_only) {
        logf_("restore_only");
        return sl_restore(&layer) ? 0 : 1;
    }

    mb_start(&buttons, trace_text);
    ctl.fd = bind_udp(MHD_SCREEN_CONTROL_PORT);
    if (ctl.fd < 0) {
        logf_("refused reason=already_running");
        return 3;
    }
    rc = sp_load(&pack, pack_path);
    if (rc != 0) {
        logf_("fail step=pack rc=%d path=%s", rc, pack_path);
        send_status(SCREEN_FAILED, 0);
        return 4;
    }
    if (mv_load_letters(&pack) != 0) logf_("letters ignored: the screen file's letters are damaged");   /* English still draws */
    /* Map names: only a pack with the name letters (the V2 look) gets them. One small local read; a missing or
     * damaged file leaves every name empty, and the page is drawn as before. */
    if (sp_find(&pack, MV_NAME_GLYPH + 'A')) {
        map_names_load(names_path, g_names[0], MV_MAPS, MV_NAME_MAX + 1, MV_NAME_MAX);
        logf_("names 1=%d 2=%d 3=%d 4=%d", g_names[0][0] != 0, g_names[1][0] != 0, g_names[2][0] != 0, g_names[3][0] != 0);
    }
#ifdef __QNX__
    rc = sl_bind(&api);
#else
    rc = fake_bind(&api);
#endif
    if (rc != 0 || sl_open(&layer) != 0) {
        logf_("fail step=libscreen rc=%d", rc);
        send_status(SCREEN_FAILED, 0);
        sl_close(&layer);
        sp_free(&pack);
        return 5;
    }
    start = now_ms();
    rc = ctl.fd;
    memset(&ctl, 0, sizeof ctl);
    ctl.fd = rc;
    ctl.last_msg = start;
    ctl.focus = MV_FOCUS_NONE;
    memset(&posted, 0, sizeof posted);
    (void)sl_prepare(&layer, 0, 0);   /* our window, made while the plugin's show delay runs (2026-12-13) */
    logf_("begin pack=%s pictures=%u components=%u read_kb=%u", pack_path, pack.nimages, pack.ncomp, (unsigned)(pack.read_words / 256u));

    while (!g_stop && !ctl.quit) {
        fd_set rd;
        struct timeval tv = {0, 33000};
        uint64_t now;
        int allowed, aside;
        FD_ZERO(&rd);
        FD_SET(ctl.fd, &rd);
        select(ctl.fd + 1, &rd, 0, 0, &tv);
        now = now_ms();
        read_control(&ctl, now);
        if (now - ctl.last_msg > SCREEN_IDLE_EXIT_MS) {
            logf_("idle_exit");
            break;
        }
        sp_prefetch(&pack, 65536u);   /* the pictures not drawn yet, 256 KB a turn (2026-12-13) */
        allowed = ctl.want && now - ctl.last_show < SCREEN_SHOW_TIMEOUT_MS && !failed;
        aside = mb_aside(&buttons, allowed, now);
        if (aside) allowed = 0;   /* iDrive's memory button preview is under us (issue 49) */
        if (!allowed && layer.shown) {
            sl_hide(&layer);
            logf_("hidden reason=%s seq=%u", aside ? "memory_button" : ctl.want ? "no_show_for_1s" : "hide", ctl.seq);
            send_status(SCREEN_DOWN, ctl.seq);
        }
        if (!allowed) continue;
        if (!layer.shown) {
            uint64_t t0 = now_ms();
            rc = sl_show(&layer, stop_check, &ctl);
            if (rc == -2) {               /* a hide arrived during set-up */
                sl_hide(&layer);
                send_status(SCREEN_DOWN, ctl.seq);
                continue;
            }
            if (rc != 0) {
                failed = 1;
                logf_("fail step=show");
                send_status(SCREEN_FAILED, ctl.seq);
                continue;
            }
            draw(&pack, &ctl, &layer);
            ++posts;
            logf_("shown seq=%u focus=%u map=%u exhaust=%u cooling=%u took_ms=%u", ctl.seq, ctl.focus, ctl.map,
                  ctl.exhaust, ctl.cooling, (unsigned)(now_ms() - t0));
            send_status(SCREEN_UP, ctl.seq);
        } else if (posted.focus == ctl.focus && posted.map == ctl.map && posted.exhaust == ctl.exhaust &&
                   posted.cooling == ctl.cooling && !strcmp(posted.text, ctl.text) &&
                   !strcmp(posted.readings, ctl.readings)) {
            continue;                     /* nothing changed: nothing posted */
        } else {
            draw(&pack, &ctl, &layer);
            ++posts;
            if (posted.map != ctl.map || posted.exhaust != ctl.exhaust || posted.cooling != ctl.cooling)
                logf_("state map=%u exhaust=%u cooling=%u", ctl.map, ctl.exhaust, ctl.cooling);
        }
        posted.focus = ctl.focus;
        posted.map = ctl.map;
        posted.exhaust = ctl.exhaust;
        posted.cooling = ctl.cooling;
        memcpy(posted.text, ctl.text, sizeof posted.text);
        memcpy(posted.readings, ctl.readings, sizeof posted.readings);
    }
    if (layer.shown) sl_hide(&layer);
    sl_restore(&layer);
    sl_close(&layer);
    sp_free(&pack);
    send_status(SCREEN_DOWN, ctl.seq);
    logf_("end posts=%u reason=%s", posts, g_stop ? "signal" : ctl.quit ? "quit" : "idle");
    return 0;
}
