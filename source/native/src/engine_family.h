/* Which engine computer answers at 0x12, for MBoost (collector.c) and MTemps (warm_worker.c), asked once per worker
 * with reads only (GitHub issue 26, 2026-12-12). Every ID5/ID6 diesel has a DDE whose live values use other DIDs
 * than the petrol DME, and some petrol DIDs mean something else there (4201 is battery voltage on DDE7/8), so the
 * petrol DIDs are only sent once no DDE answered. From BMW's SGBDs (ISTA 4.49.23; DIESEL_DIDS_2026-12-12.md):
 *   A  DDE7.x / DDE8.x (d70bx7a0, d75bx7a0, d73n57e0, d83bx7c0): N47, N57, B37, B47, B57 in F- and G-series.
 *      Ambient 22 4CF0 (u16 x 0.0305 hPa), boost 22 4841 (u16 x 0.1526 hPa absolute).
 *   A_N57  the same, but d73n57e0 scales 4841 by 0.091554: at rest it then reads about 0.6 x ambient.
 *   B  DDE9.x (d94bx7a0): B37/B47/B57 TU from 2019. Ambient 22 42AF, boost 22 4210 (s16 hPa).
 * A family is only believed when both its ambient and boost reads answer 2 bytes with plausible pressures. */
#ifndef ENGINE_FAMILY_H
#define ENGINE_FAMILY_H

#include "diag_link.h"

enum { ENG_UNKNOWN = -1, ENG_PETROL, ENG_DDE_A, ENG_DDE_A_N57, ENG_DDE_B };

/* 1 = two bytes read into *raw, 0 = refused or another size, -1 = link lost, -3 = failed, link kept (MOST). */
__attribute__((unused)) static int engine_read2(struct diag_link *link, unsigned did, unsigned *raw) {
    unsigned char request[] = {0x22, (unsigned char)(did >> 8), (unsigned char)did};
    unsigned char prefix[] = {0x62, request[1], request[2]}, reply[64];
    unsigned negative;
    int n = diag_link_request(link, 0x12, request, 3, prefix, 3, reply, sizeof reply, 500, &negative);
    if (n == -1 || n == -3) return n;
    if (n != 5) return 0;
    *raw = (unsigned)reply[3] << 8 | reply[4];
    return 1;
}

/* ENG_UNKNOWN when the link failed before an answer (ask again next cycle). */
__attribute__((unused)) static int engine_family(struct diag_link *link) {
    unsigned amb = 0, boost = 0;
    int rc = engine_read2(link, 0x4cf0, &amb);
    if (rc < 0) return ENG_UNKNOWN;
    if (rc == 1 && amb * 0.03051804 >= 700 && amb * 0.03051804 <= 1100) {
        rc = engine_read2(link, 0x4841, &boost);
        if (rc < 0) return ENG_UNKNOWN;
        if (rc == 1) {
            const double ratio = boost * 0.15259022 / (amb * 0.03051804);
            /* shortcut: N57 told apart by its scale at rest (INFERRED, not car-tested); SVK/KIS would be exact */
            if (ratio > .45 && ratio < .75) return ENG_DDE_A_N57;
            if (boost * 0.15259022 >= 500 && boost * 0.15259022 <= 4500) return ENG_DDE_A;
        }
    }
    rc = engine_read2(link, 0x42af, &amb);
    if (rc < 0) return ENG_UNKNOWN;
    if (rc == 1 && (int16_t)amb >= 700 && (int16_t)amb <= 1100) {
        rc = engine_read2(link, 0x4210, &boost);
        if (rc < 0) return ENG_UNKNOWN;
        if (rc == 1 && (int16_t)boost >= 500 && (int16_t)boost <= 4500) return ENG_DDE_B;
    }
    return ENG_PETROL;
}

__attribute__((unused)) static const char *engine_name(int family) {
    return family == ENG_DDE_A ? "diesel DDE7/DDE8" : family == ENG_DDE_A_N57 ? "diesel DDE7 (N57)"
         : family == ENG_DDE_B ? "diesel DDE9" : "petrol DME";
}

#endif
