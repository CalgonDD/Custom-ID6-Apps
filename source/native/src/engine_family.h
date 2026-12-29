/* Which engine computer answers at 0x12, for MBoost (collector.c) and MTemps (warm_worker.c), asked once per worker
 * (GitHub issue 26, 2026-12-12). Every ID5/ID6 diesel has a DDE whose live values use other DIDs
 * than the petrol DME, and some petrol DIDs mean something else there (4201 is battery voltage on DDE7/8), so the
 * petrol DIDs are only sent once no DDE answered. From BMW's SGBDs (ISTA 4.49.23; DIESEL_DIDS_2026-12-12.md):
 *   A  DDE7.x / DDE8.x (d70bx7a0, d75bx7a0, d73n57e0, d83bx7c0): N47, N57, B37, B47, B57 in F- and G-series.
 *      Ambient 22 4CF0 (u16 x 0.0305 hPa), boost 22 4841 (u16 x 0.1526 hPa absolute).
 *   A_N57  the same, but d73n57e0, d73n57a0 and d72n47a0 (also N47: F25, F10) scale 4841 by 0.091554: at rest
 *          4841 x 0.15259 then reads about 1.67 x ambient (GitHub issue 78; 0.6 x was wrong).
 * 22 F150 names the DDE first (T_GRTB.PRG, group G_MOTOR, checked 2026-12-18), so the scale is not guessed; an index
 * not in engine_index[] falls back to the reads below.
 *   B  DDE9.x (d94bx7a0): B37/B47/B57 TU from 2019. Ambient 22 42AF, boost 22 4210 (s16 hPa).
 * A family is only believed when both its ambient and boost reads answer 2 bytes with plausible pressures.
 *
 * Some DDEs refuse a live value as a plain 22 read (7F 22 31) and give it only through the temporary slot F303, as
 * ISTA reads it: 2C 03 clears the slot, 2C 01 points it at the DID, 22 F3 03 reads it (GitHub issue 18; seen on an
 * F11 530d). The slot is the DDE's working memory, no setting. It is used only on a car whose OBD monitor status
 * (01 01) says diesel, and only for the DIDs refused as a plain read. */
#ifndef ENGINE_FAMILY_H
#define ENGINE_FAMILY_H

#include "diag_link.h"
#include "gauge_core.h"

enum { ENG_UNKNOWN = -1, ENG_PETROL, ENG_DDE_A, ENG_DDE_A_N57, ENG_DDE_B };

static int engine_diesel;   /* a diesel for certain: the F303 slot may be used */

/* One 2-byte DID through the F303 slot. Returns as engine_read2; *refused is set when the DDE refuses the DID. */
__attribute__((unused)) static int engine_slot_read(struct diag_link *link, unsigned did, unsigned *raw, int *refused) {
    static const unsigned char clear[] = {0x2c, 0x03, 0xf3, 0x03}, cleared[] = {0x6c, 0x03, 0xf3, 0x03},
                               defined[] = {0x6c, 0x01, 0xf3, 0x03}, get[] = {0x22, 0xf3, 0x03}, got[] = {0x62, 0xf3, 0x03};
    const unsigned char define[] = {0x2c, 0x01, 0xf3, 0x03, (unsigned char)(did >> 8), (unsigned char)did, 0x01, 0x02};
    static uint64_t quiet_until;
    unsigned char reply[64];
    unsigned negative;
    int n;
    if (bd_mono_ms() < quiet_until) return -3;
    if (!diag_link_hold(link)) return -3;   /* the reply does not name its DID: no other worker in between */
    n = diag_link_request(link, 0x12, clear, 4, cleared, 4, reply, sizeof reply, 500, &negative);
    if (n >= 0 || n == -2) {                /* an empty slot may refuse to be cleared */
        n = diag_link_request(link, 0x12, define, 8, defined, 4, reply, sizeof reply, 500, &negative);
        if (n == -2 && negative != 0x21 && negative != 0x22) *refused = 1;   /* not just busy */
        if (n >= 0) n = diag_link_request(link, 0x12, get, 3, got, 3, reply, sizeof reply, 500, &negative);
    }
    diag_link_release(link);
    if (n == -3) quiet_until = bd_mono_ms() + 5000;   /* its late reply would pass for the next DID's value */
    if (n == -1 || n == -3) return n;
    if (n != 5) return 0;
    *raw = (unsigned)reply[3] << 8 | reply[4];
    return 1;
}

/* 1 = two bytes read into *raw, 0 = refused or another size, -1 = link lost, -3 = failed, link kept (MOST). */
__attribute__((unused)) static int engine_read2(struct diag_link *link, unsigned did, unsigned *raw) {
    enum { PLAIN, SLOT, NEITHER };
    static struct { unsigned did; int way; } ways[16];   /* DIDs refused as a plain read; more than both tables hold */
    static unsigned used;
    unsigned char request[] = {0x22, (unsigned char)(did >> 8), (unsigned char)did};
    unsigned char prefix[] = {0x62, request[1], request[2]}, reply[64];
    unsigned negative, k;
    int n, refused = 0;
    for (k = 0; k < used && ways[k].did != did; ++k) {}
    if (k == used || ways[k].way != SLOT) {
        n = diag_link_request(link, 0x12, request, 3, prefix, 3, reply, sizeof reply, 500, &negative);
        if (n == -1 || n == -3) return n;
        if (n == 5) { *raw = (unsigned)reply[3] << 8 | reply[4]; return 1; }
        if (n != -2 || negative != 0x31 || !engine_diesel || k < used || k == sizeof ways / sizeof ways[0]) return 0;
    }
    n = engine_slot_read(link, did, raw, &refused);
    if (k == used && (n == 1 || refused)) {
        ways[used].did = did;
        ways[used++].way = n == 1 ? SLOT : NEITHER;
        if (n == 1) diag_link_event(link, "12 < 22 %02X %02X through F303: %02X %02X", did >> 8, did & 0xff, *raw >> 8, *raw & 0xff);
    }
    return n;
}

/* A diesel's engine oil temperature. DDE9: 22 4A07. DDE7/8: 22 428E, the value it sends on the bus for the cluster (BMW:
 * "Ausgabewert Motoroeltemperatur fuer LoCAN"), so the app agrees with the cluster; 22 4517 (filtered) read 13 C lower on
 * a warm 125d. A refused or implausible value, or exactly 0.0 C (a B47D20B answers 4517 so for ever, GitHub issue 68),
 * means the next one: 4517, then 4B60 (oil pan). Returns as engine_read2. */
__attribute__((unused)) static int engine_oil_temperature(struct diag_link *link, int family, double *out) {
    static const unsigned dids[] = {0x428e, 0x4517, 0x4b60, 0x4a07};
    const unsigned last = family == ENG_DDE_B ? 3 : 2;
    unsigned i, raw = 0;
    for (i = family == ENG_DDE_B ? 3 : 0; i <= last; ++i) {
        unsigned char data[2];
        double value;
        const int rc = engine_read2(link, dids[i], &raw);
        if (rc < 0) return rc;
        data[0] = (unsigned char)(raw >> 8);
        data[1] = (unsigned char)raw;
        if (rc != 1 || !bd_decode_did(dids[i], data, 2, &value)) continue;
        if (i < last && value > -0.005 && value < 0.005) continue;   /* never filled in */
        *out = value;
        return 1;
    }
    return 0;
}

/* The DDE family for a 22 F150 index, ENG_UNKNOWN when not listed. 4841 scale checked in each SGBD's SG_FUNKTIONEN. */
__attribute__((unused)) static int engine_index(unsigned long index) {
    static const struct { unsigned long index; int family; } dde[] = {
        {0x0F1F90, ENG_DDE_A}, {0x0F1FA0, ENG_DDE_A},                                         /* d70bx7a0 */
        {0x0F1F70, ENG_DDE_A}, {0x0F1F80, ENG_DDE_A},                                         /* d75bx7a0 */
        {0x0F1FE8, ENG_DDE_A}, {0x0F1FF0, ENG_DDE_A}, {0x0F1FF4, ENG_DDE_A}, {0x0F1FF8, ENG_DDE_A},
        {0x0F2670, ENG_DDE_A}, {0x0F2674, ENG_DDE_A}, {0x0F2678, ENG_DDE_A}, {0x0F267C, ENG_DDE_A}, /* d83bx7c0 */
        {0x0F1740, ENG_DDE_A_N57}, {0x0F18A0, ENG_DDE_A_N57}, {0x0F1920, ENG_DDE_A_N57},      /* d72n47a0 */
        {0x0F10A0, ENG_DDE_A_N57},                                                            /* d73n57a0 */
        {0x0F17B0, ENG_DDE_A_N57}, {0x0F17B4, ENG_DDE_A_N57}, {0x0F17B8, ENG_DDE_A_N57},
        {0x0F17BC, ENG_DDE_A_N57}, {0x0F1EF0, ENG_DDE_A_N57},                                 /* d73n57e0 */
        {0x0F2C80, ENG_DDE_B}};   /* d94bx7a0: from issue 78's newer T_GRTB, not in our 2018 copy */
    unsigned i;
    for (i = 0; i < sizeof dde / sizeof dde[0]; ++i)
        if (dde[i].index == index) return dde[i].family;
    return ENG_UNKNOWN;
}

/* ENG_UNKNOWN when the link failed before an answer. */
__attribute__((unused)) static int engine_probe(struct diag_link *link) {
    static const unsigned char ask_index[] = {0x22, 0xf1, 0x50}, index_ok[] = {0x62, 0xf1, 0x50};
    unsigned char reply[16];
    unsigned amb = 0, boost = 0, negative;
    int rc = diag_link_request(link, 0x12, ask_index, 3, index_ok, 3, reply, sizeof reply, 500, &negative);
    if (rc == -1) return ENG_UNKNOWN;
    if (rc == 6) {
        const int family = engine_index((unsigned long)reply[3] << 16 | (unsigned long)reply[4] << 8 | reply[5]);
        if (family != ENG_UNKNOWN) return family;
    }
    rc = engine_read2(link, 0x4cf0, &amb);
    if (rc < 0) return ENG_UNKNOWN;
    if (rc == 1 && amb * 0.03051804 >= 700 && amb * 0.03051804 <= 1100) {
        rc = engine_read2(link, 0x4841, &boost);
        if (rc < 0) return ENG_UNKNOWN;
        if (rc == 1) {
            const double ratio = boost * 0.15259022 / (amb * 0.03051804);
            /* shortcut: an unlisted index; N57 told apart by its scale at rest (0.15259 / 0.091554 = 1.67, not car-tested).
               Only at 0 km/h (full review S9): a DDE7/8 driving at 1.4-1.95 bar abs reads the same; it keeps its own
               scale, and the next page open (a fresh worker) asks again. */
            if (ratio > 1.4 && ratio < 1.95) {
                static const unsigned char ask_speed[] = {0x01, 0x0d}, speed_ok[] = {0x41, 0x0d};
                unsigned char speed[8];
                rc = diag_link_request(link, 0x12, ask_speed, 2, speed_ok, 2, speed, sizeof speed, 500, &negative);
                if (rc == -1) return ENG_UNKNOWN;
                if (rc >= 3 && speed[2] == 0) return ENG_DDE_A_N57;
                diag_link_event(link, "engine: unlisted diesel at %.2f x ambient while not at rest, DDE7/8 scale kept",
                                ratio);
            }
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

/* Which engine computer this is; ENG_UNKNOWN when the link failed before an answer (ask again next cycle). After 3
   such cycles it is taken as petrol, or as DDE7/DDE8 when it said diesel. */
__attribute__((unused)) static int engine_family(struct diag_link *link) {
    static int tries;
    int family = engine_probe(link);
    if (family > ENG_PETROL) engine_diesel = 1;
    if (family == ENG_PETROL && !engine_diesel) {
        static const unsigned char monitor[] = {0x01, 0x01}, ok[] = {0x41, 0x01};
        unsigned char reply[16];
        unsigned negative;
        const int n = diag_link_request(link, 0x12, monitor, 2, ok, 2, reply, sizeof reply, 500, &negative);
        if (n == -1 || n == -3) family = ENG_UNKNOWN;
        else if (n >= 4 && (reply[3] & 0x08)) {   /* byte B bit 3: compression ignition */
            engine_diesel = 1;
            family = engine_probe(link);          /* again, now with the slot */
        }
    }
    if (family == ENG_UNKNOWN) {
        diag_link_drop(link);                     /* HSFZ: a late reply must not reach the next request */
        if (++tries >= 3) family = ENG_PETROL;
    }
    /* A diesel that answers neither way gets dashes; the petrol DIDs mean other things on it. */
    if (family == ENG_PETROL && engine_diesel) family = ENG_DDE_A;
    if (family != ENG_UNKNOWN) diag_link_event(link, "engine: %s", engine_name(family));
    return family;   /* engine_probe asked 22 F150 first: the log has which DDE (issue 54) */
}

/* With the engine off a petrol DME answers 01 5C with exactly 0 C (seen on a car 2026-12-24: 81 C, two seconds later 0,
 * coolant still 82). Asked only after such a 0: 1 when the engine is off and the coolant above 20 C, so the 0 is no
 * reading; 0 when it may be real frost (also when a read is refused); -1 or -3 as diag_link_request. */
__attribute__((unused)) static int oil_zero_is_empty(struct diag_link *link) {
    unsigned char reply[16];
    unsigned negative;
    int n = diag_link_request(link, 0x12, (const unsigned char *)"\x01\x0c", 2, (const unsigned char *)"\x41\x0c", 2,
                              reply, sizeof reply, 450, &negative);
    if (n == -1 || n == -3) return n;
    if (n != 4 || reply[2] || reply[3]) return 0;
    n = diag_link_request(link, 0x12, (const unsigned char *)"\x01\x05", 2, (const unsigned char *)"\x41\x05", 2,
                          reply, sizeof reply, 450, &negative);
    if (n == -1 || n == -3) return n;
    return n == 3 && reply[2] > 60;   /* A - 40 */
}

#endif
