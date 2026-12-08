/* MService worker --km (src/mservice_worker.c) against the fake DSI (tests/fake_dsi.c): exactly one MOST message, a
 * Get (op 1) of 05.00.CA0 to the Vehicle block; the client unregisters; bytes 1-3 big-endian are the km; FF FF FF is
 * "no value"; no reply is reported. Harness adapted from the MService chat's tests/test_probe.c (car-proven probe). */
#define _POSIX_C_SOURCE 200809L
#define MSERVICE_NO_MAIN
#include "../src/mservice_worker.c"

#include "fake_dsi.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int most_fake_bind(void) { return 0; }

static char *capture(int *rc)
{
    static const char *path = "build/test-mservice-km.out";
    FILE *f;
    long size;
    char *text;
    int saved;
    fflush(stdout);
    saved = dup(1);
    if (!freopen(path, "w", stdout)) { perror("freopen"); exit(2); }
    *rc = do_km();
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    f = fopen(path, "r");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = calloc(1, (size_t)size + 1);
    if (fread(text, 1, (size_t)size, f) != (size_t)size) { perror("fread"); exit(2); }
    fclose(f);
    return text;
}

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

static int km_answer = 1;
static uint8_t km_reply[4] = {0x00, 0x02, 0x04, 0x06};   /* the car's answer on 2026-12-08: 132,102 km */

static void km_hook(void *app)
{
    uint8_t b[64];
    size_t n = 0;
    int answered = 0;
    static const uint8_t speed[] = {0, 0};
    (void)app;
    fake_dsi_connect();
    put32(b, &n, 0x11); put16(b, &n, 0x0123);
    fake_dsi_deliver(0, 0x80000000u, b, n);
    n = 0;
    put32(b, &n, 2); put16(b, &n, 0x0100); put16(b, &n, 0x0500); put16(b, &n, 0x0200); put16(b, &n, 0x06F0);
    fake_dsi_deliver(0, 0xC0000001u, b, n);
    while (!__atomic_load_n(&fake_stop_calls, __ATOMIC_ACQUIRE)) {
        deliver_msg(0x0100, 0xFFFF, 0x05, 0x00, 0x621, 0xC, speed, 2);   /* other traffic is ignored */
        if (km_answer && !answered && fake_dsi_req_count(0x02) >= 1) {
            deliver_msg(0x0100, 0x0123, 0x05, 0x00, 0xCA0, 0xC, km_reply, 4);
            answered = 1;
        }
        poll(0, 0, 20);
    }
}

static unsigned u16w(const fake_write_t *w) { uint16_t v; memcpy(&v, w->bytes, 2); return v; }
static unsigned u8w(const fake_write_t *w) { return w->bytes[0]; }

static char *run(void)
{
    int rc;
    fake_dsi_reset();
    fake_dsi_set_run_hook(km_hook);
    memset(&km, 0, sizeof km);
    return capture(&rc);
}

int main(void)
{
    int i, msgs = 0;
    char *t;

    km_answer = 1;
    t = run();
    for (i = 0; i < fake_nreq; ++i) {
        const fake_req_t *r = &fake_req[i];
        CHECK(r->id == 0x02 || r->id == 0x0F || r->id == 0x10);   /* a message, the client name, unregister */
        if (r->id != 0x02) continue;
        msgs++;
        CHECK(u16w(&r->w[4]) == 0x0100);
        CHECK(u8w(&r->w[6]) == 0x05 && u8w(&r->w[7]) == 0x00 && u16w(&r->w[8]) == 0xCA0 && u8w(&r->w[9]) == 0x1);
    }
    CHECK(msgs == 1);
    CHECK(fake_dsi_req_count(0x10) == 1);
    CHECK(strcmp(t, "K 132102\nDONE\n") == 0);
    free(t);

    km_reply[1] = km_reply[2] = km_reply[3] = 0xFF;   /* the emulator's answer: no value */
    t = run();
    CHECK(strcmp(t, "K none\nDONE\n") == 0);
    free(t);

    km_answer = 0;
    t = run();
    CHECK(strcmp(t, "K error no reply\nDONE\n") == 0);
    CHECK(fake_dsi_req_count(0x02) == 1);
    free(t);

    if (failures) { fprintf(stderr, "test-mservice-km: %d failure(s)\n", failures); return 1; }
    printf("test-mservice-km: ok\n");
    return 0;
}
