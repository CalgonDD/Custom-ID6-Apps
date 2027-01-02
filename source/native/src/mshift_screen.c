/* mshift-screen-qnx: MShift full-screen (2026-11-26). Draws the approved M-View page itself, over the whole
 * 1280x480 panel, from MShift_screen.pak (tools/make_screen_pack.py) and the worker's live frames - iDrive is not
 * asked to draw anything while it is up, so it cannot freeze iDrive the way picture swaps could.
 *
 *   mshift-screen-qnx [--pack PATH]   run (started by the MShift plugin while its page is open)
 *   mshift-screen-qnx --restore       take the layer off (the plugin runs this if the program died)
 *
 * It shows only while the plugin keeps saying "show" (src/screen_control.h): the plugin stops the moment its
 * page loses focus or is hidden, the car is in reverse, park distance control is on, or iDrive puts another
 * screen up. Hiding posts a see-through frame first, so whatever iDrive shows underneath is visible at once.
 * With no "show" for 1 s it hides by itself; with no message for 5 s, or on SIGTERM, it takes the layer off and
 * exits. Every step goes to the HMI trace as "MShift screen ...". It talks to no vehicle module. */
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

#include "drive_frame.h"
#include "hmi_trace_protocol.h"
#include "memory_buttons.h"
#include "screen_control.h"
#include "screen_layer.h"
#include "screen_pack.h"
#include "shift_view.h"

#define DEFAULT_PACK "/var/opt/hmi/data/ID5/Plugins/MShift/MShift_screen.pak"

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
    n = snprintf(line, sizeof line, "wall=%lld.%03ld mono=%llu pid=%ld MShift screen %s\n", (long long)wall.tv_sec,
                 (long)(wall.tv_nsec / 1000000), (unsigned long long)now_ms(), (long)getpid(), text);
    if (n <= 0) return;
    if ((size_t)n >= sizeof line) n = (int)sizeof line - 1;
    if (getenv("MSHIFT_SCREEN_STDERR")) fputs(line, stderr);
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
    a.sin_port = htons(DRIVE_PORT);
    sendto(g_status_fd, &s, sizeof s, 0, (struct sockaddr *)&a, sizeof a);
}

/* ---- M Apps (2026-12-07): the left strip's knob ring ----
 * An M Apps pack (tools/make_mapps.py) has five more image models, MAPPS_RING_MODEL0.., one over each strip button,
 * defaulting to the blank picture. The plugin names the button with the knob; this program shows the ring there.
 * MShift's own pack has no such models, so nothing changes for it. */
#define MAPPS_STRIP_N 5
#define MAPPS_RING_MODEL0 250u
#define MAPPS_RING_ON 60001u
#define MAPPS_RING_OFF 60000u
static void mapps_ring(uint32_t *image, const sp_pack *p, int ring) {
    int k;
    for (k = 0; k < MAPPS_STRIP_N; ++k)
        if (p->defaults[MAPPS_RING_MODEL0 + (unsigned)k]) image[MAPPS_RING_MODEL0 + (unsigned)k] = k == ring ? MAPPS_RING_ON : MAPPS_RING_OFF;
}

/* ---- control from the plugin ---- */
typedef struct {
    int fd;
    int want;                 /* last command was "show" */
    unsigned target, unit, redline, seq;
    int gear;                 /* the plugin's CDS driving.gear value, -1 = none */
    int ring;                 /* M Apps (2026-12-07): which left-strip button has the knob ring, -1 = none */
    int dial;                 /* the dial's speed in km/h to show instead of the worker's real one, -1 = none */
    uint64_t last_show, last_msg;
    int quit;
} control;

/* Reads every queued command. Returns 1 if the layer must come down now (a "hide" or "quit" arrived). */
static int read_control(control *c, uint64_t now) {
    char msg[64];
    ssize_t got;
    int down = 0;
    while ((got = recv(c->fd, msg, sizeof msg - 1, 0)) > 0) {
        unsigned t, u, s;
        int g;
        msg[got] = 0;
        c->last_msg = now;
        int r, d;
        if (sscanf(msg, "show %u %u %u %d", &t, &u, &s, &g) >= 3) {   /* the gear is optional */
            c->gear = sscanf(msg, "show %u %u %u %d", &t, &u, &s, &g) == 4 && g >= -1 && g <= 255 ? g : -1;
            /* M Apps: a fifth number is the strip button with the knob ring (only packs with a strip draw it) */
            c->ring = sscanf(msg, "show %u %u %u %d %d", &t, &u, &s, &g, &r) == 5 && r >= 0 && r < MAPPS_STRIP_N ? r : -1;
            c->dial = sscanf(msg, "show %u %u %u %d %d %d", &t, &u, &s, &g, &r, &d) == 6 && d >= 0 && d <= 400 ? d : -1;
            unsigned redline;
            c->redline = sscanf(msg, "show %u %u %u %d %d %d %u", &t, &u, &s, &g, &r, &d, &redline) == 7 ?
                redline : 0u;
            c->want = 1;
            c->target = t < shift_target_count(kShiftTargetCount) ? t : kDefaultTarget;
            c->unit = u == SPEED_KMH ? SPEED_KMH : SPEED_MPH;
            c->seq = s;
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

int main(int argc, char **argv) {
    const char *pack_path = DEFAULT_PACK;
    sl_api api;
    sl_layer layer;
    memory_buttons buttons;
    sp_pack pack;
    control ctl;
    struct drive_frame frame;
    sv_state view;
    uint32_t image[SP_MAX_MODEL], posted[SP_MAX_MODEL];
    int frames_fd, i, rc, failed = 0, restore_only = 0;
    unsigned posts = 0;
    uint64_t last_post = 0, start;

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--pack") && i + 1 < argc) pack_path = argv[++i];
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
    layer.surface = SCREEN_SURFACE;
#ifndef __QNX__
    fake_setup(&layer);
#endif
    if (restore_only) {
        logf_("restore_only");
        return sl_restore(&layer) ? 0 : 1;
    }

    mb_start(&buttons, trace_text);
    frames_fd = bind_udp(SCREEN_FRAME_PORT);
    ctl.fd = bind_udp(SCREEN_CONTROL_PORT);
    if (frames_fd < 0 || ctl.fd < 0) {
        logf_("refused reason=already_running");
        return 3;
    }
    shift_range_load(pack_path);   /* the rev range this pack was drawn for (src/shift_range.h) */
    rc = sp_load(&pack, pack_path);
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
        sp_free(&pack);
        return 5;
    }
    start = now_ms();
    rc = ctl.fd;
    memset(&ctl, 0, sizeof ctl);
    ctl.fd = rc;
    ctl.last_msg = start;
    ctl.target = kDefaultTarget;
    ctl.gear = -1;
    ctl.ring = ctl.dial = -1;
    memset(&frame, 0, sizeof frame);
    memset(&view, 0, sizeof view);
    memset(posted, 0, sizeof posted);
    (void)sl_prepare(&layer, 0, 0);   /* our window, made while the plugin's show delay runs (2026-12-13) */
    logf_("begin pack=%s pictures=%u components=%u read_kb=%u rev_top=%u", pack_path, pack.nimages, pack.ncomp, (unsigned)(pack.read_words / 256u), shift_top);

    while (!g_stop && !ctl.quit) {
        fd_set rd;
        struct timeval tv = {0, 33000};
        uint64_t now;
        int maxfd = frames_fd > ctl.fd ? frames_fd : ctl.fd, live, allowed, aside;
        struct drive_frame next;
        FD_ZERO(&rd);
        FD_SET(frames_fd, &rd);
        FD_SET(ctl.fd, &rd);
        select(maxfd + 1, &rd, 0, 0, &tv);
        now = now_ms();
        while (recv(frames_fd, &next, sizeof next, 0) == (ssize_t)sizeof next) {
#ifndef __QNX__
            next.sampled_ms = now;   /* host tests: the sender's clock is not ours */
#endif
            if (next.sampled_ms >= frame.sampled_ms && next.sampled_ms <= now && next.rpm >= -1 &&
                next.rpm <= 16383 && next.kph >= -1 && next.kph <= 255)
                frame = next;
        }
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
        live = frame.sampled_ms && now - frame.sampled_ms < DRIVE_HOLD_MS;
        memcpy(image, pack.defaults, sizeof image);
        sv_models(image, &view, live ? frame.rpm : -1, live ? (ctl.dial >= 0 ? ctl.dial : frame.kph) : -1, ctl.gear, ctl.target, ctl.unit);
        shift_redline_model(image, ctl.redline);
        mapps_ring(image, &pack, ctl.ring);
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
            sp_compose(&pack, image, sl_back(&layer), SL_W, SL_W, SL_H);
            sl_post(&layer);
            memcpy(posted, image, sizeof posted);
            last_post = now_ms();
            ++posts;
            logf_("shown seq=%u target=%u unit=%s took_ms=%u", ctl.seq, sv_target_rpm(ctl.target),
                  ctl.unit == SPEED_KMH ? "kmh" : "mph", (unsigned)(last_post - t0));
            send_status(SCREEN_UP, ctl.seq);
            continue;
        }
        if (memcmp(image, posted, sizeof image) != 0 && now - last_post >= 33u) {
            uint64_t t0 = now_ms();
            sp_compose(&pack, image, sl_back(&layer), SL_W, SL_W, SL_H);
            sl_post(&layer);
            memcpy(posted, image, sizeof posted);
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
    sp_free(&pack);
    send_status(SCREEN_DOWN, ctl.seq);
    logf_("end posts=%u reason=%s", posts, g_stop ? "signal" : ctl.quit ? "quit" : "idle");
    return 0;
}
