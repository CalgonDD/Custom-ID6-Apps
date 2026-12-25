/* See bm3_proto.h. MIT notice: the matcher and request bytes follow iDriveDeck at 9ded391 (THIRD_PARTY_NOTICES). */
#include "bm3_proto.h"
#include "bm3_profiles.h"
#include <string.h>

#define COUNT ((int)(sizeof profiles / sizeof profiles[0]))

const unsigned char bm3_marker_addresses[4][4] = {
    {0x80, 0x7F, 0xFE, 0x50}, {0x09, 0x77, 0xFE, 0x4C}, {0x80, 0x1F, 0xFD, 0xAC}, {0x80, 0x05, 0xFE, 0x1E}};

unsigned bm3_profile_count(void) { return (unsigned)COUNT; }
const char *bm3_rom(int p) { return p >= 0 && p < COUNT ? profiles[p].rom : "?"; }
static int valid(int p) { return p >= 0 && p < COUNT; }
static int upper_alnum(unsigned c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }


/* Rows whose ROM is the tag's first characters, with exactly `build` characters after it (-1: any length
 * accepted only as a whole word). Returns the row, -1 none, -2 several. */
static int rows_for_tag(const unsigned char *tag, size_t n, size_t build) {
    int i, found = -1;
    for (i = 0; i < COUNT; ++i) {
        size_t k = strlen(profiles[i].rom);
        if (n != k + build || memcmp(tag, profiles[i].rom, k)) continue;
        if (found >= 0) return -2;
        found = i;
    }
    return found;
}

/* Binary layout: [#DST]BM3_ <64|80 bytes> ~|~ then underscores and #tags to a NUL; the ROM tag is the last,
 * ROM + 5 build characters, [A-Z0-9] only. Returns 1 with the tag's place, 0 if not this layout. */
static int binary_tag(const unsigned char *m, size_t *start, size_t *len) {
    static const size_t blocks[] = {64, 80};
    size_t base = memcmp(m, "#DST", 4) ? 0 : 4, b;
    for (b = 0; b < 2; ++b) {
        size_t i = base + 4 + blocks[b], s;
        if (i + 4 > BM3_MARKER_SIZE || memcmp(m + i, "~|~_", 4)) continue;
        i += 3;
        for (;;) {
            while (i < BM3_MARKER_SIZE && m[i] == '_') ++i;
            if (i >= BM3_MARKER_SIZE || m[i] != '#') return 0;
            s = ++i;
            while (i < BM3_MARKER_SIZE && m[i] >= 0x20 && m[i] < 0x7F && m[i] != '_' && m[i] != '#') ++i;
            if (i >= BM3_MARKER_SIZE || i == s) return 0;
            if (m[i] == 0) break;
            if (m[i] != '_') return 0;
        }
        for (*start = s; s < i; ++s)
            if (!upper_alnum(m[s])) return 0;
        *len = i - *start;
        return 1;
    }
    return 0;
}

/* S58 layout: BM3_, the only # at byte 101, ROM (9) + build (5) + _ + [A-Z0-9_]..., NUL. */
static int hash_layout(const unsigned char *m) {
    size_t i, nul;
    if (memcmp(m, "BM3_", 4) || m[101] != '#') return 0;
    for (i = 0; i < BM3_MARKER_SIZE; ++i)
        if (m[i] == '#' && i != 101) return 0;
    for (nul = 102; nul < BM3_MARKER_SIZE && m[nul]; ++nul) {
    }
    if (nul >= BM3_MARKER_SIZE || nul - 102 < 15 || m[116] != '_') return 0;
    for (i = 102; i < nul; ++i)
        if (!upper_alnum(m[i]) && m[i] != '_') return 0;
    for (i = 102; i < 116; ++i)
        if (m[i] == '_') return 0;
    return 1;
}

static int contains(const unsigned char *m, const char *needle) {
    size_t n = strlen(needle), i;
    for (i = 0; i + n <= BM3_MARKER_SIZE; ++i)
        if (!memcmp(m + i, needle, n)) return 1;
    return 0;
}

int bm3_has_marker(const unsigned char *m) {
    return !memcmp(m, "BM3_", 4) || !memcmp(m, "#DSTBM3_", 8) || contains(m, "BM3_R");
}

int bm3_match(const unsigned char *m) {
    size_t start, len;
    int i, found = -1;
    if (binary_tag(m, &start, &len)) return rows_for_tag(m + start, len, 5);
    if (hash_layout(m)) return rows_for_tag(m + 102, 9, 0);
    if (!contains(m, "BM3_R")) return -1;
    for (i = 0; i < COUNT; ++i) { /* older text layout: #ROM as a whole word */
        size_t k = strlen(profiles[i].rom), j;
        for (j = 0; j + k + 1 <= BM3_MARKER_SIZE; ++j) {
            if (m[j] != '#' || memcmp(m + j + 1, profiles[i].rom, k)) continue;
            if (j + k + 1 < BM3_MARKER_SIZE && upper_alnum(m[j + k + 1])) continue;
            if (found >= 0 && found != i) return -2;
            found = i;
        }
    }
    return found;
}

int bm3_s55_software(const unsigned char *r, size_t n, unsigned char out[][BM3_SOFTWARE_SIZE], int max) {
    size_t count, i;
    int found = 0;
    if (n < 7) return 0;
    count = (size_t)r[5] << 8 | r[6]; /* the modules are the last count * 8 bytes */
    if (count * BM3_SOFTWARE_SIZE > n - 7) return 0;
    for (i = n - count * BM3_SOFTWARE_SIZE; i < n && found < max; i += BM3_SOFTWARE_SIZE)
        if (r[i] == 0x08) memcpy(out[found++], r + i, BM3_SOFTWARE_SIZE);
    return found;
}

/* +124 is "#5nn_S55_": 500 seen on a 2026-12-18 S55, 509 on an M4 Competition (issue 71); "#490_N55_" on an F87 M2
 * (2026-12-24). */
static int n55_marker(const unsigned char *m) { return !memcmp(m + 124, "#4", 2) && !memcmp(m + 128, "_N55_", 5); }
int bm3_s55_has_marker(const unsigned char *m) {
    return !memcmp(m + 9, "#MEVD17.2.G________#C1#DST#BM3_", 31) && !memcmp(m + 104, "~|~________#", 12) &&
           m[126] >= '0' && m[126] <= '9' && m[127] >= '0' && m[127] <= '9' &&
           ((!memcmp(m + 124, "#5", 2) && !memcmp(m + 128, "_S55_", 5)) || n55_marker(m));
}

/* Any S55 marker is row 020000; 020001 (the same addresses) only when the marker names it. A car on software
 * 08000040051E0001 (2026-12-18, bootmod3 shows ROM 020000) has the stock software id at +116, not a ROM. */
int bm3_s55_match(const unsigned char *m, const unsigned char software[BM3_SOFTWARE_SIZE]) {
    const char *rom = !memcmp(m + 116, "020001", 6) && !upper_alnum(m[122]) ? "020001" : "020000";
    static const unsigned char n55_m2[BM3_SOFTWARE_SIZE] = {0x08, 0x00, 0x00, 0xD0, 0x01, 0x1E, 0x00, 0x01};
    int i;
    if (!bm3_s55_has_marker(m)) return -1;
    /* An N55's marker does not name its ROM: only the module bootmod3 showed as ROM 011000 gets that row. */
    if (n55_marker(m)) rom = memcmp(software, n55_m2, sizeof n55_m2) ? "" : "011000";
    for (i = 0; i < COUNT; ++i)
        if (!strcmp(profiles[i].rom, rom)) return i;
    return -1;
}

static size_t put(unsigned char *out, const unsigned char *bytes, size_t n) {
    memcpy(out, bytes, n);
    return n;
}

size_t bm3_req_read(const unsigned char a[4], unsigned n, unsigned char *out) {
    const unsigned char r[] = {0x23, 0x14, a[0], a[1], a[2], a[3], (unsigned char)n};
    return put(out, r, sizeof r);
}
size_t bm3_req_plain_read(const unsigned char a[4], unsigned char *out) { return bm3_req_read(a, 0xFF, out); }
size_t bm3_req_define(const unsigned char a[4], unsigned char *out) {
    const unsigned char r[] = {0x2C, 0x02, 0xF3, 0x01, 0x24, a[0], a[1], a[2], a[3], 0x00, 0xFF};
    return put(out, r, sizeof r);
}
size_t bm3_req_clear(unsigned char *out) {
    static const unsigned char r[] = {0x2C, 0x03, 0xF3, 0x01};
    return put(out, r, sizeof r);
}
size_t bm3_req_read_f301(unsigned char *out) {
    static const unsigned char r[] = {0x22, 0xF3, 0x01};
    return put(out, r, sizeof r);
}
size_t bm3_req_s55_marker(const unsigned char software[BM3_SOFTWARE_SIZE], unsigned char *out) {
    static const unsigned char r[] = {0x31, 0x01, 0x02, 0x05};
    put(out, r, sizeof r);
    return sizeof r + put(out + sizeof r, software, BM3_SOFTWARE_SIZE);
}
size_t bm3_req_n55_probe(const unsigned char *m, int i, unsigned char *out) {
    static const unsigned char place[2][4] = {{0xD0, 0x01, 0xD0, 0x06}, {0xD0, 0x01, 0xA0, 0x06}}; /* 011000/017000, 010000 */
    return bm3_s55_has_marker(m) && n55_marker(m) && i >= 0 && i < 2 ? bm3_req_read(place[i], 1, out) : 0;
}
int bm3_fallthrough_nrc(unsigned nrc) {
    /* 0x72: issue 41 (2026-12-13), a FEM car's DME refused the first plain read with it; reads only, so move on */
    /* 0x33: issue 41 (2026-12-14), the same DME refused the 2C define of every address with it (security) */
    return nrc == 0x11 || nrc == 0x12 || nrc == 0x13 || nrc == 0x31 || nrc == 0x72 || nrc == 0x33 || nrc == 0x7E || nrc == 0x7F;
}

size_t bm3_req_write(unsigned char sid, const unsigned char a[4], const unsigned char *bytes, unsigned n,
                     unsigned char *out) {
    const unsigned char head[] = {sid, 0x14, a[0], a[1], a[2], a[3], (unsigned char)n};
    if (!n || n > BM3_BURBLE_TABLE) return 0;
    put(out, head, sizeof head);
    memcpy(out + sizeof head, bytes, n);
    return sizeof head + n;
}
unsigned bm3_write_ack_size(int p) { return valid(p) && profiles[p].sid == 0x3E ? 2u : 1u; }
unsigned char bm3_write_ack(int p) { return (unsigned char)(valid(p) ? profiles[p].sid + 0x40 : 0); }

size_t bm3_req_map(int p, unsigned slot, unsigned char *out) {
    unsigned char d[2];
    if (!valid(p) || slot < 1 || slot > 4) return 0;
    d[0] = (unsigned char)(slot - 1);
    d[1] = 1;
    return bm3_req_write(profiles[p].sid, profiles[p].map, d, 2, out);
}
size_t bm3_req_map_read(int p, unsigned char *out) { return valid(p) ? bm3_req_read(profiles[p].map, 1, out) : 0; }

static int nonzero(const unsigned char *a) { return a[0] || a[1] || a[2] || a[3]; }
int bm3_burbles_ok(int p) {
    return valid(p) && nonzero(profiles[p].enable) && nonzero(profiles[p].timing) && profiles[p].factor &&
           12u * profiles[p].factor <= 127u;
}
void bm3_burble_table(int p, unsigned preset, unsigned char table[BM3_BURBLE_TABLE]) {
    unsigned factor = valid(p) ? profiles[p].factor : 0;
    memset(table, (unsigned char)(0u - preset * 4u * factor), BM3_BURBLE_TABLE);
}
size_t bm3_req_burble_enable(int p, int on, unsigned char *out) {
    unsigned char v = (unsigned char)(on != 0);
    return bm3_burbles_ok(p) ? bm3_req_write(profiles[p].sid, profiles[p].enable, &v, 1, out) : 0;
}
size_t bm3_req_burble_timing(int p, unsigned preset, unsigned char *out) {
    unsigned char t[BM3_BURBLE_TABLE];
    if (!bm3_burbles_ok(p) || preset > 3) return 0;
    bm3_burble_table(p, preset, t);
    return bm3_req_write(profiles[p].sid, profiles[p].timing, t, BM3_BURBLE_TABLE, out);
}
size_t bm3_req_burble_enable_read(int p, unsigned char *out) {
    return bm3_burbles_ok(p) ? bm3_req_read(profiles[p].enable, 1, out) : 0;
}
size_t bm3_req_burble_timing_read(int p, unsigned char *out) {
    return bm3_burbles_ok(p) ? bm3_req_read(profiles[p].timing, BM3_BURBLE_TABLE, out) : 0;
}

size_t bm3_req_flap(unsigned mode, unsigned char *out) {
    unsigned char r[] = {0x2F, 0x60, 0xFD, 0x03, 0x14, 0xFE};
    if (mode > 2) return 0;
    if (!mode) {
        r[3] = 0;
        return put(out, r, 4);
    }
    if (mode == 2) {
        r[4] = 0x23;
        r[5] = 0x28;
    }
    return put(out, r, sizeof r);
}
size_t bm3_req_flap_s55(unsigned mode, unsigned char *out) {
    static const unsigned char r[2][8] = {{0x2F, 0x60, 0xFD, 0x03, 0x14, 0x7A, 0xFA, 0xFF},
                                          {0x2F, 0x60, 0xFD, 0x03, 0xEB, 0x85, 0xFA, 0xFF}};
    return mode == 1 || mode == 2 ? put(out, r[mode - 1], sizeof r[0]) : 0;
}
size_t bm3_req_sound(int on, unsigned char *out) {
    const unsigned char r[] = {0x2E, 0x5F, 0xFD, (unsigned char)(on ? 0 : 1)};
    return put(out, r, sizeof r);
}
