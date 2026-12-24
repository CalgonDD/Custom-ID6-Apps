/* mdrive-health-qnx: MDrive's Engine Health reads (docs/superpowers/specs/2026-12-19-mdrive-engine-health-design.md).
 * Read-only: only 22 reads of the ids below from the engine computer (0x12; misfires also from a V8/V12's second
 * one, 0x13, as src/collector.c's exhaust flap), each once per run. Result lines on stdout
 * (read by src/mdrive.cpp, parsed by md_health_line in src/mdrive_core.c); every request and reply goes to stderr
 * (MDrive-health-log.txt) as "S ecu > hex" / "S ecu < hex".
 *
 *   mdrive-health-qnx [--host H] [--port P] [--most]
 *
 * Results: V misfire <cylinder> <count> for each cylinder the engine has (below), V mil <km>, V band <coolant|oil|gearbox> <index> <percent>, each "-" when
 * the engine gave no usable answer; last OK. Only "ERROR no reply" when the first read got no answer at all.
 * Ids and maths from BMW's own SGBDs (dme_bx8, dme8ff_r, mevd172y, mevd1724, mevd1725, s55): misfires 2 bytes;
 * 4AB3 4 bytes x 0.01 km; bands 2 bytes x 100/65536 %. 4AF4 (oil > 150 C) is never read: on diesels it is lambda.
 * Cylinders (owner 2026-12-19, "yes" to V8/V12): the files list up to 12 records whatever the engine (DME8 serves the
 * B38 to the V12), so the count comes from 4502 (1 byte; DME8, Bx8, dme98) when the engine has it. Otherwise: a second
 * computer means a V8, or a V12 when cylinders 9-12 show misfires; no second computer, 6 (an older N20/N13 four then
 * shows cylinders 5 and 6 too). With two computers each cylinder shows the higher count, so none is counted twice. */
#define _POSIX_C_SOURCE 200809L
#include "diag_link.h"
#include "worker_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { DME = 0x12, DME2 = 0x13, CYLINDERS = 0x4502, MAX_CYL = 12, CONNECT_ATTEMPTS = 4, CONNECT_RETRY_MS = 500, READ_MS = 800 };

static const unsigned kMisfire[MAX_CYL] = {0x4B23, 0x4B24, 0x4B25, 0x4B30, 0x4B31, 0x4B32,    /* cylinders 1-6 */
                                           0x4B33, 0x4B34, 0x4B35, 0x4B40, 0x4B41, 0x4B42};  /* 7-12 */
static const struct { const char *name; unsigned n, did[5]; } kBands[3] = {
    {"coolant", 5, {0x4AEB, 0x4AEC, 0x4AED, 0x4AEE, 0x4AEF}},   /* <98, 98-112, 113-120, 121-125, >125 C */
    {"oil", 4, {0x4AF0, 0x4AF1, 0x4AF2, 0x4AF3}},               /* <80, 80-110, 110-135, 135-150 C */
    {"gearbox", 5, {0x4AF5, 0x4AF6, 0x4AF7, 0x4AF8, 0x4AF9}}};  /* <80, 80-109, 110-124, 125-129, >129 C */

static struct diag_link dlink;
static unsigned last_nrc;

static void hex(unsigned ecu, const char *dir, const unsigned char *b, int n) {
    int i;
    fprintf(stderr, "S %02X %s ", ecu, dir);
    for (i = 0; i < n; ++i) fprintf(stderr, "%02X", b[i]);
    fputc('\n', stderr);
}

/* The reply's length, -2 refused, -1 no reply. */
static int read_did(unsigned ecu, unsigned did, unsigned char *reply, unsigned cap) {
    const unsigned char req[] = {0x22, (unsigned char)(did >> 8), (unsigned char)did};
    unsigned char ack[3] = {0x62, (unsigned char)(did >> 8), (unsigned char)did};
    int got;
    hex(ecu, ">", req, 3);
    got = diag_link_request(&dlink, ecu, req, 3, ack, 3, reply, cap, READ_MS, &last_nrc);
    if (got >= 0) hex(ecu, "<", reply, got);
    else if (got == -2) fprintf(stderr, "S %02X < NRC %02X\n", ecu, last_nrc);
    else fprintf(stderr, "S %02X < none\n", ecu);
    return got == -2 ? -2 : got < 0 ? -1 : got;
}

static int answered;   /* the computer asked last gave any reply or refusal */

/* A value of 1, 2 or 4 bytes; -1 unknown (no reply, refused, another size, or all FF = no value). */
static long value_at(unsigned ecu, unsigned did, unsigned size) {
    unsigned char r[32];
    unsigned long v = 0, none = size == 4 ? 0xFFFFFFFFul : size == 2 ? 0xFFFFul : 0xFFul;
    unsigned i;
    const int n = read_did(ecu, did, r, sizeof r);
    answered = n != -1;
    if (n != (int)(3 + size)) return -1;
    for (i = 0; i < size; ++i) v = v << 8 | r[3 + i];
    return v == none ? -1 : (long)v;
}
static long value(unsigned did, unsigned size) { return value_at(DME, did, size); }

static void run(void) {
    char out[2048];
    size_t used = 0;
    unsigned g, i, count;
    long v, mis[MAX_CYL];
    int second = 0;
#define PUT(...) (used += (size_t)snprintf(out + used, sizeof out - used, __VA_ARGS__))
    v = value(CYLINDERS, 1);
    if (!answered) { puts("ERROR no reply"); return; }
    count = v >= 1 && v <= MAX_CYL ? (unsigned)v : 0;   /* 0: the engine doesn't say */
    for (i = 0; i < (count ? count : MAX_CYL) && diag_running; ++i) mis[i] = value(kMisfire[i], 2);
    if (!count || count > 6) {   /* a six or fewer has one computer */
        for (i = 0; i < (count ? count : MAX_CYL) && diag_running; ++i) {
            v = value_at(DME2, kMisfire[i], 2);
            if (!i && !answered) break;    /* no second computer */
            second = 1;
            if (v > mis[i]) mis[i] = v;    /* each computer may count only its own side: the higher, never the sum */
        }
    }
    if (!count) {
        count = 6;
        if (second) for (count = 8, i = 8; i < MAX_CYL; ++i) if (mis[i] > 0) count = MAX_CYL;
    }
    for (i = 0; i < count; ++i)
        if (mis[i] < 0) PUT("V misfire %u -\n", i + 1); else PUT("V misfire %u %ld\n", i + 1, mis[i]);
    v = value(0x4AB3, 4);
    if (v < 0) PUT("V mil -\n"); else PUT("V mil %ld.%02ld\n", v / 100, v % 100);
    for (g = 0; g < 3; ++g)
        for (i = 0; i < kBands[g].n && diag_running; ++i) {
            v = value(kBands[g].did[i], 2);
            if (v < 0) PUT("V band %s %u -\n", kBands[g].name, i);
            else PUT("V band %s %u %.1f\n", kBands[g].name, i, v * 100.0 / 65536.0);
        }
#undef PUT
    if (!diag_running) return;
    fputs(out, stdout);
    puts("OK");
}

int main(int argc, char **argv) {
    const char *host = 0;
    unsigned port = 6801;
    int most = 0, i, up = 0;
    struct diag_link_cfg cfg;

    worker_log_open(ID6_DATA_ROOT "/MDrive-health-log.txt", argc, argv);
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--most")) most = 1;
        else { fputs("usage: mdrive-health-qnx [--host H] [--port P] [--most]\n", stderr); return 2; }
    }
    if (!port || port > 65535) return 2;
    if (host && !*host) host = 0;   /* no saved gateway address: MOST only (diag_link) */

    memset(&cfg, 0, sizeof cfg);
    cfg.host = host;
    cfg.port = port;
    cfg.transport = most ? DIAG_MOST : DIAG_AUTO;
    cfg.kind = DIAG_ONESHOT;
    cfg.dsi_name = "id6mdhealth";
    cfg.any_ecu = 1;
    diag_link_signals();
    diag_link_init(&dlink, &cfg);
    if (!diag_link_reserve_oneshot(&dlink)) return puts("ERROR Another app is using the diagnostics"), 0;
    for (i = 0; i < CONNECT_ATTEMPTS && diag_running && !up; ++i) {
        if (i) { struct timespec d = {0, CONNECT_RETRY_MS * 1000000L}; nanosleep(&d, 0); }
        up = diag_link_up(&dlink);
    }
    if (up) run();
    else puts("ERROR no reply");
    fflush(stdout);
    diag_link_close(&dlink);
    return 0;
}
