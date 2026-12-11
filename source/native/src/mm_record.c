/* M Memory's recorder (docs/superpowers/specs/2026-12-11-mmemory-design.md, Phase 1). A DSI MOST client in its own
 * thread, as src/most_vehicle.c's probe: Get each of the seven M Drive functions once, set one Notification for them,
 * log every 05.00 message in full, and clear the Notification at the end. The DSI client's guard (unchanged) refuses
 * anything but these Gets and the Notification Set/Clear. 05.00.001 errors (seen on the car, 2026-11-29) are only
 * logged: the Statuses still come. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <pthread.h>
#include <string.h>
#include "gauge_core.h"
#include "most/dsi_abi.h"
#include "most/dsi_client.h"
#include "most_vehicle.h"
#include "mm_record.h"

static const uint16_t mm_wanted[] = {0xC72, 0xCF3, 0xC73, 0xC74, 0xC79, 0xCF2, 0xD05};
#define MM_NWANTED (sizeof mm_wanted / sizeof mm_wanted[0])
#ifndef MM_LOG_CAP
#define MM_LOG_CAP (2L * 1024 * 1024)   /* per recording: a flooding node must not fill the HMI's data partition */
#endif

static struct {
    pthread_mutex_t mu;
    int inited, have_client, have_registry, exited, found;
    uint16_t device, vehicle;
    uint64_t t0;
    long logged;
    FILE *log;
    mm_line_fn out;
    void *u;
} mm;

static void say(const char *line) { if (mm.out) mm.out(mm.u, line); }

static void h_client(void *u, uint32_t client, uint16_t device)
{
    (void)u; (void)client;
    pthread_mutex_lock(&mm.mu);
    mm.device = device;
    mm.have_client = 1;
    pthread_mutex_unlock(&mm.mu);
}

static void h_registry(void *u, const uint16_t *pairs, int n)
{
    int i;
    (void)u;
    pthread_mutex_lock(&mm.mu);
    mm.have_registry = 1;
    for (i = 0; i < n; ++i)
        if (pairs[2 * i + 1] == 0x0500) { mm.found = 1; mm.vehicle = pairs[2 * i]; }
    pthread_mutex_unlock(&mm.mu);
}

static void h_message(void *u, uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                      const uint8_t *p, size_t n)
{
    char line[16 + 2 * 64];
    size_t i, k;
    (void)u; (void)dst;
    if (fb != 0x05 || inst != 0x00) return;
    pthread_mutex_lock(&mm.mu);
    if (mm.log && mm.logged < MM_LOG_CAP) {
        int w = fprintf(mm.log, "%llu 05.00.%03X op %X src %04X len %lu", (unsigned long long)(bd_mono_ms() - mm.t0),
                        (unsigned)fkt, (unsigned)op, (unsigned)src, (unsigned long)n);
        mm.logged += (w > 0 ? w : 0) + 3 * (long)n + 1;
        for (i = 0; i < n; ++i) fprintf(mm.log, " %02X", p[i]);
        fputc('\n', mm.log);
        if (mm.logged >= MM_LOG_CAP) fprintf(mm.log, "log full (%ld bytes): later messages are not logged\n", mm.logged);
        fflush(mm.log);
    }
    if (op == 0xC)
        for (k = 0; k < MM_NWANTED; ++k)
            if (mm_wanted[k] == fkt) {
                int at = snprintf(line, sizeof line, "A %03X ", (unsigned)fkt);
                for (i = 0; i < n && i < 64; ++i) at += snprintf(line + at, sizeof line - (size_t)at, "%02X", p[i]);
                say(line);
                break;
            }
    pthread_mutex_unlock(&mm.mu);
}

static void *mm_thread(void *arg)
{
    const dsi_handlers_t h = {NULL, NULL, h_client, h_registry, NULL, NULL, NULL, h_message};
    sigset_t set;
    (void)arg;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGHUP);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    dsi_client_run("MOSTSubSystem", &h, NULL);
    pthread_mutex_lock(&mm.mu);
    mm.exited = 1;
    pthread_mutex_unlock(&mm.mu);
    return NULL;
}

static int stopped(const volatile sig_atomic_t *stop) { return stop && *stop; }
static void nap(unsigned ms) { poll(0, 0, (int)ms); }

static int wait_flag(const int *flag, unsigned ms, const volatile sig_atomic_t *stop)
{
    uint64_t end = bd_mono_ms() + ms;
    for (;;) {
        int f, ex;
        pthread_mutex_lock(&mm.mu);
        f = *flag;
        ex = mm.exited;
        pthread_mutex_unlock(&mm.mu);
        if (f) return 1;
        if (ex || stopped(stop) || bd_mono_ms() >= end) return 0;
        nap(20);
    }
}

static void note(const char *fmt, const char *what)
{
    pthread_mutex_lock(&mm.mu);
    if (mm.log) {
        fprintf(mm.log, "%llu ", (unsigned long long)(bd_mono_ms() - mm.t0));
        fprintf(mm.log, fmt, what);
        fputc('\n', mm.log);
        fflush(mm.log);
    }
    pthread_mutex_unlock(&mm.mu);
}

int mm_record(unsigned seconds, FILE *log, mm_line_fn out, void *u, const volatile sig_atomic_t *stop)
{
    pthread_t thr;
    unsigned waited;
    int exited = 0;

    if (!mm.inited) { pthread_mutex_init(&mm.mu, NULL); mm.inited = 1; }
    mm.have_client = mm.have_registry = mm.exited = mm.found = 0;
    mm.t0 = bd_mono_ms();
    mm.logged = 0;
    mm.log = log;
    mm.out = out;
    mm.u = u;
    if (most_dsi_bind() != 0) {
        note("no DSI library: %s", most_dsi_error());
        say("E MOST not available");
        return -1;
    }
    dsi_client_set_name("mmemory");
    if (pthread_create(&thr, NULL, mm_thread, NULL) != 0) { say("E could not start"); return -1; }
    if (!wait_flag(&mm.have_client, 5000, stop)) {
        if (stopped(stop)) note("%s", "stopped before MOST gave a client id");
        else { note("%s", "no MOST client id within 5 s"); say("E no answer from MOST"); }
    } else if (!wait_flag(&mm.have_registry, 2000, stop)) {
        if (stopped(stop)) note("%s", "stopped before MOST gave its device list");
        else { note("%s", "no MOST device list within 2 s"); say("E no device list from MOST"); }
    } else {
        pthread_mutex_lock(&mm.mu);
        const int found = mm.found;
        const uint16_t device = mm.device, vehicle = mm.vehicle;
        pthread_mutex_unlock(&mm.mu);
        if (!found) {
            note("%s", "Vehicle 05.00 not listed");
            say("M none");
        } else if (!stopped(stop)) {
            uint8_t set[3 + 16], clear[3 + 16];
            const size_t np = vp_pack_fktids(mm_wanted, MM_NWANTED, set + 3, 16);
            const uint64_t end = bd_mono_ms() + (uint64_t)seconds * 1000u;
            unsigned last_left = ~0u;
            size_t k;
            say("M up");
            for (k = 0; k < MM_NWANTED; ++k)
                if (dsi_send_to(vehicle, 0x05, 0x00, mm_wanted[k], 0x1, NULL, 0) != 0) note("%s", "a Get was not sent");
            set[0] = 0x01;                          /* SetFunction */
            set[1] = (uint8_t)(device >> 8);
            set[2] = (uint8_t)device;
            memcpy(clear, set, 3 + np);
            clear[0] = 0x03;                        /* ClearFunction */
            note("%s", dsi_send_to(vehicle, 0x05, 0x00, 0x001, 0x0, set, 3 + np) == 0 ? "Notification Set sent"
                                                                                      : "Notification Set not sent");
            for (;;) {
                const uint64_t now = bd_mono_ms();
                if (now >= end || stopped(stop)) break;
                const unsigned left = (unsigned)((end - now + 999) / 1000);
                if (left != last_left) {
                    char line[24];
                    snprintf(line, sizeof line, "L %u", left);
                    say(line);
                    last_left = left;
                }
                nap(50);
            }
            note("%s", dsi_send_to(vehicle, 0x05, 0x00, 0x001, 0x0, clear, 3 + np) == 0 ? "Notification Clear sent"
                                                                                        : "Notification Clear not sent");
            nap(300);   /* Statuses still arriving after the Clear are logged too */
        }
    }
    dsi_unregister_client();
    for (waited = 0; waited < 3000; waited += 50) {
        pthread_mutex_lock(&mm.mu);
        exited = mm.exited;
        pthread_mutex_unlock(&mm.mu);
        if (exited) break;
        dsi_client_stop();
        nap(50);
    }
    if (exited) pthread_join(thr, NULL);
    pthread_mutex_lock(&mm.mu);
    mm.log = 0;
    mm.out = 0;
    pthread_mutex_unlock(&mm.mu);
    return 0;
}
