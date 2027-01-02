/* mapps-screen-qnx: M Apps' one full-screen window (2026-12-07).
 *
 * The five M Apps apps (MShift, MBoost, MTemps, MLaunch, MStrobe) each used to start their own full-screen program
 * (mshift-screen-qnx or dash-screen-qnx), so moving along the left strip closed one window and opened another. This
 * one program is the window for all five: it listens on every app's own control port, speaking each app's own
 * protocol unchanged (MShift's text commands and worker frames, src/mshift_screen.c; the dash apps' packets,
 * src/dash_screen.c), draws whichever app is in front with that app's own pack and drawing code, and answers each
 * app on its own status port. Pressing a strip button only changes what the window draws; the window stays up.
 *
 *   mapps-screen-qnx [--dir DIR]          run (the M Apps plugin starts it once; DIR holds MApps_<App>_screen.pak)
 *   mapps-screen-qnx [--surface N] --restore    take the layer off (run if the program died while up)
 *
 * Which app is in front: the M Apps plugin names it the moment one of its pages opens ("active K" on
 * MAPPS_SCREEN_HOST_PORT), and any app's "show" names it too. Rules kept from the two programs (car-tested): the
 * window comes up only on the front app's "show"; a hide from the front app takes it down at once (reverse, park
 * distance control, another iDrive screen, focus loss, settings); no "show" for 1 s hides; no message from anyone for
 * 5 s, SIGTERM or the plugin's "quit" -> layer off, exit. New for M Apps: a page that closes says "soft" with its hide;
 * the window then waits MAPPS_GRACE_MS for the next M Apps page instead of dropping (no other page -> it hides then),
 * and an app the plugin has just put in front has MAPPS_PENDING_MS to send its first "show" while the window already
 * draws it from its pack and its last values.
 *
 * Pictures: MShift's pack is read first (M Apps always opens on MShift). The other four are then read in the
 * background if the free memory (QNX: the size of /proc) leaves MAPPS_MARGIN_BYTES over; otherwise each is read
 * when its app comes to the front (the last picture stays up meanwhile) and the one it replaces is let go. Every
 * step goes to the HMI trace as "MApps screen ...". It only draws; it talks to no vehicle module. */
#define _XOPEN_SOURCE 600
#define _QNX_SOURCE 1
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "drive_frame.h"
#include "hmi_trace_protocol.h"
#include "memory_buttons.h"
#include "screen_control.h"
#include "screen_layer.h"
#include "screen_pack.h"
#include "shift_view.h"
#include "dash_view.h"

#define MAPPS_DEFAULT_DIR "/var/opt/hmi/data/ID5/Plugins/MApps/"
#define MAPPS_N 5
#define MAPPS_GRACE_MS 600u
#define MAPPS_PENDING_MS 2000u
#define MAPPS_HOST_LOCK_MS 1500u
#define MAPPS_MARGIN_BYTES (48ull * 1024u * 1024u)
/* MShift's pack: the strip's knob ring models (as src/mshift_screen.c). The dash packs get theirs in each "show". */
#define MAPPS_SHIFT_RING0 250u
#define MAPPS_RING_ON 60001u
#define MAPPS_RING_OFF 60000u

static volatile sig_atomic_t g_stop = 0;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* ---- trace (the shared writer the plugins use) ---- */
static int g_trace_fd = -1;
static pthread_mutex_t g_trace_lock = PTHREAD_MUTEX_INITIALIZER;
static void trace_text(const char *text) {
    char line[HMI_TRACE_PACKET];
    struct timespec wall;
    struct sockaddr_in a;
    int n;
    clock_gettime(CLOCK_REALTIME, &wall);
    n = snprintf(line, sizeof line, "wall=%lld.%03ld mono=%llu pid=%ld MApps screen %s\n", (long long)wall.tv_sec,
                 (long)(wall.tv_nsec / 1000000), (unsigned long long)now_ms(), (long)getpid(), text);
    if (n <= 0) return;
    if ((size_t)n >= sizeof line) n = (int)sizeof line - 1;
    pthread_mutex_lock(&g_trace_lock);
    if (getenv("MAPPS_SCREEN_STDERR")) fputs(line, stderr);
    if (g_trace_fd < 0) g_trace_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_trace_fd >= 0) {
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(HMI_TRACE_PORT);
        sendto(g_trace_fd, line, (size_t)n, 0, (struct sockaddr *)&a, sizeof a);
    }
    pthread_mutex_unlock(&g_trace_lock);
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

/* ---- the five apps, in strip order (= the plugin's index K) ---- */
enum { PACK_NONE = 0, PACK_WANTED, PACK_LOADING, PACK_READY, PACK_FAILED };

typedef struct {
    const char *name, *file;
    unsigned control, status;
    int shift;                       /* MShift: text commands + worker frames + gauge drawing */
    int fd;
    /* the pack: read by the loader thread, handed over under g_lock (state); drawn and freed by the main thread only */
    sp_pack pack;
    dv_tables *tables;
    int state, used, failed_told;
    long long file_size;
    /* what the app's page shows (dash apps), by pack slot */
    uint32_t image[SP_MAX_MODEL];
    char text[SP_MAX_MODEL][DV_TEXT_MAX + 1];
    dv_history hist;                 /* the pack's graphs (src/dash_view.h) */
    int dirty;
    uint32_t held[2048];             /* the last "show" that came before the pack was read */
    size_t held_n;
    /* control */
    int want;
    unsigned seq;
    uint64_t last_show;
    unsigned target, unit, redline;           /* MShift */
    int gear, ring, dial;   /* dial: MShift's speed as the cluster shows it, km/h, -1 = the worker's (src/mshift.cpp) */
} mapp;

static mapp g_apps[MAPPS_N] = {
    {.name = "MShift", .file = "MApps_MShift_screen.pak", .control = SCREEN_CONTROL_PORT, .status = DRIVE_PORT, .shift = 1},
    {.name = "MBoost", .file = "MApps_MBoost_screen.pak", .control = MBOOST_SCREEN_CONTROL_PORT, .status = MBOOST_SCREEN_STATUS_PORT, .shift = 0},
    {.name = "MTemps", .file = "MApps_MTemps_screen.pak", .control = MTEMPS_SCREEN_CONTROL_PORT, .status = MTEMPS_SCREEN_STATUS_PORT, .shift = 0},
    {.name = "MLaunch", .file = "MApps_MLaunch_screen.pak", .control = MLAUNCH_SCREEN_CONTROL_PORT, .status = MLAUNCH_SCREEN_STATUS_PORT, .shift = 0},
    {.name = "MStrobe", .file = "MApps_MStrobe_screen.pak", .control = MSTROBE_SCREEN_CONTROL_PORT, .status = MSTROBE_SCREEN_STATUS_PORT, .shift = 0},
};
static char g_dir[400] = MAPPS_DEFAULT_DIR;

static int g_status_fd = -1;
static void send_status(int k, unsigned state) {
    struct screen_status s;
    struct sockaddr_in a;
    if (k < 0 || k >= MAPPS_N) return;
    if (g_status_fd < 0 && (g_status_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return;
    s.magic = SCREEN_STATUS_MAGIC;
    s.state = state;
    s.seq = g_apps[k].seq;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((uint16_t)g_apps[k].status);
    sendto(g_status_fd, &s, sizeof s, 0, (struct sockaddr *)&a, sizeof a);
}

/* ---- reading the packs ---- */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake = PTHREAD_COND_INITIALIZER;
static int g_loader_quit = 0;
static int g_first = 0;              /* the app to read first when several wait (the front one) */

static int read_pack(int k, sp_pack *pack, dv_tables **tables) {
    char path[512];
    int rc;
    snprintf(path, sizeof path, "%s%s", g_dir, g_apps[k].file);
    memset(pack, 0, sizeof *pack);
    *tables = 0;
    if (g_apps[k].shift) shift_range_load(path);   /* MShift's rev range, beside its pack (src/shift_range.h) */
    rc = sp_load(pack, path);
    if (rc == 0 && !g_apps[k].shift) {
        *tables = (dv_tables *)calloc(1, sizeof **tables);
        rc = *tables ? dv_parse(pack, *tables) : -100;
    }
    if (rc != 0) {
        sp_free(pack);
        free(*tables);
        *tables = 0;
    }
    return rc;
}

static int next_wanted(void) {
    int k;
    if (g_apps[g_first].state == PACK_WANTED) return g_first;
    for (k = 0; k < MAPPS_N; ++k)
        if (g_apps[k].state == PACK_WANTED) return k;
    return -1;
}

static void *loader(void *arg) {
    (void)arg;
    for (;;) {
        int k, rc;
        sp_pack pack;
        dv_tables *tables;
        uint64_t t0;
        pthread_mutex_lock(&g_lock);
        while (!g_loader_quit && (k = next_wanted()) < 0) pthread_cond_wait(&g_wake, &g_lock);
        if (g_loader_quit) {
            pthread_mutex_unlock(&g_lock);
            break;
        }
        g_apps[k].state = PACK_LOADING;
        pthread_mutex_unlock(&g_lock);
        t0 = now_ms();
        rc = read_pack(k, &pack, &tables);
        pthread_mutex_lock(&g_lock);
        if (rc == 0) {
            g_apps[k].pack = pack;
            g_apps[k].tables = tables;
            g_apps[k].state = PACK_READY;
        } else {
            g_apps[k].state = PACK_FAILED;
        }
        pthread_mutex_unlock(&g_lock);
        if (rc == 0) logf_("pack_ready app=%s took_ms=%u pictures=%u", g_apps[k].name, (unsigned)(now_ms() - t0), pack.nimages);
        else logf_("fail step=pack app=%s rc=%d", g_apps[k].name, rc);
    }
    return 0;
}

static int pack_state(int k) {
    int s;
    pthread_mutex_lock(&g_lock);
    s = g_apps[k].state;
    pthread_mutex_unlock(&g_lock);
    return s;
}

static void want_pack(int k) {
    pthread_mutex_lock(&g_lock);
    if (g_apps[k].state == PACK_NONE) g_apps[k].state = PACK_WANTED;
    g_first = k;
    pthread_cond_signal(&g_wake);
    pthread_mutex_unlock(&g_lock);
}

/* Only for packs that are READY and not in front (main thread: nothing else touches a READY pack). */
static void drop_pack(int k) {
    pthread_mutex_lock(&g_lock);
    if (g_apps[k].state == PACK_READY) {
        sp_free(&g_apps[k].pack);
        free(g_apps[k].tables);
        g_apps[k].tables = 0;
        g_apps[k].state = PACK_NONE;
        g_apps[k].used = 0;
        logf_("pack_dropped app=%s", g_apps[k].name);
    }
    pthread_mutex_unlock(&g_lock);
}

static unsigned long long free_bytes(void) {
#ifdef __QNX__
    /* QNX: the size of /proc is the free physical memory. 32-bit stat() refused it on every car (errno 79, EOVERFLOW:
     * all 143 starts in the logs to 2026-12-20), so M Apps read each app's pictures only when it was switched to. */
    struct stat64 st;
    if (stat64("/proc", &st) != 0) {
        logf_("free_memory stat_failed errno=%d", errno);
        return 0;
    }
    return (unsigned long long)st.st_size;
#else
    const char *e = getenv("MAPPS_FREE_BYTES");   /* host tests */
    return e ? strtoull(e, 0, 10) : 1ull << 40;
#endif
}

/* ---- control ---- */
static int g_front = 0;              /* the app the window draws */
static int g_up_for = -1;            /* the app last told UP */
static uint64_t g_pending_until = 0; /* the window may stay up without a fresh "show" until then (switch / grace) */
static uint64_t g_host_lock_until = 0;
static uint64_t g_last_msg = 0;
static int g_quit = 0, g_force = 0;
static unsigned g_switches = 0;
static uint64_t g_switch_at = 0;
static int g_shown = 0;              /* mirror of layer.shown for the readers */

static void report_up(int k) {
    if (g_up_for == k) return;
    if (g_up_for >= 0) send_status(g_up_for, SCREEN_DOWN);
    g_up_for = k;
    send_status(k, SCREEN_UP);
}
static void report_down(void) {
    if (g_up_for >= 0) send_status(g_up_for, SCREEN_DOWN);
    g_up_for = -1;
}

static int g_lazy = 0;
static void bring_front(int k, const char *why, uint64_t now) {
    int j;
    if (k == g_front) return;
    logf_("switch from=%s to=%s why=%s shown=%d pack=%d gap_ms=%u", g_apps[g_front].name, g_apps[k].name, why, g_shown,
          pack_state(k), g_switch_at ? (unsigned)(now - g_switch_at) : 0u);
    g_front = k;
    g_force = 1;
    ++g_switches;
    g_switch_at = 0;
    if (g_shown) g_pending_until = now + MAPPS_PENDING_MS;
    if (g_lazy)   /* only MShift's and the front app's pictures are kept */
        for (j = 1; j < MAPPS_N; ++j)
            if (j != k) drop_pack(j);
    want_pack(k);
}

/* Applies one dash "show" packet's entries (as src/dash_screen.c); anything malformed ends the packet. */
static void dash_apply(mapp *a, const uint32_t *w, size_t n) {
    size_t at = 4, i;
    uint32_t count = w[3];
    for (i = 0; i < count && at + 3 <= n; ++i) {
        uint32_t model = w[at], kind = w[at + 1], value = w[at + 2];
        int slot = dv_slot(a->tables, model);
        at += 3;
        if (kind == 0u) {
            if (slot >= 0 && a->image[slot] != value) { a->image[slot] = value; a->dirty = 1; }
        } else if (kind == 1u) {
            size_t words = (value + 3u) / 4u;
            char text[DV_TEXT_MAX + 1];
            size_t len = value > DV_TEXT_MAX ? DV_TEXT_MAX : value;
            if (value > 4096u || at + words > n) return;
            memcpy(text, w + at, len);
            text[len] = 0;
            at += words;
            if (slot >= 0 && strcmp(a->text[slot], text) != 0) { strcpy(a->text[slot], text); a->dirty = 1; }
        } else {
            return;
        }
    }
}

/* An app's hide. A plain hide (reverse, park distance control, another screen, focus loss, settings, page closed
 * while no strip button was pressed) from ANY app takes the window down at once and waits for a new "show". A soft
 * hide (the plugin marks the page's own hides soft for a moment after a strip button press) is ignored from an app
 * that is no longer in front, and from the front app starts the MAPPS_GRACE_MS wait. Returns 1 if the window must
 * come down now. */
static int app_hide(int k, unsigned seq, int soft, uint64_t now) {
    mapp *a = &g_apps[k];
    a->want = 0;
    a->seq = seq;
    if (!soft) {
        g_apps[g_front].want = 0;
        g_pending_until = 0;
        g_host_lock_until = 0;
        return 1;
    }
    if (k != g_front) return 0;
    if (g_shown) {
        g_pending_until = now + MAPPS_GRACE_MS;
        g_switch_at = now;
        logf_("page_closed app=%s waiting_ms=%u", a->name, MAPPS_GRACE_MS);
        return 0;
    }
    g_pending_until = 0;
    return 1;
}

static void app_show(int k, unsigned seq, uint64_t now) {
    mapp *a = &g_apps[k];
    a->want = 1;
    a->seq = seq;
    a->last_show = now;
    if (k == g_front) g_host_lock_until = 0;   /* the app the plugin put in front has taken over */
    else if (now >= g_host_lock_until) bring_front(k, "show", now);
}

static int read_shift(int k, uint64_t now) {
    mapp *a = &g_apps[k];
    char msg[64];
    ssize_t got;
    int down = 0;
    while ((got = recv(a->fd, msg, sizeof msg - 1, 0)) > 0) {
        unsigned t, u, s;
        int g, r, d;
        msg[got] = 0;
        g_last_msg = now;
        if (sscanf(msg, "show %u %u %u %d", &t, &u, &s, &g) >= 3) {
            a->gear = sscanf(msg, "show %u %u %u %d", &t, &u, &s, &g) == 4 && g >= -1 && g <= 255 ? g : -1;
            a->ring = sscanf(msg, "show %u %u %u %d %d", &t, &u, &s, &g, &r) == 5 && r >= 0 && r < MAPPS_N ? r : -1;
            a->dial = sscanf(msg, "show %u %u %u %d %d %d", &t, &u, &s, &g, &r, &d) == 6 && d >= 0 && d <= 400 ? d : -1;
            unsigned redline;
            a->redline = sscanf(msg, "show %u %u %u %d %d %d %u", &t, &u, &s, &g, &r, &d, &redline) == 7 ?
                redline : 0u;
            a->target = t; /* sv_models validates against the loaded dial. */
            a->unit = u == SPEED_KMH ? SPEED_KMH : SPEED_MPH;
            app_show(k, s, now);
        } else if (sscanf(msg, "hide %u", &s) == 1) {
            down |= app_hide(k, s, strstr(msg, "soft") != 0, now);
        }
        /* "quit" from an app is ignored: the window is the plugin's (MAPPS_SCREEN_HOST_PORT) */
    }
    return down;
}

static int read_dash(int k, uint64_t now) {
    mapp *a = &g_apps[k];
    static uint32_t buf[2048];
    ssize_t got;
    int down = 0;
    while ((got = recv(a->fd, buf, sizeof buf, 0)) >= 16) {
        if (buf[0] != DASH_MAGIC) continue;
        g_last_msg = now;
        if (buf[1] == 1u) {
            if (a->used) {
                dash_apply(a, buf, (size_t)got / 4u);
            } else {   /* kept until the pack is read */
                memcpy(a->held, buf, (size_t)got);
                a->held_n = (size_t)got / 4u;
            }
            app_show(k, buf[2], now);
        } else if (buf[1] == 2u) {
            down |= app_hide(k, buf[2], buf[3] == 1u, now);
        }
    }
    return down;
}

static int read_host(int fd, uint64_t now) {
    char msg[64];
    ssize_t got;
    int down = 0;
    while ((got = recv(fd, msg, sizeof msg - 1, 0)) > 0) {
        unsigned k;
        msg[got] = 0;
        g_last_msg = now;
        if (sscanf(msg, "active %u", &k) == 1 && k < MAPPS_N) {
            if (k != (unsigned)g_front) {
                g_host_lock_until = now + MAPPS_HOST_LOCK_MS;
                bring_front((int)k, "page_opened", now);
            }
        } else if (!strncmp(msg, "quit", 4)) {
            g_quit = 1;
            down = 1;
        }
    }
    return down;
}

static int g_host_fd = -1, g_frames_fd = -1;
static struct drive_frame g_frame;

static void read_frames(uint64_t now) {
    struct drive_frame next;
    while (recv(g_frames_fd, &next, sizeof next, 0) == (ssize_t)sizeof next) {
#ifndef __QNX__
        next.sampled_ms = now;   /* host tests: the sender's clock is not ours */
#endif
        if (next.sampled_ms >= g_frame.sampled_ms && next.sampled_ms <= now && next.rpm >= -1 && next.rpm <= 16383 &&
            next.kph >= -1 && next.kph <= 255)
            g_frame = next;
    }
}

/* Every queued message. Returns 1 if the window must come down now. The plugin's port first: its "active K" (sent
 * from the strip button press, before iDrive moves the page) is older than anything the old page sends after it. */
static int read_all(uint64_t now) {
    int k, down = 0;
    read_frames(now);
    down |= read_host(g_host_fd, now);
    for (k = 0; k < MAPPS_N; ++k) down |= g_apps[k].shift ? read_shift(k, now) : read_dash(k, now);
    return down;
}

static int stop_check(void *arg) {
    (void)arg;
    return g_stop || read_all(now_ms());
}

/* A pack just read: the page starts from its defaults, then the "show" that waited. */
static void adopt(int k) {
    mapp *a = &g_apps[k];
    if (a->used || pack_state(k) != PACK_READY) return;
    a->used = 1;
    memcpy(a->image, a->pack.defaults, sizeof a->image);
    memset(a->text, 0, sizeof a->text);
    dv_history_clear(&a->hist);
    if (!a->shift && a->held_n >= 4) dash_apply(a, a->held, a->held_n);
    a->held_n = 0;
    a->dirty = 1;
    if (k == g_front) g_force = 1;
}

#ifndef __QNX__
#include "screen_fake.h"
#endif

static sv_state g_view;
static uint32_t g_shift_image[SP_MAX_MODEL], g_posted[SP_MAX_MODEL];

/* The front app's picture now; returns 1 if it differs from the last one posted. */
static int build(uint64_t now) {
    mapp *a = &g_apps[g_front];
    if (a->shift) {
        int live = g_frame.sampled_ms && now - g_frame.sampled_ms < DRIVE_HOLD_MS, k;
        memcpy(g_shift_image, a->pack.defaults, sizeof g_shift_image);
        sv_models(g_shift_image, &g_view, live ? g_frame.rpm : -1, live ? (a->dial >= 0 ? a->dial : g_frame.kph) : -1, a->gear, a->target, a->unit);
        shift_redline_model(g_shift_image, a->redline);
        for (k = 0; k < MAPPS_N; ++k)
            if (a->pack.defaults[MAPPS_SHIFT_RING0 + (unsigned)k])
                g_shift_image[MAPPS_SHIFT_RING0 + (unsigned)k] = k == a->ring ? MAPPS_RING_ON : MAPPS_RING_OFF;
        return memcmp(g_shift_image, g_posted, sizeof g_shift_image) != 0;
    }
    return a->dirty;
}

static void draw(sl_layer *layer) {
    mapp *a = &g_apps[g_front];
    uint32_t *dst = sl_back(layer);
    if (a->shift) {
        sp_compose(&a->pack, g_shift_image, dst, SL_W, SL_W, SL_H);
        memcpy(g_posted, g_shift_image, sizeof g_posted);
    } else {
        sp_compose(&a->pack, a->image, dst, SL_W, SL_W, SL_H);
        dv_graphs(a->tables, &a->hist, dst, SL_W, SL_W, SL_H);
        dv_texts(a->tables, a->image, a->text, dst, SL_W, SL_W, SL_H);
        a->dirty = 0;
        memset(g_posted, 0, sizeof g_posted);   /* MShift redraws in full when it is back in front */
    }
    sl_post(layer);
    g_force = 0;
}

int main(int argc, char **argv) {
    sl_api api;
    sl_layer layer;
    memory_buttons buttons;
    pthread_t thread;
    int i, k, rc, failed = 0, restore_only = 0, thread_ok = 0;
    unsigned posts = 0;
    uint64_t start, last_post = 0;
    unsigned long long need = 0, avail;

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--dir") && i + 1 < argc) snprintf(g_dir, sizeof g_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--surface") && i + 1 < argc) ++i;   /* the dash apps' restore passes theirs: one window, one surface */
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
    layer.surface = SCREEN_SURFACE;   /* M Apps and the separate MShift are never installed together */
#ifndef __QNX__
    fake_setup(&layer);
#endif
    if (restore_only) {
        logf_("restore_only");
        return sl_restore(&layer) ? 0 : 1;
    }

    mb_start(&buttons, trace_text);
    g_frames_fd = bind_udp(SCREEN_FRAME_PORT);
    g_host_fd = bind_udp(MAPPS_SCREEN_HOST_PORT);
    rc = g_frames_fd >= 0 && g_host_fd >= 0;
    for (k = 0; k < MAPPS_N; ++k) {
        g_apps[k].fd = bind_udp(g_apps[k].control);
        if (g_apps[k].fd < 0) rc = 0;
        g_apps[k].target = kDefaultTarget;
        g_apps[k].gear = g_apps[k].ring = g_apps[k].dial = -1;
    }
    if (!rc) {
        logf_("refused reason=already_running");
        return 3;
    }
    for (k = 0; k < MAPPS_N; ++k) {
        char path[512];
        struct stat st;
        snprintf(path, sizeof path, "%s%s", g_dir, g_apps[k].file);
        g_apps[k].file_size = stat(path, &st) == 0 ? (long long)st.st_size : 0;
        if (k) need += (unsigned long long)g_apps[k].file_size;
    }
    /* MShift first, here: M Apps always opens on it */
    {
        uint64_t t0 = now_ms();
        rc = read_pack(0, &g_apps[0].pack, &g_apps[0].tables);
        if (rc != 0) {
            logf_("fail step=pack app=MShift rc=%d dir=%s", rc, g_dir);
            send_status(0, SCREEN_FAILED);
            return 4;
        }
        g_apps[0].state = PACK_READY;
        logf_("pack_ready app=MShift took_ms=%u pictures=%u", (unsigned)(now_ms() - t0), g_apps[0].pack.nimages);
    }
    avail = free_bytes();
    g_lazy = avail < need + MAPPS_MARGIN_BYTES;
    logf_("packs mode=%s free_mb=%llu need_mb=%llu margin_mb=%llu", g_lazy ? "on_switch" : "preload", avail >> 20,
          need >> 20, (unsigned long long)(MAPPS_MARGIN_BYTES >> 20));
    if (pthread_create(&thread, 0, loader, 0) == 0) thread_ok = 1;
    else logf_("fail step=loader_thread");
    if (!g_lazy && thread_ok)
        for (k = 1; k < MAPPS_N; ++k) {
            pthread_mutex_lock(&g_lock);
            g_apps[k].state = PACK_WANTED;
            pthread_mutex_unlock(&g_lock);
        }
    pthread_mutex_lock(&g_lock);
    g_first = 0;
    pthread_cond_signal(&g_wake);
    pthread_mutex_unlock(&g_lock);
#ifdef __QNX__
    rc = sl_bind(&api);
#else
    rc = fake_bind(&api);
#endif
    if (rc != 0 || sl_open(&layer) != 0) {
        logf_("fail step=libscreen rc=%d", rc);
        send_status(0, SCREEN_FAILED);
        g_stop = 1;
    }
    start = now_ms();
    g_last_msg = start;
    memset(&g_frame, 0, sizeof g_frame);
    memset(&g_view, 0, sizeof g_view);
    memset(g_posted, 0, sizeof g_posted);
    adopt(0);
    (void)sl_prepare(&layer, 0, 0);   /* our window, made while the plugin's show delay runs (2026-12-13) */
    logf_("begin dir=%s pictures=%u components=%u", g_dir, g_apps[0].pack.nimages, g_apps[0].pack.ncomp);

    while (!g_stop && !g_quit) {
        fd_set rd;
        struct timeval tv = {0, 33000};
        uint64_t now;
        int maxfd = g_frames_fd > g_host_fd ? g_frames_fd : g_host_fd, allowed, fresh, aside;
        mapp *a;
        FD_ZERO(&rd);
        FD_SET(g_frames_fd, &rd);
        FD_SET(g_host_fd, &rd);
        for (k = 0; k < MAPPS_N; ++k) {
            FD_SET(g_apps[k].fd, &rd);
            if (g_apps[k].fd > maxfd) maxfd = g_apps[k].fd;
        }
        select(maxfd + 1, &rd, 0, 0, &tv);
        now = now_ms();
        read_all(now);
        if (g_quit) break;
        for (k = 0; k < MAPPS_N; ++k) adopt(k);
        for (k = 0; k < MAPPS_N; ++k) {   /* history graphs: the page in front is sampled, the others get a gap */
            mapp *m = &g_apps[k];
            if (!m->shift && m->used &&
                dv_sample(m->tables, &m->hist, k == g_front && m->want && now - m->last_show < SCREEN_SHOW_TIMEOUT_MS ? m->image : 0, m->text, now))
                m->dirty = 1;
        }
        if (now - g_last_msg > SCREEN_IDLE_EXIT_MS) {
            logf_("idle_exit");
            break;
        }
        if (g_apps[g_front].used) sp_prefetch(&g_apps[g_front].pack, 65536u);   /* 2026-12-13, as dash-screen */
        a = &g_apps[g_front];
        if (pack_state(g_front) == PACK_FAILED && !a->failed_told) {
            a->failed_told = 1;
            send_status(g_front, SCREEN_FAILED);
        }
        fresh = a->want && now - a->last_show < SCREEN_SHOW_TIMEOUT_MS;
        allowed = !failed && (fresh || (layer.shown && now < g_pending_until));
        aside = mb_aside(&buttons, allowed, now);
        if (aside) allowed = 0;   /* iDrive's memory button preview is under us (issue 49) */
        if (!allowed && layer.shown) {
            sl_hide(&layer);
            g_shown = 0;
            logf_("hidden reason=%s app=%s seq=%u", aside ? "memory_button" : a->want ? "no_show_for_1s" : g_pending_until ? "no_page_took_over" : "hide",
                  a->name, a->seq);
            g_pending_until = 0;
            g_switch_at = 0;
            report_down();
        }
        if (!allowed) continue;
        if (!a->used) continue;   /* its pack is still being read: the last picture stays (or nothing comes up yet) */
        if (!layer.shown) {
            uint64_t t0 = now_ms();
            build(now);
            rc = sl_show(&layer, stop_check, 0);
            if (rc == -2) {   /* a hide arrived during set-up */
                sl_hide(&layer);
                report_down();
                send_status(g_front, SCREEN_DOWN);
                continue;
            }
            if (rc != 0) {
                failed = 1;
                logf_("fail step=show");
                send_status(g_front, SCREEN_FAILED);
                continue;
            }
            g_shown = 1;
            a = &g_apps[g_front];   /* a "show" during set-up may have changed the front app */
            if (!a->used) continue;
            build(now);
            draw(&layer);
            last_post = now_ms();
            ++posts;
            logf_("shown app=%s seq=%u took_ms=%u", a->name, a->seq, (unsigned)(last_post - t0));
            report_up(g_front);
            continue;
        }
        if ((build(now) || g_force) && (g_force || now - last_post >= 33u)) {
            uint64_t t0 = now_ms();
            const int was_forced = g_force;
            draw(&layer);
            last_post = now_ms();
            report_up(g_front);
            if (was_forced) logf_("drawn app=%s draw_ms=%u", a->name, (unsigned)(last_post - t0));
            if (++posts % 300u == 0u)
                logf_("posts=%u fps_x10=%u draw_ms=%u", posts,
                      (unsigned)(posts * 10000ull / (last_post - start ? last_post - start : 1u)),
                      (unsigned)(last_post - t0));
        }
    }
    if (layer.shown) sl_hide(&layer);
    sl_restore(&layer);
    sl_close(&layer);
    report_down();
    if (thread_ok) {
        pthread_mutex_lock(&g_lock);
        g_loader_quit = 1;
        pthread_cond_signal(&g_wake);
        pthread_mutex_unlock(&g_lock);
        pthread_join(thread, 0);
    }
    for (k = 0; k < MAPPS_N; ++k) {
        sp_free(&g_apps[k].pack);
        free(g_apps[k].tables);
    }
    logf_("end posts=%u switches=%u reason=%s", posts, g_switches, g_stop ? "signal" : g_quit ? "quit" : "idle");
    return 0;
}
