/* MHybrid's requests and decoders. Layouts: the 2026-12-10 handoff facts (BMW's EDIABAS files for SME_F15 etc.;
 * facts only, no BMW file in this repo). Big-endian throughout. */
#include "hybrid_proto.h"
#include <string.h>

static const struct { unsigned char ecu, a, b, n; } kReq[HYB_POWER] = {
    {0x07, 0xDD, 0xBC, 3}, /* CHARGE */          {0x07, 0xDD, 0xC4, 3}, /* REAL_CHARGE */
    {0x07, 0x63, 0x35, 3}, /* HEALTH */          {0x07, 0xDD, 0xB4, 3}, /* VOLT */
    {0x07, 0xDD, 0x69, 3}, /* CURRENT */         {0x07, 0xDD, 0x6C, 3}, /* BATT_COOL */
    {0x12, 0x05, 0, 2},    /* ENG_COOL 01 05 */  {0x12, 0x42, 0, 2},    /* 12V 01 42 */
    {0x07, 0xDD, 0xC0, 3}, {0x07, 0xDD, 0xC0, 3}, {0x07, 0xDD, 0xC0, 3},   /* CELL_MIN/MAX/AVG */
    {0x07, 0xDD, 0x60, 3}, /* CONTACTORS */      {0x07, 0xDD, 0x64, 3}, /* HVIL */
    {0x07, 0xDD, 0x6A, 3}, /* INSULATION */      {0x07, 0xDD, 0x7D, 3}, {0x07, 0xDD, 0x7D, 3}, /* LIMITS */
};

int hyb_request_for(enum hyb_reading r, int fallback, struct hyb_request *out) {
    if ((unsigned)r >= HYB_POWER) return 0;
    memset(out, 0, sizeof *out);
    out->ecu = kReq[r].ecu;
    out->n = kReq[r].n;
    if (out->n == 2) {
        out->uds[0] = 0x01;
        out->uds[1] = kReq[r].a;
    } else {
        out->uds[0] = 0x22;
        out->uds[1] = kReq[r].a;
        out->uds[2] = (r == HYB_VOLT && fallback) ? 0x68 : kReq[r].b;
    }
    return 1;
}

int hyb_request_sgbd(struct hyb_request *out) {
    memset(out, 0, sizeof *out);
    out->ecu = 0x07;
    out->n = 3;
    out->uds[0] = 0x22;
    out->uds[1] = 0xF1;
    out->uds[2] = 0x50;
    return 1;
}

static unsigned u16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static int s16(const unsigned char *p) { unsigned v = u16(p); return v >= 0x8000u ? (int)v - 0x10000 : (int)v; }
static unsigned long u32(const unsigned char *p) {
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

int hyb_decode(enum hyb_reading r, const char *sgbd, const unsigned char *d, unsigned n, double *out) {
    double v;
    switch (r) {
    case HYB_CHARGE:
        if (n < 2) return 0;
        v = u16(d) / 10.0;
        if (v < 0.5 || v > 100.0) return 0;
        break;
    case HYB_REAL_CHARGE:
        /* the flag means "good" as 1 on SME_F15 / SME_I1, as 0 on SME_10 / SME_F18 (BMW's files) */
        if (n < 3 || strncmp(sgbd, "SME_", 4)) return 0;
        if (d[2] != (!strcmp(sgbd, "SME_10") || !strcmp(sgbd, "SME_F18") ? 0 : 1)) return 0;
        v = u16(d) / 100.0;
        if (v > 100.0) return 0;
        break;
    case HYB_HEALTH:
        if (n < 4 || u32(d) > 100ul) return 0;
        v = (double)u32(d);
        break;
    case HYB_VOLT:
        if (n < 2) return 0;
        v = u16(d) / 100.0;
        break;
    case HYB_CURRENT: {
        unsigned long raw;
        if (n < 4) return 0;
        raw = u32(d);
        v = (raw >= 0x80000000ul ? -(double)(0xFFFFFFFFul - raw + 1ul) : (double)raw) / 100.0;
        break;
    }
    case HYB_BATT_COOL:
        if (n < 2 || u16(d) == 0x7FFFu) return 0;
        v = s16(d) / 100.0;
        break;
    case HYB_ENG_COOL:
        if (n < 1) return 0;
        v = (double)d[0] - 40.0;
        break;
    case HYB_12V:
        if (n < 2) return 0;
        v = u16(d) / 1000.0;
        break;
    case HYB_CELL_MIN: case HYB_CELL_MAX: case HYB_CELL_AVG:
        if (n < 7 || d[6] != 1) return 0;
        v = s16(d + 2 * (r - HYB_CELL_MIN)) / 100.0;
        break;
    case HYB_CONTACTORS:
        if (n < 1 || d[0] > 3) return 0;
        v = d[0];
        break;
    case HYB_HVIL:
        if (n < 1 || d[0] > 1) return 0;
        v = d[0];
        break;
    case HYB_INSULATION:   /* after-run, running, internal; then their valid bytes: the running value */
        if (n < 8 || d[7] != 1) return 0;
        v = u16(d + 2);
        break;
    case HYB_CHG_LIMIT: case HYB_DIS_LIMIT:
        if (n < 4) return 0;
        v = u16(d + 2 * (r - HYB_CHG_LIMIT)) / 10.0;
        break;
    default:
        return 0;
    }
    *out = v;
    return 1;
}

const char *hyb_sgbd_name(const unsigned char *d, unsigned n) {
    unsigned long k;
    if (n < 3) return 0;
    k = (unsigned long)d[0] << 16 | (unsigned long)d[1] << 8 | d[2];
    switch (k) {
    case 0x0F22C0ul: case 0x0F22C8ul: return "SME_F15";
    case 0x0F1A00ul: return "SME_I1";
    case 0x0F1880ul: return "SME_10";
    case 0x0F1DB0ul: return "SME_F18";
    default: return 0;
    }
}

int hyb_needs_dd68(const char *sgbd) {
    return sgbd && (!strcmp(sgbd, "SME_I1") || !strcmp(sgbd, "SME_10"));
}
