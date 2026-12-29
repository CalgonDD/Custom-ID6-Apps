/* mtools-theme-qnx: the BMW M iDrive theme on a car without it, and back (2026-12-16;
 * shown on the emulator, not yet on a car).
 *
 *   mtools-theme-qnx --on        BMW M theme        mtools-theme-qnx --off       the normal theme
 *   mtools-theme-qnx --status    which theme is on; changes nothing
 *   mtools-theme-qnx --started   iDrive started: the status, and the probation below
 *   mtools-theme-qnx --opened    the user opened MTools: the screen works, the theme stays
 *   mtools-theme-qnx --long      this start has run for five minutes
 *   mtools-theme-qnx --used      as --long, and the user used iDrive's controls meanwhile
 *   mtools-theme-qnx --theme <pack>   a theme of our own from its pack file (below)
 *   mtools-theme-qnx --off --purge    the normal theme, then the unpacked theme folder deleted
 *   options: --brand <HMI_BRAND> the car's coded brand: 00 BMW (default), 04 BMW M (has the theme already)
 *
 * Two files, never the accent colour's:
 *   - bmwm/widget/variantregistry.pbvar, the M theme's list of car bodies: the bodies only the normal theme's list has
 *     are added at the end. WITHOUT THIS THE SCREEN STAYS BLANK, so it is always written and checked before the library
 *     on the way in, and put back after it on the way out;
 *   - lib/libhmicoding.so: iDrive reads the car's coding as before, then takes "BMW M" as the brand (nine words). The
 *     coding in the car is not changed.
 * Each file before and after must be exactly one we know (sha256), all of the live library's iDrive version (kVersions);
 * every other is refused. The originals are saved first; without those copies they can still be made from the changed
 * files. Copies an iDrive update left behind are of another version: never used.
 *
 * Probation: opening MTools after the change ends it, and so do two good starts: iDrive showed a menu item and ran for a
 * minute. Otherwise the normal theme goes back by itself, so a blank screen ends if iDrive still loads MTools: at the
 * third start after two short ones, at the fifth after four long ones without a menu item. Cars 2026-12-20 and 2026-12-27:
 * healthy themes went back while this still asked for the knob to be used. Over SSH --off works without a probation.
 *
 * Exit codes:
 *   0 done (--long, --used: no probation any more)   1 --long, --used: counted, still on probation   2 bad arguments        4 already so, nothing written
 *   12 --on: not a normal BMW (the coded brand)        30 files MTools doesn't know (or missing), nothing changed
 *   13 saving the originals failed        22 the probation could not be written        14 partition not writable: nothing changed
 *   15 a write failed / 16 a file did not read back: as it was before        19 as 15/16 and putting back failed too
 *   17 done, but the partition stayed writable (the restart fixes it)
 *   18 --off: the library is another version, not ours: nothing changed
 *   20 --started: the normal theme was put back automatically       21 as 20, partition stayed writable
 *   40 normal theme   41 M theme set by MTools   42 a car with its own M theme   43 not a version MTools can change
 *   44 a theme of our own (--theme), or one set by another MTools build: --off and --on work as from the normal theme
 *
 * A theme of our own: iDrive's unused brand 1 reads its own folder ro/bmwi. It is built on the car from the car's own
 * ro/bmwm and the pack (magic MTTHEME; the installer copies packs to the hard disk, only the chosen one is unpacked):
 *   - every bmwm file is checked against the pack before anything is written (BMW's file: the live one, the update
 *     repository's copy or the colour tool's saved copy), the pack's own files too;
 *   - it is written to ro/bmwi.new, the car body list as for BMW M, every file read back and checked, then renamed to
 *     bmwi. If another theme of ours is showing, the library goes back to BMW's FIRST: brand 1 without a whole bmwi
 *     hangs iDrive before it draws anything, so the library is never brand 1 while the folder is being replaced;
 *   - only then the library takes brand 1 (the same nine words, one value differs). bmwi stays when the theme goes
 *     back; --purge (the installer's uninstall) deletes it after the normal theme is back.
 *   31 --theme: the car's bmwm is not the one the pack was made for     32 the pack is missing or damaged
 *   33 --theme: under 200 MB free on the system partition: nothing changed */
#include "system_file.h"
#include "picture_guard.h"
#ifdef ACCENT_HOST_TEST
#define sync() ((void)0)   /* the PC test's Windows has none */
#endif
#include <dirent.h>
#include <errno.h>

/* A start costs THEME_START, a long one gives back half of it, a good one clears it (guard_state.pending). */
enum { THEME_START = 2, THEME_LIMIT = 4, THEME_USED_STARTS = 2, BRAND_BMW = 0, BRAND_OURS = 1, BRAND_M = 4, THEME_SPACE_MB = 200 };
#define REG7 "cf50f93b6b0cb201260c0834ec64941a4956e389d47c1eb545c466ce6c82c78f", 14160, 0   /* every 007 version's */
/* The iDrive versions MTools can change (source/theme_files.go has them too). To add one: theme_version_facts.py of
 * Handoffs/2026-12-17_MTools_M_theme_versions_ANSWERS on its library and both lists, then start it on the emulator.
 * at: the nine words' place. was: the one of them that differs per version. reg, regN: BMW's own M list and its length.
 * near: the 006 versions' block 0x3000 reader is this many words nearer (the last word's place and three jumps). */
typedef struct { const char *lib, *libM, *regM; unsigned at, was; const char* reg; long regN; unsigned near; } version;
static const version kVersions[] = {
    {"2096b6e9451dc21a1b3a191ef00af6ba617c2ffe0e2200b8b95956b43535a82b",   /* NBTevo_S19221I, swfl_00002720 007_001_016 */
     "962ce83f88cb63bd87844ccf96032ced65aab2c48d18214f6dd83b8ce291d4a6",
     "deb916f75b46662016c895c400ef65f87fe7ab93de333b1968a2a3e05682c041", 0x65d08u, 0xebff8196u, REG7},
    {"bb55845bbbbfce1ba5b6cafaf7a626d3a36ac9580b6b553685b409a05caca8d4",   /* NBTevo_V20153I */
     "9b07bfdf0b9521ae94cfb59ef5360e3aad18d19cdc592b7d0e8d2e2a7b6aa8b2",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x65decu, 0xebff816du, REG7},
    {"d1b52567a853d944a2a2ad0a50361c9ab82a0825889d9deed3b9af7739774a4d",   /* NBTevo_X20511I, 007_030_001 */
     "f20ea40759ca5a119f942291bb3f847d333d74b465de0ebb73ee3e57554edc3d",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x65fe8u, 0xebff8124u, REG7},
    {"cc6c11d49192739865f70a310ba40f97e9e7d786a97eab76e317171c1b03f16e",   /* NBTevo_Y21432J, 007_039_008 */
     "62fe2da2665d7dec2d133661f6e8df322df46b052e0c602d0c612a82e6d933a7",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x663bcu, 0xebff8087u, REG7},
    {"557744b457c20a6d87764ddf7d62e7645f4aad12e94b38fdb0977ec49667c4b9",   /* NBTevo_Y22292I, 007_047_001 */
     "21ca216fcef7c5fbc4f1d431164798c5d54f8b1ef1c3db714c706eb22015679a",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x66480u, 0xebff8086u, REG7},
    {"2bce4ed3f22b87f9eeea9b104d9674d5e13da9ac031a81203215a6254973036b",   /* NBTevo_Y24073J, 007_051_002 */
     "b2099a40dd49e0bce9f8507777aae4ad9b0a0dd9fcf3a9eadaf3ecd320b8b7a0",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x66434u, 0xebff8086u, REG7},
    /* emulator 2026-12-23: four more with the 007 M list. NBTevo_W20204I (007_022_002) has V20153I's library: its row. */
    {"f9a6d68e55b006229792d1b4bb417378dabc503076044fa574a810cd61a45e85",   /* NBTevo_R19144I, 006_072_002 (= 006_032_012) */
     "78ca46f796f7ddc9f94af671efbdd3f2cb7bd8e47d3709693036044fc605d3fc",
     "da150cc7b1e24cd1350e8759c95e8838af6010bd7697fd350da59e2af175dc27", 0x659acu, 0xebff8203u, REG7},
    {"e9c22db201b03d6efe1e8f946c5dbe550fa0f805d3894cee4a65e09f5bcb7b37",   /* NBTevo_S19322I, 007_005_013 */
     "fce157829417f3732432c5513b68012e5510fc1590ee05081bea560a659e094e",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x65ce0u, 0xebff81a0u, REG7},
    {"1de648a15392fb19bf752b6284774caa1cf7bd3a86e3ffbfc81d219f15f8bcba",   /* NBTevo_U20083I, 007_007_008 */
     "7e8e9b302528f37edb93f0706f056eb7ead87e8786e80f42292301d9bb60d6a8",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x65ce0u, 0xebff81a0u, REG7},
    {"c277c899eab070f23b2b4448353157def7c2e5e4eaceb27d7ccd10d1a33747c9",   /* NBTevo_Y23236I, 007_049_001 */
     "0ab04e3af6abe8fe4e80b83b9b5e69876e9a428ee2da934afba67829d7dbe051",
     "dd1d5e3bebaf77d2d4c84c644effa2b31d6f8977fe532c98f98d5af0b9755e6b", 0x66434u, 0xebff8086u, REG7},
    /* the 006 versions: emulator 2026-12-22 */
    {"4e00308960a8dfc4f22d6d978ec97ac8761a8eb39d2da3390379e1aed089e8ce",   /* NBTevo_M17345I, 006_006_006 */
     "709af418db8824d9be5603eb140a213bdf33b23387e9af5d75b9bbf16bcaeafe",
     "c6bc4d94b79ab3c635793841befa24cbae472d406ee1242a434221a5f3106f65", 0x64ba0u, 0xebff83cbu,
     "e01bc2c50ea7df8222daf4074e9125765cf67ee18f9c1ce5f71831ff9b902bec", 4778, 4},
    {"c96642dbb95dc974f62a154c821fd3152ac037cfed437f35600634e171ff2544",   /* NBTevo_O18184I, 006_025_001 */
     "93ae2f35360a0245fedc46ba4f3359d609968aef9ce7aac5f87819e40aa666ab",
     "3becc4231c24a33279a03233194aa57b0bd727bc869254711550e84523269666", 0x65298u, 0xebff82edu,
     "15468a66818d93ff315cf054615b4f40d41101ba366f2afe7f0d3261d423b9bb", 4778, 4},
    {"290a87736622e64593e61da98722b6d8eb8ebb3b5b26c69eab03123f3a51a417",   /* NBTevo_P18362I, 006_027_001 */
     "c2c1c1c81f6766ff85045691394052a9ddd61b8e4a432c170a180bba22854da5",
     "ad103cf46568daa79b92ce19fca488a71179e5830d2a28b94230f62e32f40a37", 0x65754u, 0xebff8273u,
     "15468a66818d93ff315cf054615b4f40d41101ba366f2afe7f0d3261d423b9bb", 4778, 4}};
static const version* V = kVersions;   /* the live library's, set once in main; an unknown library matches none of it */
/* CDsiBinaryStream::readCodingBlock, block 0x3000: after the read, byte 133 bits 2-5 = 4 (BMW M). The added code sits
 * where CFileBinaryStream::readCodingBlock was (coding from a file: not the reader the car uses). {from V->at, stock, M} */
static const unsigned kWords[9][3] = {
    {0x00u, 0xe92d4830u, 0xe92d4004u}, {0x04u, 0xe2800004u, 0xeb000919u}, {0x08u, 0xe28db00cu, 0xe8bd4004u},
    {0x0cu, 0xe1a04002u, 0xe5d21085u}, {0x10u, 0u /* V->was */, 0xe3c1103cu}, {0x14u, 0xe1540000u, 0xe3811010u},
    {0x18u, 0x13a00000u, 0xe5c21085u}, {0x1cu, 0x03a00001u, 0xea00096fu}, {0x2508u, 0xea000001u, 0xeafff6bcu}};

typedef struct { unsigned char* p; long n; } blob;
static char kLib[360], kLibSeen[360], kReg[360], kNormalReg[360], kDir[300], kFactory[340], kLibSaved[400], kRegSaved[400],
    kProbation[340], kAutoRestored[340], kRo[340], kRepoRo[340], kAccFactory[340], kBmwi[360], kBmwiNew[360], kChosen[340];
static const char* kPack = "";

static blob load(const char* path) { blob b; b.n = 0; b.p = read_alloc(path, &b.n); return b; }
static int known(blob b, const char* sha) { return b.p && sha_is(b.p, b.n, sha); }

/* The library with another brand's words (0: BMW's own words back). The caller checks the result. */
static blob swap_words(blob from, int brand) {
    blob b;
    int i, k;
    b.n = from.n;
    b.p = (unsigned char*)malloc((size_t)from.n);
    if (!b.p) return b;
    memcpy(b.p, from.p, (size_t)from.n);
    for (i = 0; i < 9; ++i) {
        /* near: the two jumps to the reader are shorter, the jump back from it and its place too */
        const unsigned at = V->at + kWords[i][0] - (i == 8 ? 4 * V->near : 0);
        const unsigned word = !brand ? kWords[i][1] ? kWords[i][1] : V->was
                              : (i == 5 ? 0xe3811000u | (unsigned)brand << 2 : kWords[i][2]) + (i == 8 ? V->near : 0) -
                                    (i == 1 || i == 7 ? V->near : 0);
        if ((long)at + 4 > b.n) { free(b.p); b.p = 0; return b; }
        for (k = 0; k < 4; ++k) b.p[at + k] = (unsigned char)(word >> (8 * k));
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

/* The M theme's list (its first V->regN bytes: stock) + every entry only the normal theme's list has. */
static blob long_list(blob m, blob normal) {
    blob b;
    long i, j, len, mlen;
    b.n = 0;
    b.p = 0;
    if (m.n < V->regN || !normal.p) return b;
    b.p = (unsigned char*)malloc((size_t)(V->regN + normal.n));
    if (!b.p) return b;
    memcpy(b.p, m.p, V->regN);
    b.n = V->regN;
    for (i = 0; i < normal.n; i += len) {
        int there = 0;
        len = entry(normal.p + i, normal.n - i);
        if (len <= 0) { free(b.p); b.p = 0; return b; }
        for (j = 0; j < V->regN && !there; j += mlen) {
            mlen = entry(m.p + j, V->regN - j);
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
/* The flash that holds the apps and our saved originals has no room for them (emulator 2026-12-26: every app on a
   500 MB flash, 8 KB free, answered 13 with no reason). */
static int flash_full(void) {
#ifdef ACCENT_HOST_TEST
    return getenv("THEME_TEST_FLASH_FULL") != 0;
#else
    struct statvfs s;
    return statvfs(kDir, &s) == 0 && (double)s.f_bavail * (double)s.f_frsize < 2.0 * 1048576.0;
#endif
}

static int save(const char* path, blob b) {
#ifdef ACCENT_HOST_TEST
    if (getenv("THEME_TEST_FLASH_FULL")) return 0;
#endif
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
    if (library) return swap_words(live, BRAND_BMW);
    if (live.n < V->regN) return b;
    b.p = live.p;
    b.n = V->regN;
    return b;
}

/* The library as another MTools build changes it (our nine words, another brand number): with BMW's words back it is BMW's. */
static int is_other(blob lib) {
    blob b;
    int yes;
    if (!lib.p || known(lib, V->lib) || known(lib, V->libM)) return 0;
    b = swap_words(lib, BRAND_BMW);
    yes = known(b, V->lib);
    free(b.p);
    return yes;
}

/* The library showing a theme of our own (BMW's library with brand 1). */
static int is_ours(blob lib) {
    blob s, g;
    int yes;
    if (!lib.p) return 0;
    s = swap_words(lib, BRAND_BMW);
    yes = known(s, V->lib);
    if (yes) {
        g = swap_words(s, BRAND_OURS);
        yes = g.p && g.n == lib.n && memcmp(g.p, lib.p, (size_t)lib.n) == 0;
        free(g.p);
    }
    free(s.p);
    return yes;
}

/* ---------- a theme pack: 'M' bmwm files, 'D' the theme's own files, 'F' the finished bmwi, 'E' the end ---------- */
/* The next record: type, path below the theme folder, sha256 hex, the data length ('D', read or skipped by the caller).
 * 0 when the pack is damaged. */
static int next_rec(FILE* f, char* type, char* rel, size_t cap, char* sha, long* n) {
    unsigned char h[4];
    size_t len;
    const int c = fgetc(f);
    *n = 0;
    if (c == 'E') { *type = 'E'; return 1; }
    if (c != 'M' && c != 'D' && c != 'F') return 0;
    *type = (char)c;
    if (fread(h, 1, 2, f) != 2) return 0;
    len = (size_t)h[0] | (size_t)h[1] << 8;
    if (len == 0 || len >= cap || fread(rel, 1, len, f) != len) return 0;
    rel[len] = 0;
    if (rel[0] == '/' || strstr(rel, "..") || strchr(rel, '\\')) return 0;
    if (fread(sha, 1, 64, f) != 64) return 0;
    sha[64] = 0;
    if (c != 'D') return 1;
    if (fread(h, 1, 4, f) != 4) return 0;
    *n = (long)h[0] | (long)h[1] << 8 | (long)h[2] << 16 | (long)h[3] << 24;
    return *n > 0 && *n <= ACC_APP_MAX_FILE;
}
static FILE* open_pack(void) {
    char magic[8];
    FILE* f = fopen(kPack, "rb");
    if (f && (fread(magic, 1, 8, f) != 8 || memcmp(magic, "MTTHEME\x01", 8) != 0)) { fclose(f); f = 0; }
    if (!f) fprintf(stderr, "%s: missing or not a theme pack\n", kPack);
    return f;
}
static blob read_data(FILE* f, long n, const char* sha) {
    blob b;
    b.n = n;
    b.p = (unsigned char*)malloc((size_t)n);
    if (b.p && (fread(b.p, 1, (size_t)n, f) != (size_t)n || !known(b, sha))) { free(b.p); b.p = 0; }
    return b;
}

/* BMW's bytes of bmwm/<rel>: the live file, the update repository's copy, else the colour tool's saved copy
 * (MTools-accent/factory/bmwm__<folders with _>__<name>, accent_core.h). 0 if none is that file. */
static blob bmwm_file(const char* rel, const char* sha) {
    static const char kWa[] = "id6l/widgetasset/";
    char p[800], flat[500];
    blob b;
    int s;
    for (s = 0; s < 3; ++s) {
        if (s < 2) snprintf(p, sizeof p, "%s/bmwm/%s", s ? kRepoRo : kRo, rel);
        else {
            const char *r = rel + sizeof kWa - 1, *slash = strrchr(rel, '/');
            size_t k, o = 0;
            if (strncmp(rel, kWa, sizeof kWa - 1) != 0 || slash < r) break;
            o = (size_t)snprintf(flat, sizeof flat, "bmwm__");
            for (k = 0; r + k < slash && o + 1 < sizeof flat; ++k) flat[o++] = r[k] == '/' ? '_' : r[k];
            snprintf(flat + o, sizeof flat - o, "__%s", slash + 1);
            snprintf(p, sizeof p, "%s/%s", kAccFactory, flat);
        }
        b = load(p);
        if (known(b, sha)) return b;
        free(b.p);
    }
    b.p = 0;
    b.n = 0;
    return b;
}

/* Every folder above the file path. */
static int make_dirs(const char* path) {
    char d[800];
    char* s;
    struct stat st;
    snprintf(d, sizeof d, "%s", path);
    for (s = strchr(d + 1, '/'); s; s = strchr(s + 1, '/')) {
        *s = 0;
        if (mkdir(d, 0755) != 0 && !(stat(d, &st) == 0 && S_ISDIR(st.st_mode))) return -1;
        *s = '/';
    }
    return 0;
}
/* A folder and all in it (only bmwi and bmwi.new are ever given). 0 also when it is not there. */
static int remove_tree(const char* path) {
    char p[800];
    struct stat st;
    struct dirent* e;
    int bad = 0;
    DIR* d = opendir(path);
    if (!d) return remove(path) == 0 || errno == ENOENT ? 0 : -1;
    while ((e = readdir(d)) != 0) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) bad |= remove_tree(p);
        else if (remove(p) != 0) bad = -1;
    }
    closedir(d);
    return rmdir(path) == 0 && !bad ? 0 : -1;
}

/* 1 when <dir> is the whole finished theme of this pack: every 'F' file and the body list. */
static int bmwi_complete(const char* dir, blob list) {
    char t = 0, rel[400], sha[65], p[800];
    long n;
    int ok = 1;
    FILE* f = open_pack();
    if (!f || !list.p) { if (f) fclose(f); return 0; }
    snprintf(p, sizeof p, "%s/widget/variantregistry.pbvar", dir);
    ok = file_is(p, list.p, list.n);
    while (ok && next_rec(f, &t, rel, sizeof rel, sha, &n) && t != 'E') {
        blob b;
        if (t == 'D') { ok = fseek(f, n, SEEK_CUR) == 0; continue; }
        if (t != 'F') continue;
        snprintf(p, sizeof p, "%s/%s", dir, rel);
        b = load(p);
        ok = known(b, sha);
        free(b.p);
    }
    ok = ok && t == 'E';
    fclose(f);
    return ok;
}

/* Before anything is written: every bmwm file is BMW's and every pack file whole. 0, 31 or 32. */
static int pack_check(void) {
    char t = 0, rel[400], sha[65];
    long n;
    int result = 0;
    FILE* f = open_pack();
    if (!f) return 32;
    while (!result && next_rec(f, &t, rel, sizeof rel, sha, &n) && t != 'E') {
        blob b;
        if (t == 'F') continue;
        b = t == 'M' ? bmwm_file(rel, sha) : read_data(f, n, sha);
        if (!b.p) {
            result = t == 'M' ? 31 : 32;
            fprintf(stderr, t == 'M' ? "bmwm/%s is not the file the theme pack was made for\n" : "theme pack: %s damaged\n", rel);
        }
        free(b.p);
    }
    if (!result && t != 'E') { result = 32; fprintf(stderr, "theme pack: damaged or cut short\n"); }
    fclose(f);
    return result;
}

/* Deletes the old ro/bmwi (another theme's: two do not fit on a full disk), writes ro/bmwi.new, reads it all back, then
 * renames it to ro/bmwi. The partition is writable and the library is NOT brand 1 (the caller saw to it), so no restart
 * reads the folder meanwhile. 0, 15, 16, 33 or 31/32. */
static int pack_build(blob list) {
    char t = 0, rel[400], sha[65], p[800];
    long n;
    int result = 0;
    FILE* f;
    sync();   /* the library write before this must be on the disk before the folder goes */
    if (remove_tree(kBmwiNew) != 0 || remove_tree(kBmwi) != 0) { fprintf(stderr, "%s: could not clear (%s)\n", kBmwi, strerror(errno)); return 15; }
    sync();   /* its room is free only now */
#ifdef ACCENT_HOST_TEST
    if (getenv("THEME_TEST_BUILD_NO_SPACE")) return 33;
#endif
    snprintf(p, sizeof p, "%s/widget/variantregistry.pbvar", kBmwiNew);
    if (make_dirs(p) != 0 || replace_file(p, list.p, list.n, 0) != 0) result = 15;
    f = result ? 0 : open_pack();
    if (!result && !f) result = 32;
    while (!result && next_rec(f, &t, rel, sizeof rel, sha, &n) && t != 'E') {
        blob b;
        if (t == 'F') break;   /* every file is written: the check is below */
        b = t == 'M' ? bmwm_file(rel, sha) : read_data(f, n, sha);
        snprintf(p, sizeof p, "%s/%s", kBmwiNew, rel);
        if (!b.p) result = t == 'M' ? 31 : 32;
        else if (make_dirs(p) != 0 || replace_file(p, b.p, b.n, 0) != 0) { result = errno == ENOSPC ? 33 : 15; fprintf(stderr, "%s: write failed (%s)\n", p, strerror(errno)); }
        free(b.p);
    }
    if (f) fclose(f);
    if (!result && t != 'F') result = 32;
    if (!result && !bmwi_complete(kBmwiNew, list)) { fprintf(stderr, "%s did not read back\n", kBmwiNew); result = 16; }
    if (!result && rename(kBmwiNew, kBmwi) != 0) { fprintf(stderr, "%s: rename failed (%s)\n", kBmwi, strerror(errno)); result = 15; }
    if (result) remove_tree(kBmwiNew);
    return result;
}

static int space_ok(void) {
#ifdef ACCENT_HOST_TEST
    return !getenv("THEME_TEST_NO_SPACE");
#else
    struct statvfs s;
    return statvfs("/fs/sda0", &s) == 0 && (double)s.f_bavail * (double)s.f_frsize >= THEME_SPACE_MB * 1048576.0;
#endif
}

/* A theme of our own on: the folder first (whole and checked), then the library. */
static int theme_pack(blob lib, blob reg) {
    const blob normal = load(kNormalReg);
    const blob lib0 = original(lib, kLibSaved, V->lib, 1), reg0 = original(reg, kRegSaved, V->reg, 0);
    blob list, libo, now = lib;
    guard_state guard;
    int result = 0, was_ro, have;
    FILE* f;
    if (!(known(lib, V->lib) || known(lib, V->libM) || is_other(lib)) || !known(lib0, V->lib) || !known(reg0, V->reg)) return 30;
    list = long_list(reg0, normal);
    libo = swap_words(lib0, BRAND_OURS);
    if (!known(list, V->regM)) { fprintf(stderr, "the normal theme's car list is another version\n"); return 30; }
    if (!libo.p) return 30;
    have = bmwi_complete(kBmwi, list);
    if (have && is_ours(lib)) return 4;
    if ((result = pack_check()) != 0) return result;   /* also with the folder there: it may be from before an iDrive update */
    if (!have && !space_ok()) return 33;
    mkdir(kDir, 0755);
    mkdir(kFactory, 0755);
    if (!save(kLibSaved, lib0)) return flash_full() ? 36 : 13;
    guard.pending = guard.healthy = 0;   /* before the first write: never on the car without the way back behind it */
    if (guard_write(kProbation, &guard) != 0) return 22;
    remove(kAutoRestored);
    was_ro = partition_read_only();
    if (was_ro && run_mount("-uw") != 0) { if (known(lib, V->lib)) remove(kProbation); return 14; }
    if (have) remove_tree(kBmwiNew);   /* a power cut's leftover; never read by iDrive */
    else {
        /* brand 1 reads bmwi: BMW's library first, so a power cut while the folder is replaced leaves the normal theme */
        if (!known(lib, V->lib) && !known(lib, V->libM)) {
            if ((result = put(kLib, lib0)) == 0) now = lib0;
            else if (put(kLib, lib) != 0) result = 19;   /* else as it was */
        }
        if (!result) result = pack_build(list);
    }
    if (!result && (result = put(kLib, libo)) != 0 && put(kLib, now) != 0) result = 19;   /* else as it was */
    if (result && result != 19 && known(now, V->lib)) remove(kProbation);
    /* one of our themes was showing and its folder is gone: say so (34 no room, 35 another write fault) */
    if ((result == 15 || result == 16 || result == 33) && now.p == lib0.p && now.p != lib.p) result = result == 33 ? 34 : 35;
    if (!result && (f = fopen(kChosen, "w")) != 0) { fprintf(f, "%s\n", kPack); fclose(f); }
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    return result;
}

/* --purge: after the normal theme is back, ro/bmwi goes (never while iDrive could still read it). */
static int theme_purge(int off) {
    struct stat st;
    blob lib;
    int was_ro, result = 0, stock;
    if (off != 0 && off != 4 && off != 17) return off;
    lib = load(kLib);
    stock = known(lib, V->lib);
    free(lib.p);
    if (!stock || (stat(kBmwi, &st) != 0 && stat(kBmwiNew, &st) != 0)) return off;
    was_ro = partition_read_only();
    if (was_ro && run_mount("-uw") != 0) { fprintf(stderr, "the unpacked theme could not be cleared (14); the normal theme is on\n"); return off; }
    sync();   /* the normal library must be on the disk before the folder goes */
    if (remove_tree(kBmwiNew) != 0 || remove_tree(kBmwi) != 0) { fprintf(stderr, "%s: could not delete\n", kBmwi); result = 15; }
    else remove(kChosen);
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    if (result) fprintf(stderr, "the unpacked theme could not be cleared (%d); the normal theme is on\n", result);
    return off;   /* the normal theme is back either way: never a reason to keep MTools */
}

static int theme_on(blob lib, blob reg) {
    const blob normal = load(kNormalReg);
    const blob lib0 = original(lib, kLibSaved, V->lib, 1), reg0 = original(reg, kRegSaved, V->reg, 0);
    blob libm, regm;
    guard_state guard;
    int result, was_ro;
    if (!(known(lib, V->lib) || known(lib, V->libM) || is_other(lib)) || !(known(reg, V->reg) || known(reg, V->regM)) ||
        !known(lib0, V->lib) || !known(reg0, V->reg)) return 30;
    if (known(lib, V->libM) && known(reg, V->regM)) return 4;
    libm = swap_words(lib0, BRAND_M);
    regm = long_list(reg0, normal);
    if (!known(libm, V->libM) || !known(regm, V->regM)) { fprintf(stderr, "the normal theme's car list is another version\n"); return 30; }
    mkdir(kDir, 0755);
    mkdir(kFactory, 0755);
    if (!save(kLibSaved, lib0) || !save(kRegSaved, reg0)) return flash_full() ? 36 : 13;
    guard.pending = guard.healthy = 0;   /* before the first write: never on the car without the way back behind it */
    if (guard_write(kProbation, &guard) != 0) return 22;
    remove(kAutoRestored);
    was_ro = partition_read_only();
    if (was_ro && run_mount("-uw") != 0) { if (known(lib, V->lib)) remove(kProbation); return 14; }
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
    const blob lib0 = original(lib, kLibSaved, V->lib, 1), reg0 = original(reg, kRegSaved, V->reg, 0);
    const int was_ro = partition_read_only();
    int result;
    if (known(lib, V->lib) && !known(reg, V->regM)) { remove(kProbation); return 4; }
    if (!known(lib, V->lib) && !known(lib, V->libM) && !is_other(lib)) return 18;   /* a software update put its own file there */
    if (!known(lib0, V->lib)) return 30;
    if (was_ro && run_mount("-uw") != 0) return 14;
    result = put(kLib, lib0);
    if (result) {   /* the M theme stays, whole */
        if (put(kLib, lib) != 0) result = 19;
    } else {
        remove(kProbation);
        /* the long list does no harm under the normal theme: a failure here is only logged */
        if (known(reg, V->regM) && known(reg0, V->reg) && put(kReg, reg0) != 0 && !file_is(kReg, reg.p, reg.n) &&
            put(kReg, reg) != 0) result = 19;
    }
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    return result;
}

int main(int argc, char** argv) {
    const char *mode = 0, *brand = "00", *ro = "/fs/sda0/opt/hmi/ID5", *seen = "/opt/hmi/ID5";
    int i, status, result, purge = 0;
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
    snprintf(kRo, sizeof kRo, "%s/ro", ro);
    snprintf(kRepoRo, sizeof kRepoRo, "%s/repo/ro", ro);
    snprintf(kAccFactory, sizeof kAccFactory, "%s/accent-factory", ro);
#else
    snprintf(kRo, sizeof kRo, "%s/data/ro", ro);
    snprintf(kRepoRo, sizeof kRepoRo, "%s", "/fs/sda0/repository/istep/opt/hmi/ID5/data/ro");
    snprintf(kAccFactory, sizeof kAccFactory, "%s", "/var/opt/hmi/data/ID5/MTools-accent/factory");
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
    snprintf(kChosen, sizeof kChosen, "%s/chosen-pack", kDir);
    snprintf(kBmwi, sizeof kBmwi, "%s/bmwi", kRo);
    snprintf(kBmwiNew, sizeof kBmwiNew, "%s/bmwi.new", kRo);

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--on") || !strcmp(argv[i], "--off") || !strcmp(argv[i], "--status") ||
            !strcmp(argv[i], "--started") || !strcmp(argv[i], "--opened") || !strcmp(argv[i], "--long") ||
            !strcmp(argv[i], "--used")) mode = argv[i];
        else if (!strcmp(argv[i], "--theme") && i + 1 < argc) { mode = argv[i]; kPack = argv[++i]; }
        else if (!strcmp(argv[i], "--purge")) purge = 1;
        else if (!strcmp(argv[i], "--brand") && i + 1 < argc) brand = argv[++i];
        else return 2;
    }
    if (!mode) return 2;
    if (!strcmp(mode, "--opened")) { remove(kProbation); return 0; }
    if (!strcmp(mode, "--long") || !strcmp(mode, "--used")) {
        if (!guard_read(kProbation, &guard)) return 0;
        if (!strcmp(mode, "--used")) { guard.pending = 0; ++guard.healthy; }
        else if (guard.pending > 0) --guard.pending;
        if (guard.healthy >= THEME_USED_STARTS) { remove(kProbation); return 0; }
        guard_write(kProbation, &guard);
        return 1;
    }

    lib = load(kLib);
    reg = load(kReg);
    /* iDrive loads /opt/hmi/...: if that is not this file, we would change one it never reads */
    if (lib.p && !file_is(kLibSeen, lib.p, lib.n)) { fprintf(stderr, "%s is not %s\n", kLibSeen, kLib); free(lib.p); lib.p = 0; }
    for (i = 0; i < (int)(sizeof kVersions / sizeof *kVersions); ++i) {
        V = &kVersions[i];
        if (known(lib, V->lib) || known(lib, V->libM) || is_other(lib)) break;
    }
    if (i == (int)(sizeof kVersions / sizeof *kVersions)) V = kVersions;
    if (!strcmp(mode, "--on")) return strcmp(brand, "00") != 0 ? 12 : theme_on(lib, reg);
    if (!strcmp(mode, "--theme")) return strcmp(brand, "00") != 0 ? 12 : theme_pack(lib, reg);
    if (!strcmp(mode, "--off")) return purge ? theme_purge(theme_off(lib, reg)) : theme_off(lib, reg);

    /* a car coded to the M theme shows it on every iDrive version, also one MTools can't change */
    status = known(lib, V->libM) ? 41 : is_other(lib) ? 44 : !strcmp(brand, "04") ? 42 : !known(lib, V->lib) || strcmp(brand, "00") ? 43 : 40;
    if (!strcmp(mode, "--started") && lib.p && status != 41 && status != 44) remove(kProbation);   /* an iDrive update took the M theme away */
    if (!strcmp(mode, "--started") && guard_read(kProbation, &guard)) {
        if (guard.pending < THEME_LIMIT) {
            guard.pending += THEME_START;
            guard_write(kProbation, &guard);
            return status;
        }
        fprintf(stderr, "MTools not opened and no good start since the theme was set: the normal theme goes back\n");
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
