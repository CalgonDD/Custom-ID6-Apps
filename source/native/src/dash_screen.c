/* dash-screen-qnx: the full-screen MTemps, MBoost and MLaunch (2026-11-27, step 2 of the owner-approved
 * FULLSCREEN_DESIGN_2026-11-26.md). One program for all three: it draws the app's main page, as designed, over the
 * whole 1280x480 panel from the app's version-2 pack (tools/make_dash_pack.py: the page's pictures, the full-screen
 * header, the labels' fonts) and the values the plugin sends - the same pictures and texts the plugin used to write
 * to the iDrive page, which now stays a plain picture. It only draws; it talks to no vehicle module.
 *
 *   dash-screen-qnx --app NAME --pack PATH --port CONTROL --status STATUS --surface ID
 *   dash-screen-qnx --surface ID --restore          take the layer off (the plugin runs this if the program died)
 *   host build only: --demo-history                 the pack's history graphs start full (still previews)
 *
 * Control (UDP 127.0.0.1:CONTROL), one packet each, all uint32: magic DASH_MAGIC, command (1 show, 2 hide, 3 quit),
 * seq, count, then count entries: (model, 0, picture id) or (model, 1, length, text bytes padded to 4).
 * "show" carries the app's whole main page every time (the plugin sends it 10 times a second while allowed), so a
 * lost packet costs nothing. The program reports the 12-byte screen_status to STATUS. As MShift's program: no "show"
 * for 1 s -> hidden; no message for 5 s or SIGTERM -> layer off, exit. Hiding posts a see-through frame first. */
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
#include "dash_view.h"

static volatile sig_atomic_t g_stop = 0;
static void on_signal(int sig) { (void)sig; g_stop = 1; }
static const char *g_app = "Dash";

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static int g_trace_fd = -1;
static void trace_text(const char *text) {
    char line[HMI_TRACE_PACKET];
    struct timespec wall;
    struct sockaddr_in a;
    int n;
    clock_gettime(CLOCK_REALTIME, &wall);
    n = snprintf(line, sizeof line, "wall=%lld.%03ld mono=%llu pid=%ld %s screen %s\n", (long long)wall.tv_sec,
                 (long)(wall.tv_nsec / 1000000), (unsigned long long)now_ms(), (long)getpid(), g_app, text);
    if (n <= 0) return;
    if ((size_t)n >= sizeof line) n = (int)sizeof line - 1;
    if (getenv("DASH_SCREEN_STDERR")) fputs(line, stderr);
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
static unsigned g_status_port;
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
    a.sin_port = htons((uint16_t)g_status_port);
    sendto(g_status_fd, &s, sizeof s, 0, (struct sockaddr *)&a, sizeof a);
}

/* What the page shows, by pack slot. */
static sp_pack g_pack;
static dv_tables g_tables;
static uint32_t g_image[SP_MAX_MODEL];
static char g_text[SP_MAX_MODEL][DV_TEXT_MAX + 1];
static dv_history g_hist;   /* the pack's graphs: the last 8 s of what the page showed */
static int g_dirty;

typedef struct {
    int fd;
    int want;
    unsigned seq;
    uint64_t last_show, last_msg;
    int quit;
} control;

/* Applies one "show" packet's entries; anything malformed ends the packet. */
static void apply(const uint32_t *w, size_t n) {
    size_t at = 4, i;
    uint32_t count = w[3];
    for (i = 0; i < count && at + 3 <= n; ++i) {
        uint32_t model = w[at], kind = w[at + 1], value = w[at + 2];
        int slot = dv_slot(&g_tables, model);
        at += 3;
        if (kind == 0u) {
            if (slot >= 0 && g_image[slot] != value) { g_image[slot] = value; g_dirty = 1; }
        } else if (kind == 1u) {
            size_t words = (value + 3u) / 4u;
            char text[DV_TEXT_MAX + 1];
            size_t len = value > DV_TEXT_MAX ? DV_TEXT_MAX : value;
            if (value > 4096u || at + words > n) return;
            memcpy(text, w + at, len);
            text[len] = 0;
            at += words;
            if (slot >= 0 && strcmp(g_text[slot], text) != 0) { strcpy(g_text[slot], text); g_dirty = 1; }
        } else {
            return;
        }
    }
}

static int read_control(control *c, uint64_t now) {
    static uint32_t buf[2048];
    ssize_t got;
    int down = 0;
    while ((got = recv(c->fd, buf, sizeof buf, 0)) >= 16) {
        if (buf[0] != DASH_MAGIC) continue;
        c->last_msg = now;
        if (buf[1] == 1u) {
            c->want = 1;
            c->seq = buf[2];
            c->last_show = now;
            apply(buf, (size_t)got / 4u);
        } else if (buf[1] == 2u) {
            c->want = 0;
            c->seq = buf[2];
            down = 1;
        } else if (buf[1] == 3u) {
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
#include "screen_fake.h"
#endif

static void draw(sl_layer *layer) {
    uint32_t *dst = sl_back(layer);
    sp_compose(&g_pack, g_image, dst, SL_W, SL_W, SL_H);
    dv_graphs(&g_tables, &g_hist, dst, SL_W, SL_W, SL_H);
    dv_texts(&g_tables, g_image, g_text, dst, SL_W, SL_W, SL_H);
    sl_post(layer);
    g_dirty = 0;
}

int main(int argc, char **argv) {
    const char *pack_path = 0;
    unsigned port = 0, surface = 0;
    sl_api api;
    sl_layer layer;
    memory_buttons buttons;
    control ctl;
    int i, rc, failed = 0, restore_only = 0;
    unsigned posts = 0;
    uint64_t start, last_post = 0;

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--pack") && i + 1 < argc) pack_path = argv[++i];
        else if (!strcmp(argv[i], "--app") && i + 1 < argc) g_app = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--status") && i + 1 < argc) g_status_port = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--surface") && i + 1 < argc) surface = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--restore")) restore_only = 1;
#ifndef __QNX__
        else if (!strcmp(argv[i], "--demo-history")) dv_demo = 1;
#endif
        else return 64;
    }
    if (!surface || (!restore_only && (!pack_path || !port || !g_status_port))) return 64;
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    memset(&layer, 0, sizeof layer);
    memset(&api, 0, sizeof api);
    layer.api = &api;
    layer.run = sl_popen_runner;
    layer.log = trace_text;
    layer.surface = surface;
#ifndef __QNX__
    fake_setup(&layer);
#endif
    if (restore_only) {
        logf_("restore_only");
        return sl_restore(&layer) ? 0 : 1;
    }
    mb_start(&buttons, trace_text);
    ctl.fd = bind_udp(port);
    if (ctl.fd < 0) {
        logf_("refused reason=already_running");
        return 3;
    }
    rc = sp_load(&g_pack, pack_path);
    if (rc == 0) rc = dv_parse(&g_pack, &g_tables);
    if (rc != 0) {
        logf_("fail step=pack rc=%d path=%s", rc, pack_path);
        send_status(SCREEN_FAILED, 0);
        return 4;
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
        sp_free(&g_pack);
        return 5;
    }
    memcpy(g_image, g_pack.defaults, sizeof g_image);
    memset(g_text, 0, sizeof g_text);
    dv_history_clear(&g_hist);
    start = now_ms();
    rc = ctl.fd;
    memset(&ctl, 0, sizeof ctl);
    ctl.fd = rc;
    ctl.last_msg = start;
    (void)sl_prepare(&layer, 0, 0);   /* our window, made while the plugin's show delay runs (2026-12-13) */
    logf_("begin pack=%s pictures=%u components=%u labels=%u fonts=%u read_kb=%u", pack_path, g_pack.nimages, g_pack.ncomp,
          g_tables.ntexts, g_tables.nfonts, (unsigned)(g_pack.read_words / 256u));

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
        sp_prefetch(&g_pack, 65536u);   /* the pictures not drawn yet, 256 KB a turn (2026-12-13) */
        allowed = ctl.want && now - ctl.last_show < SCREEN_SHOW_TIMEOUT_MS && !failed;
        aside = mb_aside(&buttons, allowed, now);
        if (aside) allowed = 0;   /* iDrive's memory button preview is under us (issue 49) */
        if (dv_sample(&g_tables, &g_hist, allowed ? g_image : 0, g_text, now)) g_dirty = 1;
        if (!allowed && layer.shown) {
            sl_hide(&layer);
            logf_("hidden reason=%s seq=%u", aside ? "memory_button" : ctl.want ? "no_show_for_1s" : "hide", ctl.seq);
            send_status(SCREEN_DOWN, ctl.seq);
        }
        if (!allowed) continue;
        if (!layer.shown) {
            uint64_t t0 = now_ms();
            rc = sl_show(&layer, stop_check, &ctl);
            if (rc == -2) {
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
            draw(&layer);
            last_post = now_ms();
            ++posts;
            logf_("shown seq=%u took_ms=%u", ctl.seq, (unsigned)(last_post - t0));
            send_status(SCREEN_UP, ctl.seq);
            continue;
        }
        if (g_dirty && now - last_post >= 33u) {
            uint64_t t0 = now_ms();
            draw(&layer);
            last_post = now_ms();
            if (++posts % 300u == 0u)
                logf_("posts=%u fps_x10=%u draw_ms=%u", posts,
                      (unsigned)(posts * 10000ull / (last_post - start ? last_post - start : 1u)),
                      (unsigned)(last_post - t0));
        }
    }
    if (layer.shown) sl_hide(&layer);
    sl_restore(&layer);
    sl_close(&layer);
    sp_free(&g_pack);
    send_status(SCREEN_DOWN, ctl.seq);
    logf_("end posts=%u reason=%s", posts, g_stop ? "signal" : ctl.quit ? "quit" : "idle");
    return 0;
}
