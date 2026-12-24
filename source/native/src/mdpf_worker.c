/* mdpf-qnx: the MDPF worker (docs/superpowers/specs/2026-12-16-mdpf-design.md). One job per run; result lines on stdout
 * (read by src/mdpf.cpp); every request and reply goes to stderr (MDPF-log.txt) as "S ecu > hex" / "S ecu < hex".
 *
 *   mdpf-qnx [--host H] [--port P] [--most] (--status | --start | --cancel | --filter)
 *
 * --status only reads. --start makes the engine computer (DDE, 0x12) count a regeneration as due, the way BMW's own
 * tester does ("fuel since the last regeneration" = 200 l); it then does it on the drive. --filter tells it that a new
 * particulate filter is fitted. --cancel takes back our own --start, only before the regeneration runs: it writes back the
 * two figures --start saved in MDPF-cancel.txt. Each is sent once and never repeated, only to the DDEs in the table below, and only
 * right after every check was answered: a missing or odd answer means nothing is sent.
 *
 * Results: I dde <index|->, I family 7|8, then for --status
 *          V soot|ash (0.1 g), V temp (deg C), V dist (m since the last regeneration), V fuel (0.1 l), V run|due|lock|engine
 *          (1/0), V cancel (1 = --cancel can be used; also after --start), each "-" when the car gave no usable answer; last OK | OK start | OK cancel | OK filter | WARN text | REFUSED text |
 *          ERROR text. */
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
#include <unistd.h>

enum { DDE = 0x12, SCR = 0x0B, NO_SCR_DDE = 0x0F10A0 };
enum { CONNECT_ATTEMPTS = 4, CONNECT_RETRY_MS = 500, READ_MS = 800, WRITE_MS = 5000 };
enum { COMMAND = 100, BLOCK_MIN = 66, BLOCK_MAX = 120, FUEL_MIN = 5243 };   /* 10.0 l at 0.00190738 l */
enum { DUE_QFL = 20000 };   /* "fuel since the last regeneration" that makes one due: 200.00 l */
enum job { NONE, STATUS, START, CANCEL, FILTER };

static const struct { long index; int family; } kDdes[] = {
    {0x0F1740, 7}, {0x0F18A0, 7}, {0x0F1920, 7},                    /* d72n47a0 */
    {0x0F10A0, 7},                                                  /* d73n57a0 */
    {0x0F17B0, 7}, {0x0F17B4, 7}, {0x0F17B8, 7}, {0x0F17BC, 7}, {0x0F1EF0, 7},   /* d73n57e0 */
    {0x0F1F70, 7}, {0x0F1F80, 7}, {0x0F1F90, 7}, {0x0F1FA0, 7},     /* d75bx7a0, d70bx7a0 */
    {0x0F1FE8, 8}, {0x0F1FF0, 8}, {0x0F1FF4, 8}, {0x0F1FF8, 8},     /* d83bx7c0 */
    {0x0F2670, 8}, {0x0F2674, 8}, {0x0F2678, 8}, {0x0F267C, 8}};

static struct diag_link dlink;
static unsigned last_nrc;
static int slot_dead;

static void hex(unsigned ecu, const char *dir, const unsigned char *b, int n) {
    int i;
    fprintf(stderr, "S %02X %s ", ecu, dir);
    for (i = 0; i < n; ++i) fprintf(stderr, "%02X", b[i]);
    fputc('\n', stderr);
}

/* The reply's length (it starts with SID + 0x40 and the pn - 1 bytes after the SID), -2 refused (last_nrc), -1 no reply. */
static int ask(unsigned ecu, const unsigned char *req, unsigned n, unsigned pn, unsigned char *reply, unsigned cap, unsigned ms) {
    unsigned char ack[4];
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
    return ask(ecu, req, sizeof req, 3, reply, cap, READ_MS);
}

/* As ISTA reads a value some DDEs refuse as a plain 22: through the temporary slot F303 (working memory, no setting).
 * Its reply doesn't name the value, so after one that never came the slot is not used again. */
static int read_slot(unsigned did, unsigned size, unsigned char *reply, unsigned cap) {
    static const unsigned char clear[] = {0x2C, 0x03, 0xF3, 0x03};
    const unsigned char define[] = {0x2C, 0x01, 0xF3, 0x03, (unsigned char)(did >> 8), (unsigned char)did, 1, (unsigned char)size};
    int n;
    if (slot_dead) return -1;
    n = ask(DDE, clear, sizeof clear, 4, reply, cap, READ_MS);      /* an empty slot may refuse to be cleared */
    if (n != -1) n = ask(DDE, define, sizeof define, 4, reply, cap, READ_MS);
    if (n >= 0) n = read_did(DDE, 0xF303, reply, cap);
    if (n == -1) slot_dead = 1;
    return n;
}

/* A value of 1, 2 or 4 bytes; -1 when unknown (no reply, refused, another size, or FF FF = no value). */
static long value(unsigned did, unsigned size) {
    unsigned char r[64];
    unsigned long v = 0;
    unsigned i;
    int n = read_did(DDE, did, r, sizeof r);
    if (n == -2 && last_nrc == 0x31) n = read_slot(did, size, r, sizeof r);
    if (n != (int)(3 + size)) return -1;
    for (i = 0; i < size; ++i) v = v << 8 | r[3 + i];
    return (size == 2 && v == 0xFFFF) || v > 0x7FFFFFFFul ? -1 : (long)v;
}

/* 1 engine running, 0 off, -1 unknown. */
static int engine(void) {
    static const unsigned char rpm[] = {0x01, 0x0C};
    unsigned char r[16];
    return ask(DDE, rpm, 2, 2, r, sizeof r, READ_MS) != 4 ? -1 : (r[2] | r[3]) != 0;
}

/* A result line the page shows: the word stays English (src/mdpf.cpp reads it), the text is in the driver's language. */
static void said(const char *kind, const char *text, unsigned v) {
    printf("%s ", kind);
    printf(tr(text), v);
    putchar('\n');
}

static const char kNeedsParked[] = N_("Needs the car parked, engine off, ignition on. Nothing sent.");
static int parked_off(void) {
    static const unsigned char speed[] = {0x01, 0x0D};
    unsigned char r[16];
    return engine() == 0 && ask(DDE, speed, 2, 2, r, sizeof r, READ_MS) == 3 && r[2] == 0;
}

static int running(void) { const long v = value(0x467E, 4); return v < 0 ? -1 : (v & 2) != 0; }
static int due(void) { const long v = value(0x44BB, 1); return v < 0 ? -1 : v >= 4 && v <= 6; }
static int locked(void) { const long v = value(0x44C2, 1); return v < 0 ? -1 : v != 0; }

static void print_value(FILE *f, const char *before, const char *name, long v, double factor, double offset) {
    if (v < 0) fprintf(f, "%s%s -\n", before, name);
    else fprintf(f, "%s%s %ld\n", before, name, (long)(v * factor + offset + (v * factor + offset < 0 ? -.5 : .5)));
}

static void print_readings(FILE *f, const char *before) {
    print_value(f, before, "soot", value(0x44BE, 2), .1525902, 0);
    print_value(f, before, "ash", value(0x44BD, 2), .1525902, 0);
    print_value(f, before, "temp", value(0x44EF, 2), .03128099, -50);
    print_value(f, before, "dist", value(0x44BF, 4), 1, 0);
}

/* 0 no AdBlue on this car, 1 it has it or it can't be ruled out. The AdBlue unit must be silent (any answer, even a
 * refusal, means it is there), and the DDE's own counter "time AdBlue active" must be exactly 0. */
static int adblue(long index) {
    unsigned char r[64];
    if (read_did(SCR, 0xF150, r, sizeof r) != -1) return 1;
    return index != NO_SCR_DDE && value(0x4DFF, 2) != 0;
}

/* The old values and the DDE's whole block, added to a file that stays on the car. */
static int save_old(long index, const unsigned char *block, int n) {
    FILE *f = fopen(ID6_DATA_ROOT "/MDPF-saved.txt", "a");
    int i, ok;
    if (!f) return 0;
    fprintf(f, "=== %ld before a new filter was registered\ndde %06lX\n", (long)time(0), (unsigned long)index);
    print_readings(f, "");
    fputs("block ", f);
    for (i = 0; i < n; ++i) fprintf(f, "%02X", block[i]);
    fputc('\n', f);
    ok = !ferror(f) && fflush(f) == 0 && fsync(fileno(f)) == 0;
    return fclose(f) == 0 && ok;
}

/* What --start changes, as it was before: "fuel since the last regeneration" (QFL, 0.01 l) and "time left on the
 * regeneration request" (TLRG, 0.01 s); dist tells whether a regeneration has finished since. */
static const char kUndo[] = ID6_DATA_ROOT "/MDPF-cancel.txt";
struct undo { long dist, qfl; unsigned long tlrg; };

/* 1 when our request can still be taken back: saved for this engine computer, and none has finished since. */
static int undo_load(long index, struct undo *u) {
    FILE *f = fopen(kUndo, "r");
    unsigned long dde = 0;
    char end[4] = "";
    long dist;
    int n;
    if (!f) return 0;
    n = fscanf(f, "dde %6lx dist %10ld qfl %5ld tlrg %10lu %3s", &dde, &u->dist, &u->qfl, &u->tlrg, end);
    fclose(f);
    if (n != 5 || strcmp(end, "end") || (long)dde != index || u->dist < 0 || u->qfl < 0 || u->qfl >= DUE_QFL) return 0;
    dist = value(0x44BF, 4);
    if (dist >= 0 && dist < u->dist) remove(kUndo);
    return dist >= u->dist;
}

/* 1 saved, 2 an earlier request's figures kept (never 200 l as "old"), 0 no way back: the app then says so. */
static int undo_save(long index, const unsigned char *block, int n, int tlrg_at) {
    struct undo u;
    const long qfl = value(0x44BC, 2), dist = value(0x44BF, 4);
    const unsigned char *t = block + tlrg_at;
    FILE *f;
    int ok;
    if (qfl >= DUE_QFL && undo_load(index, &u)) return 2;
    remove(kUndo);
    if (qfl < 0 || qfl >= DUE_QFL || dist < 0 || n < BLOCK_MIN || !(f = fopen(kUndo, "w"))) return 0;
    fprintf(f, "dde %06lX dist %ld qfl %ld tlrg %lu end\n", (unsigned long)index, dist, qfl,
            (unsigned long)t[0] << 24 | (unsigned long)t[1] << 16 | (unsigned long)t[2] << 8 | t[3]);
    ok = !ferror(f) && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) == 0 && ok) return 1;
    remove(kUndo);
    return 0;
}

static void start(long index, int family) {
    unsigned char r[512], req[BLOCK_MAX] = {0x2E, 0x5F, 0xB4, 0x04, 0x06, 0x05};
    const int at = family == 8 ? 46 : 48;       /* where "fuel since the last regeneration" sits, 0.01 l */
    const long fuel = value(0x4458, 2);
    int n = COMMAND, got, state, undo;
    if (fuel < 0) { said("REFUSED", N_("The fuel level could not be read. Nothing sent."), 0); return; }
    if (fuel < FUEL_MIN) { said("REFUSED", N_("Not enough fuel: it needs at least 10 litres. Nothing sent."), 0); return; }
    state = locked();
    if (state) { said("REFUSED", state < 0 ? N_("The regeneration lock could not be read. Nothing sent.") :
                      N_("The car has put a lock on regeneration. Read the fault codes first. Nothing sent."), 0); return; }
    state = running();
    if (state) { said("REFUSED", state < 0 ? N_("The regeneration state could not be read. Nothing sent.") :
                      N_("It is already regenerating. Keep driving."), 0); return; }
    state = due();
    if (state) { said("REFUSED", state < 0 ? N_("The regeneration state could not be read. Nothing sent.") :
                      N_("A regeneration is already due. Keep driving, the car starts it itself."), 0); return; }
    got = read_did(DDE, 0x5FB4, r, sizeof r);
    if (family == 8) {
        if (got < BLOCK_MIN || got > BLOCK_MAX) { said("REFUSED", N_("The filter's data could not be read. Nothing sent."), 0); return; }
        n = got;
        memcpy(req + 3, r + 3, (size_t)(n - 3));
        memset(req + 62, 0, 4);                 /* as BMW's own job does */
    }
    req[at] = DUE_QFL >> 8;
    req[at + 1] = DUE_QFL & 0xFF;
    undo = undo_save(index, r, got, family == 8 ? 14 : 15);
    state = engine();
    if (state != 1 || !diag_running) {
        if (undo == 1) remove(kUndo);   /* nothing goes out: nothing to cancel */
        if (state != 1) said("REFUSED", state < 0 ? N_("The engine speed could not be read. Nothing sent.") :
                             N_("Start the engine first. Nothing sent."), 0);
        return;
    }
    got = ask(DDE, req, (unsigned)n, 3, r, sizeof r, WRITE_MS);
    if (got == -2) {
        said("REFUSED", N_("The car refused (NRC %02X). Switch the ignition off and on, then try once more."), last_nrc);
        if (undo == 1) remove(kUndo);
        return;
    }
    if (got < 0 && ((got = read_did(DDE, 0x5FB4, r, sizeof r)) < at + 2 || r[at] != 0x4E || r[at + 1] != 0x20)) {
        said("WARN", N_("Not confirmed: the car gave no answer. Drive for 10 minutes and look again before another try."), 0);
        return;
    }
    printf("V cancel %d\nOK start\n", undo != 0);
}

static void put32(unsigned char *p, unsigned long v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}

/* Puts the two saved figures back: DDE7 one request each, DDE8 its whole block, as BMW's own job writes them. */
static void cancel(long index, int family) {
    unsigned char r[512], req[2][BLOCK_MAX] = {{0x2E, 0x5F, 0xB4, 0x04, 0x06, 0x05}, {0x2E, 0x5F, 0xB4, 0x04, 0x06, 0x07}};
    const int at = family == 8 ? 46 : 48;
    struct undo u;
    int i, n = COMMAND, got, state;
    if (!undo_load(index, &u)) { said("REFUSED", N_("There is no request from this app to cancel. Nothing sent."), 0); return; }
    if (family == 8) {
        n = read_did(DDE, 0x5FB4, r, sizeof r);
        if (n < BLOCK_MIN || n > BLOCK_MAX) { said("REFUSED", N_("The filter's data could not be read. Nothing sent."), 0); return; }
        memcpy(req[0] + 3, r + 3, (size_t)(n - 3));
        memset(req[0] + 62, 0, 4);
    }
    req[0][at] = (unsigned char)(u.qfl >> 8);
    req[0][at + 1] = (unsigned char)u.qfl;
    if (family == 8) put32(req[0] + 14, u.tlrg); else put32(req[1] + 16, u.tlrg);
    state = running();                          /* the last thing checked before it goes out */
    if (state < 0) { said("REFUSED", N_("The regeneration state could not be read. Nothing sent."), 0); return; }
    if (state) {
        remove(kUndo);
        said("REFUSED", N_("Too late: it is running. It can only be cancelled before it starts."), 0);
        return;
    }
    for (i = 0; i < (family == 8 ? 1 : 2); ++i) {
        if (!diag_running) return;
        got = ask(DDE, req[i], (unsigned)n, 3, r, sizeof r, WRITE_MS);
        if (got == -2) { said("WARN", N_("Not cancelled: the car refused (NRC %02X). If it starts, you can park and switch off."), last_nrc); return; }
        if (got < 0) { said("WARN", N_("Not confirmed: the car gave no answer. Read again, then try once more."), 0); return; }
    }
    for (i = 0; i < 4 && diag_running; ++i) {   /* the car decides: only its own flag counts as cancelled */
        struct timespec d = {1, 0};
        long qfl;
        nanosleep(&d, 0);
        qfl = value(0x44BC, 2);
        if (due() == 0 && running() == 0 && qfl >= 0 && qfl < DUE_QFL) { remove(kUndo); puts("OK cancel"); return; }
    }
    said("WARN", N_("The car still has the regeneration as due. If it starts, you can park and switch off."), 0);
}

static void new_filter(long index, int family) {
    static const unsigned char dde7[] = {0x2E, 0x5F, 0xB4, 0x04, 0x03}, dde8[] = {0x31, 0x01, 0xF5, 0x71, 0x03};
    unsigned char r[512], req[COMMAND] = {0};
    int got;
    memcpy(req, family == 8 ? dde8 : dde7, sizeof dde7);
    if (!parked_off()) { said("REFUSED", kNeedsParked, 0); return; }
    if (adblue(index)) { said("REFUSED", N_("AdBlue car, or it could not be ruled out: needs BMW's own tester. Nothing sent."), 0); return; }
    got = read_did(DDE, 0x5FB4, r, sizeof r);
    if (got < BLOCK_MIN || !save_old(index, r, got)) { said("REFUSED", N_("The old values could not be read and saved. Nothing sent."), 0); return; }
    if (!parked_off()) { said("REFUSED", kNeedsParked, 0); return; }   /* again, as the last thing before it goes out */
    if (!diag_running) return;
    got = ask(DDE, req, sizeof req, family == 8 ? 4 : 3, r, sizeof r, WRITE_MS);
    if (got == -2) said("REFUSED", N_("The car refused (NRC %02X). Not changed."), last_nrc);
    else if (got < 0) said("WARN", N_("Not confirmed: the car gave no answer. Read again and compare the ash before another try."), 0);
    else { remove(kUndo); puts("OK filter"); }
}

static void run(enum job job) {
    unsigned char r[16];
    const int n = read_did(DDE, 0xF150, r, sizeof r);
    const long index = n == 6 ? (long)r[3] << 16 | (long)r[4] << 8 | r[5] : 0;
    int family = 0;
    struct undo u;
    unsigned i;
    int state;
    if (n == -1) { puts("ERROR no reply"); return; }
    for (i = 0; i < sizeof kDdes / sizeof kDdes[0]; ++i) if (kDdes[i].index == index) family = kDdes[i].family;
    if (index) printf("I dde %06lX\n", index); else puts("I dde -");
    if (!family) { said("REFUSED", N_("This engine is not supported: diesels with DDE 7 or DDE 8 only. Nothing is sent."), 0); return; }
    printf("I family %d\n", family);
    if (job == START) { start(index, family); return; }
    if (job == CANCEL) { cancel(index, family); return; }
    if (job == FILTER) { new_filter(index, family); return; }
    print_readings(stdout, "V ");
    print_value(stdout, "V ", "fuel", value(0x4458, 2), .0190738, 0);
    state = running();
    if (state == 1) remove(kUndo);              /* it has started: too late to cancel */
    print_value(stdout, "V ", "run", state, 1, 0);
    print_value(stdout, "V ", "due", due(), 1, 0);
    print_value(stdout, "V ", "lock", locked(), 1, 0);
    print_value(stdout, "V ", "engine", engine(), 1, 0);
    printf("V cancel %d\nOK\n", state == 0 && undo_load(index, &u));
}

static int usage(void) {
    fputs("usage: mdpf-qnx [--host H] [--port P] [--most] (--status | --start | --cancel | --filter)\n", stderr);
    return 2;
}

int main(int argc, char **argv) {
    const char *host = 0;
    unsigned port = 6801;
    int most = 0, i, up = 0;
    enum job job = NONE;
    struct diag_link_cfg cfg;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    worker_log_open(ID6_DATA_ROOT "/MDPF-log.txt", argc, argv);
    for (i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(a, "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(a, "--most")) most = 1;
        else if (job == NONE && !strcmp(a, "--status")) job = STATUS;
        else if (job == NONE && !strcmp(a, "--start")) job = START;
        else if (job == NONE && !strcmp(a, "--cancel")) job = CANCEL;
        else if (job == NONE && !strcmp(a, "--filter")) job = FILTER;
        else return usage();
    }
    if (job == NONE || !port || port > 65535) return usage();
    if (host && !*host) host = 0;   /* no saved gateway address: MOST only (diag_link) */

    memset(&cfg, 0, sizeof cfg);
    cfg.host = host;
    cfg.port = port;
    cfg.transport = most ? DIAG_MOST : DIAG_AUTO;
    cfg.kind = DIAG_ONESHOT;
    cfg.dsi_name = "id6mdpf";
    cfg.any_ecu = 1;
    diag_link_signals();
    diag_link_init(&dlink, &cfg);
    if (!diag_link_reserve_oneshot(&dlink)) return said("ERROR", N_("Another app is using the diagnostics"), 0), 0;
    for (i = 0; i < CONNECT_ATTEMPTS && diag_running && !up; ++i) {
        if (i) { struct timespec d = {0, CONNECT_RETRY_MS * 1000000L}; nanosleep(&d, 0); }
        up = diag_link_up(&dlink);
    }
    if (up) run(job);
    else puts("ERROR no reply");
    fflush(stdout);
    diag_link_close(&dlink);
    return 0;
}
