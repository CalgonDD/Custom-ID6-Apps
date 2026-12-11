/* M Memory's recorder (src/mm_record.c) against the fake DSI (as tests/test_most_vehicle.c).
 *
 * The fake server answers the registration (client 0x11, device 0x0123), lists Vehicle 05.00 at 0x0100 (or not), and
 * every 50 ms sends 05.00.CF3 and C72 Statuses, a 05.00.001 error, 05.00.621 and a tunnel message. Checks: the 7 Gets
 * in the plan's order once a second and nothing else (no Notification Set or Clear: on Brad's F13 M6, GitHub issue 24,
 * 2026-12-11, the car's MOST process stopped and the head unit rebooted about 1 s after the Set, three times), full
 * bytes in the log, only the seven counted as answers, 001 errors not a failure, the guard unchanged, and the setup
 * decode. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "most/dsi_abi.h"
#include "most/dsi_client.h"
#include "mm_record.h"
#include "fake_dsi.h"
#include "gauge_core.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static volatile sig_atomic_t g_stop;
static int stop_after_ms;          /* the hook sets g_stop this long after the client is up; 0 = never */
static int list_vehicle = 1;
static int hook_mode;               /* 0 normal, 1 no client id, 2 client id but no device list */

int most_fake_bind(void) { return 0; }

static void put(uint8_t *b, size_t *n, const void *v, size_t k) { memcpy(b + *n, v, k); *n += k; }
static void put32(uint8_t *b, size_t *n, uint32_t v) { put(b, n, &v, 4); }
static void put16(uint8_t *b, size_t *n, uint16_t v) { put(b, n, &v, 2); }
static void put8(uint8_t *b, size_t *n, uint8_t v) { put(b, n, &v, 1); }

static void deliver_msg(uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                        const uint8_t *p, uint32_t len)
{
    uint8_t b[128];
    size_t n = 0;
    put32(b, &n, 0); put32(b, &n, 2); put32(b, &n, 0);
    put16(b, &n, dst); put16(b, &n, src);
    put8(b, &n, fb); put8(b, &n, inst); put16(b, &n, fkt); put8(b, &n, op);
    put32(b, &n, 0); put32(b, &n, len);
    put(b, &n, p, len);
    fake_dsi_deliver(0, 0x80000001u, b, n);
}

static const uint8_t cf3[] = {0x00, 0x02, 0x01, 0x03, 0x02, 0x03, 0x01, 0x00, 0x02, 0x03, 0xFF, 0xFF};
static const uint8_t c72[] = {0x00, 0x00, 0x03, 0x01, 0x02, 0x03, 0x02, 0x01, 0x01, 0x00, 0x02};

static void run_hook(void *app)
{
    uint8_t b[64];
    size_t n = 0;
    uint64_t t0;
    (void)app;
    fake_dsi_connect();
    if (hook_mode) {
        t0 = bd_mono_ms();
        if (hook_mode == 2) { put32(b, &n, 0x11); put16(b, &n, 0x0123); fake_dsi_deliver(0, 0x80000000u, b, n); }
        while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
            if (stop_after_ms && bd_mono_ms() - t0 >= (uint64_t)stop_after_ms) g_stop = 1;
            poll(0, 0, 20);
        }
        return;
    }
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 2); put16(b, &n, 0x0100); put16(b, &n, list_vehicle ? 0x0500 : 0x0501);
    put16(b, &n, 0x0200); put16(b, &n, 0x06F0);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    t0 = bd_mono_ms();
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        static const uint8_t err[] = {0x20, 0x10, 0x0C, 0x72}, speed[] = {0x00, 0x00}, tunnel[] = {0xAA};
        deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0xCF3, 0xC, cf3, sizeof cf3);
        deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0xC72, 0xC, c72, sizeof c72);
        deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0x001, 0xF, err, sizeof err);
        deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0x621, 0xC, speed, sizeof speed);
        deliver_msg(0x0200, 0x0123, 0x06, 0xF0, 0x050, 0xC, tunnel, sizeof tunnel);
        if (stop_after_ms && bd_mono_ms() - t0 >= (uint64_t)stop_after_ms) g_stop = 1;
        poll(0, 0, 50);
    }
}

static char lines[65536];
static void collect(void *u, const char *line)
{
    (void)u;
    if (strlen(lines) + strlen(line) + 2 < sizeof lines) { strcat(lines, line); strcat(lines, "\n"); }
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "r");
    long size;
    char *text;
    if (!f) return calloc(1, 1);
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = calloc(1, (size_t)size + 1);
    if (fread(text, 1, (size_t)size, f) != (size_t)size) { perror("fread"); exit(2); }
    fclose(f);
    return text;
}

static unsigned u16w(const fake_write_t *w) { uint16_t v; memcpy(&v, w->bytes, 2); return v; }
static unsigned u8w(const fake_write_t *w) { return w->bytes[0]; }

/* Runs the recorder; returns its return value, the log text in *log_text, the elapsed ms in *ms. */
static int run(unsigned seconds, int stop_ms, int listed, char **log_text, uint64_t *ms)
{
    FILE *log = fopen("build/test-mm-record.log", "w");
    uint64_t t0;
    int rc;
    fake_dsi_reset();
    fake_dsi_set_run_hook(run_hook);
    g_stop = 0;
    stop_after_ms = stop_ms;
    list_vehicle = listed;
    lines[0] = 0;
    t0 = bd_mono_ms();
    rc = mm_record(seconds, log, collect, NULL, &g_stop);
    *ms = bd_mono_ms() - t0;
    fclose(log);
    *log_text = slurp("build/test-mm-record.log");
    return rc;
}

/* The MOST messages (request 0x02) sent, in order: fkt and op, and the payload's first byte. */
static int sent(uint16_t *fkt, uint8_t *op, uint8_t *first, int cap)
{
    int i, k = 0;
    for (i = 0; i < fake_nreq && k < cap; ++i) {
        const fake_req_t *r = &fake_req[i];
        if (r->id != 0x02) continue;
        CHECK(u16w(&r->w[4]) == 0x0100 && u8w(&r->w[6]) == 0x05 && u8w(&r->w[7]) == 0x00);
        fkt[k] = (uint16_t)u16w(&r->w[8]);
        op[k] = (uint8_t)u8w(&r->w[9]);
        first[k] = r->n >= 13 ? r->w[12].bytes[0] : 0;
        k++;
    }
    return k;
}

int main(void)
{
    static const uint16_t want[] = {0xC72, 0xCF3, 0xC73, 0xC74, 0xC79, 0xCF2, 0xD05};
    uint16_t fkt[64];
    uint8_t op[64], first[64];
    struct mm_setup s;
    char *log;
    uint64_t ms;
    int k, i;

    /* Guard unchanged: no Set of an M setup, the Notification Set still allowed. */
    CHECK(!dsi_message_allowed(0x05, 0x00, 0xC72, 0x0));
    CHECK(!dsi_message_allowed(0x05, 0x00, 0xCF3, 0x0));
    CHECK(dsi_message_allowed(0x05, 0x00, 0x001, 0x0));

    /* Setup decode. */
    CHECK(mm_setup_decode(0xC72, (const uint8_t *)"\x00\x00\x03\x01\x02\x03\x02\x01\x01\x00\x02", 11, &s) == 1 &&
          s.index == 1 && s.engine == 3 && s.chassis == 2 && s.steering == 1);
    CHECK(mm_setup_decode(0xCF3, (const uint8_t *)"\x01\x03\x02\x02\x01\x03\x01\x00\x02\x03\xFF\xFF", 12, &s) == 1 &&
          s.index == 1 && s.engine == 2 && s.chassis == 1 && s.steering == 3);
    CHECK(mm_setup_decode(0xC72, c72, 10, &s) == 0);
    CHECK(mm_setup_decode(0xC73, c72, 11, &s) == 0);

    /* Time limit: 2 s, the seven Gets at 0 s and 1 s, nothing else. */
    CHECK(run(2, 0, 1, &log, &ms) == 0);
    CHECK(ms >= 2000 && ms < 3500);
    k = sent(fkt, op, first, 64);
    CHECK(k == 14);
    for (i = 0; i < k; ++i) CHECK(fkt[i] == want[i % 7] && op[i] == 0x1);
    CHECK(strstr(log, "Notification") == NULL);
    CHECK(fake_dsi_req_count(0x10) == 1);
    CHECK(strstr(lines, "M up\n") != NULL);
    CHECK(strstr(lines, "A CF3 00020103020301000203FFFF\n") != NULL);
    CHECK(strstr(lines, "A C72 0000030102030201010002\n") != NULL);
    CHECK(strstr(lines, "A 001") == NULL && strstr(lines, "A 621") == NULL);
    CHECK(strstr(lines, "L 2\n") != NULL || strstr(lines, "L 1\n") != NULL);
    CHECK(strstr(log, "05.00.CF3 op C src 0100 len 12 00 02 01 03 02 03 01 00 02 03 FF FF") != NULL);
    CHECK(strstr(log, "05.00.001 op F src 0100 len 4 20 10 0C 72") != NULL);
    CHECK(strstr(log, "05.00.621 op C") != NULL);
    CHECK(strstr(log, "06.F0") == NULL);
    /* The log is capped during a recording (review 2026-12-11; MM_LOG_CAP is 4096 in this test build): one
       "log full" line, the A lines and the Clear still go on. */
    CHECK(strlen(log) < 4096 + 512);
    CHECK(strstr(log, "log full") != NULL);
    CHECK(strstr(lines, "L 1\n") != NULL);
    free(log);

    /* Stopped after 1.5 s of a 300 s recording: ends at once, only Gets were sent. */
    CHECK(run(300, 1500, 1, &log, &ms) == 0);
    CHECK(ms < 3000);
    k = sent(fkt, op, first, 64);
    CHECK(k == 14);
    for (i = 0; i < k; ++i) CHECK(fkt[i] != 0x001 && op[i] == 0x1);
    free(log);

    /* Stop before MOST gave a client id: no error line, nothing sent (review 2026-12-11). */
    hook_mode = 1;
    CHECK(run(300, 300, 1, &log, &ms) == 0);
    CHECK(ms < 1500 && strstr(lines, "E ") == NULL && strstr(lines, "M none") == NULL);
    CHECK(sent(fkt, op, first, 64) == 0);
    free(log);
    /* A client id but no device list in 2 s: an error, not "M none" (a slow start is not a car without M Drive). */
    hook_mode = 2;
    CHECK(run(300, 0, 1, &log, &ms) == 0);
    CHECK(strstr(lines, "E no device list from MOST\n") != NULL && strstr(lines, "M none") == NULL);
    CHECK(sent(fkt, op, first, 64) == 0);
    free(log);
    hook_mode = 0;

    /* Vehicle 05.00 not listed: M none, nothing sent. */
    CHECK(run(2, 0, 0, &log, &ms) == 0);
    CHECK(strstr(lines, "M none\n") != NULL);
    CHECK(sent(fkt, op, first, 64) == 0);
    free(log);

    if (failures) { fprintf(stderr, "test-mm-record: %d failed\n", failures); return 1; }
    printf("test-mm-record: all passed\n");
    return 0;
}
