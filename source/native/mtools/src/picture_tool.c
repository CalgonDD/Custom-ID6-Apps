/* mtools-picture-qnx: swap the "My vehicle" car picture for one from a USB stick, or put the factory
 * picture back.
 *
 *   mtools-picture-qnx --install [file]   default: mtools-picture.png in the root of the USB stick
 *   mtools-picture-qnx --restore
 *   mtools-picture-qnx --check            validate the USB picture only, change nothing
 *   mtools-picture-qnx --started          iDrive started: count it for the new picture's probation, and put
 *                                         the factory picture back after 3 starts in a row that never ran for
 *                                         a minute (src/picture_guard.h; nothing to do without a probation)
 *   mtools-picture-qnx --healthy          this iDrive start has run for a minute
 *   options: --brand <HMI_BRAND value>     (default 00 = BMW theme)
 *
 * Crash-loop protection (owner 2026-11-30): the user's file is never written as it is. It is checked in full,
 * then rewritten into the plainest PNG (canonical_picture(): signature, IHDR, standard zlib picture data, IEND),
 * which is checked again and must unpack to exactly the same pixels. The probation file is written before the
 * picture, so a new picture is never on the car without the automatic restore behind it.
 *
 * The picture lives on the read-only system partition, so writing it means remounting /fs/sda0
 * read-write for the few milliseconds of the write. The factory picture is saved to
 * /var/opt/hmi/data/ID5/MTools-picture/ before anything is changed, and the new file replaces the old
 * one with a single rename, so a power cut leaves either the old or the new picture, never half a file.
 * The HMI shows the change after it restarts.
 *
 * Exit codes (the plugin turns these into the status line):
 *   0 done            10 no picture on USB     11 picture wrong size or format
 *   12 car model or picture folder unknown     13 factory backup failed
 *   14 could not make the partition writable  15 write failed, old picture kept
 *   16 written file did not verify, factory picture put back
 *   19 written file did not verify AND putting the factory picture back failed (choose Restore)
 *   17 written, but the partition stayed writable (restart fixes it)
 *   18 nothing to restore from                 2 bad arguments
 *   20 --started: the factory picture was put back automatically
 *   21 --started: put back automatically, but the partition stayed writable (restart fixes it)
 *   22 the automatic-restore probation could not be written, nothing changed
 *   23 the rewritten picture did not match the user's picture, nothing changed */
#define _QNX_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
#include <dirent.h>
#include "mtools_spawn.h"

enum { MAX_PNG = 512 * 1024 };
#include "png_check.h"   /* PIC_W, PIC_H, be32(), valid_picture(), canonical_picture() */
#include "picture_guard.h"

static const char kCarplayIni[] = "/var/opt/conn/carplay/carplay.ini";
static const char kSystemMount[] = "/fs/sda0";
static const char kBackupDir[] = "/var/opt/hmi/data/ID5/MTools-picture";
static const char kProbation[] = "/var/opt/hmi/data/ID5/MTools-picture/probation";
static const char kAutoRestored[] = "/var/opt/hmi/data/ID5/MTools-picture/auto-restored";   /* read by MTools */
static const char* const kUsbRoots[] = {"/fs/usb0", "/fs/usb1", 0};

/* The USB stick's picture: /fs/usb0 and /fs/usb1 first, then any /fs/usb* or /mnt/umass* mount (where USB
 * storage appears on this platform is not confirmed on the car yet; review 2026-11-27). 1 if found. */
static int find_usb_picture(char* out, size_t cap) {
    static const char* const parents[][2] = {{"/fs", "usb"}, {"/mnt", "umass"}};
    unsigned p, i;
    for (i = 0; kUsbRoots[i]; ++i) {
        snprintf(out, cap, "%s/mtools-picture.png", kUsbRoots[i]);
        if (access(out, R_OK) == 0) return 1;
    }
    for (p = 0; p < sizeof parents / sizeof parents[0]; ++p) {
        DIR* d = opendir(parents[p][0]);
        struct dirent* e;
        if (!d) continue;
        while ((e = readdir(d)) != NULL) {
            if (strncmp(e->d_name, parents[p][1], strlen(parents[p][1])) != 0) continue;
            snprintf(out, cap, "%s/%s/mtools-picture.png", parents[p][0], e->d_name);
            if (access(out, R_OK) == 0) { closedir(d); return 1; }
        }
        closedir(d);
    }
    return 0;
}


/* Read a whole file (at most MAX_PNG bytes). Returns the size, or -1. */
static long read_file(const char* path, unsigned char* buf) {
    int fd = open(path, O_RDONLY);
    long total = 0;
    if (fd < 0) return -1;
    for (;;) {
        ssize_t n = read(fd, buf + total, (size_t)(MAX_PNG + 1 - total));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        total += n;
        if (total > MAX_PNG) { close(fd); return -1; }
    }
    close(fd);
    return total;
}


/* "Model=F22-NBTEvo-0716" in the car's CarPlay settings gives the series, e.g. F22. */
static int car_series(char out[4]) {
    FILE* f = fopen(kCarplayIni, "r");
    char line[256];
    int found = 0;
    if (!f) return 0;
    while (!found && fgets(line, sizeof line, f)) {
        if (strncmp(line, "Model=", 6) == 0 && (line[6] == 'F' || line[6] == 'G' || line[6] == 'I') &&
            line[7] >= '0' && line[7] <= '9' && line[8] >= '0' && line[8] <= '9') {
            out[0] = line[6]; out[1] = line[7]; out[2] = line[8]; out[3] = 0;
            found = 1;
        }
    }
    fclose(f);
    return found;
}

static int run_mount(const char* option) {
    const char* argv[] = {"/bin/mount", option, kSystemMount, 0};
    int status = 0;
    pid_t pid = mtools_spawn(argv, 0);
    if (pid <= 0) return -1;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int partition_read_only(void) {
    struct statvfs s;
    return statvfs(kSystemMount, &s) == 0 && (s.f_flag & ST_RDONLY) != 0;
}

/* Write data to a temporary file next to path, flush it, then rename it over path. */
static int replace_file(const char* path, const unsigned char* data, long n, mode_t mode) {
    char tmp[512];
    long done = 0;
    int fd;
    snprintf(tmp, sizeof tmp, "%s.mtools-new", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) return -1;
    while (done < n) {
        ssize_t w = write(fd, data + done, (size_t)(n - done));
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { close(fd); unlink(tmp); return -1; }
        done += w;
    }
    if (fsync(fd) != 0 || close(fd) != 0) { unlink(tmp); return -1; }
    if (rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

static int same_contents(const char* path, const unsigned char* data, long n, unsigned char* scratch) {
    long m = read_file(path, scratch);
    return m == n && memcmp(scratch, data, (size_t)n) == 0;
}

static unsigned char g_new[MAX_PNG + 1], g_factory[MAX_PNG + 1], g_scratch[MAX_PNG + 1];
static unsigned char g_canon[RAW_SIZE + RAW_SIZE / 50 + 4096], g_pixels[RAW_SIZE];

/* The user's picture rewritten (canonical_picture()) and proven: it passes the full check again and unpacks
 * to the very same bytes. Returns its size, or 0. */
static long rewrite_picture(const unsigned char* in, long in_n) {
    long n;
    if (!valid_picture(in, in_n)) return 0;
    memcpy(g_pixels, g_raw, RAW_SIZE);
    n = canonical_picture(g_canon, (long)sizeof g_canon);
    if (n <= 0 || n > MAX_PNG || !valid_picture(g_canon, n) || memcmp(g_pixels, g_raw, RAW_SIZE) != 0) return 0;
    return n;
}

/* Restore finished (by hand or automatically): the probation is over. */
static void end_probation(int automatic) {
    remove(kProbation);
    if (automatic) {
        FILE* f = fopen(kAutoRestored, "w");
        if (f) { fputs("1\n", f); fclose(f); }
    } else {
        remove(kAutoRestored);
    }
}

/* Write data over the system picture with the partition made writable only for the write. */
static int write_system_picture(const char* target, const unsigned char* data, long n,
                                const unsigned char* fallback, long fallback_n) {
    const int was_ro = partition_read_only();
    int result = 0;
    if (was_ro && run_mount("-uw") != 0) return 14;
    if (replace_file(target, data, n, 0644) != 0) result = 15;
    else if (!same_contents(target, data, n, g_scratch)) {
        result = 16;
        /* 19 if the factory picture could not be put back (review 2026-11-27: 16 used to claim it was). */
        if (!fallback || fallback_n <= 0 || replace_file(target, fallback, fallback_n, 0644) != 0 ||
            !same_contents(target, fallback, fallback_n, g_scratch)) result = 19;
    }
    if (was_ro && run_mount("-ur") != 0 && result == 0) result = 17;
    return result;
}

int main(int argc, char** argv) {
    const char* mode = 0;
    const char* source = 0;
    const char* brand = "00";
    const char* brand_dir;
    char series[4], lower[4], target[512], factory_copy[512], backup[512], usb_path[256];
    long new_n = 0, factory_n = -1, canon_n = 0;
    int i, automatic = 0, had_probation, result;
    guard_state guard;

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--install") || !strcmp(argv[i], "--restore") || !strcmp(argv[i], "--check") ||
            !strcmp(argv[i], "--started") || !strcmp(argv[i], "--healthy")) {
            mode = argv[i];
            if (!strcmp(argv[i], "--install") && i + 1 < argc && argv[i + 1][0] != '-') source = argv[++i];
        } else if (!strcmp(argv[i], "--brand") && i + 1 < argc) brand = argv[++i];
        else return 2;
    }
    if (!mode) return 2;

    /* The probation (src/picture_guard.h). Without a probation file both do nothing. */
    if (!strcmp(mode, "--healthy")) {
        if (!guard_read(kProbation, &guard)) return 0;
        if (guard_on_healthy(&guard)) remove(kProbation);
        else guard_write(kProbation, &guard);
        return 0;
    }
    if (!strcmp(mode, "--started")) {
        if (!guard_read(kProbation, &guard)) return 0;
        if (!guard_on_start(&guard)) { guard_write(kProbation, &guard); return 0; }
        fprintf(stderr, "%d iDrive starts in a row stopped within a minute of a new car picture: restoring\n",
                guard.pending);
        automatic = 1;
        mode = "--restore";
    }

    if (!strcmp(brand, "00")) brand_dir = "bmw";
    else { fprintf(stderr, "unsupported HMI_BRAND %s\n", brand); return 12; }
    if (!car_series(series)) { fprintf(stderr, "car model not found in %s\n", kCarplayIni); return 12; }
    for (i = 0; i < 4; ++i) lower[i] = (char)((series[i] >= 'A' && series[i] <= 'Z') ? series[i] + 32 : series[i]);
    snprintf(target, sizeof target,
             "%s/opt/hmi/ID5/data/ro/%s/id6l/assetDB/Domains/Main/Heroes/hero_myvehicle_%s/id6hero_%s.png",
             kSystemMount, brand_dir, series, lower);
    snprintf(factory_copy, sizeof factory_copy,
             "%s/repository/istep/opt/hmi/ID5/data/ro/%s/id6l/assetDB/Domains/Main/Heroes/hero_myvehicle_%s/id6hero_%s.png",
             kSystemMount, brand_dir, series, lower);
    snprintf(backup, sizeof backup, "%s/factory_%s_%s.png", kBackupDir, brand_dir, series);
    if (access(target, F_OK) != 0) { fprintf(stderr, "no picture at %s\n", target); return 12; }

    /* The factory picture: our saved copy, else the update repository's copy, else (first install only)
     * the picture currently on the system partition. */
    factory_n = read_file(backup, g_factory);
    if (factory_n < 0 || !valid_picture(g_factory, factory_n)) {
        factory_n = read_file(factory_copy, g_factory);
        if (factory_n < 0 || !valid_picture(g_factory, factory_n)) factory_n = -1;
    }

    if (!strcmp(mode, "--restore")) {
        if (factory_n < 0) return 18;   /* an automatic restore keeps its probation and tries again next start */
        result = same_contents(target, g_factory, factory_n, g_scratch)
                     ? 0 : write_system_picture(target, g_factory, factory_n, 0, 0);
        if (result == 0 || result == 17) end_probation(automatic);
        if (automatic && result == 0) return 20;
        if (automatic && result == 17) return 21;
        return result;
    }

    if (!source) {
        if (!find_usb_picture(usb_path, sizeof usb_path)) return 10;
        source = usb_path;
    }
    new_n = read_file(source, g_new);
    if (new_n < 0) return 10;
    if (!valid_picture(g_new, new_n)) return 11;
    canon_n = rewrite_picture(g_new, new_n);   /* what is written: never the user's file as it is */
    if (canon_n <= 0) return 23;
    if (!strcmp(mode, "--check")) return 0;

    if (factory_n < 0) {
        factory_n = read_file(target, g_factory);
        if (factory_n < 0 || !valid_picture(g_factory, factory_n)) return 13;
    }
    if (access(backup, F_OK) != 0) {
        mkdir(kBackupDir, 0755);
        if (replace_file(backup, g_factory, factory_n, 0644) != 0 ||
            !same_contents(backup, g_factory, factory_n, g_scratch)) return 13;
    }
    if (same_contents(target, g_canon, canon_n, g_scratch)) return 0;

    /* The probation goes first: a new picture is never on the car without the automatic restore behind it. */
    had_probation = access(kProbation, F_OK) == 0;
    guard.pending = guard.healthy = 0;
    if (guard_write(kProbation, &guard) != 0) return 22;
    remove(kAutoRestored);
    result = write_system_picture(target, g_canon, canon_n, g_factory, factory_n);
    /* 14/15: nothing changed (an earlier picture's probation stays); 16: the factory picture is back. */
    if (result == 16 || ((result == 14 || result == 15) && !had_probation)) remove(kProbation);
    return result;
}
