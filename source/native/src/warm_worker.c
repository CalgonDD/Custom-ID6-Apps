/* mtemp-qnx: MTemps's data worker.
 *
 * Every 3 seconds: engine oil (OBD 01 5C) and coolant (OBD 01 05) from the DME, gearbox oil (22 DA12, or a DCT read: gearbox_temp.h) from the
 * EGS, or the M differential's oil on a car without one (third_temperature). Reads only (some diesels through a temporary slot: engine_family.h). HSFZ first, the MOST tunnel when there is no cable (any_ecu, so the EGS is asked through the
 * tunnel too - MBoost does the same and the car answers DA12 over MOST, 2026-11-18). Skipping the gearbox
 * on MOST.
 *
 * Rules:
 *  - a read that fails but keeps the link (-3, MOST only) pauses just that signal (gearbox 30 s, others 8 s), so a
 *    module that does not answer through the tunnel never costs the ~2 s wait every round;
 *  - one request per signal every READ_MS (owner 2026-12-17: was every second; a B48 logged CDB404, a missed message
 *    from the car's body gateway), every second only while a dial has no first value yet, at most FIRST_ROUNDS times;
 *  - the link is looked after and the lease offered back every CYCLE_MS (session);
 *  - the parent going away, SIGTERM or a lost link ends the worker; the plugin restarts it with back-off. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "diag_link.h"
#include "gauge_core.h"
#include "gearbox_temp.h"
#include "engine_family.h"
#include "hmi_trace_sink.h"
#include "warm_frame.h"

enum { CYCLE_MS = 1000, READ_MS = 3000, FIRST_ROUNDS = 15, PAUSE_MS = 8000, TRANS_PAUSE_MS = 30000 };

static int family = ENG_UNKNOWN;   /* engine_family.h: a diesel DDE has no OBD oil temperature (issue 26) */

/* The third dial. A manual M car has no gearbox unit, but its M differential (GHAS, 0x0F) has an oil temperature:
 * 22 DC47, s16 degC (BMW's ghas10.prg TEMP_OEL; not tried on a car yet, issue 52). It is asked only when the gearbox
 * refuses every read, or has given no answer THIRD_MISSES times while the engine answered; then the two take turns
 * until one answers, and that one is kept for this process. --third differential (MTemps OPTIONS, an M car with a
 * gearbox unit, e.g. M2 DKG) asks only the differential. */
enum { THIRD_MISSES = 3 };
static unsigned third_misses;
static int differential;   /* 1: the differential answered, or was chosen */

static int third_is_gone(void) { return gearbox_kind == GB_NONE || third_misses > THIRD_MISSES; }

static int third_temperature(struct diag_link *link, int engine_answers, double *out) {
    static const unsigned char request[] = {0x22, 0xdc, 0x47}, prefix[] = {0x62, 0xdc, 0x47};
    unsigned char reply[16];
    unsigned negative;
    int rc;
    if (gearbox_dde) return gearbox_temperature(link, out);   /* a diesel: never the M differential */
    const int turn = third_misses >= THIRD_MISSES && (third_misses - THIRD_MISSES) % 2 == 0;
    if (!differential && gearbox_kind != GB_NONE && (gearbox_kind >= 0 || !turn)) {
        rc = gearbox_temperature(link, out);
        if (gearbox_kind != GB_NONE) {
            if (rc < 0 && gearbox_kind < 0 && engine_answers && !diag_link_busy(link)) ++third_misses;
            return rc;
        }
    }
    rc = diag_link_request(link, 0x0f, request, sizeof request, prefix, sizeof prefix, reply, sizeof reply, 500, &negative);
    if (rc == 5) {
        *out = (int16_t)(reply[3] << 8 | reply[4]);
        rc = *out >= -48 && *out <= 180;
        if (rc) differential = 1;
    } else if (rc >= 0 || rc == -2) rc = 0;
    if (!differential && engine_answers && !diag_link_busy(link)) ++third_misses;   /* a busy link is not a missing unit */
    return rc;
}

/* 1 decoded, 0 refused or unusable, -1 link lost, -3 failed but the link is kept (MOST). */
static int temperature(struct diag_link *link, unsigned signal, double *out) {
    static const unsigned char requests[2][2] = {{0x01, 0x5c}, {0x01, 0x05}};
    static const unsigned char prefixes[2][2] = {{0x41, 0x5c}, {0x41, 0x05}};
    unsigned char reply[16];
    unsigned negative;
    const unsigned length = 2;
    int n;
    if (signal == WARM_OIL && family > ENG_PETROL) return engine_oil_temperature(link, family, out);
    n = diag_link_request(link, 0x12, requests[signal], length, prefixes[signal], length, reply, sizeof reply,
                          450, &negative);
    if (n == -1 || n == -3) return n;
    if (n < 0 || (unsigned)n <= length) return 0;
    *out = (double)reply[length] - 40.0;   /* OBD PIDs 05 and 5C: A - 40 degC */
    if (signal == WARM_OIL && !*out && (n = oil_zero_is_empty(link)) != 0) return n < 0 ? n : 0;
    return *out >= -40.0 && *out <= 215.0;
}

int main(int argc, char **argv) {
    const char *host = 0;
    unsigned port = 6801, cycles = 0, count = 0;
    int i, fd, lost;
    pid_t parent;
    uint64_t paused_until[WARM_COUNT] = {0, 0, 0}, read_at = 0;
    unsigned rounds = 0;
    struct sockaddr_in address;
    struct diag_link_cfg config;
    struct diag_link link;
    struct warm_frame frame;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) cycles = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--third") && i + 1 < argc) {
            ++i;
            if (!strcmp(argv[i], "differential")) differential = 1;
            else if (strcmp(argv[i], "gearbox")) return 2;
        }
        else return 2;
    }
    if (!host || !port || port > 65535) return 2;
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 1;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(WARM_PORT);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    memset(&config, 0, sizeof config);
    config.host = host;
    config.port = port;
    config.transport = DIAG_AUTO;
    config.kind = DIAG_LOOP;
    config.dsi_name = "mtemp";
    config.session = 1;
    config.any_ecu = 1;   /* the EGS on MOST */
    config.log_answers = 1;
    memset(&frame, 0, sizeof frame);
    frame.differential = differential;   /* from the first frame: the page names the dial before the car answers */
    diag_link_signals();
    diag_link_init(&link, &config);
    parent = getppid();
    while (diag_running && getppid() == parent && !diag_link_lost(&link) && (!cycles || count < cycles)) {
        diag_link_tick(&link);
        if (diag_link_up(&link) && family == ENG_UNKNOWN) {
            family = engine_family(&link);
            gearbox_dde = family == ENG_DDE_A || family == ENG_DDE_A_N57;
        }
        if (diag_link_up(&link) && family != ENG_UNKNOWN) {
            const int on_most = diag_link_on_most(&link);
            const uint64_t start = bd_mono_ms();
            const int due = start >= read_at;
            int engine_answers = 0;
            for (i = 0; due && i < WARM_COUNT && diag_running; ++i) {
                const uint64_t now = bd_mono_ms();
                double value = 0;
                int rc;
                if (now < paused_until[i]) continue;   /* a held value goes stale on the plugin's side */
                rc = i == WARM_TRANS ? third_temperature(&link, engine_answers, &value)
                                     : temperature(&link, (unsigned)i, &value);
                if (rc == 1) {
                    engine_answers = 1;
                    frame.celsius[i] = value;
                    if (!frame.sample[i] && i + 1 < WARM_COUNT) {   /* a first value does not wait for the slower reads */
                        frame.sample[i] = bd_mono_ms();
                        frame.via_most = on_most;
                        (void)sendto(fd, &frame, sizeof frame, 0, (const struct sockaddr *)&address, sizeof address);
                    }
                    frame.sample[i] = bd_mono_ms();
                } else if (i == WARM_TRANS && !differential && third_is_gone()) {   /* neither unit: ask rarely */
                    paused_until[i] = bd_mono_ms() + TRANS_PAUSE_MS;
                    if (rc == -1) { diag_link_drop(&link); break; }
                } else if (rc == -3 && diag_link_busy(&link)) {
                    /* another app has the link for a moment (issue 87, MCodes' flap): ask again at the next read */
                } else if (rc == -3) {
                    paused_until[i] = bd_mono_ms() + (i == WARM_TRANS && (gearbox_kind >= 0 || differential) ?
                                                      TRANS_PAUSE_MS : PAUSE_MS);
                } else if (rc == 0) {
                    if (on_most) paused_until[i] = bd_mono_ms() + PAUSE_MS;
                } else {   /* -1: link lost */
                    diag_link_drop(&link);
                    break;
                }
            }
            if (due) {   /* a parked car's engine computer answers too: the page stops this worker by the engine speed */
                static const unsigned char rpm[] = {0x01, 0x0c}, prefix[] = {0x41, 0x0c};
                unsigned char reply[16];
                unsigned negative;
                const int n = !engine_answers || !diag_link_up(&link) ? 0 :
                              diag_link_request(&link, 0x12, rpm, 2, prefix, 2, reply, sizeof reply, 450, &negative);
                frame.running = n == 4 ? (reply[2] | reply[3]) != 0 : n == -2;
                if (n == -1) diag_link_drop(&link);
                const int all = frame.sample[WARM_OIL] && frame.sample[WARM_COOLANT] && frame.sample[WARM_TRANS];
                /* a little early: the loop's own sleeps must not push a read to the next second */
                read_at = start + (all || ++rounds >= FIRST_ROUNDS ? READ_MS : CYCLE_MS) - CYCLE_MS / 2;
            }
            frame.via_most = on_most;
            frame.differential = differential && !gearbox_dde;   /* a diesel reads its gearbox whatever was chosen */
            (void)diag_link_should_yield(&link, bd_mono_ms());
        }
        (void)sendto(fd, &frame, sizeof frame, 0, (const struct sockaddr *)&address, sizeof address);
        ++count;
        if (!cycles || count < cycles) (void)diag_link_wait(&link, CYCLE_MS);
    }
    lost = diag_link_lost(&link);
    diag_link_close(&link);
    close(fd);
    return lost ? 1 : 0;
}
