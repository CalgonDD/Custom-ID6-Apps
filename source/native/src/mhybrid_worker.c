/* mhybrid-qnx: MHybrid's data worker (design docs/superpowers/specs/2026-12-10-mhybrid-design.md 5.2-5.5).
 *
 *   mhybrid-qnx --host H [--port P] [--most] [--cycles N]     loop: a frame to HYB_FRAME_PORT after every cycle
 *   mhybrid-qnx --host H [--port P] [--most] --probe          one pass, one line per request, then ROUTE
 *
 * Reads only: the battery unit (0x07) is asked `22 xx xx`, the DME `01 05` / `01 42` (src/hybrid_proto.c).
 * One cycle reads every request the poll file (ID6_DATA_ROOT/MHybrid-poll, written by the plugin) needs, in table
 * order, then waits 1 s. Three cycles without a positive 07 reply -> battery_silent: 07 is then asked only DD BC,
 * 10 s after going silent and every 10 s after; the DME carries on. HSFZ first, MOST when there is no cable. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "diag_link.h"
#include "gauge_core.h"
#include "hybrid_frame.h"
#include "hmi_trace_sink.h"
#include "worker_log.h"

enum { CYCLE_MS = 1000, TIMEOUT_MS = 450, SILENT_CYCLES = 3, SILENT_RETRY_MS = 10000, LOGGED_CYCLES = 3 };
static const int kDefaultPoll[] = {HYB_CHARGE, HYB_HEALTH, HYB_VOLT, HYB_CURRENT, HYB_BATT_COOL, HYB_ENG_COOL,
                                   HYB_12V, HYB_CELL_MAX};

static int logging = 1;   /* the trace: probe and the first cycles only, so a long drive cannot fill the log */

static void sleep_ms(unsigned ms) {
    uint64_t end = bd_mono_ms() + ms;
    while (diag_running) {
        uint64_t now = bd_mono_ms();
        if (now >= end) break;
        poll(0, 0, end - now > 100 ? 100 : (int)(end - now));
    }
}

static void hex(char *out, const unsigned char *b, unsigned n) {
    unsigned i;
    for (i = 0; i < n; ++i) sprintf(out + 2 * i, "%02X", b[i]);
    out[2 * n] = 0;
}

/* The data after the echo, its length; -1 lost, -2 negative (*nrc), -3 failed, link kept (MOST). */
static int ask(struct diag_link *link, const struct hyb_request *q, unsigned char *data, unsigned cap,
               unsigned *nrc) {
    unsigned char prefix[3], reply[64];
    char t[2 * sizeof reply + 1];
    int n;
    memcpy(prefix, q->uds, q->n);
    prefix[0] = (unsigned char)(q->uds[0] + 0x40);
    *nrc = 0;
    n = diag_link_request(link, q->ecu, q->uds, q->n, prefix, q->n, reply, sizeof reply, TIMEOUT_MS, nrc);
    if (logging) {
        hex(t, q->uds, q->n);
        fprintf(stderr, "S > %02X %s\n", q->ecu, t);
        if (n >= 0) { hex(t, reply, (unsigned)n); fprintf(stderr, "S < %s\n", t); }
        else if (n == -2) fprintf(stderr, "S < NRC %02X\n", *nrc);
        else fprintf(stderr, "S < none\n");
    }
    if (n < 0) return n;
    if ((unsigned)n < q->n) return -3;
    n -= (int)q->n;
    if ((unsigned)n > cap) n = (int)cap;
    memcpy(data, reply + q->n, (size_t)n);
    return n;
}

static void read_poll(int want[HYB_PICKABLE]) {
    char line[128], *p, *end;
    int got[HYB_PICKABLE], count = 0, ok = 0, i;
    FILE *f = fopen(ID6_DATA_ROOT "/MHybrid-poll", "r");
    memset(got, 0, sizeof got);
    if (f) {
        if (fgets(line, sizeof line, f)) {
            ok = 1;
            for (p = line; ok; p = end) {
                long v;
                while (*p == ' ') ++p;
                if (*p == '\n' || !*p) break;
                v = strtol(p, &end, 10);
                if (end == p || v < 0 || v >= HYB_PICKABLE) ok = 0;
                else { got[v] = 1; ++count; }
            }
        }
        fclose(f);
    }
    if (!ok || !count) {
        memset(got, 0, sizeof got);
        for (i = 0; i < (int)(sizeof kDefaultPoll / sizeof *kDefaultPoll); ++i) got[kDefaultPoll[i]] = 1;
    }
    memcpy(want, got, sizeof got);
}

static int same(const struct hyb_request *a, const struct hyb_request *b) {
    return a->ecu == b->ecu && a->n == b->n && !memcmp(a->uds, b->uds, a->n);
}

static int probe(struct diag_link *link) {
    struct hyb_request q, seen[HYB_PICKABLE + 1];
    unsigned char data[48];
    unsigned nrc, nseen = 0, k;
    int r, n, tries;
    char t[2 * sizeof data + 1];
    const char *unit = "";
    for (tries = 0; !diag_link_up(link) && diag_running && tries < 100; ++tries) sleep_ms(100);
    for (r = -1; r < HYB_PICKABLE && diag_running; ++r) {
        if (r < 0) hyb_request_sgbd(&q);
        else hyb_request_for((enum hyb_reading)r, 0, &q);
        for (k = 0; k < nseen && !same(&q, &seen[k]); ++k) {}
        if (k < nseen) continue;
        seen[nseen++] = q;
        hex(t, q.uds, q.n);
        printf("%02X %s -> ", q.ecu, t);
        n = ask(link, &q, data, sizeof data, &nrc);
        if (n == -2) printf("NRC %02X\n", nrc);
        else if (n < 0) {
            printf("TIMEOUT\n");
            if (n == -1) { diag_link_drop(link); sleep_ms(200); (void)diag_link_up(link); }
        } else {
            int j, any = 0;
            hex(t, data, (unsigned)n);
            printf("%s =", t);
            if (r < 0) {
                const char *name = hyb_sgbd_name(data, (unsigned)n);
                if (name) unit = name;
                printf(" %s", name ? name : "unknown");
                any = 1;
            } else {
                for (j = 0; j < HYB_PICKABLE; ++j) {
                    struct hyb_request o;
                    double v;
                    hyb_request_for((enum hyb_reading)j, 0, &o);
                    if (!same(&o, &q)) continue;
                    if (hyb_decode((enum hyb_reading)j, unit, data, (unsigned)n, &v)) printf(" %.1f", v);
                    else printf(" --");
                    any = 1;
                }
            }
            if (!any) printf(" --");
            putchar('\n');
        }
        fflush(stdout);
    }
    printf("ROUTE %s\n", diag_link_on_most(link) ? "most" : "hsfz");
    return 0;
}

int main(int argc, char **argv) {
    const char *host = 0;
    unsigned port = 6801, cycles = 0, count = 0, silent_cycles = 0;
    int i, fd, lost, most = 0, probing = 0, use_dd68 = 0, sgbd_known = 0;
    pid_t parent;
    uint64_t next_silent_try = 0;
    struct sockaddr_in address;
    struct diag_link_cfg config;
    struct diag_link link;
    struct hybrid_frame frame;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) cycles = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--most")) most = 1;
        else if (!strcmp(argv[i], "--probe")) probing = 1;
        else return 2;
    }
    if (host && !*host) host = 0;   /* no saved gateway address: diag_link goes to MOST */
    if (!port || port > 65535) return 2;
    worker_log_open(ID6_DATA_ROOT "/MHybrid-log.txt", argc, argv);

    memset(&config, 0, sizeof config);
    config.host = host;
    config.port = port;
    config.transport = most ? DIAG_MOST : DIAG_AUTO;
    config.kind = DIAG_LOOP;
    config.dsi_name = "mhybrid";
    config.session = 1;
    config.any_ecu = 1;   /* the battery unit (0x07) through the tunnel */
    diag_link_signals();
    diag_link_init(&link, &config);
    if (probing) {
        probe(&link);
        diag_link_close(&link);
        return 0;
    }

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 1;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(HYB_FRAME_PORT);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    memset(&frame, 0, sizeof frame);
    parent = getppid();
    while (diag_running && getppid() == parent && !diag_link_lost(&link) && (!cycles || count < cycles)) {
        int want[HYB_PICKABLE];
        struct hyb_request done[HYB_PICKABLE];
        unsigned ndone = 0, asked07 = 0, answered07 = 0;
        const uint32_t cycle = frame.cycle + 1;
        logging = count < LOGGED_CYCLES;
        diag_link_tick(&link);
        read_poll(want);
        if (frame.battery_silent) want[HYB_CHARGE] = 1;   /* DD BC is the silent unit's retry, whatever the view polls */
        if (diag_link_up(&link)) {
            const int on_most = diag_link_on_most(&link);
            unsigned char data[48];
            unsigned nrc;
            int n, r, broken = 0;
            if (!sgbd_known && !frame.battery_silent) {
                struct hyb_request q;
                hyb_request_sgbd(&q);
                n = ask(&link, &q, data, sizeof data, &nrc);
                ++asked07;
                if (n == -1) broken = 1;
                else if (n >= 3) {
                    const char *name = hyb_sgbd_name(data, (unsigned)n);
                    if (name) snprintf(frame.sgbd, sizeof frame.sgbd, "%s", name);
                    else hex(frame.sgbd, data, 3);
                    sgbd_known = 1;
                    ++answered07;
                }
            }
            for (r = 0; r < HYB_PICKABLE && !broken && diag_running; ++r) {
                struct hyb_request q;
                unsigned k;
                int j;
                if (!want[r]) continue;
                hyb_request_for((enum hyb_reading)r, r == HYB_VOLT && use_dd68, &q);
                for (k = 0; k < ndone && !same(&q, &done[k]); ++k) {}
                if (k < ndone) continue;
                done[ndone++] = q;
                if (q.ecu == 0x07 && frame.battery_silent) {
                    if (r != HYB_CHARGE || bd_mono_ms() < next_silent_try) continue;
                    next_silent_try = bd_mono_ms() + SILENT_RETRY_MS;
                }
                n = ask(&link, &q, data, sizeof data, &nrc);
                if (q.ecu == 0x07) ++asked07;
                if (n == -1) { broken = 1; break; }
                if (n == -2 && r == HYB_VOLT && !use_dd68 && hyb_needs_dd68(frame.sgbd)) {
                    use_dd68 = 1;
                    hyb_request_for(HYB_VOLT, 1, &q);
                    n = ask(&link, &q, data, sizeof data, &nrc);
                    if (n == -1) { broken = 1; break; }
                }
                if (n < 0) continue;
                if (q.ecu == 0x07) ++answered07;
                for (j = 0; j < HYB_PICKABLE; ++j) {   /* every wanted reading this reply carries */
                    struct hyb_request o;
                    double v;
                    if (!want[j]) continue;
                    hyb_request_for((enum hyb_reading)j, j == HYB_VOLT && use_dd68, &o);
                    if (same(&o, &q) && hyb_decode((enum hyb_reading)j, frame.sgbd, data, (unsigned)n, &v)) {
                        frame.value[j] = v;
                        frame.sample_cycle[j] = cycle;
                    }
                }
            }
            if (broken) diag_link_drop(&link);
            if (asked07) {
                if (answered07) {
                    if (frame.battery_silent) fprintf(stderr, "battery unit answering again\n");
                    silent_cycles = 0;
                    frame.battery_silent = 0;
                } else if (++silent_cycles >= SILENT_CYCLES && !frame.battery_silent) {
                    frame.battery_silent = 1;
                    next_silent_try = bd_mono_ms() + SILENT_RETRY_MS;
                    fprintf(stderr, "battery unit not answering: DD BC only, every %u s\n", SILENT_RETRY_MS / 1000);
                }
            }
            if (frame.sample_cycle[HYB_VOLT] == cycle && frame.sample_cycle[HYB_CURRENT] == cycle) {
                frame.value[HYB_POWER] = frame.value[HYB_VOLT] * frame.value[HYB_CURRENT] / 1000.0;
                frame.sample_cycle[HYB_POWER] = cycle;
            }
            frame.via_most = on_most;
            (void)diag_link_should_yield(&link, bd_mono_ms());
        }
        frame.cycle = cycle;
        (void)sendto(fd, &frame, sizeof frame, 0, (const struct sockaddr *)&address, sizeof address);
        ++count;
        if (!cycles || count < cycles) (void)diag_link_wait(&link, CYCLE_MS);   /* answers alive checks (issue 87) */
    }
    lost = diag_link_lost(&link);
    diag_link_close(&link);
    close(fd);
    return lost ? 1 : 0;
}
