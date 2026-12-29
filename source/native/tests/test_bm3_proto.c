/* src/bm3_proto.c: the bootmod3 marker matcher and the request bytes. The marker layouts are the ones iDriveDeck's
 * tests build (MIT, entrynav/tests/test_bm3.c at 9ded391). Host test, no I/O. */
#include "bm3_proto.h"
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

static int same(const unsigned char *got, size_t n, const unsigned char *want, size_t wn) {
    return n == wn && !memcmp(got, want, n);
}
#define SAME(got, n, ...)                                                                                         \
    do {                                                                                                          \
        static const unsigned char want_[] = {__VA_ARGS__};                                                       \
        CHECK(same(got, n, want_, sizeof want_));                                                                 \
    } while (0)

static int idx(const char *rom) {
    unsigned i;
    for (i = 0; i < bm3_profile_count(); ++i)
        if (!strcmp(bm3_rom((int)i), rom)) return (int)i;
    return -1;
}

/* BM3_, <block> binary bytes (64 or 80, no '#'), ~|~, underscores, #token, NUL, the rest 0xFF. */
static void binary_marker(unsigned char *m, unsigned block, const char *token) {
    unsigned i, at = 4;
    memset(m, 0xFF, BM3_MARKER_SIZE);
    memcpy(m, "BM3_", 4);
    for (i = 0; i < block; ++i) m[at++] = (unsigned char)(0x11 + i * 7 == '#' ? 0x24 : 0x11 + i * 7);
    memcpy(m + at, "~|~", 3);
    at += 3;
    memset(m + at, '_', 30);
    at += 30;
    m[at++] = '#';
    memcpy(m + at, token, strlen(token));
    m[at + strlen(token)] = 0;
}

/* The F-series MEVD17 layout: #DST, the 64-byte layout, the stock ROM's tag, then bootmod3's. */
static void mevd17_marker(unsigned char *m, const char *stock, const char *token) {
    unsigned char inner[BM3_MARKER_SIZE];
    unsigned at;
    binary_marker(inner, 64, "X");
    memset(m, 0xFF, BM3_MARKER_SIZE);
    memcpy(m, "#DST", 4);
    memcpy(m + 4, inner, 4 + 64 + 3);
    at = 4 + 4 + 64 + 3;
    memset(m + at, '_', 4);
    at += 4;
    at += (unsigned)sprintf((char *)m + at, "#%s", stock);
    memset(m + at, '_', 6);
    at += 6;
    sprintf((char *)m + at, "#%s", token);
}

/* The S58 layout: BM3_, binary without '#', the only '#' at byte 101, ROM + build + _ + more, NUL. */
static void hash_marker(unsigned char *m, const char *tag) {
    unsigned i;
    memset(m, 0, BM3_MARKER_SIZE);
    memcpy(m, "BM3_", 4);
    for (i = 4; i < 101; ++i) {
        unsigned char v = (unsigned char)((i * 37 + 11) & 0xFF);
        m[i] = v == 0x23 ? 0x24 : v;
    }
    m[101] = '#';
    memcpy(m + 102, tag, strlen(tag));
}

/* The older text layout: BM3_R... somewhere, #ROM. */
static void text_marker(unsigned char *m, const char *roms) {
    memset(m, 0, BM3_MARKER_SIZE);
    sprintf((char *)m, "xxBM3_REV1 %s end", roms);
}

int main(void) {
    unsigned char m[BM3_MARKER_SIZE], out[64], table[24];
    size_t n;
    int row, i;

    CHECK(bm3_profile_count() == 150);

    /* Markers */
    binary_marker(m, 64, "R4C9H5V02OKLX0");
    CHECK(bm3_has_marker(m));
    CHECK(bm3_match(m) == idx("R4C9H5V02") && idx("R4C9H5V02") >= 0);
    binary_marker(m, 80, "R4C9H5V02OKLX0");
    CHECK(bm3_match(m) == idx("R4C9H5V02"));
    binary_marker(m, 64, "UNKNOWN12OKLX0");
    CHECK(bm3_has_marker(m) && bm3_match(m) == -1);
    binary_marker(m, 64, "R4C9H5V02");                  /* no build characters */
    CHECK(bm3_match(m) == -1);
    mevd17_marker(m, "EPST:R1C9J8B3B", "R1C900000CEKXA");
    CHECK(bm3_has_marker(m) && bm3_match(m) == idx("R1C900000") && idx("R1C900000") >= 0);
    hash_marker(m, "F4C9L8R02GGGJM_G87_RWD_USA_");
    CHECK(bm3_match(m) == idx("F4C9L8R02") && idx("F4C9L8R02") >= 0);
    hash_marker(m, "ZZZZZZZZZGGGJM_G87_RWD_USA_");
    CHECK(bm3_match(m) == -1);
    text_marker(m, "#011000");
    CHECK(bm3_has_marker(m) && bm3_match(m) == idx("011000"));
    text_marker(m, "#011000 #R4C9H5V02");             /* names two rows */
    CHECK(bm3_match(m) == -2);
    memset(m, 0xFF, sizeof m);
    CHECK(!bm3_has_marker(m) && bm3_match(m) == -1);

    /* Marker reads */
    {
        static const unsigned char a[4] = {0x80, 0x7F, 0xFE, 0x50};
        n = bm3_req_plain_read(a, out);
        SAME(out, n, 0x23, 0x14, 0x80, 0x7F, 0xFE, 0x50, 0xFF);
        n = bm3_req_define(a, out);
        SAME(out, n, 0x2C, 0x02, 0xF3, 0x01, 0x24, 0x80, 0x7F, 0xFE, 0x50, 0x00, 0xFF);
    }
    n = bm3_req_clear(out);
    SAME(out, n, 0x2C, 0x03, 0xF3, 0x01);
    n = bm3_req_read_f301(out);
    SAME(out, n, 0x22, 0xF3, 0x01);
    CHECK(bm3_fallthrough_nrc(0x31) == 1 && bm3_fallthrough_nrc(0x11) && bm3_fallthrough_nrc(0x7F) && bm3_fallthrough_nrc(0x72) && bm3_fallthrough_nrc(0x33));
    CHECK(bm3_fallthrough_nrc(0x22) == 0 && bm3_fallthrough_nrc(0x35) == 0);

    /* S55: the marker comes from a routine, per software module of the DME's list (22 F101). The marker layout is the
       one iDriveDeck's PR 252 found on two cars. */
    {
        static const unsigned char known[8] = {0x08, 0x00, 0x00, 0x40, 0x01, 0x1E, 0x00, 0x01};
        static const unsigned char other[8] = {0x08, 0x00, 0x00, 0x40, 0x01, 0x22, 0x00, 0x05};
        unsigned char list[14 + 24] = {0x62, 0xF1, 0x01, 0x01, 0x01, 0x00, 0x03, 0x18, 0x10, 0x14, 0x08, 0x08, 0x08, 0x08}, sw[4][8];
        n = bm3_req_s55_marker(known, out);
        SAME(out, n, 0x31, 0x01, 0x02, 0x05, 0x08, 0x00, 0x00, 0x40, 0x01, 0x1E, 0x00, 0x01);
        memcpy(list + 14, "\x06\x00\x00\x12\x34\x01\x02\x03", 8);
        memcpy(list + 22, known, 8);
        memcpy(list + 30, other, 8);
        CHECK(bm3_s55_software(list, sizeof list, sw, 4) == 2 && !memcmp(sw[0], known, 8) && !memcmp(sw[1], other, 8));
        CHECK(bm3_s55_software(list, sizeof list, sw, 1) == 1);
        list[6] = 200;                                      /* more modules than bytes */
        CHECK(bm3_s55_software(list, sizeof list, sw, 4) == 0);
        CHECK(bm3_s55_software(list, 5, sw, 4) == 0);

        memset(m, 0, sizeof m);
        CHECK(!bm3_s55_has_marker(m));
        memcpy(m + 9, "#MEVD17.2.G________#C1#DST#BM3_", 31);
        memcpy(m + 104, "~|~________#", 12);
        CHECK(!bm3_s55_has_marker(m));
        memcpy(m + 124, "#500_S55_", 9);
        CHECK(bm3_s55_has_marker(m));
        CHECK(bm3_s55_match(m, known) == idx("020000"));
        CHECK(bm3_s55_match(m, other) == idx("020000"));     /* any S55 marker: 020000 (020001 has the same addresses) */
        memcpy(m + 116, "020001", 6);
        CHECK(bm3_s55_match(m, other) == idx("020001"));     /* when bootmod3 names it */
        memcpy(m + 116, "0200019", 7);
        CHECK(bm3_s55_match(m, other) == idx("020000"));
        /* 2026-12-18 S55 (Y21432J, bootmod3 shows ROM 020000): software 08000040051E0001, the stock software id at
           +116, not a ROM. Only the text the match reads is copied from the car's reply. */
        memset(m, 0, sizeof m);
        memcpy(m + 9, "#MEVD17.2.G________#C1#DST#BM3_", 31);
        memcpy(m + 104, "~|~________#6MC9ECCB#500_S55_BG2_EU6_DKG_239", 44);
        {
            static const unsigned char car[8] = {0x08, 0x00, 0x00, 0x40, 0x05, 0x1E, 0x00, 0x01};
            CHECK(bm3_s55_has_marker(m) && bm3_s55_match(m, car) == idx("020000"));
        }
        /* Issue 71 (2026-12-18, M4 Competition, software 08000060131E0001): its marker names calibration 509, not 500.
           Only the text the match reads is copied from the car's reply. */
        memcpy(m + 104, "~|~________#6MC9EEEB#509_S55_Comp_EU6c_DKG_OPF_42_", 50);
        CHECK(bm3_s55_has_marker(m) && bm3_s55_match(m, other) == idx("020000"));
        memcpy(m + 124, "#5x9_S55_", 9);
        CHECK(!bm3_s55_has_marker(m));                       /* still three digits */
        memcpy(m + 124, "#509_S58_", 9);
        CHECK(!bm3_s55_has_marker(m));                       /* and still an S55 */
        /* 2026-12-24 F87 M2 N55 (Y21432J, bootmod3 shows ROM 011000): the same layout with "#490_N55_". Its ROM is
           not in the marker (the stock software id is), so only this car's calibration module is given the row;
           another N55 has a marker (flap, sound) but no row (no map or burble writes to a guessed address). */
        memset(m, 0, sizeof m);
        memcpy(m + 9, "#MEVD17.2.G________#C1#DST#BM3_", 31);
        memcpy(m + 104, "~|~________#75Z9G0EB#490_N55_F087_EU6_DKG_038", 45);
        {
            static const unsigned char m2[8] = {0x08, 0x00, 0x00, 0xD0, 0x01, 0x1E, 0x00, 0x01};
            CHECK(bm3_s55_has_marker(m) && bm3_s55_match(m, m2) == idx("011000"));
            CHECK(bm3_s55_match(m, other) == -1);
        }
        memcpy(m + 124, "#490_N54_", 9);
        CHECK(!bm3_s55_has_marker(m));
    }

    /* Maps */
    n = bm3_req_map(idx("R4C9H5V02"), 2, out);
    SAME(out, n, 0x3E, 0x14, 0x60, 0x03, 0x80, 0x06, 0x02, 0x01, 0x01);
    n = bm3_req_map(idx("011000"), 3, out);
    SAME(out, n, 0x3D, 0x14, 0xD0, 0x01, 0xD0, 0x06, 0x02, 0x02, 0x01);
    CHECK(bm3_req_map(idx("011000"), 0, out) == 0 && bm3_req_map(idx("011000"), 5, out) == 0);
    CHECK(bm3_req_map(-1, 1, out) == 0);
    n = bm3_req_map_read(idx("011000"), out);
    SAME(out, n, 0x23, 0x14, 0xD0, 0x01, 0xD0, 0x06, 0x01);
    CHECK(bm3_write_ack_size(idx("R4C9H5V02")) == 2 && bm3_write_ack_size(idx("011000")) == 1);

    /* Burbles */
    row = idx("011000");
    CHECK(bm3_burbles_ok(row));
    bm3_burble_table(row, 2, table);
    for (i = 0; i < 24; ++i) CHECK(table[i] == 0xF0);
    bm3_burble_table(row, 0, table);
    for (i = 0; i < 24; ++i) CHECK(table[i] == 0x00);
    n = bm3_req_burble_enable(row, 1, out);
    SAME(out, n, 0x3D, 0x14, 0xD0, 0x01, 0xD0, 0x99, 0x01, 0x01);
    n = bm3_req_burble_timing(row, 1, out);
    CHECK(n == 7 + 24 && out[0] == 0x3D && out[2] == 0xD0 && out[4] == 0xD1 && out[5] == 0x16 && out[6] == 24 &&
          out[7] == 0xF8 && out[30] == 0xF8);
    n = bm3_req_burble_enable_read(row, out);
    SAME(out, n, 0x23, 0x14, 0xD0, 0x01, 0xD0, 0x99, 0x01);
    n = bm3_req_burble_timing_read(row, out);
    SAME(out, n, 0x23, 0x14, 0xD0, 0x01, 0xD1, 0x16, 24);
    CHECK(bm3_req_burble_timing(row, 4, out) == 0);

    /* Flap and Active Sound */
    n = bm3_req_flap(0, out);
    SAME(out, n, 0x2F, 0x60, 0xFD, 0x00);
    n = bm3_req_flap(1, out);
    SAME(out, n, 0x2F, 0x60, 0xFD, 0x03, 0x14, 0xFE);
    n = bm3_req_flap(2, out);
    SAME(out, n, 0x2F, 0x60, 0xFD, 0x03, 0x23, 0x28);
    CHECK(bm3_req_flap(3, out) == 0);
    n = bm3_req_flap_s55(1, out);
    SAME(out, n, 0x2F, 0x60, 0xFD, 0x03, 0x14, 0x7A, 0xFA, 0xFF);
    n = bm3_req_flap_s55(2, out);
    SAME(out, n, 0x2F, 0x60, 0xFD, 0x03, 0xEB, 0x85, 0xFA, 0xFF);
    CHECK(bm3_req_flap_s55(0, out) == 0 && bm3_req_flap_s55(3, out) == 0);
    n = bm3_req_sound(1, out);
    SAME(out, n, 0x2E, 0x5F, 0xFD, 0x00);
    n = bm3_req_sound(0, out);
    SAME(out, n, 0x2E, 0x5F, 0xFD, 0x01);

    if (failures) {
        fprintf(stderr, "bm3 proto: %d failure(s)\n", failures);
        return 1;
    }
    puts("bm3 proto: ok");
    return 0;
}
