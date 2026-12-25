/* Gearbox oil temperature from the gearbox unit 0x18, for MBoost (collector.c) and MTemps (warm_worker.c).
 * 8HP first, then the DCT reads (docs/superpowers/specs/2026-12-11-dct-gearbox-temp-design.md). The first read
 * that answers is kept for this process; if every read is refused, the gearbox is not asked again until the
 * worker restarts. Returns 1 decoded, 0 refused or unusable, -1 link lost, -3 failed with the link kept (MOST). */
#ifndef GEARBOX_TEMP_H
#define GEARBOX_TEMP_H

#include "diag_link.h"
#include "gauge_core.h"

/* GB_8HP_TU: the 2018 8HP (G05, G20, G29, Supra) has no DA12 but 22 6000; GB_AISIN: 22 403D. Both one byte - 40,
   from BMW's tables (2026-12-25), not seen on a car yet; asked only after every earlier read was refused. */
enum { GB_8HP, GB_MDCT, GB_7DCT, GB_MDCT_OLD, GB_8HP_TU, GB_AISIN, GB_NONE };

static int gearbox_kind = -1;   /* -1 not known yet */
/* Set by the worker on a DDE7/DDE8 diesel: that engine computer has its own copy of the gearbox oil temperature, 22 4F7B
 * (BMW's tables, not seen on a car yet). Used when the gearbox refuses every read, or was silent twice before it ever
 * answered (GitHub issue 68). */
static int gearbox_dde;
static unsigned gearbox_silent;

static inline int gearbox_dde_read(struct diag_link *link, double *out) {
    static const unsigned char req[] = {0x22, 0x4f, 0x7b}, ok[] = {0x62, 0x4f, 0x7b};
    unsigned char reply[16];
    unsigned negative;
    const int size = diag_link_request(link, 0x12, req, 3, ok, 3, reply, sizeof reply, 500, &negative);
    if (size < 0) return size == -2 ? 0 : size;
    /* 0, 40 and 255 (-40, 0 and 215 C) are what an unused value holds, e.g. on a manual car */
    if (size != 4 || !reply[3] || reply[3] == 40 || reply[3] == 255) return 0;
    *out = (double)reply[3] - 40;
    return *out <= 180;
}

static inline int gearbox_read(struct diag_link *link, int kind, double *out) {
    static const unsigned char req[6][3] = {{0x22, 0xda, 0x12}, {0x22, 0xde, 0x31}, {0x22, 0x40, 0xa0}, {0x21, 0x0a},
                                            {0x22, 0x60, 0x00}, {0x22, 0x40, 0x3d}};
    static const unsigned char ok[6][3] = {{0x62, 0xda, 0x12}, {0x62, 0xde, 0x31}, {0x62, 0x40, 0xa0}, {0x61, 0x0a},
                                           {0x62, 0x60, 0x00}, {0x62, 0x40, 0x3d}};
    const unsigned n = kind == GB_MDCT_OLD ? 2 : 3;
    unsigned char reply[64];
    unsigned negative;
    int size = diag_link_request(link, 0x18, req[kind], n, ok[kind], n, reply, sizeof reply, 500, &negative);
    const unsigned char *d = reply + n;
    int raw;
    if (size < 0) return size;
    size -= (int)n;
    switch (kind) {
    case GB_8HP: return bd_decode_did(0xda12, d, (size_t)size, out);
    case GB_MDCT: if (size < 22) return 0; raw = (int16_t)(d[20] << 8 | d[21]); *out = raw; break;
    case GB_7DCT: if (size != 2) return 0; raw = (int16_t)(d[0] << 8 | d[1]); *out = raw / 4.0; break;
    case GB_MDCT_OLD: if (size != 1 || d[0] < 7 || d[0] > 235) return 0; *out = d[0] - 55; break;
    /* 0, 40 and 255 are what an unused value holds */
    default: if (size != 1 || !d[0] || d[0] == 40 || d[0] == 255) return 0; *out = d[0] - 40; break;
    }
    return *out >= -48 && *out <= 180;
}

static inline int gearbox_temperature(struct diag_link *link, double *out) {
    int kind, rc = 0;
    if (gearbox_dde && (gearbox_kind == GB_NONE || (gearbox_kind < 0 && gearbox_silent >= 2))) return gearbox_dde_read(link, out);
    if (gearbox_kind == GB_NONE) return 0;
    if (gearbox_kind >= 0) {
        rc = gearbox_read(link, gearbox_kind, out);
        return rc == -2 ? 0 : rc;
    }
    for (kind = GB_8HP; kind < GB_NONE; ++kind) {
        rc = gearbox_read(link, kind, out);
        if (rc == -2) continue;           /* refused: this gearbox has another read */
        if (rc == 1) gearbox_kind = kind;
        if (rc < 0) ++gearbox_silent;
        return rc;                        /* answered but unusable, or a link problem: try again next time */
    }
    gearbox_kind = GB_NONE;
    return gearbox_dde ? gearbox_dde_read(link, out) : 0;
}

#endif
