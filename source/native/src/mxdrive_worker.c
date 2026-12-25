/* mxdrive-qnx: the MxDrive worker (docs/superpowers/specs/2026-12-15-mxdrive-design.md). One job per run; result lines on
 * stdout (read by src/mxdrive.cpp); every request and reply goes to stderr as "S ecu > hex" / "S ecu < hex".
 *
 *   mxdrive-qnx [--host H] [--port P] [--most] [--accepted FILE] (--status | --rear | --xdrive)
 *
 * --status only reads (it also logs the brake module's stored faults). --rear / --xdrive ask the brake module (DSC, 0x29) to stop / resume driving the transfer case
 * until the ignition is cycled: 2E DB E1 00 / 01, sent once and never retried. It is sent only to the one known pair
 * (DSC 0F1860 with transfer case 0F1480), right after reading Park, engine running and speed 0; a missing, different or
 * slow reply means nothing is sent. Only the transfer case's own reading (22 4002) is reported as success.
 * --rear also needs FILE to be exactly "RWD RISK ACCEPTED\n" (the warning page). The network (HSFZ) first, then MOST.
 *
 * Results: I dsc|lmv <index|->, V mode 1|0|- (1 xDrive, 0 rear), V ready 1|0, then
 *          OK | OK rear | OK xdrive | WARN text | REFUSED text | ERROR text.
 *
 * The request sequence and the meaning of the replies are from iDriveDeck's xdrive_control_worker.c:
 * MIT License, Copyright (c) 2026 ID6 Apps contributors. Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation files, to deal in the Software without restriction,
 * subject to including this copyright notice and permission notice in all copies or substantial portions of the
 * Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND. (Full text: third-party/iDriveDeck-MIT-LICENSE.) */
#define _POSIX_C_SOURCE 200809L
#include "diag_link.h"
#include "worker_log.h"
#include "gauge_core.h"
#include "lang.h"
#include "hmi_trace_sink.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { DSC = 0x29, LMV = 0x19, EGS = 0x18, DME = 0x12 };
enum { DSC_KNOWN = 0x0F1860, LMV_KNOWN = 0x0F1480 };
enum { CONNECT_ATTEMPTS = 4, CONNECT_RETRY_MS = 500, READ_MS = 800, WRITE_MS = 2400, CONFIRM_MS = 2000, POLL_MS = 250,
       CHECKS_MAX_MS = 1500 };   /* Park, engine and speed must all be newer than this when the request goes out */
enum job { NONE, STATUS, REAR, XDRIVE };

static struct diag_link dlink;
static unsigned last_nrc;

static void hex(unsigned ecu, const char *dir, const unsigned char *b, int n) {
    int i;
    fprintf(stderr, "S %02X %s ", ecu, dir);
    for (i = 0; i < n; ++i) fprintf(stderr, "%02X", b[i]);
    fputc('\n', stderr);
}

static void sleep_ms(unsigned ms) {
    struct timespec d;
    d.tv_sec = ms / 1000;
    d.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&d, &d) < 0 && errno == EINTR && diag_running) {
    }
}

/* The reply's length (its first bytes are SID + 0x40 and the echoed id), -2 refused (last_nrc), -1 no reply. */
static int ask(unsigned ecu, const unsigned char *req, unsigned n, unsigned char *reply, unsigned cap, unsigned ms) {
    unsigned char ack[3];
    const unsigned pn = req[0] == 0x01 || req[0] == 0x19 ? 2 : 3;   /* 19 02: the third byte back is not the one sent */
    int got;
    memcpy(ack, req, pn);
    ack[0] = (unsigned char)(ack[0] + 0x40);
    hex(ecu, ">", req, (int)n);
    got = diag_link_request(&dlink, ecu, req, n, ack, pn, reply, cap, ms, &last_nrc);
    if (got >= 0) hex(ecu, "<", reply, got);
    else if (got == -2) fprintf(stderr, "S %02X < NRC %02X\n", ecu, last_nrc);
    else fprintf(stderr, "S %02X < none\n", ecu);
    return got == -2 ? -2 : got < 0 ? -1 : got;
}

static int read_did(unsigned ecu, unsigned did, unsigned char *reply, unsigned cap) {
    const unsigned char req[] = {0x22, (unsigned char)(did >> 8), (unsigned char)did};
    return ask(ecu, req, sizeof req, reply, cap, READ_MS);
}

/* The module's type (22 F150): 0 = answered with something else, -1 no answer. */
static long module_index(unsigned ecu) {
    unsigned char r[16];
    const int n = read_did(ecu, 0xF150, r, sizeof r);
    if (n == -1) return -1;
    return n == 6 ? (long)r[3] << 16 | (long)r[4] << 8 | r[5] : 0;
}

/* 1 xDrive, 0 rear-wheel drive, -1 unknown (no reply, engine off, standby...).
 * 28 is "open the clutch fast" and 70 "no target": the car also orders them for a moment by itself while xDrive is
 * set (tester 2026-12-25: the page flipped to rear-wheel drive while driving), so they only mean rear-wheel drive
 * when the brake module's own setting (22 DBE1) is not on. */
static int drive_mode(void) {
    unsigned char r[64], set[8];
    if (read_did(LMV, 0x4002, r, sizeof r) < 6) return -1;
    if (r[5] == 0x20) return 1;
    if (r[5] != 0x28 && r[5] != 0x70) return -1;
    return read_did(DSC, 0xDBE1, set, sizeof set) == 4 && set[3] == 1;
}

/* The engine turns. */
static int engine(void) {
    static const unsigned char rpm[] = {0x01, 0x0C};
    unsigned char r[16];
    return ask(DME, rpm, 2, r, sizeof r, READ_MS) == 4 && (r[2] | r[3]) != 0;
}

/* Park with the engine running and standing still; speed is read last. */
static int parked_running(void) {
    static const unsigned char speed[] = {0x01, 0x0D};
    unsigned char r[16];
    if (read_did(EGS, 0xDA2E, r, sizeof r) != 5 || r[3] != 0 || r[4] != 1) return 0;
    if (!engine()) return 0;
    return ask(DME, speed, 2, r, sizeof r, READ_MS) == 3 && r[2] == 0;
}

static int accepted(const char *path) {
    char text[32];
    size_t n;
    FILE *f = path ? fopen(path, "rb") : 0;
    if (!f) return 0;
    n = fread(text, 1, sizeof text, f);
    fclose(f);
    return n == 18 && !memcmp(text, "RWD RISK ACCEPTED\n", 18);
}

/* A WARN / REFUSED line the page shows: the word stays English (src/mxdrive.cpp reads it), the text after it is
 * in the driver's language (src/lang.h). */
static int said(const char *kind, const char *text, unsigned v) {
    printf("%s ", kind);
    printf(tr(text), v);
    putchar('\n');
    return 0;
}

static void print_index(const char *name, long index) {
    if (index > 0) printf("I %s %06lX\n", name, index);
    else printf("I %s -\n", name);
}

/* The brake module's stored faults go into the log (stderr), for the stability warning a tester's car shows in
   rear-wheel drive. Read only, after the result is printed: nothing depends on the answer. */
static void log_faults(void) {
    static const unsigned char req[] = {0x19, 0x02, 0x0C};
    unsigned char r[512];
    fflush(stdout);
    ask(DSC, req, sizeof req, r, sizeof r, READ_MS);
}

static void run(enum job job) {
    const unsigned char value = job == XDRIVE;
    const unsigned char req[] = {0x2E, 0xDB, 0xE1, value};
    unsigned char r[64];
    const long dsc = module_index(DSC);
    long lmv;
    uint64_t t;
    int mode, got;
    if (dsc == -1) { puts("ERROR no reply"); return; }
    lmv = module_index(LMV);
    print_index("dsc", dsc);
    print_index("lmv", lmv);
    if (lmv == -1) { said("REFUSED", N_("No xDrive transfer case answered. Nothing is sent to this car."), 0); return; }
    if (dsc != DSC_KNOWN || lmv != LMV_KNOWN) { said("REFUSED", N_("This car's xDrive modules are not supported. Nothing is sent."), 0); return; }
    if (read_did(DSC, 0xDBE1, r, sizeof r) < 4) { said("REFUSED", N_("The brake module does not offer this. Nothing is sent."), 0); return; }
    mode = drive_mode();
    if (job == STATUS) {
        printf("V mode %s\n", mode < 0 ? "-" : mode ? "1" : "0");
        printf("V engine %d\n", engine());
        printf("V ready %d\nOK\n", parked_running());
        log_faults();
        return;
    }
    if (mode < 0) { said("REFUSED", N_("Start the engine first: the transfer case gives no drive mode. Nothing sent."), 0); return; }
    t = bd_mono_ms();
    if (!parked_running()) { said("REFUSED", N_("Needs Park, standing still, with the engine running. Nothing sent."), 0); return; }
    if (bd_mono_ms() - t > CHECKS_MAX_MS || !diag_running) { said("REFUSED", N_("The car answered too slowly to be safe. Nothing sent."), 0); return; }
    got = ask(DSC, req, sizeof req, r, sizeof r, WRITE_MS);
    if (got == -2) { said("REFUSED", N_("The brake module refused (NRC %02X). Not changed."), last_nrc); return; }
    /* DSC_25 can take over 2 s to acknowledge, so the transfer case is asked even without an acknowledgement. */
    for (t = bd_mono_ms(); diag_running;) {
        if (drive_mode() == value) { printf("OK %s\n", value ? "xdrive" : "rear"); log_faults(); return; }
        if (bd_mono_ms() - t >= CONFIRM_MS) break;
        sleep_ms(POLL_MS);
    }
    said("WARN", N_("Not confirmed. Switch the ignition off and on to be sure xDrive is back."), 0);
    log_faults();
}

static int usage(void) {
    fputs("usage: mxdrive-qnx [--host H] [--port P] [--most] [--accepted FILE] (--status | --rear | --xdrive)\n", stderr);
    return 2;
}

int main(int argc, char **argv) {
    const char *host = 0, *file = 0;
    unsigned port = 6801;
    int most = 0, i, up = 0;
    enum job job = NONE;
    struct diag_link_cfg cfg;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    worker_log_open(ID6_DATA_ROOT "/MxDrive-log.txt", argc, argv);
    for (i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(a, "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(a, "--accepted") && i + 1 < argc) file = argv[++i];
        else if (!strcmp(a, "--most")) most = 1;
        else if (job == NONE && !strcmp(a, "--status")) job = STATUS;
        else if (job == NONE && !strcmp(a, "--rear")) job = REAR;
        else if (job == NONE && !strcmp(a, "--xdrive")) job = XDRIVE;
        else return usage();
    }
    if (job == NONE || !port || port > 65535) return usage();
    if (job == REAR && !accepted(file)) return said("REFUSED", N_("Read and accept the warning first"), 0);
    if (host && !*host) host = 0;   /* no saved gateway address: MOST only (diag_link) */

    memset(&cfg, 0, sizeof cfg);
    cfg.host = host;
    cfg.port = port;
    cfg.transport = most ? DIAG_MOST : DIAG_AUTO;
    cfg.kind = DIAG_ONESHOT;
    cfg.dsi_name = "id6mxdrive";
    cfg.any_ecu = 1;
    diag_link_signals();
    diag_link_init(&dlink, &cfg);
    if (!diag_link_reserve_oneshot(&dlink)) return puts("ERROR Another app is using the diagnostics"), 0;
    for (i = 0; i < CONNECT_ATTEMPTS && diag_running && !up; ++i) {
        if (i) sleep_ms(CONNECT_RETRY_MS);
        up = diag_link_up(&dlink);
    }
    if (up) run(job);
    else puts("ERROR no reply");
    fflush(stdout);
    diag_link_close(&dlink);
    return 0;
}
