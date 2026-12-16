/* mtools-accent-qnx: the iDrive accent colour (design MTOOLS_ACCENT_COLOUR_DESIGN_2026-12-07.md 0.10-0.12, owner
 * approved 2026-12-07). Recolours BMW's own 14 accent files (+ 22 optional ones) (src/accent_core.h) or puts the factory ones back.
 *
 *   mtools-accent-qnx --apply RRGGBB   the whole accent in that colour (test G's rule)
 *   mtools-accent-qnx --restore        factory orange
 *   mtools-accent-qnx --check          are all 14 files ones we know (optional ones may be skipped)? changes nothing
 *   mtools-accent-qnx --started        iDrive started: probation count (src/picture_guard.h), automatic restore
 *                                      after 3 starts in a row that never ran for a minute
 *   mtools-accent-qnx --healthy        this start has run for a minute
 *   mtools-accent-qnx --apps           our apps' buttons follow the saved colour (the installer runs it after
 *                                      installing; 0 also when no colour is saved, 24 a file failed, 25 no map)
 * --apply and --restore (and the automatic restore) also do our apps' buttons (src/accent_apps.h, design 0.12): the
 * knob rings and the Active/On frames listed in accent-apps.map, originals kept in MTools-accent/apps/. They follow
 * the system result (coloured on 0/17, factory on 15/16); their errors are logged and never change the exit code.
 *   options: --brand <HMI_BRAND>       00 (BMW) and 04 (BMW M, issue 29) are supported; others refused (12)
 *
 * Safety (as the car picture tool, src/picture_tool.c):
 *   - only files whose sha256 is BMW's factory file (or our saved factory copy of it) are ever used as the source;
 *     a car with different files is refused before anything is written (code 30);
 *   - every new file is made in memory and checked (only colour bytes / the 6 outline instructions changed; arrows
 *     decode to the expected pixels with alpha untouched) before the first write;
 *   - the factory files are saved to /var/opt/hmi/data/ID5/MTools-accent/factory/ first;
 *   - the probation file is written before the first system file;
 *   - each write: temp file, fsync, rename, read back, compare; /fs/sda0 writable only for the writes;
 *   - any write that fails or does not read back puts every file this run changed back to factory.
 * The iDrive reads these files only when it starts, so MTools restarts it after a successful --apply/--restore.
 *
 * Exit codes:
 *   0 done        2 bad arguments        4 --apply: every file already has that colour, nothing written
 *   12 unsupported brand / a file is missing
 *   30 the files on this iDrive are not ones MTools knows, nothing changed
 *   31 a recoloured file failed its own check, nothing changed
 *   13 saving the factory files failed, nothing changed
 *   22 the probation could not be written, nothing changed
 *   14 could not make the system partition writable, nothing changed
 *   15 a write failed; every file is factory again        16 a file did not read back; every file is factory again
 *   19 a write failed AND putting the factory files back failed (choose Factory orange)
 *   17 done, but the partition stayed writable (the restart fixes it)
 *   18 restore: no factory copy for some files (those were left as they are)
 *   20 --started: put back to factory automatically       21 as 20, partition stayed writable */
#define _QNX_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef ACCENT_HOST_TEST
#include <sys/statvfs.h>
#include <sys/wait.h>
#include "mtools_spawn.h"
#endif
#if defined(ACCENT_HOST_TEST) && defined(_WIN32)
/* PC test on Windows: rename() does not replace an existing file there (POSIX and QNX do). */
static int acc_test_rename(const char* from, const char* to) { remove(to); return rename(from, to); }
#define rename acc_test_rename
#define mkdir(p, m) mkdir(p)
#include <io.h>
#define fsync(fd) _commit(fd)
#define ACC_O_BINARY O_BINARY
#else
#define ACC_O_BINARY 0
#endif
#include "accent_core.h"
#include "accent_apps.h"
#include "picture_guard.h"

static char kRoot[300] = "/fs/sda0/opt/hmi/ID5/data/ro";
static char kRepo[300] = "/fs/sda0/repository/istep/opt/hmi/ID5/data/ro";
static char kDir[300] = "/var/opt/hmi/data/ID5/MTools-accent";
static char kPlugins[300] = "/var/opt/hmi/data/ID5/Plugins";
static char kFactoryDir[360], kProbation[360], kAutoRestored[360], kColour[360], kAppsDir[360], kMap[360];

#ifdef ACCENT_HOST_TEST
/* PC test (tests/test_accent_tool.sh): paths under $ACCENT_TEST_ROOT, no mount, and ACCENT_TEST_FAIL_WRITE=N makes
 * the Nth system-file write fail, ACCENT_TEST_BAD_READBACK=N makes the Nth one read back wrong. */
static int g_write_no = 0;
static int run_mount(const char* option) { (void)option; return getenv("ACCENT_TEST_FAIL_MOUNT") ? -1 : 0; }
static int partition_read_only(void) { return 1; }
#else
static int run_mount(const char* option) {
    const char* argv[] = {"/bin/mount", option, "/fs/sda0", 0};
    int status = 0;
    pid_t pid = mtools_spawn(argv, 0);
    if (pid <= 0) return -1;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}
static int partition_read_only(void) {
    struct statvfs s;
    return statvfs("/fs/sda0", &s) == 0 && (s.f_flag & ST_RDONLY) != 0;
}
#endif

static long read_file(const char* path, unsigned char* buf, long cap) {
    int fd = open(path, O_RDONLY | ACC_O_BINARY);
    long total = 0;
    if (fd < 0) return -1;
    for (;;) {
        ssize_t n = read(fd, buf + total, (size_t)(cap + 1 - total));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        total += n;
        if (total > cap) { close(fd); return -1; }
    }
    close(fd);
    return total;
}

/* Temp file next to path, fsync, rename over path. */
static int replace_file(const char* path, const unsigned char* data, long n, int system_file) {
    char tmp[600];
    long done = 0;
    int fd;
#ifdef ACCENT_HOST_TEST
    if (system_file) {
        const char* f = getenv("ACCENT_TEST_FAIL_WRITE");
        ++g_write_no;
        if (f && atoi(f) == g_write_no) return -1;
    }
#else
    (void)system_file;
#endif
    snprintf(tmp, sizeof tmp, "%s.mtools-new", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | ACC_O_BINARY, 0644);
    if (fd < 0) return -1;
    while (done < n) {
        ssize_t w = write(fd, data + done, (size_t)(n - done));
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { close(fd); unlink(tmp); return -1; }
        done += w;
    }
    if (fsync(fd) != 0 || close(fd) != 0) { unlink(tmp); return -1; }
    if (rename(tmp, path) != 0) { unlink(tmp); return -1; }
#ifdef ACCENT_HOST_TEST
    if (system_file) {
        const char* f = getenv("ACCENT_TEST_BAD_READBACK");
        if (f && atoi(f) == g_write_no) {   /* damage the written file */
            FILE* h = fopen(path, "r+b");
            if (h) { fputc(0x5a, h); fclose(h); }
        }
    }
#endif
    return 0;
}

static unsigned char g_factory[ACC_NFILES][ACC_MAX_FILE + 1];
static long g_factory_n[ACC_NFILES];
static unsigned char g_new[ACC_NFILES][ACC_MAX_FILE * 2];
static long g_new_n[ACC_NFILES];
static unsigned char g_scratch[ACC_MAX_FILE * 2 + 1];

static int same_contents(const char* path, const unsigned char* data, long n) {
    long m = read_file(path, g_scratch, (long)sizeof g_scratch - 1);
    return m == n && memcmp(g_scratch, data, (size_t)n) == 0;
}

static void path_of(char* out, size_t cap, const char* base, const char* rel) { snprintf(out, cap, "%s/%s", base, rel); }

/* BMW's factory bytes for file i: our saved copy, else the update repository's copy, else the live file. Each only
 * if its sha256 is BMW's. *from_live = 1 when it came from the live file (it still needs saving). 1 if found. */
static int load_factory(int i, int* from_live) {
    const char* sources[3];
    int s;
    char a[480], b[480], c[480];
    path_of(a, sizeof a, kFactoryDir, kAccFiles[i].flat);
    path_of(b, sizeof b, kRepo, kAccFiles[i].rel);
    path_of(c, sizeof c, kRoot, kAccFiles[i].rel);
    sources[0] = a; sources[1] = b; sources[2] = c;
    for (s = 0; s < 3; ++s) {
        long n = read_file(sources[s], g_factory[i], ACC_MAX_FILE);
        if (n > 0 && acc_is_factory(i, g_factory[i], n)) {
            g_factory_n[i] = n;
            *from_live = s == 2;
            return 1;
        }
    }
    g_factory_n[i] = -1;
    return 0;
}

static void end_probation(int automatic) {
    remove(kProbation);
    if (automatic) {
        FILE* f = fopen(kAutoRestored, "w");
        if (f) { fputs("1\n", f); fclose(f); }
    } else {
        remove(kAutoRestored);
    }
}

static void write_colour(const char* text) {
    char tmp[600];
    FILE* f;
    snprintf(tmp, sizeof tmp, "%s.new", kColour);
    f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "%s\n", text);
    if (fclose(f) == 0) rename(tmp, kColour); else remove(tmp);
}

/* Write want[i] (wn[i] bytes) over every live file that differs. On any failure, every file goes back to factory. Returns 0, 15, 16, 19 (14 if the partition could not be made writable; 17 if it stayed
 * writable after an otherwise good run). */
static int write_all(unsigned char want[][ACC_MAX_FILE * 2], const long* wn, int to_factory) {
    char p[480];
    int i, result = 0;
    const int was_ro = partition_read_only();
    if (was_ro && run_mount("-uw") != 0) return 14;
    for (i = 0; i < ACC_NFILES && result == 0; ++i) {
        const unsigned char* data = to_factory ? g_factory[i] : want[i];
        const long n = to_factory ? g_factory_n[i] : wn[i];
        if (n <= 0) continue;   /* restore without a factory copy: left as it is */
        path_of(p, sizeof p, kRoot, kAccFiles[i].rel);
        if (same_contents(p, data, n)) continue;
        if (replace_file(p, data, n, 1) != 0) result = 15;
        else if (!same_contents(p, data, n)) result = 16;
        if (result) fprintf(stderr, "%s: %s\n", kAccFiles[i].rel, result == 15 ? "write failed" : "did not read back");
    }
    if (result) {   /* put EVERY file back to factory (never a mix of two colours) */
        for (i = 0; i < ACC_NFILES; ++i) {
            if (g_factory_n[i] <= 0 && kAccFiles[i].optional) continue;   /* never touched */
            path_of(p, sizeof p, kRoot, kAccFiles[i].rel);
            if (g_factory_n[i] > 0 && same_contents(p, g_factory[i], g_factory_n[i])) continue;
            if (g_factory_n[i] <= 0 || replace_file(p, g_factory[i], g_factory_n[i], 1) != 0 ||
                !same_contents(p, g_factory[i], g_factory_n[i])) {
                fprintf(stderr, "%s: putting the factory file back failed\n", kAccFiles[i].rel);
                result = 19;
            }
        }
    }
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    return result;
}

/* ---------- our apps' buttons (src/accent_apps.h, accent-apps.map) ---------- */
enum { ACC_APP_MAX_FILE = 48 * 1024 * 1024 };

/* The whole file (malloc'd, *n), or 0. */
static unsigned char* read_alloc(const char* path, long* n) {
    struct stat st;
    unsigned char* buf;
    long got;
    if (stat(path, &st) != 0 || st.st_size <= 0 || st.st_size > ACC_APP_MAX_FILE) return 0;
    buf = (unsigned char*)malloc((size_t)st.st_size + 1);
    if (!buf) return 0;
    got = read_file(path, buf, (long)st.st_size);
    if (got != (long)st.st_size) { free(buf); return 0; }
    *n = got;
    return buf;
}
static int file_is(const char* path, const unsigned char* data, long n) {
    long m = 0;
    unsigned char* have = read_alloc(path, &m);
    const int same = have && m == n && memcmp(have, data, (size_t)n) == 0;
    free(have);
    return same;
}
static int sha_is(const unsigned char* data, long n, const char* want) {
    char hex[65];
    acc_sha256_hex(data, n, hex);
    return strcmp(hex, want) == 0;
}

/* Our apps' button outlines in colour hex (0: factory). Each app file listed in the map: the original (the file as
 * this release installs it, sha256 in the map) is kept in MTools-accent/apps/<App>/; the new file is made from it,
 * checked, written (temp, fsync, rename) and read back; a write that fails puts the original back. A file that is
 * neither the original nor ours (another version of the app, or the app not installed) is left alone.
 * Returns 0 all done, 24 some file failed (logged), 25 no usable map. Never touches BMW's files. */
static int apps_set(const char* hex) {
    acc_map m;
    acc_target t;
    long mn = 0;
    unsigned char* text = read_alloc(kMap, &mn);
    int f, failed = 0, ok;
    if (!text) { fprintf(stderr, "apps: no %s\n", kMap); return 25; }
    ok = acc_map_parse((const char*)text, mn, &m);
    free(text);
    if (!ok) { fprintf(stderr, "apps: %s is not a map this tool understands\n", kMap); return 25; }
    if (hex && !acc_parse_target(hex, &t)) { acc_map_free(&m); return 2; }
    for (f = 0; f < m.nfiles; ++f) {
        const acc_mfile* mf = &m.files[f];
        char live[480], dir[480], orig[600];
        long ln = 0, on = 0, wn = 0, changed = 0;
        unsigned char *lv, *og = 0, *want = 0;
        int live_is_orig = 0;
        snprintf(live, sizeof live, "%s/%s/%s", kPlugins, mf->app, mf->file);
        snprintf(dir, sizeof dir, "%s/%s", kAppsDir, mf->app);
        snprintf(orig, sizeof orig, "%s/%s", dir, mf->file);
        lv = read_alloc(live, &ln);
        if (!lv) { fprintf(stderr, "apps: %s not installed, skipped\n", live); continue; }
        if (sha_is(lv, ln, mf->sha)) {          /* the original is live: keep a copy */
            og = lv; on = ln; lv = 0; live_is_orig = 1;
            mkdir(kDir, 0755); mkdir(kAppsDir, 0755); mkdir(dir, 0755);
            if (!file_is(orig, og, on) && (replace_file(orig, og, on, 0) != 0 || !file_is(orig, og, on))) {
                fprintf(stderr, "apps: saving %s failed\n", orig);
                free(og); ++failed; continue;
            }
        } else {
            /* 2026-12-09: live is another listed version of this file (MStrobe with another car picture, installed
             * since): that version's own entry does it; this one's saved original must not be put over it. */
            int g, other = 0;
            for (g = 0; g < m.nfiles && !other; ++g)
                other = g != f && !strcmp(m.files[g].app, mf->app) && !strcmp(m.files[g].file, mf->file) &&
                        sha_is(lv, ln, m.files[g].sha);
            if (other) { free(lv); continue; }
            og = read_alloc(orig, &on);
            /* 2026-12-12 (owner's car: MHD Live went back to V1): only a file we recoloured from this saved original
             * is ours; any other version (MHD Live V2's pack) is left alone, never overwritten with the original. */
            if (og && sha_is(og, on, mf->sha) &&
                !(strstr(mf->file, ".pak") ? acc_pak_ours(og, on, lv, ln, &m, f) : acc_zip_check(og, on, lv, ln, &m, f))) {
                free(og); og = 0;
            }
            if (!og || !sha_is(og, on, mf->sha)) {
                fprintf(stderr, "apps: %s is another version, skipped\n", live);
                free(lv); free(og); continue;
            }
        }
        if (!hex) { want = og; wn = on; }
        else if (strstr(mf->file, ".pak")) {
            want = (unsigned char*)malloc((size_t)on);
            if (want) {
                memcpy(want, og, (size_t)on);
                wn = on;
                changed = acc_pak_recolour(want, wn, &m, f, &t);
                if (changed <= 0) { fprintf(stderr, "apps: %s recolour failed (%ld)\n", live, changed); free(want); want = 0; }
            }
        } else {
            want = acc_zip_recolour(og, on, &m, f, &t, &wn, &changed);
            if (want && !acc_zip_check(og, on, want, wn, &m, f)) { free(want); want = 0; }
            if (!want) fprintf(stderr, "apps: %s recolour failed\n", live);
        }
        if (!want) { free(lv); free(og); ++failed; continue; }
        if (!(want == og && live_is_orig) && !(lv && ln == wn && memcmp(lv, want, (size_t)wn) == 0)) {
            if (replace_file(live, want, wn, 0) != 0 || !file_is(live, want, wn)) {
                fprintf(stderr, "apps: writing %s failed, putting the original back\n", live);
                if (replace_file(live, og, on, 0) != 0 || !file_is(live, og, on))
                    fprintf(stderr, "apps: putting %s back failed\n", live);
                ++failed;
            }
        }
        if (want != og) free(want);
        free(og); free(lv);
    }
    acc_map_free(&m);
    return failed ? 24 : 0;
}
/* The saved colour ("factory", RRGGBB or nothing) into out (7 bytes). 1 if a colour. */
static int saved_colour(char* out) {
    char line[32] = "";
    FILE* f = fopen(kColour, "r");
    size_t n;
    acc_target t;
    if (!f) return 0;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    fclose(f);
    n = strcspn(line, "\r\n");
    line[n] = 0;
    if (n != 6 || !acc_parse_target(line, &t)) return 0;
    memcpy(out, line, 7);
    return 1;
}

int main(int argc, char** argv) {
    const char* mode = 0;
    const char* hex = 0;
    const char* brand = "00";
    int i, automatic = 0, missing = 0, from_live[ACC_NFILES], result;
    guard_state guard;
    acc_target t;

#ifdef ACCENT_HOST_TEST
    {
        const char* r = getenv("ACCENT_TEST_ROOT");
        if (!r) return 2;
        snprintf(kRoot, sizeof kRoot, "%s/live", r);
        snprintf(kRepo, sizeof kRepo, "%s/repo", r);
        snprintf(kDir, sizeof kDir, "%s/var", r);
        snprintf(kPlugins, sizeof kPlugins, "%s/plugins", r);
    }
#endif
    snprintf(kFactoryDir, sizeof kFactoryDir, "%s/factory", kDir);
    snprintf(kProbation, sizeof kProbation, "%s/probation", kDir);
    snprintf(kAutoRestored, sizeof kAutoRestored, "%s/auto-restored", kDir);
    snprintf(kColour, sizeof kColour, "%s/colour", kDir);
    snprintf(kAppsDir, sizeof kAppsDir, "%s/apps", kDir);
    snprintf(kMap, sizeof kMap, "%s/MTools/accent-apps.map", kPlugins);

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--apply") && i + 1 < argc) { mode = argv[i]; hex = argv[++i]; }
        else if (!strcmp(argv[i], "--restore") || !strcmp(argv[i], "--check") || !strcmp(argv[i], "--started") ||
                 !strcmp(argv[i], "--healthy") || !strcmp(argv[i], "--apps")) mode = argv[i];
        else if (!strcmp(argv[i], "--brand") && i + 1 < argc) brand = argv[++i];
        else return 2;
    }
    if (!mode) return 2;
    if (hex && !acc_parse_target(hex, &t)) return 2;

    if (!strcmp(mode, "--healthy")) {
        if (!guard_read(kProbation, &guard)) return 0;
        if (guard_on_healthy(&guard)) remove(kProbation);
        else guard_write(kProbation, &guard);
        return 0;
    }
    if (!strcmp(mode, "--started")) {
        if (!guard_read(kProbation, &guard)) return 0;
        if (!guard_on_start(&guard)) { guard_write(kProbation, &guard); return 0; }
        fprintf(stderr, "%d iDrive starts in a row stopped within a minute of an accent colour change: restoring\n",
                guard.pending);
        automatic = 1;
        mode = "--restore";
    }
    if (!strcmp(mode, "--apps")) {   /* the installer, after it installed an app: our apps follow the saved colour */
        char saved[7];
        return saved_colour(saved) ? apps_set(saved) : 0;
    }
    /* 00 BMW, 04 BMW M (issue 29: an F82 M4 reports 04; its BMW and M theme files are both ours to recolour). */
    if (strcmp(brand, "00") != 0 && strcmp(brand, "04") != 0) { fprintf(stderr, "unsupported HMI_BRAND %s\n", brand); return 12; }

    for (i = 0; i < ACC_NFILES; ++i) {
        char p[480];
        path_of(p, sizeof p, kRoot, kAccFiles[i].rel);
        if (kAccFiles[i].optional) {   /* missing or another version: left alone */
            if (access(p, F_OK) != 0 || !load_factory(i, &from_live[i])) g_factory_n[i] = -1;
            continue;
        }
        if (access(p, F_OK) != 0) { fprintf(stderr, "missing %s\n", p); return 12; }
        if (!load_factory(i, &from_live[i])) { fprintf(stderr, "not a known factory file: %s\n", kAccFiles[i].rel); ++missing; }
    }

    if (!strcmp(mode, "--restore")) {
        result = write_all(g_new, g_new_n, 1);
        if (result == 0 || result == 17) {
            end_probation(automatic);
            write_colour("factory");
            if (missing) result = 18;
        }
        if (apps_set(0) == 24) fprintf(stderr, "apps: some app pictures could not be put back\n");
        if (automatic && result == 0) return 20;
        if (automatic && result == 17) return 21;
        return result;
    }

    if (missing) return 30;
    for (i = 0; i < ACC_NFILES; ++i) {
        if (g_factory_n[i] <= 0) { g_new_n[i] = 0; continue; }   /* an optional file left alone */
        const int from = kAccFiles[i].kind == ACC_SHADER_M ? ACC_FRAME4 : i;
        g_new_n[i] = hex ? acc_make(from, g_factory[from], g_factory_n[from], &t, g_new[i], (long)sizeof g_new[i]) : 1;
        if (g_new_n[i] <= 0) { fprintf(stderr, "%s: recolour check failed (%ld)\n", kAccFiles[i].rel, g_new_n[i]); return 31; }
    }
    if (hex) fprintf(stderr, "#%s: outline (%.3f, %.3f, %.3f) %s\n", hex, t.out_r, t.out_g, t.out_b,
                     acc_outline_exact(&t) ? "exact" : "close match");
    if (!strcmp(mode, "--check")) return 0;

    /* save the factory files (once) */
    mkdir(kDir, 0755);
    mkdir(kFactoryDir, 0755);
    for (i = 0; i < ACC_NFILES; ++i) {
        char p[480];
        if (g_factory_n[i] <= 0) continue;
        path_of(p, sizeof p, kFactoryDir, kAccFiles[i].flat);
        if (same_contents(p, g_factory[i], g_factory_n[i])) continue;
        if (replace_file(p, g_factory[i], g_factory_n[i], 0) != 0 || !same_contents(p, g_factory[i], g_factory_n[i])) return 13;
    }
    (void)from_live;

    /* nothing to change? */
    for (i = 0; i < ACC_NFILES; ++i) {
        char p[480];
        if (g_new_n[i] <= 0) continue;
        path_of(p, sizeof p, kRoot, kAccFiles[i].rel);
        if (!same_contents(p, g_new[i], g_new_n[i])) break;
    }
    if (i == ACC_NFILES) { write_colour(hex); apps_set(hex); return 4; }

    /* the probation goes first: the new files are never on the car without the automatic restore behind them */
    guard.pending = guard.healthy = 0;
    if (guard_write(kProbation, &guard) != 0) return 22;
    remove(kAutoRestored);
    result = write_all(g_new, g_new_n, 0);
    /* our apps follow what the system files ended as (their errors are logged, never fatal) */
    if (result == 0 || result == 17) { write_colour(hex); apps_set(hex); }
    else if (result == 15 || result == 16) { remove(kProbation); write_colour("factory"); apps_set(0); }   /* all factory again */
    /* 14: nothing was written, the earlier colour (and its probation, if any) stays */
    return result;
}
