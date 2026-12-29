/* system_file.h: how MTools' colour and theme tools (accent_tool.c, theme_tool.c) read and write iDrive's own files:
 * /fs/sda0 made writable only for the writes; each write a temp file, fsync, rename; read back by the caller. */
#ifndef MTOOLS_SYSTEM_FILE_H
#define MTOOLS_SYSTEM_FILE_H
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
#include "sha256.h"

#ifdef ACCENT_HOST_TEST
/* PC test (tests/test_accent_tool.py, test_theme_tool.py): paths under $ACCENT_TEST_ROOT / $THEME_TEST_ROOT, no mount, and ACCENT_TEST_FAIL_WRITE=N makes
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
#ifndef ACCENT_HOST_TEST
    if (system_file) {   /* the same owner and rights as the file it replaces */
        struct stat st;
        if (stat(path, &st) != 0 || fchown(fd, st.st_uid, st.st_gid) != 0 || fchmod(fd, st.st_mode & 07777) != 0) {
            close(fd); unlink(tmp); return -1;
        }
    }
#endif
    while (done < n) {
        ssize_t w = write(fd, data + done, (size_t)(n - done));
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { const int e = w == 0 ? ENOSPC : errno; close(fd); unlink(tmp); errno = e; return -1; }   /* the caller logs why */
        done += w;
    }
    if (fsync(fd) != 0 || close(fd) != 0) { const int e = errno; unlink(tmp); errno = e; return -1; }
    if (rename(tmp, path) != 0) { const int e = errno; unlink(tmp); errno = e; return -1; }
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
#endif
