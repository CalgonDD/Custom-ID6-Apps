/* mservice-qnx: the MService worker (owner-approved design MSERVICE_DESIGN_v2_2026-12-08.md, spec
 * MSERVICE_APP_HANDOFF.md). All file, diagnostic and MOST work of the MService app runs here, never in iDrive.
 *
 *   mservice-qnx --list              read the history, recover an unfinished job, save the first-open copy
 *   mservice-qnx --km                one MOST Get of 05.00.CA0 (bytes 1-3 big-endian = odometer km)
 *   mservice-qnx --write HEX         new entry at the top: copy, ERASE, ADD(new), ADD(each old entry), check
 *   mservice-qnx --delete N HEX      remove entry N (0 = top) if MService added it: copy, ERASE, re-add the rest
 *   mservice-qnx --restore NAME      put a saved copy back (entries not added in MService are always kept)
 *   test only: --host H --port P (default 160.48.199.99 6801, the head unit's own diagnostic server)
 *
 * The requests go to ECU 0x63 over HSFZ (tester F4), car-proven 2026-12-08 (MService chat, results/car_write_*):
 *   ADD   31 01 A0 81 + record  ->  71 01 A0 81 00, record appended to the file
 *   ERASE 31 01 A0 80           ->  71 01 A0 80 00, file emptied
 * After every request the file is read back until it is exactly what that request should make it (5 s). The
 * shared diagnostics lease is held for the whole sequence. Any failure after the file changed puts the old history
 * back; if that fails too, the job marker stays and page 1 asks for Restore.
 *
 * Output (one line each, read by src/mservice.cpp):
 *   F ok N | F missing | F bad K | F unreadable    the history file (K = first unreadable entry, 1-based)
 *   R M HEX                                        an entry, top first; M = 1 if added in MService
 *   C EPOCH WHY COUNT NAME                         a saved copy, newest first (WHY f first open, w write, d delete,
 *                                                  r restore)
 *   J ok | J undone | J restore NAME | J running   an unfinished job found by --list
 *   S TEXT                                         a step of a write, delete or restore
 *   K KM | K none | K error TEXT                   --km
 *   E TEXT                                         an error
 *   X unchanged | X restored | X needs-restore NAME  after a failed write, delete or restore
 *   OK                                             the write, delete or restore is done and checked
 *   DONE                                           always last
 * Everything is also logged to MService-log.txt (requests, replies, file contents) for the diagnostics pull. */
#define _POSIX_C_SOURCE 200809L
#include "sh_request.h"
#include "diagnostic_lease.h"
#include "diag_link.h"
#include "cbs.h"
#include "lang.h"
#include "hmi_trace_sink.h"
#include "most/dsi_abi.h"
#include "most/dsi_client.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef MS_HISTORY_FILE
#define MS_HISTORY_FILE "/fs/sda1/opt/sys/servicehistory.bin"
#endif
#ifndef MS_DATA_DIR   /* outside the plugin folder, so a reinstall never touches it */
#define MS_DATA_DIR "/var/opt/hmi/data/ID5/MServiceData"
#endif
#ifndef MS_LOG_FILE
#define MS_LOG_FILE "/var/opt/hmi/data/ID5/MService-log.txt"
#endif
#ifndef MS_FILE_WAIT_MS
#define MS_FILE_WAIT_MS 5000
#endif

enum { TESTER = 0xF4, CONNECT_MS = 1500, REPLY_MS = 3000, PENDING_MS = 10000, LEASE_WAIT_MS = 3000,
       MAX_FILE = 4096, MAX_ENTRIES = 64, MAX_COPIES = 400, LOG_MAX = 256 * 1024, JOB_PORT = 42897,
       VEHICLE_KEY = 0x0500, FKT_KM = 0xCA0 };

/* ---- small helpers ---------------------------------------------------------------------------------- */

static uint64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void nap(unsigned ms) { poll(0, 0, (int)ms); }

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

/* A line the driver reads (E, S, K error): kind, then fmt in the chosen language (src/lang.h). */
static void say(const char *kind, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(const char *kind, const char *fmt, ...)
{
    va_list ap;
    fputs(kind, stdout);
    va_start(ap, fmt);
    vprintf(tr(fmt), ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

static FILE *g_log;

static void log_open(const char *job)
{
    struct stat st;
    char stamp[32];
    time_t now = time(0);
    struct tm utc;
    if (stat(MS_LOG_FILE, &st) == 0 && st.st_size > LOG_MAX) rename(MS_LOG_FILE, MS_LOG_FILE ".previous");
    g_log = fopen(MS_LOG_FILE, "a");
    gmtime_r(&now, &utc);
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &utc);
    if (g_log) fprintf(g_log, "\n== %s UTC pid %ld: %s\n", stamp, (long)getpid(), job);
}

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    fprintf(g_log, "%lu ", (unsigned long)(mono_ms() % 100000000u));
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

static void log_hex(const char *tag, const unsigned char *p, size_t n)
{
    size_t i;
    if (!g_log) return;
    fprintf(g_log, "%lu %s (%lu bytes):", (unsigned long)(mono_ms() % 100000000u), tag, (unsigned long)n);
    for (i = 0; i < n; ++i) fprintf(g_log, " %02X", p[i]);
    fputc('\n', g_log);
    fflush(g_log);
}

static void hex_text(const unsigned char *p, size_t n, char *text)
{
    static const char digits[] = "0123456789ABCDEF";
    size_t i;
    for (i = 0; i < n; ++i) { text[2 * i] = digits[p[i] >> 4]; text[2 * i + 1] = digits[p[i] & 15]; }
    text[2 * n] = 0;
}

static int hex_value(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 :
                                    c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

static size_t parse_hex(const char *s, unsigned char *b, size_t cap)
{
    size_t n = 0;
    while (s[0] && s[1]) {
        int hi = hex_value(s[0]), lo = hex_value(s[1]);
        if (hi < 0 || lo < 0 || n == cap) return 0;
        b[n++] = (unsigned char)(hi << 4 | lo);
        s += 2;
    }
    return *s ? 0 : n;
}

/* ---- the history: a list of records --------------------------------------------------------------- */

typedef struct { unsigned char b[MAX_FILE]; size_t n; int ok, missing; } blob;
typedef struct { size_t at[MAX_ENTRIES], len[MAX_ENTRIES]; unsigned n; int bad; } entries;   /* bad: 1-based */

static blob read_blob(const char *path)
{
    blob f;
    FILE *fp = fopen(path, "rb");
    memset(&f, 0, sizeof f);
    if (!fp) { f.ok = f.missing = errno == ENOENT; return f; }   /* a missing file counts as empty */
    f.n = fread(f.b, 1, sizeof f.b, fp);
    f.ok = !ferror(fp) && f.n < sizeof f.b;
    fclose(fp);
    return f;
}

static entries split(const blob *f)
{
    entries e;
    size_t at = 0;
    memset(&e, 0, sizeof e);
    while (at < f->n) {
        sh_entry one;
        size_t used = sh_parse_record(f->b + at, f->n - at, &one);
        if (!used || e.n == MAX_ENTRIES) { e.bad = (int)e.n + 1; return e; }
        e.at[e.n] = at;
        e.len[e.n++] = used;
        at += used;
    }
    return e;
}

static int same_record(const blob *a, const entries *ea, unsigned i, const blob *b, const entries *eb, unsigned j)
{
    return ea->len[i] == eb->len[j] && !memcmp(a->b + ea->at[i], b->b + eb->at[j], ea->len[i]);
}

/* Which entries of the history MService added: entry i is "mine" if, counting identical entries from the top,
 * its number is below how often MService wrote that exact record (written.bin). */
static void mine_flags(const blob *h, const entries *eh, const blob *w, const entries *ew, int *mine)
{
    unsigned i, j, k;
    for (i = 0; i < eh->n; ++i) {
        unsigned before = 0, written = 0;
        for (k = 0; k < i; ++k) if (same_record(h, eh, k, h, eh, i)) ++before;
        for (j = 0; j < ew->n; ++j) if (same_record(w, ew, j, h, eh, i)) ++written;
        mine[i] = before < written;
    }
}

static int write_whole(const char *path, const unsigned char *b, size_t n)
{
    char tmp[256];
    FILE *fp;
    snprintf(tmp, sizeof tmp, "%s.new", path);
    fp = fopen(tmp, "wb");
    if (!fp) return 0;
    if ((n && fwrite(b, 1, n, fp) != n) || fflush(fp) || fsync(fileno(fp)) || fclose(fp)) { remove(tmp); return 0; }
    return rename(tmp, path) == 0;
}

static int append_written(const unsigned char *rec, size_t n)
{
    blob w = read_blob(MS_DATA_DIR "/written.bin");
    if (!w.ok || w.n + n >= sizeof w.b) return 0;
    memcpy(w.b + w.n, rec, n);
    return write_whole(MS_DATA_DIR "/written.bin", w.b, w.n + n);
}

/* ---- saved copies: c<epoch>-<why>-<count>[a-z].bin (short: the car's file systems limit names) ---------- */

typedef struct { long epoch; char why; unsigned count; char name[40]; } copy_info;

static int copy_name_ok(const char *name, copy_info *c)
{
    long epoch;
    char why, tail[16];
    unsigned count;
    if (name[0] != 'c' || sscanf(name, "c%ld-%c-%u%15s", &epoch, &why, &count, tail) != 4) return 0;
    if (!strchr("fwdr", why) || strlen(name) >= sizeof c->name) return 0;
    if (strcmp(tail, ".bin") && !(tail[0] >= 'a' && tail[0] <= 'z' && !strcmp(tail + 1, ".bin"))) return 0;
    c->epoch = epoch; c->why = why; c->count = count;
    strcpy(c->name, name);
    return 1;
}

static int copy_newer(const void *a, const void *b)
{
    const copy_info *x = a, *y = b;
    if (x->epoch != y->epoch) return x->epoch > y->epoch ? -1 : 1;
    return strcmp(y->name, x->name);
}

static unsigned list_copies(copy_info *c, unsigned cap)
{
    DIR *d = opendir(MS_DATA_DIR);
    struct dirent *e;
    unsigned n = 0;
    if (!d) return 0;
    while ((e = readdir(d)) != NULL && n < cap)
        if (copy_name_ok(e->d_name, &c[n])) ++n;
    closedir(d);
    qsort(c, n, sizeof c[0], copy_newer);
    return n;
}

/* Saves the history as it is now. name gets the copy's file name. */
static int save_copy(const blob *h, unsigned count, char why, char *name, size_t cap)
{
    char path[256];
    struct stat st;
    long now = (long)time(0);
    int k;
    mkdir(MS_DATA_DIR, 0755);
    for (k = 0; k <= 26; ++k) {
        if (k) snprintf(name, cap, "c%ld-%c-%u%c.bin", now, why, count, 'a' + k - 1);
        else snprintf(name, cap, "c%ld-%c-%u.bin", now, why, count);
        snprintf(path, sizeof path, "%s/%s", MS_DATA_DIR, name);
        if (stat(path, &st) != 0) break;
    }
    if (k > 26 || !write_whole(path, h->b, h->n)) { logf_("copy %s NOT saved", name); return 0; }
    logf_("copy saved %s (%lu bytes)", name, (unsigned long)h->n);
    return 1;
}

/* ---- the job lock and marker ---------------------------------------------------------------------------- */

static int g_job_lock = -1;

/* One MService job at a time, whichever plugin instance started it: a loopback port only one process can hold. */
static int take_job_lock(void)
{
    struct sockaddr_in a;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 0;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(JOB_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0) { close(fd); return 0; }
    g_job_lock = fd;
    return 1;
}

#define MARKER MS_DATA_DIR "/job.txt"

/* The marker says what the history must become, so a job cut off by an iDrive restart or ignition off is found
 * by the next --list: copy NAME, expect HEX, add HEX (the new entry of a write, or -). */
static int write_marker(const char *copy, const blob *expect, const unsigned char *add, size_t add_n)
{
    static char text[3 * MAX_FILE + 512];
    char *p = text;
    p += sprintf(p, "copy %s\nexpect ", copy);
    hex_text(expect->b, expect->n, p);
    p += strlen(p);
    p += sprintf(p, "\nadd ");
    if (add_n) { hex_text(add, add_n, p); p += strlen(p); } else *p++ = '-';
    *p++ = '\n';
    return write_whole(MARKER, (const unsigned char *)text, (size_t)(p - text));
}

typedef struct { char copy[40]; blob expect; unsigned char add[MAX_FILE]; size_t add_n; int present; } marker;

static marker read_marker(void)
{
    static char line[3 * MAX_FILE + 64];
    marker m;
    FILE *fp = fopen(MARKER, "r");
    memset(&m, 0, sizeof m);
    if (!fp) return m;
    m.present = 1;
    m.expect.ok = 0;
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "copy ", 5)) snprintf(m.copy, sizeof m.copy, "%.39s", line + 5);
        else if (!strncmp(line, "expect ", 7)) {
            m.expect.n = line[7] ? parse_hex(line + 7, m.expect.b, sizeof m.expect.b) : 0;
            m.expect.ok = !line[7] || m.expect.n > 0;
        } else if (!strncmp(line, "add ", 4) && strcmp(line + 4, "-")) m.add_n = parse_hex(line + 4, m.add, sizeof m.add);
    }
    fclose(fp);
    return m;
}

static int same_blob(const blob *a, const blob *b) { return a->ok && b->ok && a->n == b->n && !memcmp(a->b, b->b, a->n); }

/* ---- HSFZ to ECU 0x63 (the car-proven exchange of mservice_cartest.c: its own framing, because a request is up
 * to 127 bytes and diag_hsfz_exchange's buffer is 48) ------------------------------------------------------ */

static const char *g_host = "160.48.199.99";
static unsigned g_port = 6801;
static int g_hu = -1, g_lease = -1;

static int ready(int fd, short events, uint64_t deadline)
{
    for (;;) {
        struct pollfd p;
        uint64_t now = mono_ms();
        int rc;
        if (now >= deadline) return 0;
        p.fd = fd; p.events = events; p.revents = 0;
        rc = poll(&p, 1, (int)(deadline - now));
        if (rc < 0 && errno == EINTR) continue;
        return rc > 0 && (p.revents & events);
    }
}

static int transfer(int fd, unsigned char *buf, size_t n, int sending, uint64_t deadline)
{
    while (n) {
        ssize_t k;
        if (!ready(fd, sending ? POLLOUT : POLLIN, deadline)) return 0;
        k = sending ? send(fd, buf, n, 0) : recv(fd, buf, n, 0);
        if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (k <= 0) return 0;
        buf += k; n -= (size_t)k;
    }
    return 1;
}

static int connect_hu(void)
{
    struct sockaddr_in a;
    int fd, error = 0, no_delay = 1;
    socklen_t len = sizeof error;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)g_port);
    if (inet_pton(AF_INET, g_host, &a.sin_addr) != 1) return -1;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof no_delay);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) { close(fd); return -1; }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    if (!ready(fd, POLLOUT, mono_ms() + CONNECT_MS) || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) || error) {
        close(fd);
        return -1;
    }
    return fd;
}

/* One request. Returns the reply length, -2 for a negative reply (*nrc set), -1 for no answer. */
static int exchange(const unsigned char *uds, size_t n, unsigned char *reply, size_t cap, unsigned *nrc)
{
    unsigned char frame[8 + 4 + MAX_FILE], header[6], body[4096];
    uint64_t deadline = mono_ms() + REPLY_MS;
    uint32_t length = (uint32_t)n + 2;
    if (n > 4 + MAX_FILE) return -1;
    frame[0] = (unsigned char)(length >> 24); frame[1] = (unsigned char)(length >> 16);
    frame[2] = (unsigned char)(length >> 8);  frame[3] = (unsigned char)length;
    frame[4] = 0; frame[5] = 1; frame[6] = TESTER; frame[7] = SH_ECU;
    memcpy(frame + 8, uds, n);
    *nrc = 0;
    if (!transfer(g_hu, frame, 8 + n, 1, deadline)) return -1;
    for (;;) {
        uint32_t len;
        unsigned ctrl;
        if (!transfer(g_hu, header, 6, 0, deadline)) return -1;
        len = ((uint32_t)header[0] << 24) | ((uint32_t)header[1] << 16) | ((uint32_t)header[2] << 8) | header[3];
        ctrl = ((unsigned)header[4] << 8) | header[5];
        if (len > sizeof body || !transfer(g_hu, body, len, 0, deadline)) return -1;
        if (ctrl == 0x12) {                                   /* alive check */
            unsigned char alive[8] = {0, 0, 0, 2, 0, 0x13, 0, TESTER};
            if (!transfer(g_hu, alive, 8, 1, deadline)) return -1;
            continue;
        }
        if (ctrl != 1 || len < 3 || body[0] != SH_ECU || body[1] != TESTER) continue;   /* acks, other ECUs */
        if (len == 5 && body[2] == 0x7F && body[3] == uds[0]) {
            if (body[4] == 0x78) { logf_("response pending"); deadline = mono_ms() + PENDING_MS; continue; }
            *nrc = body[4];
            return -2;
        }
        if (len - 2 > cap) return -1;
        memcpy(reply, body + 2, len - 2);
        return (int)(len - 2);
    }
}

static int take_lease(void)
{
    uint64_t until = mono_ms() + LEASE_WAIT_MS;
    for (;;) {
        int lock = reserve_gateway();
        if (lock >= 0 || errno != EADDRINUSE || mono_ms() >= until) return lock;
        nap(50);
    }
}

/* Waits for the history file to be exactly want. */
static int wait_file(const blob *want)
{
    uint64_t until = mono_ms() + MS_FILE_WAIT_MS;
    for (;;) {
        blob f = read_blob(MS_HISTORY_FILE);
        if (same_blob(&f, want)) return 1;
        if (mono_ms() >= until) { log_hex("file is now", f.b, f.n); return 0; }
        nap(100);
    }
}

/* Sends one request (ERASE when rec is NULL, else ADD rec) and waits for the file to become want. */
static int step(const unsigned char *rec, size_t n, const blob *want, const char *what)
{
    unsigned char req[4 + MAX_FILE], reply[64];
    unsigned nrc;
    int got;
    req[0] = 0x31; req[1] = 0x01; req[2] = 0xA0; req[3] = rec ? 0x81 : 0x80;
    if (rec) memcpy(req + 4, rec, n); else n = 0;
    if (g_hu < 0 && (g_hu = connect_hu()) < 0) {
        logf_("%s: cannot connect to %s:%u, not sent", what, g_host, g_port);
        say("E ", N_("cannot reach the head unit's diagnostic server"));
        return 0;
    }
    log_hex(what, req, 4 + n);
    got = exchange(req, 4 + n, reply, sizeof reply, &nrc);
    if (got == -2) { logf_("%s: refused, NRC %02X", what, nrc); say("E ", N_("%s refused (%02X)"), what, nrc); return 0; }
    if (got < 0) { logf_("%s: no answer", what); say("E ", N_("no answer to %s"), what); return 0; }
    log_hex("reply", reply, (size_t)got);
    if (got < 4 || reply[0] != 0x71 || reply[1] != 0x01 || reply[2] != 0xA0 || reply[3] != req[3]) {
        say("E ", N_("unexpected answer to %s"), what);
        return 0;
    }
    if (got >= 5 && reply[4] != 0x00) logf_("%s: status byte %02X", what, reply[4]);
    if (!wait_file(want)) { say("E ", N_("the history did not change as expected after %s"), what); return 0; }
    return 1;
}

/* Makes the file exactly target (records in target_e order), from what it is now. Erases only if not empty. */
static int rewrite(const blob *target, const entries *te, const char *label)
{
    blob now = read_blob(MS_HISTORY_FILE), want;
    unsigned i;
    char what[48];
    memset(&want, 0, sizeof want);
    want.ok = 1;
    if (!now.ok) { say("E ", N_("cannot read the history file")); return 0; }
    if (now.n) {
        say("S ", N_("%s: erasing the history"), tr(label));
        if (!step(NULL, 0, &want, "ERASE")) return 0;
    }
    for (i = 0; i < te->n; ++i) {
        memcpy(want.b + want.n, target->b + te->at[i], te->len[i]);
        want.n += te->len[i];
        snprintf(what, sizeof what, "ADD entry %u of %u", i + 1, te->n);
        say("S ", N_("%s: writing entry %u of %u"), tr(label), i + 1, te->n);
        if (!step(target->b + te->at[i], te->len[i], &want, what)) return 0;
    }
    return 1;
}

/* ---- list ------------------------------------------------------------------------------------------- */

static void print_history(void)
{
    blob h = read_blob(MS_HISTORY_FILE), w = read_blob(MS_DATA_DIR "/written.bin");
    entries eh, ew;
    int mine[MAX_ENTRIES];
    unsigned i;
    char hex[2 * MAX_FILE + 1];
    static copy_info copies[MAX_COPIES];
    unsigned nc;
    if (!h.ok) { out("F unreadable"); logf_("history unreadable"); }
    else {
        eh = split(&h);
        ew = split(&w);
        if (ew.bad) { ew.n = ew.bad - 1; logf_("written.bin: unreadable from entry %d", ew.bad); }
        log_hex("history", h.b, h.n);
        if (eh.bad) out("F bad %d", eh.bad);
        else if (h.missing) out("F missing");
        else out("F ok %u", eh.n);
        mine_flags(&h, &eh, &w, &ew, mine);
        for (i = 0; i < eh.n; ++i) {
            hex_text(h.b + eh.at[i], eh.len[i], hex);
            out("R %d %s", mine[i], hex);
        }
    }
    nc = list_copies(copies, sizeof copies / sizeof copies[0]);
    for (i = 0; i < nc && i < 60; ++i)   /* the newest 60 are offered; older ones stay on the head unit */
        out("C %ld %c %u %s", copies[i].epoch, copies[i].why, copies[i].count, copies[i].name);
}

/* A job marker left by a job that was cut off: finish its bookkeeping or say Restore is needed. */
static void recover_marker(void)
{
    marker m = read_marker();
    blob h, c;
    char path[256];
    if (!m.present) return;
    h = read_blob(MS_HISTORY_FILE);
    snprintf(path, sizeof path, "%s/%s", MS_DATA_DIR, m.copy);
    c = read_blob(path);
    logf_("unfinished job found (copy %s)", m.copy);
    if (m.expect.ok && same_blob(&h, &m.expect)) {
        if (m.add_n) append_written(m.add, m.add_n);
        remove(MARKER);
        out("J ok");
    } else if (c.ok && !c.missing && same_blob(&h, &c)) {
        remove(MARKER);
        out("J undone");
    } else {
        out("J restore %s", m.copy);
    }
}

static int do_list(void)
{
    copy_info any[1];
    if (!take_job_lock()) { out("J running"); out("DONE"); return 0; }
    recover_marker();
    if (!list_copies(any, 1)) {   /* MService's first open on this car: keep the history as it was */
        blob h = read_blob(MS_HISTORY_FILE);
        entries e = split(&h);
        char name[40];
        if (h.ok && !e.bad) save_copy(&h, e.n, 'f', name, sizeof name);
    }
    print_history();
    out("DONE");
    return 0;
}

/* ---- write, delete, restore ------------------------------------------------------------------------- */

/* Runs a change: old -> target. The copy and the marker first, then the lease, then rewrite; on a failure after
 * the file changed, old is put back. add/add_n: the new entry of a write (appended to written.bin when done). */
static int change(const blob *old, const blob *target, char why, const char *label, const unsigned char *add,
                  size_t add_n)
{
    entries te = split(target), eo = split(old);
    char copy[40];
    blob after;
    int ok;
    if (!save_copy(old, eo.bad ? 0 : eo.n, why, copy, sizeof copy)) { say("E ", N_("could not save a copy; nothing changed")); return 1; }
    say("S ", N_("%s: copy saved"), tr(label));
    if (!write_marker(copy, target, add, add_n)) { say("E ", N_("could not save the job marker; nothing changed")); return 1; }
    g_lease = take_lease();
    if (g_lease < 0) {
        remove(MARKER);
        say("E ", N_("diagnostics busy (another app is using them); nothing changed"));
        out("X unchanged");
        return 1;
    }
    ok = rewrite(target, &te, label);
    if (ok) {
        say("S ", N_("%s: checking the history"), tr(label));
        after = read_blob(MS_HISTORY_FILE);
        ok = same_blob(&after, target);
        if (!ok) say("E ", N_("the history is not what was written"));
    }
    if (ok) {
        release_gateway(&g_hu, &g_lease);
        if (add_n && !append_written(add, add_n)) logf_("written.bin NOT updated");
        remove(MARKER);
        logf_("%s done", label);
        out("OK");
        return 0;
    }
    after = read_blob(MS_HISTORY_FILE);
    if (same_blob(&after, old)) {
        release_gateway(&g_hu, &g_lease);
        remove(MARKER);
        out("X unchanged");
        return 1;
    }
    say("S ", N_("putting the old history back"));
    logf_("putting the old history back");
    if (eo.bad == 0 && rewrite(old, &eo, N_("putting back"))) {
        after = read_blob(MS_HISTORY_FILE);
        if (same_blob(&after, old)) {
            release_gateway(&g_hu, &g_lease);
            remove(MARKER);
            out("X restored");
            return 1;
        }
    }
    release_gateway(&g_hu, &g_lease);
    out("X needs-restore %s", copy);
    return 1;
}

static void block_stop_signals(void)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGHUP);
    sigprocmask(SIG_BLOCK, &set, NULL);   /* a write is never cut off by the app closing */
}

static int read_current(blob *h, entries *e)
{
    *h = read_blob(MS_HISTORY_FILE);
    if (!h->ok) { say("E ", N_("cannot read the history file; nothing changed")); return 0; }
    *e = split(h);
    if (e->bad) { say("E ", N_("entry %d of the history is unreadable; nothing changed (use Restore)"), e->bad); return 0; }
    return 1;
}

static int do_write(const char *hex)
{
    static blob h, target;
    entries e, one;
    unsigned char rec[MAX_FILE];
    size_t n = parse_hex(hex, rec, sizeof rec);
    blob r;
    memset(&r, 0, sizeof r);
    if (n) { memcpy(r.b, rec, n); r.n = n; r.ok = 1; }
    one = split(&r);
    if (!n || one.bad || one.n != 1) { say("E ", N_("the new entry is not a valid record; nothing changed")); return 1; }
    if (!read_current(&h, &e)) return 1;
    if (h.n + n >= sizeof h.b) { say("E ", N_("the history is full; nothing changed")); return 1; }
    memset(&target, 0, sizeof target);
    target.ok = 1;
    memcpy(target.b, rec, n);                 /* newest first: the new entry, then the old ones in order */
    memcpy(target.b + n, h.b, h.n);
    target.n = n + h.n;
    log_hex("new entry", rec, n);
    return change(&h, &target, 'w', N_("write"), rec, n);
}

static int do_delete(const char *index, const char *hex)
{
    static blob h, w, target;
    entries e, ew;
    int mine[MAX_ENTRIES];
    unsigned char rec[MAX_FILE];
    size_t n = parse_hex(hex, rec, sizeof rec);
    char *end;
    unsigned long k = strtoul(index, &end, 10), i;
    if (!read_current(&h, &e)) return 1;
    if (*end || k >= e.n || n != e.len[k] || memcmp(h.b + e.at[k], rec, n)) {
        say("E ", N_("the history changed since it was shown; nothing changed"));
        return 1;
    }
    w = read_blob(MS_DATA_DIR "/written.bin");
    ew = split(&w);
    if (ew.bad) ew.n = ew.bad - 1;
    mine_flags(&h, &e, &w, &ew, mine);
    if (!mine[k]) { say("E ", N_("that entry was not added in this app; nothing changed")); return 1; }
    memset(&target, 0, sizeof target);
    target.ok = 1;
    for (i = 0; i < e.n; ++i)
        if (i != k) { memcpy(target.b + target.n, h.b + e.at[i], e.len[i]); target.n += e.len[i]; }
    log_hex("deleting entry", rec, n);
    return change(&h, &target, 'd', N_("delete"), NULL, 0);
}

static int do_restore(const char *name)
{
    static blob h, c, w, target;
    entries e, ec, ew;
    copy_info info;
    int mine[MAX_ENTRIES], used[MAX_ENTRIES];
    char path[256];
    unsigned i, j;
    if (!copy_name_ok(name, &info)) { say("E ", N_("no such copy")); return 1; }
    snprintf(path, sizeof path, "%s/%s", MS_DATA_DIR, name);
    c = read_blob(path);
    if (!c.ok || c.missing) { say("E ", N_("the copy cannot be read; nothing changed")); return 1; }
    ec = split(&c);
    if (ec.bad) { say("E ", N_("the copy is damaged (entry %d); nothing changed"), ec.bad); return 1; }
    h = read_blob(MS_HISTORY_FILE);
    if (!h.ok) { say("E ", N_("cannot read the history file; nothing changed")); return 1; }
    e = split(&h);
    if (e.bad) e.n = e.bad - 1;   /* restore is the way out of a damaged history: keep what still reads */
    w = read_blob(MS_DATA_DIR "/written.bin");
    ew = split(&w);
    if (ew.bad) ew.n = ew.bad - 1;
    mine_flags(&h, &e, &w, &ew, mine);
    target = c;
    memset(used, 0, sizeof used);
    for (i = 0; i < e.n; ++i) {   /* entries not added in MService that the copy lacks are kept, at the end */
        int found = 0;
        if (mine[i]) continue;
        for (j = 0; j < ec.n && !found; ++j)
            if (!used[j] && same_record(&h, &e, i, &c, &ec, j)) { used[j] = 1; found = 1; }
        if (!found) {
            if (target.n + e.len[i] >= sizeof target.b) { say("E ", N_("the history would be too big; nothing changed")); return 1; }
            memcpy(target.b + target.n, h.b + e.at[i], e.len[i]);
            target.n += e.len[i];
            logf_("keeping entry %u (not added in MService, not in the copy)", i + 1);
        }
    }
    logf_("restoring %s", name);
    if (same_blob(&h, &target)) { remove(MARKER); say("S ", N_("the history already matches the copy")); out("OK"); return 0; }
    return change(&h, &target, 'r', N_("restore"), NULL, 0);
}

/* ---- km over MOST (probe_km of mservice_probe.c, car-proven 2026-12-08: 00 02 04 06 = 132,102 km) ------------ */

static struct {
    pthread_mutex_t mu;
    int have_client, have_registry, exited, found, got;
    uint16_t vehicle;
    uint8_t op, data[16];
    size_t len;
} km;

static void k_client(void *u, uint32_t client, uint16_t device)
{
    (void)u; (void)client; (void)device;
    pthread_mutex_lock(&km.mu);
    km.have_client = 1;
    pthread_mutex_unlock(&km.mu);
}

static void k_registry(void *u, const uint16_t *pairs, int n)
{
    int i;
    (void)u;
    pthread_mutex_lock(&km.mu);
    km.have_registry = 1;
    for (i = 0; i < n; ++i)
        if (pairs[2 * i + 1] == VEHICLE_KEY) { km.found = 1; km.vehicle = pairs[2 * i]; }
    pthread_mutex_unlock(&km.mu);
}

static void k_message(void *u, uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                      const uint8_t *p, size_t n)
{
    (void)u; (void)src; (void)dst;
    if (fb != 0x05 || inst != 0x00 || fkt != FKT_KM) return;
    pthread_mutex_lock(&km.mu);
    if (!km.got) {
        km.got = 1;
        km.op = op;
        km.len = n;
        memcpy(km.data, p, n < sizeof km.data ? n : sizeof km.data);
    }
    pthread_mutex_unlock(&km.mu);
}

static void *k_thread(void *arg)
{
    const dsi_handlers_t h = {NULL, NULL, k_client, k_registry, NULL, NULL, NULL, k_message};
    (void)arg;
    dsi_client_run("MOSTSubSystem", &h, NULL);
    pthread_mutex_lock(&km.mu);
    km.exited = 1;
    pthread_mutex_unlock(&km.mu);
    return NULL;
}

static int k_wait(const int *flag, unsigned ms)
{
    uint64_t end = mono_ms() + ms;
    for (;;) {
        int f, ex;
        pthread_mutex_lock(&km.mu);
        f = *flag;
        ex = km.exited;
        pthread_mutex_unlock(&km.mu);
        if (f) return 1;
        if (ex || mono_ms() >= end) return 0;
        nap(20);
    }
}

static int do_km(void)
{
    pthread_t thr;
    int exited = 0;
    unsigned waited;
    pthread_mutex_init(&km.mu, NULL);
    if (most_dsi_bind() != 0) { logf_("km: no DSI library: %s", most_dsi_error()); say("K error ", N_("MOST not available")); out("DONE"); return 0; }
    dsi_client_set_name("mservice");
    if (pthread_create(&thr, NULL, k_thread, NULL) != 0) { say("K error ", N_("could not start")); out("DONE"); return 0; }
    if (!k_wait(&km.have_client, 5000)) {
        logf_("km: no MOST client id within 5 s");
        say("K error ", N_("no answer from MOST"));
    } else {
        k_wait(&km.have_registry, 2000);
        if (!km.found) { logf_("km: Vehicle 05.00 not listed"); say("K error ", N_("the car's km is not on MOST")); }
        else if (dsi_send_to(km.vehicle, 0x05, 0x00, FKT_KM, 0x1, NULL, 0) != 0) say("K error ", N_("not sent"));
        else if (!k_wait(&km.got, 3000)) { logf_("km: no reply within 3 s"); say("K error ", N_("no reply")); }
        else {
            pthread_mutex_lock(&km.mu);
            log_hex("km reply", km.data, km.len < sizeof km.data ? km.len : sizeof km.data);
            if (km.op == 0xC && km.len >= 4) {
                unsigned long v = ((unsigned long)km.data[1] << 16) | ((unsigned long)km.data[2] << 8) | km.data[3];
                if (v == 0xFFFFFFUL) out("K none");
                else out("K %lu", v);
            } else {
                say("K error ", N_("unexpected reply"));
            }
            pthread_mutex_unlock(&km.mu);
        }
    }
    dsi_unregister_client();
    for (waited = 0; waited < 3000; waited += 50) {
        pthread_mutex_lock(&km.mu);
        exited = km.exited;
        pthread_mutex_unlock(&km.mu);
        if (exited) break;
        dsi_client_stop();
        nap(50);
    }
    if (exited) pthread_join(thr, NULL);
    out("DONE");
    return 0;
}

/* ---- main ------------------------------------------------------------------------------------------------ */

/* ---- service status and reset (design 2026-12-12-mservice-service-reset-design.md) ----------------------
 * The car's own modules (cluster 0x60, engine 0x12, DSC 0x29) through diag_link: OBD (HSFZ) when it is plugged in,
 * otherwise the MOST UDS tunnel, so it works without OBD. Lines (read by src/mservice.cpp):
 *   V ECU INDEX|none 5|6|?      a module's 22 F1 50 index and the CBS version it maps to
 *   I ID VALUE UNIT STATUS MONTH YEAR COUNT OWNER RESETTABLE   one item of the cluster's 22 10 01
 *   T ID HEX                    the exact default-reset request of a resettable item
 *   Q ok ID | Q refused ID NRC REASON|- | Q unchanged ID         --cbs-reset's result (R, K, X are taken) */
#ifndef CBS_POLL_MS
#define CBS_POLL_MS 1000
#endif
#ifndef CBS_POLL_TRIES
#define CBS_POLL_TRIES 10
#endif
enum { CBS_MAX_ITEMS = 48, CBS_REPLY = 3 + CBS_MAX_ITEMS * CBS_ITEM_BYTES, CBS_TIMEOUT_MS = 1000, CBS_MODULES = 3 };

struct cbs_module {
    unsigned ecu;
    const char *name;
    char index[8];                 /* 6 hex digits, "" = no answer */
    int version;                   /* 5, 6 or 0 (not known) */
    int listed;                    /* its 22 10 01 answered */
    unsigned char raw[CBS_REPLY];
    int raw_n, count;
    struct cbs_item items[CBS_MAX_ITEMS];
};
static struct diag_link g_cbs;
/* designated: QNX's gcc 4.4 -Wextra calls a partial positional initializer an error; the rest is zero (static) */
static struct cbs_module g_mod[CBS_MODULES] = {{.ecu = 0x60, .name = N_("cluster")}, {.ecu = 0x12, .name = N_("engine")},
                                                {.ecu = 0x29, .name = "DSC"}};

static struct cbs_module *cbs_module_of(unsigned ecu)
{
    int i;
    for (i = 0; i < CBS_MODULES; ++i) if (g_mod[i].ecu == ecu) return &g_mod[i];
    return 0;
}

/* One request to a module: the reply length, or diag_link_request's negative codes (-2: *nrc holds the code). */
static int cbs_request(unsigned ecu, const unsigned char *req, unsigned n, unsigned char *reply, unsigned cap,
                       unsigned *nrc)
{
    unsigned char prefix[3];
    unsigned pn = n < 3 ? n : 3, i;
    int r;
    char tag[40];
    for (i = 0; i < pn; ++i) prefix[i] = req[i];
    prefix[0] = (unsigned char)(req[0] + 0x40);
    *nrc = 0;
    snprintf(tag, sizeof tag, "cbs -> %02X", ecu);
    log_hex(tag, req, n);
    r = diag_link_request(&g_cbs, ecu, req, n, prefix, pn, reply, cap, CBS_TIMEOUT_MS, nrc);
    snprintf(tag, sizeof tag, "cbs <- %02X rc %d nrc %02X", ecu, r, *nrc);
    log_hex(tag, reply, r > 0 ? (size_t)r : 0);
    return r;
}

/* The link with the shared lease held: 1, or 0 after an E line. */
static int cbs_link_open(void)
{
    struct diag_link_cfg config;
    unsigned attempt;
    memset(&config, 0, sizeof config);
    config.host = g_host;
    config.port = g_port;
    config.transport = DIAG_AUTO;
    config.kind = DIAG_ONESHOT;
    config.any_ecu = 1;            /* the cluster and DSC are not the DME */
    config.dsi_name = "mservice";
    diag_link_signals();
    diag_link_init(&g_cbs, &config);
    if (!diag_link_reserve_oneshot(&g_cbs)) { say("E ", N_("Diagnostics are busy (another app is using them); try again")); return 0; }
    for (attempt = 0; attempt < 4 && diag_running; ++attempt) {
        if (attempt) nap(500);
        if (diag_link_up(&g_cbs)) { logf_("cbs link up, %s", diag_link_on_most(&g_cbs) ? "MOST" : "HSFZ"); return 1; }
    }
    say("E ", N_("Could not reach the car's modules (no OBD connection and no MOST answer)"));
    return 0;
}

static int cbs_read_list(struct cbs_module *m)
{
    static const unsigned char req[] = {0x22, 0x10, 0x01};
    unsigned nrc;
    int n = cbs_request(m->ecu, req, sizeof req, m->raw, sizeof m->raw, &nrc);
    m->raw_n = n > 0 ? n : 0;
    m->count = n > 0 ? cbs_parse(m->raw, n, m->items, CBS_MAX_ITEMS) : 0;
    if (n > 0 && (n - 3) % CBS_ITEM_BYTES) logf_("cbs %02X: %d bytes after the last whole item ignored", m->ecu,
                                                 (n - 3) % CBS_ITEM_BYTES);
    return n > 0;
}

/* Reads every module's index and item list; prints V and E lines. */
static void cbs_read_modules(void)
{
    static const unsigned char f150[] = {0x22, 0xF1, 0x50};
    const char *no_answer = diag_link_on_most(&g_cbs) ? N_("No answer from the %s (via MOST)") : N_("No answer from the %s");
    int i;
    for (i = 0; i < CBS_MODULES; ++i) {
        struct cbs_module *m = &g_mod[i];
        unsigned char reply[64];
        unsigned nrc;
        int n = cbs_request(m->ecu, f150, sizeof f150, reply, sizeof reply, &nrc);
        const struct cbs_family *f = n >= 6 ? cbs_family_of(reply, n) : 0;
        m->index[0] = 0;
        m->version = f ? f->version : 0;
        m->listed = 0;
        if (n >= 6) snprintf(m->index, sizeof m->index, "%02X%02X%02X", reply[3], reply[4], reply[5]);
        if (n >= 6) m->listed = cbs_read_list(m);
        out("V %02X %s %c", m->ecu, m->index[0] ? m->index : "none", m->version ? (char)('0' + m->version) : '?');
        if (!m->listed) say("E ", no_answer, tr(m->name));
        if (m->index[0] && !f) logf_("cbs %02X: index %s is not in the version table: read-only", m->ecu, m->index);
    }
}

/* The default reset of item id, when it is offered here: 15 bytes in req, else 0. */
static int cbs_resettable(unsigned id, unsigned char req[15])
{
    const struct cbs_module *owner = cbs_module_of(cbs_owner(id));
    if (!owner || !owner->listed) return 0;
    return cbs_reset_request(id, owner->version, req);
}

static void cbs_print_items(void)
{
    static const char *units[] = {"%", "km", "days"};
    const struct cbs_module *k = cbs_module_of(0x60);
    int i;
    for (i = 0; i < k->count; ++i) {
        const struct cbs_item *it = &k->items[i];
        unsigned char req[15];
        char month[12] = "-", year[12] = "-";
        int ok = cbs_resettable(it->id, req);
        if (it->month) snprintf(month, sizeof month, "%u", it->month);
        if (it->year) snprintf(year, sizeof year, "%u", it->year);
        out("I %02X %u %s %u %s %s %u %02X %d", it->id, it->unit == 1 ? it->value * 10u : it->value,
            it->unit < 3 ? units[it->unit] : "-", it->status, month, year, it->count, cbs_owner(it->id), ok ? 1 : 0);
    }
    for (i = 0; i < k->count; ++i) {
        unsigned char req[15];
        char text[40];
        if (!cbs_resettable(k->items[i].id, req)) continue;
        hex_text(req, sizeof req, text);
        out("T %02X %s", k->items[i].id, text);
    }
}

static int do_cbs_list(void)
{
    if (!cbs_link_open()) { diag_link_close(&g_cbs); return 1; }
    cbs_read_modules();
    cbs_print_items();
    diag_link_close(&g_cbs);
    return 0;
}

/* Saves every module's 22 10 01 reply before a reset, so old values can be put back by hand if ever needed. */
static void cbs_save_before(void)
{
    char path[256], text[2 * CBS_REPLY + 1];
    FILE *f;
    int i;
    mkdir(MS_DATA_DIR, 0755);
    snprintf(path, sizeof path, MS_DATA_DIR "/cbs-before-%ld.txt", (long)time(0));
    f = fopen(path, "w");
    if (!f) { logf_("cbs: could not save %s", path); return; }
    for (i = 0; i < CBS_MODULES; ++i) {
        hex_text(g_mod[i].raw, (size_t)g_mod[i].raw_n, text);
        fprintf(f, "%02X %s %s\n", g_mod[i].ecu, g_mod[i].index[0] ? g_mod[i].index : "none", text);
    }
    fclose(f);
    logf_("cbs: saved %s", path);
}

static const struct cbs_item *cbs_find(const struct cbs_module *m, unsigned id)
{
    int i;
    for (i = 0; i < m->count; ++i) if (m->items[i].id == id) return &m->items[i];
    return 0;
}

/* 1 when OBD 01 0D from the engine reads 0 km/h. */
static int cbs_stopped(void)
{
    static const unsigned char req[] = {0x01, 0x0D};
    unsigned char reply[16];
    unsigned nrc;
    int n = cbs_request(0x12, req, sizeof req, reply, sizeof reply, &nrc);
    return n >= 3 && reply[2] == 0;
}

static int do_cbs_reset(const char *arg)
{
    unsigned char req[15], reply[64];
    char *end = 0;
    unsigned long id = strtoul(arg, &end, 16);
    struct cbs_module *poll_m;
    struct cbs_item before;
    const struct cbs_item *seen;
    unsigned nrc;
    int n, tries, rc = 1;
    if (!*arg || *end || strlen(arg) > 2 || id > 0xFF || !cbs_offered((unsigned)id)) {
        say("E ", N_("Reset not offered for this item"));
        return 1;
    }
    if (!cbs_link_open()) { diag_link_close(&g_cbs); return 1; }
    cbs_read_modules();
    cbs_print_items();
    if (!cbs_resettable((unsigned)id, req)) { say("E ", N_("Reset not offered for this item")); goto done; }
    if (!cbs_stopped()) { say("E ", N_("Could not confirm the car is stopped")); goto done; }
    poll_m = cbs_module_of(cbs_owner((unsigned)id));
    if (!cbs_find(poll_m, (unsigned)id)) poll_m = cbs_module_of(0x60);   /* the owner does not list it itself */
    seen = cbs_find(poll_m, (unsigned)id);
    if (!seen) { say("E ", N_("Reset not offered for this item")); goto done; }
    before = *seen;
    cbs_save_before();
    if (cbs_owner((unsigned)id) == 0x29 && cbs_module_of(0x29)->version == 5) {   /* DSC_25: BMW's job reads this first */
        static const unsigned char f101[] = {0x22, 0xF1, 0x01};
        (void)cbs_request(0x29, f101, sizeof f101, reply, sizeof reply, &nrc);
    }
    n = cbs_request(cbs_owner((unsigned)id), req, sizeof req, reply, sizeof reply, &nrc);
    if (n == -2) {
        static const unsigned char why[] = {0x22, 0x10, 0x02};
        char reason[8] = "-";
        unsigned nrc2;
        if (cbs_module_of(0x60)->version == 6 &&
            cbs_request(0x60, why, sizeof why, reply, sizeof reply, &nrc2) >= 4)
            snprintf(reason, sizeof reason, "%u", reply[3]);
        out("Q refused %02lX %02X %s", id, nrc, reason);
    } else if (n <= 0) {
        say("E ", N_("No answer to the reset; read the list again to see whether it took"));
    } else {
        int took = 0;
        for (tries = 0; tries < CBS_POLL_TRIES && !took && diag_running; ++tries) {
            nap(CBS_POLL_MS);
            if (cbs_read_list(poll_m) && (seen = cbs_find(poll_m, (unsigned)id)) != 0) took = cbs_reset_took(&before, seen);
        }
        out(took ? "Q ok %02lX" : "Q unchanged %02lX", id);
        rc = took ? 0 : 1;
    }
    cbs_read_modules();   /* what the cluster shows now */
    cbs_print_items();
done:
    diag_link_close(&g_cbs);
    return rc;
}

#ifndef MSERVICE_NO_MAIN
int main(int argc, char **argv)
{
    int i, rc = 2;
    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    signal(SIGPIPE, SIG_IGN);
    for (i = 1; i + 1 < argc; ++i) {
        if (!strcmp(argv[i], "--host")) g_host = argv[i + 1];
        else if (!strcmp(argv[i], "--port")) g_port = (unsigned)strtoul(argv[i + 1], NULL, 10);
    }
    for (i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--host") || !strcmp(a, "--port")) { ++i; continue; }
        if (!strcmp(a, "--list")) { log_open("list"); return do_list(); }
        if (!strcmp(a, "--km")) { log_open("km"); return do_km(); }
        if (!strcmp(a, "--cbs-reset")) {
            int rc2;
            block_stop_signals();
            log_open("cbs-reset");
            if (!take_job_lock()) { say("E ", N_("another service job is running; nothing changed")); out("DONE"); return 1; }
            rc2 = do_cbs_reset(i + 1 < argc ? argv[i + 1] : "");
            out("DONE");
            return rc2;
        }
        if (!strcmp(a, "--cbs-list")) { int rc2; log_open("cbs-list"); rc2 = do_cbs_list(); out("DONE"); return rc2; }
        if (!strcmp(a, "--write") || !strcmp(a, "--delete") || !strcmp(a, "--restore")) {
            int need = !strcmp(a, "--delete") ? 2 : 1;
            if (i + need >= argc) break;
            block_stop_signals();
            log_open(a + 2);
            if (!take_job_lock()) { say("E ", N_("another service job is running; nothing changed")); out("DONE"); return 1; }
            if (!strcmp(a, "--write")) rc = do_write(argv[i + 1]);
            else if (!strcmp(a, "--delete")) rc = do_delete(argv[i + 1], argv[i + 2]);
            else rc = do_restore(argv[i + 1]);
            print_history();
            out("DONE");
            return rc;
        }
    }
    fprintf(stderr, "usage: %s --list | --km | --write HEX | --delete N HEX | --restore NAME\n", argv[0]);
    return rc;
}
#endif
