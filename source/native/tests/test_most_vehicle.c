/* The Vehicle-data probe (src/most_vehicle.c) and the DSI client's guard, against the fake DSI.
 *
 * The fake server answers the registration (client 0x11, device 0x0123), lists Vehicle 05.00 at 0x0100, and
 * sends 05.00.CD0 = 0x0C80, 05.00.621 and some tunnel traffic every 50 ms. OBD says 800 rpm, so CD0/rpm = 4.
 * Checks: listen-only sends no MOST message at all; subscribe sends exactly 8 Gets, one Notification Set and one
 * Clear, to 0x0100, with the packed FktIDs; no forbidden request ever goes out; the guard refuses a Set to any
 * other function and any other FBlock without sending; the report has the functions and the ratio. */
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

/* Runs the probe with stdout to a file and returns that file's text (malloc'd). */
static char *run_probe(int subscribe, int stop_early)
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
    vehicle_probe(2, subscribe, rpm800, NULL, &g_stop);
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

static unsigned u16w(const fake_write_t *w) { uint16_t v; memcpy(&v, w->bytes, 2); return v; }
static unsigned u8w(const fake_write_t *w) { return w->bytes[0]; }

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
    static const uint16_t wanted[] = {0x621, 0xCD0, 0xCD1, 0x626, 0x228, 0xCB5, 0xCB8, 0xC0C};
    static const uint8_t packed[] = {0x62, 0x1C, 0xD0, 0xCD, 0x16, 0x26, 0x22, 0x8C, 0xB5, 0xCB, 0x8C, 0x0C};
    static const uint16_t one[] = {0x621}, three[] = {0x621, 0xCD0, 0x228};
    uint8_t out[16];
    char *text;
    int i, gets = 0, sets = 0, msgs = 0;
    unsigned id;

    /* Guard tables. */
    for (id = 0; id <= 0x20; ++id)
        CHECK(dsi_request_allowed(id) == (id == 0x01 || id == 0x02 || id == 0x05 || id == 0x0F || id == 0x10));
    CHECK(!dsi_request_allowed(0x0C) && !dsi_request_allowed(0x00) && !dsi_request_allowed(0x06) && !dsi_request_allowed(0x0D));
    CHECK(dsi_message_allowed(0x06, 0xF0, 0x050, 0x0));
    CHECK(dsi_message_allowed(0x05, 0x00, 0x001, 0x0));
    CHECK(dsi_message_allowed(0x05, 0x00, 0xCD0, 0x1));
    CHECK(!dsi_message_allowed(0x05, 0x00, 0xCD0, 0x0));
    CHECK(!dsi_message_allowed(0x05, 0x00, 0x001, 0x2));
    CHECK(!dsi_message_allowed(0x05, 0x01, 0x621, 0x1));
    CHECK(!dsi_message_allowed(0x06, 0xF0, 0x051, 0x0));
    CHECK(!dsi_message_allowed(0x22, 0x00, 0x400, 0x1));

    /* FktID packing. */
    CHECK(vp_pack_fktids(wanted, 8, out, sizeof out) == 12 && !memcmp(out, packed, 12));
    CHECK(vp_pack_fktids(one, 1, out, sizeof out) == 2 && out[0] == 0x62 && out[1] == 0x10);
    CHECK(vp_pack_fktids(three, 3, out, sizeof out) == 5 && !memcmp(out, "\x62\x1C\xD0\x22\x80", 5));
    CHECK(vp_pack_fktids(wanted, 8, out, 4) == 0);

    /* Listen only: no MOST message is sent at all. */
    text = run_probe(0, 0);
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

    /* Subscribe: 8 Gets, a Notification Set and a Clear, all to the Vehicle address. */
    text = run_probe(1, 0);
    check_no_forbidden();
    for (i = 0; i < fake_nreq; ++i) {
        const fake_req_t *r = &fake_req[i];
        if (r->id != 0x02) continue;
        msgs++;
        CHECK(r->n >= 12);
        CHECK(u16w(&r->w[4]) == 0x0100);                          /* to the Vehicle address */
        CHECK(u16w(&r->w[5]) == 0x0123);                          /* from our device */
        CHECK(u8w(&r->w[6]) == 0x05 && u8w(&r->w[7]) == 0x00);
        if (u8w(&r->w[9]) == 0x1) {
            CHECK(u16w(&r->w[8]) == wanted[gets]);
            gets++;
        } else {
            uint8_t want[15];
            CHECK(u8w(&r->w[9]) == 0x0 && u16w(&r->w[8]) == 0x001 && r->n == 13);
            want[0] = sets == 0 ? 0x01 : 0x03;                      /* SetFunction, then ClearFunction */
            want[1] = 0x01; want[2] = 0x23;
            memcpy(want + 3, packed, 12);
            CHECK(r->w[12].size == 15 && !memcmp(r->w[12].bytes, want, 15));
            sets++;
        }
    }
    CHECK(gets == 8 && sets == 2 && msgs == 10);
    CHECK(strstr(text, "PROBE Notification Set (device 0x0123) -> sent") != NULL);
    CHECK(strstr(text, "PROBE Notification Clear -> sent") != NULL);
    CHECK(strstr(text, "PROBE phase subscribed") != NULL);
    free(text);

    /* Stopped (SIGTERM) right after the client is up: no subscribe, still unregistered and freed. */
    text = run_probe(1, 1);
    check_no_forbidden();
    CHECK(fake_dsi_req_count(0x02) == 0);
    CHECK(fake_dsi_req_count(0x10) == 1);
    CHECK(strstr(text, "PROBE done\n") != NULL);
    free(text);

    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("most_vehicle: guard refuses requests 0x0/0x6/0xC/0xD and every message but the tunnel and 05.00 Get/Notification Set; "
           "listen-only sends nothing on MOST; subscribe sends 8 Gets + Set + Clear to the Vehicle address; CD0/OBD ratio reported.\n");
    return 0;
}
