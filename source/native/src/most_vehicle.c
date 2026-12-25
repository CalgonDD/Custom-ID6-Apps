/* The Vehicle-data probe (owner's request 2026-11-20; method from the owner's findings file
 * Diagnostics/MOST_vehicle_data_2026-11-20/M240i_apps_MOST_findings_2026-11-20.txt).
 *
 * The V850 copies CAN signals onto MOST as Status messages of the Vehicle FBlock 0x05, instance 0 (e.g.
 * 05.00.621 speed from CAN 0x1A1, 05.00.CD0 probably engine speed from CAN 0x0A5). They reach the OMAP's
 * DSYSMOSTServer, which our MOST tunnel already uses as a client. This probe is a second, separate client
 * in its own process:
 *   1. listen: register as a client and log every 05.00 message that arrives, sending nothing on MOST;
 * It never sends a MOST message: the Notification Set it once had rebooted an M car (issue 24) and was removed.
 * Every second it also reads engine speed the normal way (OBD PID 0C), so the log shows whether 05.00.CD0
 * is engine speed and at what scale. The DSI client's guard keeps every request but the five harmless ones,
 * and every MOST message but the tunnel and these 05.00 Gets / Notification Sets, from ever being sent. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include "gauge_core.h"
#include "most/dsi_abi.h"
#include "most/dsi_client.h"
#include "most_vehicle.h"
#include "tyre_frame.h"

#define VP_ROLE        "MOSTSubSystem"
#define VP_VEHICLE_KEY 0x0500
#define VP_MAX_STATS   128
#define VP_MAX_OTHER   48
#define VP_MAX_LINES   400
#define VP_JOIN_MS     3000

/* Speed, engine speed?, its neighbour from the same CAN message, driving condition, gear, hand brake, and two
   from CAN 0x3F9 (engine data). The meanings of 621/626/228/CB5 come from NBT-AAD (decoded on a Supra). */

struct vp_stat {
    uint16_t fkt;
    uint8_t op;
    unsigned count;
    uint8_t first[8], last[8];
    uint8_t first_n, last_n;
    unsigned first_len, last_len;
    uint64_t first_ms, last_ms;
};
struct vp_other { uint8_t fb, inst; unsigned count; };

static struct {
    pthread_mutex_t mu;
    int inited;
    int have_client, have_registry, exited;
    uint32_t client;
    uint16_t device;
    int vehicle_found;
    uint16_t vehicle_addr;
    unsigned registry_n;
    struct vp_stat st[VP_MAX_STATS];
    unsigned nst, st_full;
    struct vp_other other[VP_MAX_OTHER];
    unsigned nother, other_total, other_full;
    unsigned lines, lines_dropped;
    uint64_t t0;
    int cd0_have;
    uint16_t cd0;
    uint64_t cd0_ms;
    int tyres;            /* 1 tyre probe (print TYRE lines), 2 tyre_watch (record only) */
    int tyre[3];          /* C01, C02, C09: 0 not heard, 1 Status, 2 Error only */
    uint8_t tyre_raw[3][8];   /* latest Status payload (first 8 bytes) */
    uint64_t tyre_ok_ms[3];   /* when the latest Status arrived; 0 never */
    uint64_t tyre_err_ms[3];  /* when the latest Error arrived; 0 never */
    wheel_fn wheel;           /* wheel_listen(): every non-05.00 message */
    void *wheel_u;
    int wheel_print;
    unsigned wheel_lines;
} vp;

static const uint16_t vp_tyre_fkt[3] = {0xC01, 0xC02, 0xC09};

size_t vp_tyre_words(const uint8_t *p, size_t n, uint16_t out[4])
{
    size_t k;
    for (k = 0; k < 4 && 2 * k + 1 < n; ++k) out[k] = (uint16_t)((p[2 * k] << 8) | p[2 * k + 1]);
    return k;
}

static unsigned since(uint64_t ms) { return (unsigned)(ms - vp.t0); }

static void hex(char *dst, const uint8_t *p, size_t n, size_t max)
{
    size_t i;
    for (i = 0; i < n && i < max; ++i) sprintf(dst + 2 * i, "%02X", p[i]);
    dst[2 * (i < max ? i : max)] = 0;
    if (n > max) strcat(dst, "..");
}

/* DSI thread callbacks. */

static void h_client(void *u, uint32_t client, uint16_t device)
{
    (void)u;
    pthread_mutex_lock(&vp.mu);
    vp.client = client;
    vp.device = device;
    vp.have_client = 1;
    pthread_mutex_unlock(&vp.mu);
}

static void h_registry(void *u, const uint16_t *pairs, int n)
{
    int i;
    (void)u;
    pthread_mutex_lock(&vp.mu);
    vp.registry_n = (unsigned)n;
    vp.have_registry = 1;
    for (i = 0; i < n; ++i) {
        if (vp.wheel_print) printf("WHEEL registry %04X key %04X\n", pairs[2 * i], pairs[2 * i + 1]);
        if (pairs[2 * i + 1] == VP_VEHICLE_KEY) {
            vp.vehicle_found = 1;
            vp.vehicle_addr = pairs[2 * i];
        }
    }
    pthread_mutex_unlock(&vp.mu);
}

static void h_message(void *u, uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                      const uint8_t *p, size_t n)
{
    uint64_t now = bd_mono_ms();
    unsigned i;
    (void)u;
    pthread_mutex_lock(&vp.mu);
    if (fb == 0x05 && inst == 0x00) {
        struct vp_stat *s = 0;
        for (i = 0; i < vp.nst; ++i)
            if (vp.st[i].fkt == fkt && vp.st[i].op == op) { s = &vp.st[i]; break; }
        if (!s && vp.nst < VP_MAX_STATS) {
            s = &vp.st[vp.nst++];
            memset(s, 0, sizeof *s);
            s->fkt = fkt;
            s->op = op;
            s->first_ms = now;
            s->first_len = (unsigned)n;
            s->first_n = (uint8_t)(n < sizeof s->first ? n : sizeof s->first);
            memcpy(s->first, p, s->first_n);
        } else if (!s) {
            vp.st_full++;
        }
        if (s) {
            s->count++;
            s->last_ms = now;
            s->last_len = (unsigned)n;
            s->last_n = (uint8_t)(n < sizeof s->last ? n : sizeof s->last);
            memcpy(s->last, p, s->last_n);
        }
        for (i = 0; vp.tyres && i < 3; ++i) {
            char h[2 * 16 + 3], line[160];
            uint16_t w[4];
            size_t k, nw;
            int at;
            if (fkt != vp_tyre_fkt[i] || (op != 0xC && op != 0xF)) continue;
            if (op == 0xC) {
                vp.tyre[i] = 1;
                memset(vp.tyre_raw[i], 0, sizeof vp.tyre_raw[i]);
                memcpy(vp.tyre_raw[i], p, n < sizeof vp.tyre_raw[i] ? n : sizeof vp.tyre_raw[i]);
                vp.tyre_ok_ms[i] = now;
            } else {
                if (!vp.tyre[i]) vp.tyre[i] = 2;
                vp.tyre_err_ms[i] = now;
            }
            if (vp.tyres != 1) continue;
            hex(h, p, n, 16);
            at = snprintf(line, sizeof line, "TYRE 05.00.%03X op %X len %u raw %s", fkt, op, (unsigned)n, h);
            nw = op == 0xC && fkt != 0xC01 ? vp_tyre_words(p, n, w) : 0;
            if (nw) at += snprintf(line + at, sizeof line - (size_t)at, " words");
            for (k = 0; k < nw; ++k) at += snprintf(line + at, sizeof line - (size_t)at, " %u", w[k]);
            printf("%s\n", line);
        }
        if (fkt == 0xCD0 && op == 0xC && n >= 2) {
            vp.cd0 = (uint16_t)((p[0] << 8) | p[1]);
            vp.cd0_ms = now;
            vp.cd0_have = 1;
        }
        if (vp.lines < VP_MAX_LINES) {
            char h[2 * 16 + 3];
            hex(h, p, n, 16);
            printf("MOST +%u ms 05.00.%03X op %X src %04X dst %04X len %u %s\n", since(now), fkt, op, src, dst,
                   (unsigned)n, h);
            vp.lines++;
        } else {
            vp.lines_dropped++;
        }
    } else {
        struct vp_other *o = 0;
        vp.other_total++;
        for (i = 0; i < vp.nother; ++i)
            if (vp.other[i].fb == fb && vp.other[i].inst == inst) { o = &vp.other[i]; break; }
        if (!o && vp.nother < VP_MAX_OTHER) {
            o = &vp.other[vp.nother++];
            o->fb = fb;
            o->inst = inst;
            o->count = 0;
        } else if (!o) {
            vp.other_full++;
        }
        if (o) o->count++;
        if (vp.wheel_print && vp.wheel_lines < VP_MAX_LINES) {
            char h[2 * 16 + 3];
            hex(h, p, n, 16);
            printf("WHEEL +%u ms %02X.%02X.%03X op %X src %04X len %u %s\n", since(now), fb, inst, fkt, op, src,
                   (unsigned)n, h);
            vp.wheel_lines++;
        }
        if (vp.wheel) vp.wheel(fb, inst, fkt, op, p, n, now, vp.wheel_u);
    }
    pthread_mutex_unlock(&vp.mu);
}

static void *vp_thread(void *arg)
{
    const dsi_handlers_t h = {NULL, NULL, h_client, h_registry, NULL, NULL, NULL, h_message};
    sigset_t set;
    (void)arg;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGHUP);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    dsi_client_run(VP_ROLE, &h, NULL);
    pthread_mutex_lock(&vp.mu);
    vp.exited = 1;
    pthread_mutex_unlock(&vp.mu);
    return NULL;
}

static int stopped(const volatile sig_atomic_t *stop) { return stop && *stop; }

static void nap(unsigned ms) { poll(0, 0, (int)ms); }

/* Waits until *flag is set (read under the lock), the thread exits, stop, or ms pass. */
static int wait_flag(const int *flag, unsigned ms, const volatile sig_atomic_t *stop)
{
    uint64_t end = bd_mono_ms() + ms;
    for (;;) {
        int f, ex;
        pthread_mutex_lock(&vp.mu);
        f = *flag;
        ex = vp.exited;
        pthread_mutex_unlock(&vp.mu);
        if (f) return 1;
        if (ex || stopped(stop) || bd_mono_ms() >= end) return 0;
        nap(20);
    }
}

struct vp_ratio { unsigned n; double sum, min, max; };

/* One phase: listen for seconds, sampling OBD engine speed once a second next to the latest 05.00.CD0. */
static void listen_phase(const char *name, unsigned seconds, vp_rpm_fn rpm, void *rpm_u,
                         const volatile sig_atomic_t *stop, struct vp_ratio *ratio)
{
    uint64_t end = bd_mono_ms() + (uint64_t)seconds * 1000u, next = bd_mono_ms();
    printf("PROBE phase %s: %u s\n", name, seconds);
    fflush(stdout);
    while (!stopped(stop) && bd_mono_ms() < end) {
        if (bd_mono_ms() >= next) {
            int r = rpm ? rpm(rpm_u) : -1;
            uint64_t now = bd_mono_ms();
            int have;
            uint16_t raw;
            uint64_t at;
            next = now + 1000;
            pthread_mutex_lock(&vp.mu);
            have = vp.cd0_have;
            raw = vp.cd0;
            at = vp.cd0_ms;
            if (rpm || have) {
                if (have)
                    printf("SAMPLE +%u ms obd_rpm %d cd0_raw %u (0x%04X, %u ms old)\n", since(now), r, raw, raw,
                           (unsigned)(now - at));
                else
                    printf("SAMPLE +%u ms obd_rpm %d cd0_raw none\n", since(now), r);
            }
            pthread_mutex_unlock(&vp.mu);
            if (r > 0 && have && now - at < 1500) {
                double q = (double)raw / (double)r;
                if (!ratio->n || q < ratio->min) ratio->min = q;
                if (!ratio->n || q > ratio->max) ratio->max = q;
                ratio->sum += q;
                ratio->n++;
            }
            fflush(stdout);
        }
        nap(50);
    }
}

static void report(const struct vp_ratio *ratio)
{
    unsigned i;
    pthread_mutex_lock(&vp.mu);
    printf("PROBE summary: 05.00 functions seen %u%s, messages logged %u, not logged %u\n", vp.nst,
           vp.st_full ? " (table full)" : "", vp.lines, vp.lines_dropped);
    for (i = 0; i < vp.nst; ++i) {
        const struct vp_stat *s = &vp.st[i];
        char a[2 * 8 + 3], b[2 * 8 + 3];
        unsigned span = (unsigned)(s->last_ms - s->first_ms);
        hex(a, s->first, s->first_len < s->first_n ? s->first_len : s->first_n, 8);
        hex(b, s->last, s->last_len < s->last_n ? s->last_len : s->last_n, 8);
        printf("FUNC 05.00.%03X op %X count %u over %u ms (about %u per s) first %s last %s\n", s->fkt, s->op,
               s->count, span, span ? (unsigned)((s->count - 1) * 1000u / span) : 0u, a, b);
    }
    printf("PROBE other MOST traffic: %u messages%s\n", vp.other_total, vp.other_full ? " (table full)" : "");
    for (i = 0; i < vp.nother; ++i)
        printf("OTHER %02X.%02X count %u\n", vp.other[i].fb, vp.other[i].inst, vp.other[i].count);
    pthread_mutex_unlock(&vp.mu);
    if (ratio->n)
        printf("CD0 vs OBD rpm: %u pairs, raw/rpm mean %.3f (min %.3f, max %.3f)\n", ratio->n,
               ratio->sum / ratio->n, ratio->min, ratio->max);
    else
        printf("CD0 vs OBD rpm: no pairs (CD0 not seen, or no OBD reading)\n");
}

static const char *tyre_word(int state) { return state == 1 ? "seen" : state == 2 ? "error" : "none"; }

/* Starts the DSI client for the tyre readers (tyres: 1 probe, 2 watch). Returns 1 with the thread running and
   *found / *vehicle set (0 when the server never answered), 0 when nothing could start (message printed). */
static int tyre_start(int tyres, const char *name, const char *tag, pthread_t *thr, int *found, uint16_t *vehicle,
                      const volatile sig_atomic_t *stop)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!vp.inited) { pthread_mutex_init(&vp.mu, NULL); vp.inited = 1; }
    pthread_mutex_lock(&vp.mu);
    vp.have_client = vp.have_registry = vp.exited = vp.vehicle_found = 0;
    vp.nst = vp.st_full = vp.nother = vp.other_total = vp.other_full = vp.lines = vp.lines_dropped = 0;
    if (tyres != 1) vp.lines = VP_MAX_LINES;   /* only the tyre probe prints 05.00 lines */
    vp.wheel_lines = 0;
    vp.cd0_have = 0;
    vp.tyres = tyres;
    memset(vp.tyre, 0, sizeof vp.tyre);
    memset(vp.tyre_ok_ms, 0, sizeof vp.tyre_ok_ms);
    memset(vp.tyre_err_ms, 0, sizeof vp.tyre_err_ms);
    vp.t0 = bd_mono_ms();
    pthread_mutex_unlock(&vp.mu);
    *found = 0;
    *vehicle = 0;
    if (most_dsi_bind() != 0) {
        printf("%s no DSI library: %s\n", tag, most_dsi_error());
        vp.tyres = 0;
        return 0;
    }
    dsi_client_set_name(name);
    if (pthread_create(thr, NULL, vp_thread, NULL) != 0) {
        printf("%s could not start the DSI thread\n", tag);
        vp.tyres = 0;
        return 0;
    }
    if (!wait_flag(&vp.have_client, 5000, stop)) {
        unsigned c[5];
        dsi_client_counts(c);   /* issues 61/95: which step of the start-up the server did not answer */
        printf("%s no answer from DSYSMOSTServer (no MOST client id within 5 s; connected %u, disconnected %u, "
               "answers %u, refused %u, last refused 0x%08x)\n", tag, c[0], c[1], c[2], c[3], c[4]);
        return 1;
    }
    wait_flag(&vp.have_registry, 2000, stop);
    pthread_mutex_lock(&vp.mu);
    *found = vp.vehicle_found;
    *vehicle = vp.vehicle_addr;
    pthread_mutex_unlock(&vp.mu);
    if (tyres) printf("%s Vehicle 05.00 %s\n", tag, *found ? "listed" : "NOT listed (nothing will be asked)");
    return 1;
}

static void tyre_end(pthread_t thr, const char *tag)
{
    unsigned waited;
    int exited = 0;
    pthread_mutex_lock(&vp.mu);
    vp.tyres = 0;
    pthread_mutex_unlock(&vp.mu);
    dsi_unregister_client();
    for (waited = 0; waited < VP_JOIN_MS; waited += 50) {
        pthread_mutex_lock(&vp.mu);
        exited = vp.exited;
        pthread_mutex_unlock(&vp.mu);
        if (exited) break;
        dsi_client_stop();
        nap(50);
    }
    if (exited) pthread_join(thr, NULL);
    printf("%s done%s\n", tag, exited ? "" : " (DSI thread did not stop; the process exits anyway)");
    fflush(stdout);
}

/* MTyres step 1 (docs/superpowers/specs/2026-12-15-mtyres-design.md): listen, then one plain Get for each tyre
   function not heard yet, listen again. Never a Notification Set (issue 24). */
int tyre_probe(unsigned listen_s, unsigned get_wait_s, const volatile sig_atomic_t *stop)
{
    pthread_t thr;
    int found, gets = 0, k, state[3];
    uint16_t vehicle;
    uint64_t end;

    printf("TYRE Tyre data on MOST (05.00.C01 status, C02 pressure, C09 temperature; read-only)\n");
    if (!tyre_start(1, "id6tyreprobe", "TYRE", &thr, &found, &vehicle, stop)) return -1;
    if (vp.have_client) {
        printf("TYRE phase listen: %u s\n", listen_s);
        for (end = bd_mono_ms() + listen_s * 1000u; !stopped(stop) && bd_mono_ms() < end;) nap(50);
        if (found && !stopped(stop)) {
            pthread_mutex_lock(&vp.mu);
            memcpy(state, vp.tyre, sizeof state);
            pthread_mutex_unlock(&vp.mu);
            for (k = 0; k < 3; ++k) {
                int rc;
                if (state[k]) continue;
                rc = dsi_send_to(vehicle, 0x05, 0x00, vp_tyre_fkt[k], 0x1, NULL, 0);
                if (rc == 0) gets++;
                printf("TYRE Get 05.00.%03X -> %s\n", vp_tyre_fkt[k], rc == 0 ? "sent" : "not sent");
            }
            printf("TYRE phase after Get: %u s\n", get_wait_s);
            for (end = bd_mono_ms() + get_wait_s * 1000u; !stopped(stop) && bd_mono_ms() < end;) nap(50);
        }
    }
    pthread_mutex_lock(&vp.mu);
    printf("TYRE result: status %s pressure %s temperature %s, Gets sent %d\n", tyre_word(vp.tyre[0]),
           tyre_word(vp.tyre[1]), tyre_word(vp.tyre[2]), gets);
    pthread_mutex_unlock(&vp.mu);
    tyre_end(thr, "TYRE");
    return 0;
}

/* MTyres app: every period, one plain Get for each tyre function that sent no Status in the last period (never a
   Notification Set, issue 24), then a frame from the latest values. */
int tyre_watch(unsigned period_ms, tyre_fn fn, void *u, const volatile sig_atomic_t *stop)
{
    pthread_t thr;
    int found, k;
    uint16_t vehicle;
    uint32_t seq = 0;
    uint64_t since_ms = bd_mono_ms();

    if (!tyre_start(2, "mtyres", "TYRE", &thr, &found, &vehicle, stop)) return -1;
    while (!stopped(stop)) {
        struct tyre_frame f;
        uint64_t end, now;
        int32_t *have[3];
        if (found) {
            uint64_t ok[3];
            pthread_mutex_lock(&vp.mu);
            memcpy(ok, vp.tyre_ok_ms, sizeof ok);
            pthread_mutex_unlock(&vp.mu);
            for (k = 0; k < 3; ++k)
                if (ok[k] < since_ms) dsi_send_to(vehicle, 0x05, 0x00, vp_tyre_fkt[k], 0x1, NULL, 0);
        }
        since_ms = bd_mono_ms();
        for (end = since_ms + period_ms; !stopped(stop) && bd_mono_ms() < end;) nap(20);
        if (stopped(stop)) break;
        now = bd_mono_ms();
        memset(&f, 0, sizeof f);
        f.magic = TYRE_FRAME_MAGIC;
        f.seq = ++seq;
        have[0] = &f.have_status; have[1] = &f.have_press; have[2] = &f.have_temp;
        pthread_mutex_lock(&vp.mu);
        for (k = 0; k < 3; ++k) {
            /* fresh: a Status within the last three periods. Our own answer skips the next Get, so a value is up to
               two periods plus the answer time old; two periods blanked the page every other frame (car 2026-12-18). */
            if (vp.tyre_ok_ms[k] && now - vp.tyre_ok_ms[k] <= 3u * period_ms) *have[k] = 1;
            else if (vp.tyre_err_ms[k] && now - vp.tyre_err_ms[k] <= 3u * period_ms) *have[k] = 2;
        }
        memcpy(f.status, vp.tyre_raw[0], sizeof f.status);
        vp_tyre_words(vp.tyre_raw[1], 8, f.press);
        vp_tyre_words(vp.tyre_raw[2], 8, f.temp);
        pthread_mutex_unlock(&vp.mu);
        fn(&f, u);
    }
    tyre_end(thr, "TYRE");
    return 0;
}

int wheel_listen(unsigned seconds, wheel_fn fn, void *u, int print, const volatile sig_atomic_t *stop)
{
    pthread_t thr;
    int found, ran;
    uint16_t vehicle;
    const uint64_t end = bd_mono_ms() + seconds * 1000u;
    if (!vp.inited) { pthread_mutex_init(&vp.mu, NULL); vp.inited = 1; }
    pthread_mutex_lock(&vp.mu);
    vp.wheel = fn;
    vp.wheel_u = u;
    vp.wheel_print = print;
    pthread_mutex_unlock(&vp.mu);
    ran = tyre_start(0, "id6wheel", "WHEEL", &thr, &found, &vehicle, stop);
    if (ran) {
        int gone = !vp.have_client;
        while (!gone && !stopped(stop) && (!seconds || bd_mono_ms() < end)) {
            nap(100);
            pthread_mutex_lock(&vp.mu);
            gone = vp.exited;
            if (!gone) fn(0, 0, 0, 0, NULL, 0, bd_mono_ms(), u);
            pthread_mutex_unlock(&vp.mu);
        }
        if (!vp.have_client) ran = 0;
        tyre_end(thr, "WHEEL");
    }
    pthread_mutex_lock(&vp.mu);
    vp.wheel = NULL;
    vp.wheel_print = 0;
    pthread_mutex_unlock(&vp.mu);
    return ran ? 0 : -1;
}

int vehicle_probe(unsigned listen_s, vp_rpm_fn rpm, void *rpm_u, const volatile sig_atomic_t *stop)
{
    pthread_t thr;
    struct vp_ratio ratio;
    int exited = 0;
    unsigned waited;
    uint16_t device, vehicle;
    int found;

    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!vp.inited) { pthread_mutex_init(&vp.mu, NULL); vp.inited = 1; }
    vp.have_client = vp.have_registry = vp.exited = vp.vehicle_found = 0;
    vp.nst = vp.st_full = vp.nother = vp.other_total = vp.other_full = vp.lines = vp.lines_dropped = 0;
    vp.cd0_have = 0;
    vp.t0 = bd_mono_ms();
    memset(&ratio, 0, sizeof ratio);

    printf("PROBE Vehicle data on MOST (listen only; guard on). Listen %u s.\n", listen_s);
    if (most_dsi_bind() != 0) {
        printf("PROBE no DSI library: %s\n", most_dsi_error());
        return -1;
    }
    dsi_client_set_name("id6vehicleprobe");
    if (pthread_create(&thr, NULL, vp_thread, NULL) != 0) {
        printf("PROBE could not start the DSI thread\n");
        return -1;
    }
    if (!wait_flag(&vp.have_client, 5000, stop)) {
        printf("PROBE no answer from DSYSMOSTServer (no MOST client id within 5 s)\n");
    } else {
        wait_flag(&vp.have_registry, 2000, stop);
        pthread_mutex_lock(&vp.mu);
        device = vp.device;
        found = vp.vehicle_found;
        vehicle = vp.vehicle_addr;
        printf("PROBE client 0x%08X device 0x%04X; registry %s, %u entries; Vehicle 05.00 %s",
               (unsigned)vp.client, device, vp.have_registry ? "received" : "NOT received", vp.registry_n,
               found ? "listed at " : "NOT listed");
        if (found) printf("0x%04X", vehicle);
        printf("\n");
        pthread_mutex_unlock(&vp.mu);

        listen_phase("listen (nothing sent on MOST)", listen_s, rpm, rpm_u, stop, &ratio);

    }
    report(&ratio);

    dsi_unregister_client();
    for (waited = 0; waited < VP_JOIN_MS; waited += 50) {
        pthread_mutex_lock(&vp.mu);
        exited = vp.exited;
        pthread_mutex_unlock(&vp.mu);
        if (exited) break;
        dsi_client_stop();
        nap(50);
    }
    if (exited) pthread_join(thr, NULL);
    printf("PROBE done%s\n", exited ? "" : " (DSI thread did not stop; the process exits anyway)");
    fflush(stdout);
    return 0;
}
