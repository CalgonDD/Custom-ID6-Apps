/* The Vehicle-data probe (owner's request 2026-11-20; method from the owner's findings file
 * Diagnostics/MOST_vehicle_data_2026-11-20/M240i_apps_MOST_findings_2026-11-20.txt).
 *
 * The V850 copies CAN signals onto MOST as Status messages of the Vehicle FBlock 0x05, instance 0 (e.g.
 * 05.00.621 speed from CAN 0x1A1, 05.00.CD0 probably engine speed from CAN 0x0A5). They reach the OMAP's
 * DSYSMOSTServer, which our MOST tunnel already uses as a client. This probe is a second, separate client
 * in its own process:
 *   1. listen: register as a client and log every 05.00 message that arrives, sending nothing on MOST;
 *   2. (subscribe only) Get each wanted function once and set a Notification for them, listen again;
 *   3. (subscribe only) clear that Notification.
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

#define VP_ROLE        "MOSTSubSystem"
#define VP_VEHICLE_KEY 0x0500
#define VP_MAX_STATS   128
#define VP_MAX_OTHER   48
#define VP_MAX_LINES   400
#define VP_JOIN_MS     3000

/* Speed, engine speed?, its neighbour from the same CAN message, driving condition, gear, hand brake, and two
   from CAN 0x3F9 (engine data). The meanings of 621/626/228/CB5 come from NBT-AAD (decoded on a Supra). */
static const uint16_t vp_wanted[] = {0x621, 0xCD0, 0xCD1, 0x626, 0x228, 0xCB5, 0xCB8, 0xC0C};
#define VP_NWANTED (sizeof vp_wanted / sizeof vp_wanted[0])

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
} vp;

size_t vp_pack_fktids(const uint16_t *fkt, size_t n, uint8_t *out, size_t cap)
{
    size_t i, bytes = (n * 12 + 7) / 8;
    if (bytes > cap) return 0;
    memset(out, 0, bytes);
    for (i = 0; i < n; ++i) {
        size_t bit = i * 12, byte = bit / 8;
        uint16_t f = fkt[i] & 0x0FFF;
        if (bit % 8 == 0) {
            out[byte] = (uint8_t)(f >> 4);
            out[byte + 1] = (uint8_t)((f & 0x0F) << 4);
        } else {
            out[byte] |= (uint8_t)(f >> 8);
            out[byte + 1] = (uint8_t)(f & 0xFF);
        }
    }
    return bytes;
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
    for (i = 0; i < n; ++i)
        if (pairs[2 * i + 1] == VP_VEHICLE_KEY) {
            vp.vehicle_found = 1;
            vp.vehicle_addr = pairs[2 * i];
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

int vehicle_probe(unsigned listen_s, int subscribe, vp_rpm_fn rpm, void *rpm_u, const volatile sig_atomic_t *stop)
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

    printf("PROBE Vehicle data on MOST (read-mostly; guard on). Listen %u s%s.\n", listen_s,
           subscribe ? ", then Get + Notification for 8 functions, listen again, clear" : "");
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

        if (subscribe && !stopped(stop)) {
            if (!found) {
                printf("PROBE subscribe skipped: Vehicle 05.00 not in the registry\n");
            } else {
                uint8_t set[3 + 16], clear[3 + 16];
                size_t k, np = vp_pack_fktids(vp_wanted, VP_NWANTED, set + 3, 16);
                for (k = 0; k < VP_NWANTED; ++k) {
                    int rc = dsi_send_to(vehicle, 0x05, 0x00, vp_wanted[k], 0x1, NULL, 0);
                    printf("PROBE Get 05.00.%03X -> %s\n", vp_wanted[k], rc == 0 ? "sent" : "not sent");
                }
                set[0] = 0x01;                          /* SetFunction */
                set[1] = (uint8_t)(device >> 8);
                set[2] = (uint8_t)device;
                memcpy(clear, set, 3 + np);
                clear[0] = 0x03;                        /* ClearFunction */
                printf("PROBE Notification Set (device 0x%04X) -> %s\n", device,
                       dsi_send_to(vehicle, 0x05, 0x00, 0x001, 0x0, set, 3 + np) == 0 ? "sent" : "not sent");
                listen_phase("subscribed", listen_s, rpm, rpm_u, stop, &ratio);
                printf("PROBE Notification Clear -> %s\n",
                       dsi_send_to(vehicle, 0x05, 0x00, 0x001, 0x0, clear, 3 + np) == 0 ? "sent" : "not sent");
                nap(300);
            }
        }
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
