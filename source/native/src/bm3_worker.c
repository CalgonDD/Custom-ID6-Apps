/* bm3-qnx: the BM3 worker. One job per run, one result line on stdout (read by src/bm3.cpp); every request and
 * reply goes to stderr as "S > hex" / "S < hex" for the diagnostics pull.
 *
 *   bm3-qnx [--host H (empty or left out: MOST only)] [--port P] [--most] --confirmed FILE (--identify | --map 1..4 | --flap 0..2 | --sound 0|1 |
 *           --burbles 0..3)
 *
 * Nothing is sent unless FILE holds exactly "yes\n" (the user's answer to "Does this car run bootmod3?").
 * Every job reads the bootmod3 marker first: a plain 23 14 <addr> FF read of the four addresses, and only after a
 * refusal (bm3_fallthrough_nrc) the 2C define of F301, its read, and the 2C 03 clear right after. Flap and Active
 * Sound need a marker; maps and burbles need exactly one ROM row. Burbles are refused on MOST. An S55 DME is asked for
 * its marker another way (s55_marker), and gets its own flap format after an NRC 13.
 *
 * Results: OK rom=R map=N burbles=P | OK map=N verified | OK burbles=P verified | OK flap=M sent | OK sound=S sent |
 *          WARN text | REFUSED text | ERROR text | NOMARKER | UNSUPPORTED rom=?
 * BM3 is not made or supported by bootmod3. Request bytes: bm3_proto.c (MIT notices there). */
#define _POSIX_C_SOURCE 200809L
#include "bm3_proto.h"
#include "diag_link.h"
#include "worker_log.h"
#include "gauge_core.h"
#include "lang.h"
#include "hmi_trace_sink.h"

#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CONNECT_ATTEMPTS = 4, CONNECT_RETRY_MS = 500, REPLY_MS = 1600 };
enum { RES_OK = 0, RES_REFUSED = -2, RES_NOREPLY = -1 };

static struct diag_link dlink;
static unsigned last_nrc;

static void hex(const char *dir, const unsigned char *b, int n) {
    int i;
    fprintf(stderr, "S %s ", dir);
    for (i = 0; i < n; ++i) fprintf(stderr, "%02X", b[i]);
    fputc('\n', stderr);
}

/* The reply length, -2 negative (last_nrc), -1 no reply. */
static int ask(const unsigned char *req, size_t n, const unsigned char *prefix, unsigned pn, unsigned char *reply,
               unsigned cap) {
    int got;
    hex(">", req, (int)n);
    got = diag_link_request(&dlink, BM3_DME, req, (unsigned)n, prefix, pn, reply, cap, REPLY_MS, &last_nrc);
    if (got >= 0) hex("<", reply, got);
    else if (got == -2) fprintf(stderr, "S < NRC %02X\n", last_nrc);
    else fprintf(stderr, "S < none\n");
    return got == -2 ? -2 : got < 0 ? -1 : got;
}

static int result(const char *fmt, const char *a, unsigned v) {
    printf(fmt, a, v);
    putchar('\n');
    fflush(stdout);
    return 0;
}

/* A WARN / REFUSED / ERROR line the page shows: the word stays English (src/bm3.cpp reads it), the text after it is
 * in the driver's language (src/lang.h). */
static int said(const char *kind, const char *text, unsigned v) {
    printf("%s ", kind);
    printf(tr(text), v);
    putchar('\n');
    fflush(stdout);
    return 0;
}

static int confirmed(const char *path) {
    char buf[8] = {0};
    size_t n;
    FILE *f = path ? fopen(path, "rb") : 0;
    if (!f) return 0;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    return n == 4 && !memcmp(buf, "yes\n", 4);
}

/* Reads the marker. Returns 1 found (bytes in m), 0 none, -1 no reply, -2 refused with another NRC. */
static int read_marker(unsigned char *m) {
    unsigned char req[16], reply[512];
    static const unsigned char p63[] = {0x63}, p6c2[] = {0x6C, 0x02, 0xF3, 0x01}, p62[] = {0x62, 0xF3, 0x01},
                               p6c3[] = {0x6C, 0x03, 0xF3, 0x01};
    unsigned a;
    for (a = 0; a < 4 && diag_running; ++a) {
        int n = ask(req, bm3_req_plain_read(bm3_marker_addresses[a], req), p63, 1, reply, sizeof reply), off = 1;
        if (n == -2 && bm3_fallthrough_nrc(last_nrc)) {
            n = ask(req, bm3_req_define(bm3_marker_addresses[a], req), p6c2, 4, reply, sizeof reply);
            if (n >= 0) {
                int read = ask(req, bm3_req_read_f301(req), p62, 3, reply, sizeof reply);
                unsigned keep = last_nrc;
                int clear = ask(req, bm3_req_clear(req), p6c3, 4, (unsigned char[8]){0}, 8);
                if (clear == -1) return -1;
                last_nrc = keep;
                n = read;
                off = 3;
            }
        }
        if (n == -1) return -1;
        if (n == -2) {
            if (bm3_fallthrough_nrc(last_nrc)) continue;
            return -2;
        }
        if (n == off + BM3_MARKER_SIZE && bm3_has_marker(reply + off)) {
            memcpy(m, reply + off, BM3_MARKER_SIZE);
            return 1;
        }
    }
    return 0;
}

/* An S55 without a marker at the four addresses: as read_marker, and its software module in software. Only an S55
 * (22 F150 = 0F1EA0) or an N55 DME (0F1910: a general N55 id, first seen on an F87 M2 blank at all four addresses, 2026-12-18) is sent the routine; it
 * reports on the module and changes nothing. The N55's marker is "#4nn_N55_" (bm3_s55_has_marker, 2026-12-24). */
static int s55_marker(unsigned char *m, unsigned char software[BM3_SOFTWARE_SIZE]) {
    static const unsigned char engine[] = {0x22, 0xF1, 0x50}, s55[] = {0x62, 0xF1, 0x50, 0x0F, 0x1E, 0xA0},
                               n55[] = {0x62, 0xF1, 0x50, 0x0F, 0x19, 0x10},
                               list[] = {0x22, 0xF1, 0x01}, routine[] = {0x71, 0x01, 0x02, 0x05};
    unsigned char req[16], reply[512], modules[4][BM3_SOFTWARE_SIZE];
    int i, count, n = ask(engine, sizeof engine, s55, 3, reply, sizeof reply);
    if (n == -1) return -1;
    if (n < (int)sizeof s55 || (memcmp(reply, s55, sizeof s55) && memcmp(reply, n55, sizeof n55))) return 0;
    n = ask(list, sizeof list, (const unsigned char *)"\x62\xF1\x01", 3, reply, sizeof reply);
    if (n < 0) return n == -1 ? -1 : 0;
    count = bm3_s55_software(reply, (size_t)n, modules, 4);
    for (i = 0; i < count && diag_running; ++i) {
        n = ask(req, bm3_req_s55_marker(modules[i], req), routine, sizeof routine, reply, sizeof reply);
        if (n == -1) return -1;
        if (n == 5 + BM3_MARKER_SIZE && reply[4] == 0xFF && bm3_s55_has_marker(reply + 5)) {
            memcpy(m, reply + 5, BM3_MARKER_SIZE);
            memcpy(software, modules[i], BM3_SOFTWARE_SIZE);
            return 1;
        }
    }
    return 0;
}

/* A memory write: 1 acknowledged, -2 refused, -1 no reply. */
static int write_mem(int row, const unsigned char *req, size_t n) {
    unsigned char reply[64], ack[2];
    int got;
    ack[0] = bm3_write_ack(row);
    ack[1] = 0x3D;
    got = ask(req, n, ack, bm3_write_ack_size(row), reply, sizeof reply);
    return got >= 0 ? 1 : got;
}

/* Reads n bytes at the request's address into out: 1, or 0. */
static int read_mem(const unsigned char *req, size_t rn, unsigned char *out, unsigned n) {
    static const unsigned char p63[] = {0x63};
    unsigned char reply[64];
    int got = ask(req, rn, p63, 1, reply, sizeof reply);
    if (got != (int)n + 1) return 0;
    memcpy(out, reply + 1, n);
    return 1;
}

static int current_map(int row) {
    unsigned char req[16], v;
    return read_mem(req, bm3_req_map_read(row, req), &v, 1) && v <= 3 ? v + 1 : 0;
}

/* The burble preset now set (0..3), or -1 unknown. */
static int current_burbles(int row) {
    unsigned char req[16], on, t[BM3_BURBLE_TABLE], want[BM3_BURBLE_TABLE];
    unsigned p;
    if (!bm3_burbles_ok(row) || !read_mem(req, bm3_req_burble_enable_read(row, req), &on, 1)) return -1;
    if (!on) return 0;
    if (!read_mem(req, bm3_req_burble_timing_read(row, req), t, BM3_BURBLE_TABLE)) return -1;
    for (p = 1; p <= 3; ++p) {
        bm3_burble_table(row, p, want);
        if (!memcmp(t, want, sizeof t)) return (int)p;
    }
    return -1;
}

static int do_burbles(int row, unsigned preset) {
    unsigned char en[16], tm[BM3_MAX_REQUEST], req[16], on, t[BM3_BURBLE_TABLE], want[BM3_BURBLE_TABLE];
    size_t en_n = bm3_req_burble_enable(row, preset != 0, en), tm_n = bm3_req_burble_timing(row, preset, tm);
    int a, b;
    if (!en_n || !tm_n) return said("REFUSED", N_("Burbles are not known for this ROM"), 0);
    /* On: the timing table first, then enable. Off: disable first, then the table. */
    a = write_mem(row, preset ? tm : en, preset ? tm_n : en_n);
    b = a == 1 ? write_mem(row, preset ? en : tm, preset ? en_n : tm_n) : a;
    if (a == -2 || b == -2) return said("REFUSED", N_("Burbles refused by the DME (NRC %02X)"), last_nrc);
    if (a == -1 || b == -1) return said("WARN", N_("Burbles sent, no reply"), 0);
    bm3_burble_table(row, preset, want);
    if (read_mem(req, bm3_req_burble_timing_read(row, req), t, BM3_BURBLE_TABLE) && !memcmp(t, want, sizeof t) &&
        read_mem(req, bm3_req_burble_enable_read(row, req), &on, 1) && on == (preset != 0))
        return result("OK burbles=%s%u verified", "", preset);
    return said("WARN", N_("Burbles %u sent, the read-back did not match"), preset);
}

static int do_map(int row, unsigned slot) {
    unsigned char req[16];
    int w = write_mem(row, req, bm3_req_map(row, slot, req)), now;
    if (w == -2) return said("REFUSED", N_("Map change refused by the DME (NRC %02X)"), last_nrc);
    now = current_map(row);
    if (w == 1 && now == (int)slot) return result("OK map=%s%u verified", "", slot);
    if (now) {
        printf("WARN ");
        printf(tr("Map %u not confirmed, the DME reports map %d"), slot, now);
        putchar('\n');
        fflush(stdout);
        return 0;
    }
    return said("WARN", N_("Map %u not confirmed"), slot);
}

static int do_flap(unsigned mode) {
    unsigned char req[8], reply[32], ack[4] = {0x6F, 0x60, 0xFD, 0};
    size_t n = bm3_req_flap(mode, req);
    int got;
    ack[3] = req[3];
    got = ask(req, n, ack, 4, reply, sizeof reply);
    if (got == -2 && last_nrc == 0x13 && (n = bm3_req_flap_s55(mode, req)) != 0) got = ask(req, n, ack, 4, reply, sizeof reply);
    if (got >= 0) return result("OK flap=%s%u sent", "", mode);
    if (got == -2 && (last_nrc == 0x13 || last_nrc == 0x31))
        return said("REFUSED", N_("Flap not supported on this engine yet - send diagnostics"), 0);
    if (got == -2) return said("REFUSED", N_("Flap refused by the DME (NRC %02X)"), last_nrc);
    return said("WARN", N_("Flap sent, no reply"), 0);
}

static int do_sound(int on) {
    unsigned char req[8], reply[32];
    static const unsigned char ack[] = {0x6E, 0x5F, 0xFD};
    int got = ask(req, bm3_req_sound(on, req), ack, 3, reply, sizeof reply);
    if (got >= 0) return result("OK sound=%s%u sent", "", (unsigned)on);
    if (got == -2) return said("REFUSED", N_("Active Sound refused by the DME (NRC %02X)"), last_nrc);
    return said("WARN", N_("Active Sound sent, no reply"), 0);
}

static int connect_link(void) {
    unsigned i;
    for (i = 0; i < CONNECT_ATTEMPTS && diag_running; ++i) {
        if (i) poll(0, 0, CONNECT_RETRY_MS);
        if (diag_link_up(&dlink)) return 1;
    }
    return 0;
}

static int usage(void) {
    fputs("usage: bm3-qnx [--host H] [--port P] [--most] --confirmed FILE (--identify | --map 1..4 | --flap 0..2 |"
          " --sound 0|1 | --burbles 0..3) [--repeat, with --flap]\n", stderr);
    return 2;
}

int main(int argc, char **argv) {
    const char *host = 0, *file = 0, *job = 0;
    unsigned port = 6801, value = 0;
    int most = 0, repeat = 0, i, found, row, rc;
    unsigned char marker[BM3_MARKER_SIZE], software[BM3_SOFTWARE_SIZE];
    struct diag_link_cfg cfg;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    worker_log_open(ID6_DATA_ROOT "/BM3-log.txt", argc, argv);

    for (i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(a, "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(a, "--confirmed") && i + 1 < argc) file = argv[++i];
        else if (!strcmp(a, "--most")) most = 1;
        else if (!strcmp(a, "--repeat")) repeat = 1;
        else if (!job && !strcmp(a, "--identify")) job = a;
        else if (!job && i + 1 < argc &&
                 (!strcmp(a, "--map") || !strcmp(a, "--flap") || !strcmp(a, "--sound") || !strcmp(a, "--burbles"))) {
            char *end;
            job = a;
            value = (unsigned)strtoul(argv[++i], &end, 10);
            if (*end || !*argv[i]) return usage();
        } else return usage();
    }
    if (host && !*host) host = 0;   /* no saved gateway address: MOST only (diag_link) */
    if (!job || !port || port > 65535 || !file || (repeat && strcmp(job, "--flap"))) return usage();
    if ((!strcmp(job, "--map") && (value < 1 || value > 4)) || (!strcmp(job, "--flap") && value > 2) ||
        (!strcmp(job, "--sound") && value > 1) || (!strcmp(job, "--burbles") && value > 3))
        return usage();
    if (!confirmed(file)) return result("REFUSED Not confirmed%s", "", 0);
    if (most && !strcmp(job, "--burbles")) return said("REFUSED", N_("Burbles need the network connection"), 0);

    memset(&cfg, 0, sizeof cfg);
    cfg.host = host;
    cfg.port = port;
    cfg.transport = most ? DIAG_MOST : DIAG_AUTO;
    cfg.kind = DIAG_ONESHOT;
    cfg.dsi_name = "bm3";
    diag_link_signals();
    diag_link_init(&dlink, &cfg);
    if (!diag_link_reserve_oneshot(&dlink)) return said("ERROR", N_("Another app is using the diagnostics"), 0);
    if (!connect_link()) {
        diag_link_close(&dlink);
        return result("ERROR no reply%s", "", 0);
    }
    if (!strcmp(job, "--burbles") && diag_link_on_most(&dlink)) {
        diag_link_close(&dlink);
        return said("REFUSED", N_("Burbles need the network connection"), 0);
    }
    /* Full review S6: the page's 1 s repeat of a forced flap. This page found the marker for the first send
       seconds ago; the confirmed file is checked above. Only the flap goes out, no re-identification. */
    if (repeat) {
        rc = do_flap(value);
        diag_link_close(&dlink);
        return rc;
    }
    found = read_marker(marker);
    row = found == 1 ? bm3_match(marker) : -1;
    if (!found && (found = s55_marker(marker, software)) == 1) row = bm3_s55_match(marker, software);
    if (found == -1) rc = result("ERROR no reply%s", "", 0);
    else if (found == -2) rc = said("ERROR", N_("Marker read refused (NRC %02X)"), last_nrc);
    else if (!found) rc = result("NOMARKER%s", "", 0);
    else if (!strcmp(job, "--flap")) rc = do_flap(value);
    else if (!strcmp(job, "--sound")) rc = do_sound((int)value);
    else if (row < 0) {
        /* An N55 on software we have no row for: its map byte at the two known places goes to the log (reads only),
           so a diagnostics zip shows which row it is. */
        unsigned char req[16], reply[8];
        size_t n;
        int i;
        if (!strcmp(job, "--identify"))
            for (i = 0; (n = bm3_req_n55_probe(marker, i, req)) != 0 && diag_running; ++i)
                ask(req, n, (const unsigned char *)"\x63", 1, reply, sizeof reply);
        rc = result("UNSUPPORTED rom=?%s", "", 0);
    }
    else if (!strcmp(job, "--map")) rc = do_map(row, value);
    else if (!strcmp(job, "--burbles")) rc = do_burbles(row, value);
    else {
        int map = current_map(row), burbles = current_burbles(row);
        printf("OK rom=%s map=", bm3_rom(row));
        if (map) printf("%d", map); else putchar('?');
        printf(" burbles=");
        if (burbles >= 0) printf("%d\n", burbles); else puts("?");
        fflush(stdout);
        rc = 0;
    }
    diag_link_close(&dlink);
    return rc;
}
