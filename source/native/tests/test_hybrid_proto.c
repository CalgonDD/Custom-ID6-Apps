/* src/hybrid_proto.c: MHybrid's battery-unit and DME requests and reply decoders. Host test, no I/O.
 * Byte layouts from the 2026-12-10 handoff facts (BMW's EDIABAS files, facts only). */
#include "hybrid_proto.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(x)                                                                                                  \
    do {                                                                                                          \
        if (!(x)) {                                                                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x);                                                  \
            ++failures;                                                                                           \
        }                                                                                                         \
    } while (0)
#define NEAR(a, b) (fabs((a) - (b)) < 1e-6)

static int dec(enum hyb_reading r, const unsigned char *d, unsigned n, double *v) { return hyb_decode(r, "SME_F15", d, n, v); }

int main(void) {
    struct hyb_request q;
    double v = 0;
    int r;

    /* only_reads: 07 gets 22 xx xx, the DME 01 xx, nothing else */
    for (r = 0; r <= HYB_DIS_LIMIT; ++r) {
        CHECK(hyb_request_for((enum hyb_reading)r, 0, &q) == 1);
        CHECK((q.ecu == 0x07 && q.uds[0] == 0x22 && q.n == 3) || (q.ecu == 0x12 && q.uds[0] == 0x01 && q.n == 2));
    }
    CHECK(hyb_request_for(HYB_POWER, 0, &q) == 0);
    CHECK(hyb_request_for(HYB_VOLT, 1, &q) == 1 && q.ecu == 0x07 && q.uds[0] == 0x22 && q.uds[1] == 0xDD &&
          q.uds[2] == 0x68);
    CHECK(hyb_request_for(HYB_VOLT, 0, &q) == 1 && q.uds[1] == 0xDD && q.uds[2] == 0xB4);
    CHECK(hyb_request_sgbd(&q) == 1 && q.ecu == 0x07 && q.n == 3 && q.uds[0] == 0x22 && q.uds[1] == 0xF1 &&
          q.uds[2] == 0x50);
    {   /* readings sharing one id share the request */
        struct hyb_request a, b;
        hyb_request_for(HYB_CELL_MIN, 0, &a);
        hyb_request_for(HYB_CELL_AVG, 0, &b);
        CHECK(!memcmp(&a, &b, sizeof a) && a.uds[1] == 0xDD && a.uds[2] == 0xC0);
        hyb_request_for(HYB_CHG_LIMIT, 0, &a);
        hyb_request_for(HYB_DIS_LIMIT, 0, &b);
        CHECK(!memcmp(&a, &b, sizeof a) && a.uds[1] == 0xDD && a.uds[2] == 0x7D);
    }

    { static const unsigned char d[] = {0x03, 0x0C, 0, 0, 0, 0}; CHECK(dec(HYB_CHARGE, d, 6, &v) && NEAR(v, 78.0)); }
    { static const unsigned char d[] = {0, 0, 0, 0, 0, 0}; CHECK(!dec(HYB_CHARGE, d, 6, &v)); }
    { static const unsigned char d[] = {0x1E, 0xA2, 1}; CHECK(dec(HYB_REAL_CHARGE, d, 3, &v) && NEAR(v, 78.42)); }
    { static const unsigned char d[] = {0x1E, 0xA2, 0}; CHECK(!dec(HYB_REAL_CHARGE, d, 3, &v)); }
    {   /* the flag after the real charge: 1 = good on SME_F15 / SME_I1, 0 = good on SME_10 / SME_F18 (BMW's files) */
        static const unsigned char one[] = {0x1E, 0xA2, 1}, zero[] = {0x1E, 0xA2, 0}, two[] = {0x1E, 0xA2, 2};
        CHECK(hyb_decode(HYB_REAL_CHARGE, "SME_I1", one, 3, &v) && !hyb_decode(HYB_REAL_CHARGE, "SME_I1", zero, 3, &v));
        CHECK(hyb_decode(HYB_REAL_CHARGE, "SME_10", zero, 3, &v) && NEAR(v, 78.42));
        CHECK(hyb_decode(HYB_REAL_CHARGE, "SME_F18", zero, 3, &v) && NEAR(v, 78.42));
        CHECK(!hyb_decode(HYB_REAL_CHARGE, "SME_10", one, 3, &v) && !hyb_decode(HYB_REAL_CHARGE, "SME_F18", one, 3, &v));
        CHECK(!hyb_decode(HYB_REAL_CHARGE, "SME_10", two, 3, &v));
        /* not known which way round: no value */
        CHECK(!hyb_decode(HYB_REAL_CHARGE, "0F9999", one, 3, &v) && !hyb_decode(HYB_REAL_CHARGE, "", zero, 3, &v));
    }
    { static const unsigned char d[] = {0, 0, 0, 96}; CHECK(dec(HYB_HEALTH, d, 4, &v) && NEAR(v, 96)); }
    { static const unsigned char d[] = {0, 0, 0, 101}; CHECK(!dec(HYB_HEALTH, d, 4, &v)); }
    { static const unsigned char d[] = {0xFF, 0xFF, 0xFB, 0x31}; CHECK(dec(HYB_CURRENT, d, 4, &v) && NEAR(v, -12.31)); }
    { static const unsigned char d[] = {0x89, 0xA8}; CHECK(dec(HYB_VOLT, d, 2, &v) && NEAR(v, 352.40)); }
    { static const unsigned char d[] = {0x09, 0x6A}; CHECK(dec(HYB_BATT_COOL, d, 2, &v) && NEAR(v, 24.10)); }
    { static const unsigned char d[] = {0xFD, 0xEE}; CHECK(dec(HYB_BATT_COOL, d, 2, &v) && NEAR(v, -5.30)); }
    { static const unsigned char d[] = {0x7F, 0xFF}; CHECK(!dec(HYB_BATT_COOL, d, 2, &v)); }
    {
        static const unsigned char d[] = {0x08, 0xD4, 0x09, 0xBA, 0x09, 0x4C, 0x01};
        static const unsigned char bad[] = {0x08, 0xD4, 0x09, 0xBA, 0x09, 0x4C, 0x00};
        CHECK(dec(HYB_CELL_MIN, d, 7, &v) && NEAR(v, 22.60));
        CHECK(dec(HYB_CELL_MAX, d, 7, &v) && NEAR(v, 24.90));
        CHECK(dec(HYB_CELL_AVG, d, 7, &v) && NEAR(v, 23.80));
        CHECK(!dec(HYB_CELL_MIN, bad, 7, &v) && !dec(HYB_CELL_MAX, bad, 7, &v) && !dec(HYB_CELL_AVG, bad, 7, &v));
    }
    {
        static const unsigned char d[] = {0x00, 0x10, 0x20, 0x08, 0x00, 0x05, 0x00, 0x01, 0x00};
        static const unsigned char bad[] = {0x00, 0x10, 0x20, 0x08, 0x00, 0x05, 0x01, 0x00, 0x01};
        CHECK(dec(HYB_INSULATION, d, 9, &v) && NEAR(v, 8200));
        CHECK(!dec(HYB_INSULATION, bad, 9, &v));
    }
    {
        static const unsigned char d[] = {0x03, 0x84, 0x07, 0x6C};
        CHECK(dec(HYB_CHG_LIMIT, d, 4, &v) && NEAR(v, 90.0));
        CHECK(dec(HYB_DIS_LIMIT, d, 4, &v) && NEAR(v, 190.0));
    }
    { static const unsigned char d[] = {1}; CHECK(dec(HYB_CONTACTORS, d, 1, &v) && NEAR(v, 1)); }
    { static const unsigned char d[] = {4}; CHECK(!dec(HYB_CONTACTORS, d, 1, &v)); }
    { static const unsigned char d[] = {1}; CHECK(dec(HYB_HVIL, d, 1, &v) && NEAR(v, 1)); }
    { static const unsigned char d[] = {2}; CHECK(!dec(HYB_HVIL, d, 1, &v)); }
    { static const unsigned char d[] = {128}; CHECK(dec(HYB_ENG_COOL, d, 1, &v) && NEAR(v, 88)); }
    { static const unsigned char d[] = {0x37, 0x14}; CHECK(dec(HYB_12V, d, 2, &v) && NEAR(v, 14.1)); }
    { static const unsigned char d[] = {0x03, 0x0C}; CHECK(!dec(HYB_POWER, d, 2, &v)); }

    /* short replies never decode */
    {
        static const unsigned char z[16] = {0};
        for (r = 0; r <= HYB_DIS_LIMIT; ++r) {
            static const unsigned need[] = {2, 3, 4, 2, 4, 2, 1, 2, 7, 7, 7, 1, 1, 8, 4, 4};
            CHECK(!hyb_decode((enum hyb_reading)r, "SME_F15", z, need[r] - 1, &v));
        }
    }

    {
        static const unsigned char f15[] = {0x0F, 0x22, 0xC8}, f15b[] = {0x0F, 0x22, 0xC0}, i1[] = {0x0F, 0x1A, 0x00},
                                   s10[] = {0x0F, 0x18, 0x80}, f18[] = {0x0F, 0x1D, 0xB0}, unk[] = {0x0F, 0x99, 0x99};
        CHECK(hyb_sgbd_name(f15, 3) && !strcmp(hyb_sgbd_name(f15, 3), "SME_F15"));
        CHECK(hyb_sgbd_name(f15b, 3) && !strcmp(hyb_sgbd_name(f15b, 3), "SME_F15"));
        CHECK(hyb_sgbd_name(i1, 3) && !strcmp(hyb_sgbd_name(i1, 3), "SME_I1"));
        CHECK(hyb_sgbd_name(s10, 3) && !strcmp(hyb_sgbd_name(s10, 3), "SME_10"));
        CHECK(hyb_sgbd_name(f18, 3) && !strcmp(hyb_sgbd_name(f18, 3), "SME_F18"));
        CHECK(hyb_sgbd_name(unk, 3) == 0);
        CHECK(hyb_sgbd_name(f15, 2) == 0);
        CHECK(hyb_needs_dd68("SME_I1") == 1 && hyb_needs_dd68("SME_10") == 1);
        CHECK(hyb_needs_dd68("SME_F15") == 0 && hyb_needs_dd68(0) == 0);
    }

    if (failures) return 1;
    puts("hybrid proto: ok");
    return 0;
}
