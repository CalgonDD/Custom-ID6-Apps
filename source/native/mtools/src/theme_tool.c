/* mtools-theme-qnx: the BMW M iDrive theme on a car without it, and back (owner approved 2026-12-16; findings
 * MTOOLS_M_THEME_ACCENT_FINDINGS_2026-12-16 sections 4 and 5; shown on the emulator, not yet on a car).
 *
 *   mtools-theme-qnx --on        BMW M theme        mtools-theme-qnx --off       the normal theme
 *   mtools-theme-qnx --status    which theme is on; changes nothing
 *   mtools-theme-qnx --started   iDrive started: the status, and the probation below
 *   mtools-theme-qnx --opened    the owner opened MTools: the screen works, the theme stays
 *   options: --brand <HMI_BRAND> the car's coded brand: 00 BMW (default), 04 BMW M (has the theme already)
 *
 * Two files, never the accent colour's:
 *   - bmwm/widget/variantregistry.pbvar, the M theme's list of car bodies: the bodies only the normal theme's list has
 *     are added at the end. WITHOUT THIS THE SCREEN STAYS BLANK, so it is always written and checked before the library
 *     on the way in, and put back after it on the way out;
 *   - lib/libhmicoding.so: iDrive reads the car's coding as before, then takes "BMW M" as the brand (nine words). The
 *     coding in the car is not changed.
 * Each file before and after must be exactly one we know (sha256): one iDrive version (NBTevo_V20153I), every other is
 * refused. The originals are saved first; without those copies they can still be made from the changed files.
 *
 * Probation: opening MTools after the change ends it. After two iDrive starts without that, the third puts the normal
 * theme back, so a blank screen ends by itself if iDrive still loads MTools. Over SSH --off works without a screen.
 *
 * Exit codes:
 *   0 done        2 bad arguments        4 already so, nothing written
 *   12 --on: not a normal BMW (the coded brand)        30 files MTools doesn't know (or missing), nothing changed
 *   13 saving the originals failed        22 the probation could not be written        14 partition not writable: nothing changed
 *   15 a write failed / 16 a file did not read back: as it was before        19 as 15/16 and putting back failed too
 *   17 done, but the partition stayed writable (the restart fixes it)
 *   18 --off: the library is another version, not ours: nothing changed
 *   20 --started: the normal theme was put back automatically       21 as 20, partition stayed writable
 *   40 normal theme   41 M theme set by MTools   42 a car with its own M theme   43 not a version MTools can change */
#include "system_file.h"
#include "picture_guard.h"

enum { THEME_STARTS = 2, MREG_STOCK_N = 14160 };
static const char kLibStock[] = "bb55845bbbbfce1ba5b6cafaf7a626d3a36ac9580b6b553685b409a05caca8d4";
static const char kLibM[] = "9b07bfdf0b9521ae94cfb59ef5360e3aad18d19cdc592b7d0e8d2e2a7b6aa8b2";
static const char kRegStock[] = "cf50f93b6b0cb201260c0834ec64941a4956e389d47c1eb545c466ce6c82c78f";
static const char kRegM[] = "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b";
/* CDsiBinaryStream::readCodingBlock, block 0x3000: after the read, byte 133 bits 2-5 = 4 (BMW M). The added code sits
 * where CFileBinaryStream::readCodingBlock was (coding from a file: not the reader the car uses). {offset, stock, M} */
static const unsigned kWords[9][3] = {
    {0x65decu, 0xe92d4830u, 0xe92d4004u}, {0x65df0u, 0xe2800004u, 0xeb000919u}, {0x65df4u, 0xe28db00cu, 0xe8bd4004u},
    {0x65df8u, 0xe1a04002u, 0xe5d21085u}, {0x65dfcu, 0xebff816du, 0xe3c1103cu}, {0x65e00u, 0xe1540000u, 0xe3811010u},
    {0x65e04u, 0x13a00000u, 0xe5c21085u}, {0x65e08u, 0x03a00001u, 0xea00096fu}, {0x682f4u, 0xea000001u, 0xeafff6bcu}};

typedef struct { unsigned char* p; long n; } blob;
static char kLib[360], kLibSeen[360], kReg[360], kNormalReg[360], kDir[300], kFactory[340], kLibSaved[400], kRegSaved[400],
    kProbation[340], kAutoRestored[340];

static blob load(const char* path) { blob b; b.n = 0; b.p = read_alloc(path, &b.n); return b; }
static int known(blob b, const char* sha) { return b.p && sha_is(b.p, b.n, sha); }

/* The library with the other set of words (to_m: 1 stock -> M, 0 M -> stock). The caller checks the sha256. */
static blob swap_words(blob from, int to_m) {
    blob b;
    int i, k;
    b.n = from.n;
    b.p = (unsigned char*)malloc((size_t)from.n);
    if (!b.p) return b;
    memcpy(b.p, from.p, (size_t)from.n);
    for (i = 0; i < 9; ++i) {
        if ((long)kWords[i][0] + 4 > b.n) { free(b.p); b.p = 0; return b; }
        for (k = 0; k < 4; ++k) b.p[kWords[i][0] + k] = (unsigned char)(kWords[i][to_m ? 2 : 1] >> (8 * k));
    }
    return b;
}

/* The length of the list entry at p (0x0A, length, body), or 0 if it is not a whole one. */
static long entry(const unsigned char* p, long left) {
    long n = 0, i = 1;
    int shift = 0;
    if (left < 2 || p[0] != 0x0a) return 0;
    for (;; shift += 7) {
        if (i >= left || shift > 21) return 0;
        n |= (long)(p[i] & 127) << shift;
        if (p[i++] < 128) break;
    }
    return n <= left - i ? i + n : 0;
}

/* The M theme's list (its first MREG_STOCK_N bytes: stock) + every entry only the normal theme's list has. */
static blob long_list(blob m, blob normal) {
    blob b;
    long i, j, len, mlen;
    b.n = 0;
    b.p = 0;
    if (m.n < MREG_STOCK_N || !normal.p) return b;
    b.p = (unsigned char*)malloc((size_t)(MREG_STOCK_N + normal.n));
    if (!b.p) return b;
    memcpy(b.p, m.p, MREG_STOCK_N);
    b.n = MREG_STOCK_N;
    for (i = 0; i < normal.n; i += len) {
        int there = 0;
        len = entry(normal.p + i, normal.n - i);
        if (len <= 0) { free(b.p); b.p = 0; return b; }
        for (j = 0; j < MREG_STOCK_N && !there; j += mlen) {
            mlen = entry(m.p + j, MREG_STOCK_N - j);
            if (mlen <= 0) { free(b.p); b.p = 0; return b; }
            there = mlen == len && memcmp(m.p + j, normal.p + i, (size_t)len) == 0;
        }
        if (!there) { memcpy(b.p + b.n, normal.p + i, (size_t)len); b.n += len; }
    }
    return b;
}

/* 0 written and read back (or already so), 15, 16. */
static int put(const char* path, blob b) {
    if (file_is(path, b.p, b.n)) return 0;
    if (replace_file(path, b.p, b.n, 1) != 0) { fprintf(stderr, "%s: write failed\n", path); return 15; }
    if (!file_is(path, b.p, b.n)) { fprintf(stderr, "%s: did not read back\n", path); return 16; }
    return 0;
}
static int save(const char* path, blob b) {
    return file_is(path, b.p, b.n) || (replace_file(path, b.p, b.n, 0) == 0 && file_is(path, b.p, b.n));
}

/* An original: the live file if it is one, our saved copy, else made from the live (changed) one. */
static blob original(blob live, const char* saved, const char* sha, int library) {
    blob b;
    if (known(live, sha)) return live;
    b = load(saved);
    if (known(b, sha)) return b;
    free(b.p);
    b.p = 0;
    if (!live.p) return b;
    if (library) return swap_words(live, 0);
    if (live.n < MREG_STOCK_N) return b;
    b.p = live.p;
    b.n = MREG_STOCK_N;
    return b;
}

static int theme_on(blob lib, blob reg) {
    const blob normal = load(kNormalReg);
    const blob lib0 = original(lib, kLibSaved, kLibStock, 1), reg0 = original(reg, kRegSaved, kRegStock, 0);
    blob libm, regm;
    guard_state guard;
    int result, was_ro;
    if (!(known(lib, kLibStock) || known(lib, kLibM)) || !(known(reg, kRegStock) || known(reg, kRegM)) ||
        !known(lib0, kLibStock) || !known(reg0, kRegStock)) return 30;
    if (known(lib, kLibM) && known(reg, kRegM)) return 4;
    libm = swap_words(lib0, 1);
    regm = long_list(reg0, normal);
    if (!known(libm, kLibM) || !known(regm, kRegM)) { fprintf(stderr, "the normal theme's car list is another version\n"); return 30; }
    mkdir(kDir, 0755);
    mkdir(kFactory, 0755);
    if (!save(kLibSaved, lib0) || !save(kRegSaved, reg0)) return 13;
    guard.pending = guard.healthy = 0;   /* before the first write: never on the car without the way back behind it */
    if (guard_write(kProbation, &guard) != 0) return 22;
    remove(kAutoRestored);
    was_ro = partition_read_only();
    if (was_ro && run_mount("-uw") != 0) { if (known(lib, kLibStock)) remove(kProbation); return 14; }
    result = put(kReg, regm);
    if (!result) result = put(kLib, libm);
    if (result) {   /* the library first: never the M theme with the short list */
        if (put(kLib, lib0) != 0 || put(kReg, reg0) != 0) result = 19;
        else remove(kProbation);
    }
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    return result;
}

static int theme_off(blob lib, blob reg) {
    const blob lib0 = original(lib, kLibSaved, kLibStock, 1), reg0 = original(reg, kRegSaved, kRegStock, 0);
    const int was_ro = partition_read_only();
    int result;
    if (known(lib, kLibStock) && !known(reg, kRegM)) { remove(kProbation); return 4; }
    if (!known(lib, kLibStock) && !known(lib, kLibM)) return 18;   /* a software update put its own file there */
    if (!known(lib0, kLibStock)) return 30;
    if (was_ro && run_mount("-uw") != 0) return 14;
    result = put(kLib, lib0);
    if (result) {   /* the M theme stays, whole */
        if (put(kLib, lib) != 0) result = 19;
    } else {
        remove(kProbation);
        /* the long list does no harm under the normal theme: a failure here is only logged */
        if (known(reg, kRegM) && known(reg0, kRegStock) && put(kReg, reg0) != 0 && !file_is(kReg, reg.p, reg.n) &&
            put(kReg, reg) != 0) result = 19;
    }
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    return result;
}

int main(int argc, char** argv) {
    const char *mode = 0, *brand = "00", *ro = "/fs/sda0/opt/hmi/ID5", *seen = "/opt/hmi/ID5";
    int i, status, result;
    guard_state guard;
    blob lib, reg;
    snprintf(kDir, sizeof kDir, "%s", "/var/opt/hmi/data/ID5/MTools-theme");
#ifdef ACCENT_HOST_TEST
    ro = getenv("THEME_TEST_ROOT");
    if (!ro) return 2;
    seen = ro;
    snprintf(kDir, sizeof kDir, "%s/var", ro);
    snprintf(kReg, sizeof kReg, "%s/ro/bmwm/widget/variantregistry.pbvar", ro);
    snprintf(kNormalReg, sizeof kNormalReg, "%s/ro/bmw/widget/variantregistry.pbvar", ro);
#else
    snprintf(kReg, sizeof kReg, "%s/data/ro/bmwm/widget/variantregistry.pbvar", ro);
    snprintf(kNormalReg, sizeof kNormalReg, "%s/data/ro/bmw/widget/variantregistry.pbvar", ro);
#endif
    snprintf(kLib, sizeof kLib, "%s/lib/libhmicoding.so", ro);
    snprintf(kLibSeen, sizeof kLibSeen, "%s/lib/libhmicoding.so", seen);
    snprintf(kFactory, sizeof kFactory, "%s/factory", kDir);
    snprintf(kLibSaved, sizeof kLibSaved, "%s/libhmicoding.so", kFactory);
    snprintf(kRegSaved, sizeof kRegSaved, "%s/variantregistry.pbvar", kFactory);
    snprintf(kProbation, sizeof kProbation, "%s/probation", kDir);
    snprintf(kAutoRestored, sizeof kAutoRestored, "%s/auto-restored", kDir);

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--on") || !strcmp(argv[i], "--off") || !strcmp(argv[i], "--status") ||
            !strcmp(argv[i], "--started") || !strcmp(argv[i], "--opened")) mode = argv[i];
        else if (!strcmp(argv[i], "--brand") && i + 1 < argc) brand = argv[++i];
        else return 2;
    }
    if (!mode) return 2;
    if (!strcmp(mode, "--opened")) { remove(kProbation); return 0; }

    lib = load(kLib);
    reg = load(kReg);
    /* iDrive loads /opt/hmi/...: if that is not this file, we would change one it never reads */
    if (lib.p && !file_is(kLibSeen, lib.p, lib.n)) { fprintf(stderr, "%s is not %s\n", kLibSeen, kLib); free(lib.p); lib.p = 0; }
    if (!strcmp(mode, "--on")) return strcmp(brand, "00") != 0 ? 12 : theme_on(lib, reg);
    if (!strcmp(mode, "--off")) return theme_off(lib, reg);

    /* a car coded to the M theme shows it on every iDrive version, also one MTools can't change */
    status = known(lib, kLibM) ? 41 : !strcmp(brand, "04") ? 42 : !known(lib, kLibStock) || strcmp(brand, "00") ? 43 : 40;
    if (!strcmp(mode, "--started") && guard_read(kProbation, &guard)) {
        if (guard.pending < THEME_STARTS) {
            ++guard.pending;
            guard_write(kProbation, &guard);
            return status;
        }
        fprintf(stderr, "%d iDrive starts without MTools opened: the normal theme goes back\n", guard.pending);
        result = theme_off(lib, reg);
        if (result != 0 && result != 17) return result;
        {
            FILE* f = fopen(kAutoRestored, "w");
            if (f) { fputs("1\n", f); fclose(f); }
        }
        return result == 0 ? 20 : 21;
    }
    return status;
}
