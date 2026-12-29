/* mgflasher-qnx: the MGFlasher worker. One job per run; result lines on stdout (read by src/mgflasher.cpp); every
 * request and reply goes to stderr as "S > hex" / "S < hex" for the diagnostics pull.
 *
 *   mgflasher-qnx --host H [--port P] [--most] --profile FILE (--status | --<feature> VALUE)
 *   features: map 0-4, burbles 0-5, cooling 0-1, antilag 15-60 (x100 rpm), exhaust 0-2, valet 0-1,
 *             ethanol-enable 0-1, ethanol-value 0-100 (%), radiator 0-2 (Gen 2 only)
 *
 * Nothing is sent unless FILE is exactly "MGF73 GEN1\n" or "MGF73 GEN2\n" (written only after the user answered Yes
 * to "Does this car run MG Flasher Custom Code 7.3?" and chose the generation). The network (HSFZ) first, then the
 * MOST tunnel like BM3 (2026-12-09: every request is 5-7 bytes); --most, or no --host, is MOST only. A write is sent only after a valid current value was read; NRC 21
 * (busy) is retried every 200 ms (20 times at most); NRC 69 is a refusal. Then the active-DID echo and the value are
 * read back.
 *
 * Results: --status: "V <feature> <raw|->" per feature, then "OK". Writes: OK <feature>=<value> verified |
 *          WARN text | REFUSED text | ERROR text.
 * MGFlasher is not made or supported by MG Flasher. Request bytes: mgf_proto.c (MIT notice there). */
#define _POSIX_C_SOURCE 200809L
#include "mgf_proto.h"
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

enum { CONNECT_ATTEMPTS = 4, CONNECT_RETRY_MS = 500, READ_MS = 750, WRITE_MS = 1600, BUSY_RETRIES = 20 };

static struct diag_link dlink;
static unsigned last_nrc;

static void hex(const char *dir, const unsigned char *b, int n) {
    int i;
    fprintf(stderr, "S %s ", dir);
    for (i = 0; i < n; ++i) fprintf(stderr, "%02X", b[i]);
    fputc('\n', stderr);
}

static int ask(const unsigned char *req, size_t n, const unsigned char *prefix, unsigned pn, unsigned char *reply,
               unsigned cap, unsigned ms) {
    int got;
    hex(">", req, (int)n);
    got = diag_link_request(&dlink, MGF_DME, req, (unsigned)n, prefix, pn, reply, cap, ms, &last_nrc);
    if (got >= 0) hex("<", reply, got);
    else if (got == -2) fprintf(stderr, "S < NRC %02X\n", last_nrc);
    else fprintf(stderr, "S < none\n");
    return got == -2 ? -2 : got < 0 ? -1 : got;
}

static void sleep_ms(unsigned ms) {
    struct timespec d;
    d.tv_sec = ms / 1000;
    d.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&d, &d) < 0 && errno == EINTR && diag_running) {
    }
}

/* 1 read (raw set), -1 no reply, 0 refused or malformed. */
static int read_raw(int gen, enum mgf_feature f, unsigned *raw) {
    static const unsigned char p63[] = {0x63};
    unsigned char req[8], reply[8];
    size_t n = mgf_req_read(gen, f, req);
    int got;
    if (!n) return 0;
    got = ask(req, n, p63, 1, reply, sizeof reply, READ_MS);
    if (got == -1) return -1;
    return got > 0 && mgf_decode(gen, f, reply, (size_t)got, raw);
}

static int read_echo(int gen, unsigned *raw) {
    static const unsigned char p63[] = {0x63};
    unsigned char req[8], reply[8];
    int got = ask(req, mgf_req_echo(gen, req), p63, 1, reply, sizeof reply, READ_MS);
    return got > 0 && mgf_decode_echo(gen, reply, (size_t)got, raw);
}

static int status(int gen) {
    int f, any = 0, silent = 0;
    for (f = 0; f < MGF_FEATURE_COUNT && diag_running; ++f) {
        unsigned raw = 0;
        int r = mgf_req_read(gen, (enum mgf_feature)f, (unsigned char[8]){0}) ? read_raw(gen, (enum mgf_feature)f, &raw) : 0;
        if (r == -1) ++silent;
        if (r == 1 && mgf_valid((enum mgf_feature)f, raw)) {
            printf("V %s %u\n", mgf_name((enum mgf_feature)f), raw);
            any = 1;
        } else printf("V %s -\n", mgf_name((enum mgf_feature)f));
        if (r == -1 && !any) break;   /* the first read had no reply: the DME is not there */
    }
    puts(!any && silent ? "ERROR no reply" : "OK");
    return 0;
}

/* A WARN / REFUSED / ERROR line the page shows: the word stays English (src/mgflasher.cpp reads it), the text after
 * it is in the driver's language (src/lang.h). */
static int said(const char *kind, const char *text) {
    printf("%s %s\n", kind, tr(text));
    return 0;
}

static int write_feature(int gen, enum mgf_feature f, unsigned value) {
    unsigned char req[8], reply[8], ack[3];
    unsigned raw = 0, echo = 0, retry;
    size_t n = mgf_req_write(f, value, req);
    int r = read_raw(gen, f, &raw), got;
    if (r == -1) return puts("ERROR no reply"), 0;
    if (r != 1 || !mgf_valid(f, raw)) return said("REFUSED", N_("Cannot read a valid current setting. Nothing sent."));
    ack[0] = 0x6E;
    ack[1] = req[1];
    ack[2] = req[2];
    for (retry = 0;; ++retry) {
        got = ask(req, n, ack, 3, reply, sizeof reply, WRITE_MS);
        if (got == -2 && last_nrc == 0x21 && retry < BUSY_RETRIES && diag_running) {
            sleep_ms(200);
            continue;
        }
        break;
    }
    if (got == -2 && last_nrc == 0x21) return said("WARN", N_("The DME stayed busy. Not changed."));
    /* stays English: src/mgflasher.cpp looks for "(NRC 69)" in it */
    if (got == -2) return printf("REFUSED MG Flasher refused the setting (NRC %02X)\n", last_nrc), 0;
    if (got < 0) return said("WARN", N_("Sent, but the DME did not answer. Read again to check."));
    if (!read_echo(gen, &echo)) return said("WARN", N_("Accepted, but the DME's answer could not be read. Read again to check."));
    if (echo == MGF_ECHO_CHECKSUM) return said("REFUSED", N_("The DME rejected the checksum"));
    if (echo == MGF_ECHO_REJECTED) return said("REFUSED", N_("The DME rejected the setting"));
    if (echo == mgf_did(f) && read_raw(gen, f, &raw) == 1 && raw == mgf_verify_raw(f, value))
        return printf("OK %s=%u verified\n", mgf_name(f), value), 0;
    printf("WARN ");
    printf(tr("%s %u accepted but not confirmed. Read again to check."), mgf_name(f), value);
    return puts(""), 0;
}

static int usage(void) {
    fputs("usage: mgflasher-qnx --host H [--port P] [--most] --profile FILE (--status | --<feature> VALUE)\n", stderr);
    return 2;
}

int main(int argc, char **argv) {
    const char *host = 0, *profile = 0;
    unsigned port = 6801, value = 0;
    int most = 0, job = -2, i, gen, rc;
    struct diag_link_cfg cfg;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    worker_log_open(ID6_DATA_ROOT "/MGFlasher-log.txt", argc, argv);

    for (i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(a, "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(a, "--profile") && i + 1 < argc) profile = argv[++i];
        else if (!strcmp(a, "--most")) most = 1;
        else if (job == -2 && !strcmp(a, "--status")) job = -1;
        else if (job == -2 && mgf_feature_for(a) >= 0 && i + 1 < argc) {
            char *end;
            job = mgf_feature_for(a);
            value = (unsigned)strtoul(argv[++i], &end, 10);
            if (*end || !*argv[i] || !mgf_value_ok((enum mgf_feature)job, value)) return usage();
        } else return usage();
    }
    if (job == -2 || !profile || !port || port > 65535) return usage();
    gen = mgf_load_profile(profile);
    if (gen < 0) return said("REFUSED", N_("Choose the DME generation first"));
    if (job >= 0 && !mgf_req_read(gen, (enum mgf_feature)job, (unsigned char[8]){0}))
        return said("REFUSED", N_("The radiator flap is Gen 2 only"));
    if (host && !*host) host = 0;   /* no saved gateway address: MOST only (diag_link) */

    memset(&cfg, 0, sizeof cfg);
    cfg.host = host;
    cfg.port = port;
    cfg.transport = most ? DIAG_MOST : DIAG_AUTO;
    cfg.kind = DIAG_ONESHOT;
    cfg.dsi_name = "id6mgflasher";   /* the MOST client name; not upstream iDriveDeck's "mgflasher" */
    diag_link_signals();
    diag_link_init(&dlink, &cfg);
    if (!diag_link_reserve_oneshot(&dlink)) return said("ERROR", N_("Another app is using the diagnostics"));
    for (i = 0, rc = 0; i < CONNECT_ATTEMPTS && diag_running && !rc; ++i) {
        if (i) sleep_ms(CONNECT_RETRY_MS);
        rc = diag_link_up(&dlink);
    }
    if (!rc) rc = puts("ERROR no reply") < 0;
    else rc = job < 0 ? status(gen) : write_feature(gen, (enum mgf_feature)job, value);
    fflush(stdout);
    diag_link_close(&dlink);
    return 0;
}
