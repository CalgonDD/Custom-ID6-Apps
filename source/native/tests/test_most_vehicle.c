/* The Vehicle-data probe (src/most_vehicle.c) and the DSI client's guard, against the fake DSI.
 *
 * The fake server answers the registration (client 0x11, device 0x0123), lists Vehicle 05.00 at 0x0100, and
 * sends 05.00.CD0 = 0x0C80, 05.00.621 and some tunnel traffic every 50 ms. OBD says 800 rpm, so CD0/rpm = 4.
 * Checks: the probe sends no MOST message at all; no forbidden request ever goes out; the guard refuses every
 * Notification Set (issue 24), any other function and any other FBlock without sending; the report has the functions and the ratio. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "most/dsi_abi.h"
#include "most/dsi_client.h"
#include "most_vehicle.h"
#include "fake_dsi.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static int guard_ok = -1;
static int stop_after_client;         /* the run hook sets *g_stop once the client is up */
static volatile sig_atomic_t g_stop;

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

static void run_hook(void *app)
{
    uint8_t b[64];
    size_t n = 0;
    int before;
    static const uint8_t two[] = {0x01, 0x00};
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 2); put16(b, &n, 0x0100); put16(b, &n, 0x0500); put16(b, &n, 0x0200); put16(b, &n, 0x06F0);
    fake_dsi_deliver(0, 0xC0000001u, b, n);

    /* The guard, with the client up: nothing may be recorded. */
    before = __atomic_load_n(&fake_nreq, __ATOMIC_ACQUIRE);
    guard_ok = dsi_send_to(0x0100, 0x05, 0x00, 0x621, 0x0, two, 2) == -1 &&       /* Set to a data function */
               dsi_send_to(0x0100, 0x22, 0x00, 0x400, 0x1, NULL, 0) == -1 &&      /* another FBlock */
               dsi_send_to(0x0100, 0x05, 0x01, 0x621, 0x1, NULL, 0) == -1 &&      /* another instance */
               dsi_send_to(0x0100, 0x15, 0x0C, 0xC02, 0x0, two, 2) == -1 &&       /* a Set to the memory buttons */
               dsi_send_to(0x0100, 0x15, 0x0C, 0x001, 0x0, two, 2) == -1 &&       /* their Notification */
               __atomic_load_n(&fake_nreq, __ATOMIC_ACQUIRE) == before;
    if (stop_after_client) g_stop = 1;

    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        static const uint8_t cd0[] = {0x0C, 0x80}, speed[] = {0x00, 0x00}, tunnel[] = {0xAA};
        deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0xCD0, 0xC, cd0, 2);
        deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0x621, 0xC, speed, 2);
        deliver_msg(0x0200, 0x0123, 0x06, 0xF0, 0x050, 0xC, tunnel, 1);
        poll(0, 0, 50);
    }
}

static int rpm800(void *u) { (void)u; return 800; }

/* The tyre probe's fake car (MTyres step 1). tyre_vehicle: 05.00 is in the registry. tyre_c01: C01 arrives by
   itself. tyre_answer: 'C' Status with the payloads below, 'F' Error, 0 no answer. A Get is answered from the
   run loop (never from inside the send), so the probe's own locks are never held when the answer arrives. */
static int tyre_vehicle, tyre_c01;
static char tyre_answer;
static const uint8_t *tyre_c02;
static uint32_t tyre_c02_len;
static volatile int tyre_pending[3];   /* C01, C02, C09: a Get waiting for its answer */

static int tyre_slot(uint16_t fkt) { return fkt == 0xC01 ? 0 : fkt == 0xC02 ? 1 : fkt == 0xC09 ? 2 : -1; }

static void tyre_send_hook(const fake_req_t *r)
{
    if (r->id == 0x02 && r->n >= 10 && r->w[9].bytes[0] == 0x1) {
        uint16_t fkt;
        memcpy(&fkt, r->w[8].bytes, 2);
        if (tyre_slot(fkt) >= 0) __atomic_store_n(&tyre_pending[tyre_slot(fkt)], 1, __ATOMIC_RELEASE);
    }
}

static void tyre_hook(void *app)
{
    uint8_t b[64];
    size_t n = 0;
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 1);
    put16(b, &n, 0x0100); put16(b, &n, tyre_vehicle ? 0x0500 : 0x0600);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        static const uint8_t c01[] = {0x00, 0x00, 0x00, 0x00, 0x00}, temps[] = {0x00, 0x3C, 0x00, 0x3D, 0x00, 0x3B, 0x00, 0x3C};
        static const uint8_t err[] = {0x01};
        static const uint16_t fkts[] = {0xC01, 0xC02, 0xC09};
        int k;
        if (tyre_c01) deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0xC01, 0xC, c01, sizeof c01);
        for (k = 0; k < 3; ++k) {
            if (!__atomic_exchange_n(&tyre_pending[k], 0, __ATOMIC_ACQ_REL) || !tyre_answer) continue;
            if (tyre_answer == 'F') deliver_msg(0x0100, 0x0123, 0x05, 0x00, fkts[k], 0xF, err, 1);
            else if (k == 0) deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0xC01, 0xC, c01, sizeof c01);
            else if (k == 1) deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0xC02, 0xC, tyre_c02, tyre_c02_len);
            else deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0xC09, 0xC, temps, sizeof temps);
        }
        poll(0, 0, 50);
    }
}

/* Runs the tyre probe (1 s + 1 s) with stdout to a file and returns that file's text (malloc'd). */
static char *run_tyres(int vehicle, int c01, char answer, const uint8_t *c02, uint32_t c02_len)
{
    FILE *f;
    long size;
    char *text;
    int saved;
    fake_dsi_reset();
    fake_dsi_set_run_hook(tyre_hook);
    fake_dsi_set_send_hook(tyre_send_hook);
    tyre_vehicle = vehicle; tyre_c01 = c01; tyre_answer = answer; tyre_c02 = c02; tyre_c02_len = c02_len;
    tyre_pending[0] = tyre_pending[1] = tyre_pending[2] = 0;
    g_stop = 0;
    fflush(stdout);
    saved = dup(1);
    if (!freopen("build/test-most-vehicle.out", "w", stdout)) { perror("freopen"); exit(2); }
    tyre_probe(1, 1, &g_stop);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    fake_dsi_set_send_hook(NULL);
    f = fopen("build/test-most-vehicle.out", "r");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = calloc(1, (size_t)size + 1);
    if (fread(text, 1, (size_t)size, f) != (size_t)size) { perror("fread"); exit(2); }
    fclose(f);
    return text;
}

/* The steering-wheel listener's fake car: 05.00 at 0x0100 and 15.02 at 0x0200 in the registry; every 50 ms one
   15.02.516 (the wheel buttons' copy) and one 05.00.CD0 message. */
static void wheel_hook(void *app)
{
    uint8_t b[64];
    size_t n = 0;
    static const uint8_t press[] = {0x00, 0x40}, cd0[] = {0x0C, 0x80};
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 2); put16(b, &n, 0x0100); put16(b, &n, 0x0500); put16(b, &n, 0x0200); put16(b, &n, 0x1502);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        deliver_msg(0x0200, 0xFFFF, 0x15, 0x02, 0x516, 0xC, press, sizeof press);
        deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0xCD0, 0xC, cd0, sizeof cd0);
        poll(0, 0, 50);
    }
}

static int wheel_seen, wheel_vehicle;
static void on_wheel(uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n, uint64_t ms, void *u)
{
    (void)op; (void)p; (void)n; (void)ms; (void)u;
    if (fb == 0x15 && inst == 0x02 && fkt == 0x516) wheel_seen++;
    if (fb == 0x05) wheel_vehicle++;
}

/* Runs the wheel listener for 1 s (printing) with stdout to a file and returns that file's text (malloc'd). */
static char *run_wheel(void)
{
    FILE *f;
    long size;
    char *text;
    int saved;
    fake_dsi_reset();
    fake_dsi_set_run_hook(wheel_hook);
    wheel_seen = wheel_vehicle = 0;
    g_stop = 0;
    fflush(stdout);
    saved = dup(1);
    if (!freopen("build/test-most-vehicle.out", "w", stdout)) { perror("freopen"); exit(2); }
    CHECK(wheel_listen(1, on_wheel, NULL, 1, &g_stop) == 0);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    f = fopen("build/test-most-vehicle.out", "r");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = calloc(1, (size_t)size + 1);
    if (fread(text, 1, (size_t)size, f) != (size_t)size) { perror("fread"); exit(2); }
    fclose(f);
    return text;
}

/* Gets sent by the last run, per tyre function; any Notification Set (05.00.001 op 0) fails the test. */
static void tyre_gets(int *c01, int *c02, int *c09, int *total)
{
    int i;
    *c01 = *c02 = *c09 = *total = 0;
    for (i = 0; i < fake_nreq; ++i) {
        const fake_req_t *r = &fake_req[i];
        uint16_t fkt;
        if (r->id != 0x02) continue;
        memcpy(&fkt, r->w[8].bytes, 2);
        CHECK(r->w[9].bytes[0] == 0x1);                          /* Get only: never a Set/Notification */
        CHECK(!(fkt == 0x001 && r->w[9].bytes[0] == 0x0));
        (*total)++;
        if (fkt == 0xC01) (*c01)++;
        if (fkt == 0xC02) (*c02)++;
        if (fkt == 0xC09) (*c09)++;
    }
}

/* Runs the probe with stdout to a file and returns that file's text (malloc'd). */
static char *run_probe(int stop_early)
{
    FILE *f;
    long size;
    char *text;
    int saved;
    fake_dsi_reset();
    fake_dsi_set_run_hook(run_hook);
    guard_ok = -1;
    g_stop = 0;
    stop_after_client = stop_early;
    fflush(stdout);
    saved = dup(1);
    if (!freopen("build/test-most-vehicle.out", "w", stdout)) { perror("freopen"); exit(2); }
    vehicle_probe(2, rpm800, NULL, &g_stop);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    f = fopen("build/test-most-vehicle.out", "r");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = calloc(1, (size_t)size + 1);
    if (fread(text, 1, (size_t)size, f) != (size_t)size) { perror("fread"); exit(2); }
    fclose(f);
    return text;
}

static void check_no_forbidden(void)
{
    int i;
    for (i = 0; i < fake_nreq; ++i) {
        uint32_t id = fake_req[i].id;
        CHECK(id == 0x02 || id == 0x0F || id == 0x10);    /* the probe registers no device control */
        CHECK(dsi_request_allowed(id));
    }
}

int main(void)
{
    char *text;
    unsigned id;

    /* Guard tables. */
    for (id = 0; id <= 0x20; ++id)
        CHECK(dsi_request_allowed(id) == (id == 0x01 || id == 0x02 || id == 0x05 || id == 0x0F || id == 0x10));
    CHECK(!dsi_request_allowed(0x0C) && !dsi_request_allowed(0x00) && !dsi_request_allowed(0x06) && !dsi_request_allowed(0x0D));
    CHECK(dsi_message_allowed(0x06, 0xF0, 0x050, 0x0));
    CHECK(!dsi_message_allowed(0x05, 0x00, 0x001, 0x0));   /* Notification Set: rebooted an M car (issue 24) */
    CHECK(dsi_message_allowed(0x05, 0x00, 0xCD0, 0x1));
    CHECK(!dsi_message_allowed(0x05, 0x00, 0xCD0, 0x0));
    CHECK(!dsi_message_allowed(0x05, 0x00, 0x001, 0x2));
    CHECK(!dsi_message_allowed(0x05, 0x01, 0x621, 0x1));
    CHECK(!dsi_message_allowed(0x06, 0xF0, 0x051, 0x0));
    CHECK(!dsi_message_allowed(0x22, 0x00, 0x400, 0x1));

    /* Listen only: no MOST message is sent at all. */
    text = run_probe(0);
    check_no_forbidden();
    CHECK(fake_dsi_req_count(0x02) == 0);
    CHECK(fake_dsi_req_count(0x10) == 1);                         /* unregistered at the end */
    CHECK(guard_ok == 1);
    CHECK(strstr(text, "Vehicle 05.00 listed at 0x0100") != NULL);
    CHECK(strstr(text, "MOST +") && strstr(text, " 05.00.CD0 op C src 0100 dst FFFF len 2 0C80"));
    CHECK(strstr(text, "FUNC 05.00.CD0 op C count ") != NULL);
    CHECK(strstr(text, "FUNC 05.00.621 op C count ") != NULL);
    CHECK(strstr(text, "OTHER 06.F0 count ") != NULL);
    CHECK(strstr(text, "SAMPLE +") && strstr(text, "obd_rpm 800 cd0_raw 3200 (0x0C80"));
    CHECK(strstr(text, "raw/rpm mean 4.000 (min 4.000, max 4.000)") != NULL);
    CHECK(strstr(text, "PROBE done\n") != NULL);
    CHECK(fake_free_calls == 1);
    free(text);

    /* Stopped (SIGTERM) right after the client is up: still unregistered and freed. */
    text = run_probe(1);
    check_no_forbidden();
    CHECK(fake_dsi_req_count(0x02) == 0);
    CHECK(fake_dsi_req_count(0x10) == 1);
    CHECK(strstr(text, "PROBE done\n") != NULL);
    free(text);

    /* Tyre probe (MTyres step 1). */
    {
        static const uint8_t press[] = {0x00, 0xF0, 0x00, 0xF2, 0x00, 0xEE, 0x00, 0xF0}, shortp[] = {0x00, 0xF0, 0x01};
        uint16_t w[4];
        int c01, c02, c09, total;
        CHECK(vp_tyre_words(press, 8, w) == 4 && w[0] == 240 && w[1] == 242 && w[2] == 238 && w[3] == 240);
        CHECK(vp_tyre_words(shortp, 3, w) == 1 && w[0] == 240);
        CHECK(vp_tyre_words(press, 0, w) == 0);

        /* heard_needs_no_get: C01 arrives by itself, so only C02 and C09 are asked for, once each. */
        text = run_tyres(1, 1, 'C', press, sizeof press);
        check_no_forbidden();
        tyre_gets(&c01, &c02, &c09, &total);
        CHECK(c01 == 0 && c02 == 1 && c09 == 1 && total == 2);
        CHECK(strstr(text, "TYRE Get 05.00.C02 -> sent") && strstr(text, "TYRE Get 05.00.C09 -> sent"));
        CHECK(strstr(text, "TYRE 05.00.C02 op C len 8 raw 00F000F200EE00F0 words 240 242 238 240\n") != NULL);
        CHECK(strstr(text, "words 60 61 59 60\n") != NULL);
        CHECK(strstr(text, "TYRE result: status seen pressure seen temperature seen, Gets sent 2\n") != NULL);
        free(text);

        /* tyre_error_only: a car without tyre sensors answers Error. */
        text = run_tyres(1, 0, 'F', press, sizeof press);
        check_no_forbidden();
        tyre_gets(&c01, &c02, &c09, &total);
        CHECK(c01 == 1 && c02 == 1 && c09 == 1 && total == 3);
        CHECK(strstr(text, "TYRE 05.00.C02 op F len 1 raw 01\n") != NULL);
        CHECK(strstr(text, "words") == NULL);
        CHECK(strstr(text, "TYRE result: status error pressure error temperature error, Gets sent 3\n") != NULL);
        free(text);

        /* no_vehicle_no_gets: Vehicle 05.00 not in the registry - nothing is sent. */
        text = run_tyres(0, 0, 'C', press, sizeof press);
        check_no_forbidden();
        CHECK(fake_dsi_req_count(0x02) == 0);
        CHECK(strstr(text, "TYRE result: status none pressure none temperature none, Gets sent 0\n") != NULL);
        free(text);

        /* short_payload: only whole words are printed. */
        text = run_tyres(1, 1, 'C', shortp, sizeof shortp);
        CHECK(strstr(text, "TYRE 05.00.C02 op C len 3 raw 00F001 words 240\n") != NULL);
        free(text);

        /* no answer at all: the run still ends and says none. */
        text = run_tyres(1, 0, 0, press, sizeof press);
        CHECK(strstr(text, "TYRE result: status none pressure none temperature none, Gets sent 3\n") != NULL);
        free(text);
    }

    /* Steering-wheel listener: every message but 05.00 reaches the worker, the registry is listed, nothing is sent. */
    text = run_wheel();
    CHECK(wheel_seen > 0 && wheel_vehicle == 0);
    CHECK(fake_dsi_req_count(0x02) == 0);
    CHECK(strstr(text, "WHEEL registry 0200 key 1502") != NULL);
    CHECK(strstr(text, " 15.02.516 op C src 0200 len 2 0040") != NULL);
    CHECK(strstr(text, "05.00.CD0") == NULL);
    free(text);

    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("most_vehicle: guard refuses requests 0x0/0x6/0xC/0xD and every message but the tunnel and 05.00 Get (never a Notification Set); "
           "the probe sends nothing on MOST; CD0/OBD ratio reported; the wheel listener hears all but 05.00 and sends nothing.\n");
    return 0;
}
