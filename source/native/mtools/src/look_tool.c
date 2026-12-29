/* mtools-look-qnx: an app's look, changed on the car from the looks the installer stored on the hard disk
 * (2026-12-27: chosen per app; PC-tested only, not yet on a car;
 * tests/test_look_tool.py, tests/look_tool_knockouts.py).
 *
 *   mtools-look-qnx --list                 the installed apps that have stored looks, and each one's look in use:
 *                                          "app <App> <Look or ?> <pending Look or -> [the look in use's name to show]"
 *   mtools-look-qnx --list <App>           that app's stored looks, in the index's order, the one in use marked
 *   mtools-look-qnx --set <App> <Look>     that app's files of the look copied over the ones in use
 *   mtools-look-qnx --verify               every stored file read and checked against its index (the installer, after sending)
 *   mtools-look-qnx --status               one line: the hard disk, and how many installed apps have stored looks
 *
 * The look in use stays on the app flash, whole, in the app's own folder: iDrive and the apps never read the hard disk.
 * The hard disk is only read here, never written (the installer writes it):
 *   /mnt/data/ID6Looks/index.txt                  "ID6LOOKS 1", then "app <App>" per app, in display order
 *   /mnt/data/ID6Looks/<App>/index.txt            "ID6LOOK 1", "app <App>", then
 *        need <sha256> <name>                     a file in the app's folder that must be exactly this one: what the looks
 *                                                 were built for (lib<App>.so: the app version; <App>.xml: language, M setting)
 *        look <Look> <name to show>               in display order; "Current" (the standard look) must be one of them
 *        file <sha256> <size> <name>              of the look above; every look of an app has the same names in the same order
 *   /mnt/data/ID6Looks/<App>/<Look>/<name>        the finished file as an install would send it
 * Only <App>_..._screen.pak and <App>_ALL_Images.zip (under 1,000,000 bytes) are look files: an index can never make
 * this program replace an app's program, page or manifest, or write outside the app's folder.
 * Notes on the app flash, one pair per app so a failed write never loses another app's:
 *   /var/opt/hmi/data/ID5/MTools-look/<App>.look      the look in use (the installer writes it too); none: not known
 *   /var/opt/hmi/data/ID5/MTools-look/<App>.pending   a change to this look began and did not finish
 *
 * --set: nothing in use is touched until every file to change has been copied to <name>.look-new beside it, flushed,
 * checked against the index (the bytes read from the disk) and read back from the flash. Then each is renamed over the
 * old one, the marker written, the pending note removed. Files already the look's are left alone, so a second run
 * finishes a change that stopped half way, and setting the old look goes back. A file is always a whole old one or a
 * whole new one.
 *
 * Exit codes (0, 4 and 36 mean what they mean for mtools-theme-qnx; the rest are this program's alone):
 *   0 done   2 bad arguments   4 already so, nothing written   36 the app flash has no room: nothing changed
 *   50 no hard disk   51 no looks on the hard disk   52 the hard disk did not answer   53 an index is damaged
 *   54 this app has no such look   55 a stored file is missing or damaged: nothing changed
 *   56 the stored looks were built for another app version, language or M setting: nothing changed
 *   57 a symbolic link where an app folder or file should be: nothing changed
 *   58 a write failed / 59 a written file did not read back: nothing changed   60 the pending note could not be written: nothing changed
 *   61 a rename failed part way: the files named "new:" are the new look's, "old:" the old one's, all whole; run again
 *   62 every file is in place, only the marker could not be written; run again
 *   64 the app is not installed or has no stored looks */
#include "system_file.h"
#include <ctype.h>
#include <signal.h>
#ifdef __QNX__
#include <sched.h>
#endif
#ifdef ACCENT_HOST_TEST
#define sync() ((void)0)   /* the PC test's Windows has none */
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

enum { LOOK_MAX_LOOKS = 128, LOOK_MAX_FILES = 12, LOOK_MAX_NEED = 4, LOOK_MAX_APPS = 64, LOOK_INDEX_MAX = 512 * 1024,
       LOOK_BLOCK = 65536, LOOK_ZIP_LIMIT = 1000000, LOOK_DISK_WAIT_S = 20, LOOK_PATH = 800 };
#define LOOK_MARGIN (2.0 * 1048576.0)   /* left free on the flash, as the theme tool */

typedef struct { const char *sha, *name; long size; } lfile;
typedef struct { const char *id, *shown; lfile f[LOOK_MAX_FILES]; int nf; } look;
static look g_looks[LOOK_MAX_LOOKS];
static lfile g_need[LOOK_MAX_NEED];
static int g_nlooks, g_nneed;
static char* g_index;                              /* the app's index; g_looks and g_need point into it */
static char g_tmp[LOOK_MAX_FILES][LOOK_PATH];      /* the temporary files of this run, "" when none */
static unsigned char g_block[LOOK_BLOCK];
static char kApps[400], kNotes[400], kMount[400], kLooks[400];

/* ---------- the hard disk may be asleep: one bounded wait, never a loop ---------- */
static void drop_temps(void) {
    int i;
    for (i = 0; i < LOOK_MAX_FILES; ++i) if (g_tmp[i][0]) { unlink(g_tmp[i]); g_tmp[i][0] = 0; }
}
#ifdef _WIN32
#define disk_wait(s) ((void)0)
#else
static void disk_late(int sig) { (void)sig; drop_temps(); _exit(52); }   /* nothing in use has been touched yet */
#define disk_wait(s) alarm(s)   /* set again before each read of the disk; 0 before anything in use is replaced */
#endif

/* ---------- sha256 of a stream (sha256.h has only the whole-buffer one; kept here so the other tools' builds stay as tested) ---------- */
static void sha_start(acc_sha* s) {
    static const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, init, sizeof init);
    s->len = 0;
    s->n = 0;
}
static void sha_add(acc_sha* s, const unsigned char* p, long n) {
    long i = 0;
    s->len += (uint64_t)n * 8;
    if (s->n) {
        while (i < n && s->n < 64) s->buf[s->n++] = p[i++];
        if (s->n < 64) return;
        acc_sha_block(s, s->buf);
        s->n = 0;
    }
    for (; i + 64 <= n; i += 64) acc_sha_block(s, p + i);
    while (i < n) s->buf[s->n++] = p[i++];
}
static void sha_hex(acc_sha* s, char* hex) {
    static const char d[] = "0123456789abcdef";
    unsigned char pad[128];
    const unsigned k = s->n + 9 <= 64 ? 64 : 128;
    int i;
    memset(pad, 0, sizeof pad);
    memcpy(pad, s->buf, s->n);
    pad[s->n] = 0x80;
    for (i = 0; i < 8; ++i) pad[k - 1 - i] = (unsigned char)(s->len >> (8 * i));
    acc_sha_block(s, pad);
    if (k == 128) acc_sha_block(s, pad + 64);
    for (i = 0; i < 32; ++i) {
        const unsigned char byte = (unsigned char)(s->h[i / 4] >> (24 - 8 * (i % 4)));
        hex[2 * i] = d[byte >> 4];
        hex[2 * i + 1] = d[byte & 15];
    }
    hex[64] = 0;
}

/* ---------- files ---------- */
enum { K_NONE, K_FILE, K_DIR, K_LINK, K_OTHER, K_ERROR };
/* What is at the path, never following a link there (the installer refuses linked app folders the same way). */
static int kind(const char* path, struct stat* st) {
    struct stat own;
    if (!st) st = &own;
#ifdef ACCENT_HOST_TEST
    { const char* l = getenv("LOOK_TEST_LINK"); if (l && !strcmp(l, path)) return K_LINK; }
#endif
#ifdef _WIN32
    if (stat(path, st) != 0) return errno == ENOENT ? K_NONE : K_ERROR;   /* the PC test's Windows has no lstat */
#else
    if (lstat(path, st) != 0) return errno == ENOENT || errno == ENOTDIR ? K_NONE : K_ERROR;
    if (S_ISLNK(st->st_mode)) return K_LINK;
#endif
    return S_ISREG(st->st_mode) ? K_FILE : S_ISDIR(st->st_mode) ? K_DIR : K_OTHER;
}

static long read_some(int fd, unsigned char* buf, long cap) {
    for (;;) {
        const ssize_t n = read(fd, buf, (size_t)cap);
        if (n >= 0 || errno != EINTR) return (long)n;
    }
}

/* The file's sha256 and length, read in blocks. 0, or -1. */
static int hash_file(const char* path, char* hex, long* size) {
    acc_sha s;
    long n, total = 0;
    const int fd = open(path, O_RDONLY | ACC_O_BINARY | O_NOFOLLOW);
    if (fd < 0) return -1;
    sha_start(&s);
    for (;;) {
        disk_wait(LOOK_DISK_WAIT_S);
        n = read_some(fd, g_block, LOOK_BLOCK);
        if (n <= 0) break;
        sha_add(&s, g_block, n);
        total += n;
    }
    close(fd);
    if (n < 0) return -1;
    sha_hex(&s, hex);
    *size = total;
    return 0;
}
/* 1 when the path is a plain file with exactly these bytes (size -1: any length, the hash decides). */
static int is_file(const char* path, const lfile* f) {
    char hex[65];
    struct stat st;
    long n = 0;
    return kind(path, &st) == K_FILE && (f->size < 0 || (long)st.st_size == f->size) && hash_file(path, hex, &n) == 0 &&
           (f->size < 0 || n == f->size) && strcmp(hex, f->sha) == 0;
}

/* ---------- the indexes ---------- */
/* An app or look name: letters, digits, _ and - (never a path). */
static int is_id(const char* s, size_t max) {
    size_t i;
    for (i = 0; s[i]; ++i) if (!isalnum((unsigned char)s[i]) && s[i] != '_' && s[i] != '-') return 0;
    return i > 0 && i <= max && s[0] != '-';
}
static int is_name(const char* s) {
    size_t i;
    for (i = 0; s[i]; ++i) if (!isalnum((unsigned char)s[i]) && s[i] != '_' && s[i] != '-' && s[i] != '.') return 0;
    return i > 0 && i <= 64 && s[0] != '.' && !strstr(s, "..");
}
static int is_sha(const char* s) { return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64; }
static int ends(const char* s, const char* tail) {
    const size_t a = strlen(s), b = strlen(tail);
    return a >= b && strcmp(s + a - b, tail) == 0;
}
/* The next word of the line (0 at its end); *s moves past it. */
static char* word(char** s) {
    char* w = *s;
    if (!*w) return 0;
    *s += strcspn(w, " ");
    if (**s) *(*s)++ = 0;
    return w;
}
/* The next line of the text, cut out of it (0 at the end). */
static char* line(char** s) {
    char* l = *s;
    size_t n;
    if (!*l) return 0;
    n = strcspn(l, "\n");
    *s += l[n] ? n + 1 : n;
    l[n] = 0;
    if (n && l[n - 1] == '\r') l[n - 1] = 0;
    return l;
}

/* 0 the hard disk and the looks folder are there, or 50, 51, 52. */
static int disk_state(void) {
    int k;
#ifdef ACCENT_HOST_TEST
    if (getenv("LOOK_TEST_DISK_NOT_READY")) return 52;
#endif
    disk_wait(LOOK_DISK_WAIT_S);
    k = kind(kMount, 0);
    if (k != K_DIR) return k == K_ERROR ? 52 : 50;
    k = kind(kLooks, 0);
    return k == K_DIR ? 0 : k == K_ERROR ? 52 : 51;
}
/* An index file, whole, with a 0 after it (malloc'd). 0 and *why = 51 not there, 52 not readable, 53 not an index. */
static char* load_text(const char* path, int* why) {
    struct stat st;
    long n = 0;
    char* text;
    const int k = kind(path, &st);
    disk_wait(LOOK_DISK_WAIT_S);
    *why = k == K_NONE ? 51 : k == K_ERROR ? 52 : 53;
    if (k != K_FILE || st.st_size <= 0 || st.st_size > LOOK_INDEX_MAX) return 0;
    text = (char*)read_alloc(path, &n);   /* one byte more than the file */
    if (!text) { *why = 52; return 0; }
    text[n] = 0;
    if ((long)strlen(text) != n) { free(text); *why = 53; return 0; }
    return text;
}

/* The app's index into g_looks and g_need. 0, or 50, 51, 52, 53, 64 (nothing stored for this app). */
static int load_app(const char* app) {
    char path[LOOK_PATH], prefix[40];
    char *s, *l, *w, *end;
    look* L = 0;
    int why = disk_state(), i, j, standard = 0;
    free(g_index);
    g_index = 0;
    g_nlooks = g_nneed = 0;
    if (why) return why;
    snprintf(path, sizeof path, "%s/%s/index.txt", kLooks, app);
    snprintf(prefix, sizeof prefix, "%s_", app);
    s = g_index = load_text(path, &why);
    if (!s) return why == 51 ? 64 : why;
    if (!(l = line(&s)) || strcmp(l, "ID6LOOK 1") != 0) return 53;
    if (!(l = line(&s)) || strncmp(l, "app ", 4) != 0 || strcmp(l + 4, app) != 0) return 53;
    while ((l = line(&s)) != 0) {
        if (!*l) continue;
        w = word(&l);
        if (!strcmp(w, "need") && !L) {
            lfile* f = &g_need[g_nneed];
            if (g_nneed == LOOK_MAX_NEED || !(f->sha = word(&l)) || !is_sha(f->sha) || !is_name(l)) return 53;
            f->name = l;
            f->size = -1;
            ++g_nneed;
        } else if (!strcmp(w, "look")) {
            if (g_nlooks == LOOK_MAX_LOOKS || (L && !L->nf)) return 53;
            L = &g_looks[g_nlooks];
            L->nf = 0;
            if (!(L->id = word(&l)) || !is_id(L->id, 32)) return 53;
            L->shown = *l ? l : L->id;
            for (i = 0; i < g_nlooks; ++i) if (!strcmp(g_looks[i].id, L->id)) return 53;
            if (!strcmp(L->id, "Current")) standard = 1;
            ++g_nlooks;
        } else if (!strcmp(w, "file") && L) {
            lfile* f = &L->f[L->nf];
            if (L->nf == LOOK_MAX_FILES || !(f->sha = word(&l)) || !is_sha(f->sha) || !(w = word(&l))) return 53;
            f->size = strtol(w, &end, 10);
            f->name = l;
            if (*end || !isdigit((unsigned char)w[0]) || f->size <= 0 || f->size > ACC_APP_MAX_FILE || !is_name(l)) return 53;
            /* only this app's screen packs and its pictures zip; iDrive shows nothing from a zip of 1,000,000 bytes */
            if (strncmp(l, prefix, strlen(prefix)) != 0) return 53;
            if (!ends(l, "_screen.pak") && !(ends(l, "_ALL_Images.zip") && f->size < LOOK_ZIP_LIMIT)) return 53;
            for (j = 0; j < L->nf; ++j) if (!strcmp(L->f[j].name, l)) return 53;
            ++L->nf;
        } else return 53;
    }
    /* every app can go back to its standard look; a look with fewer files would leave another look's behind */
    if (!standard || !g_looks[g_nlooks - 1].nf) return 53;
    for (i = 1; i < g_nlooks; ++i) {
        if (g_looks[i].nf != g_looks[0].nf) return 53;
        for (j = 0; j < g_looks[0].nf; ++j) if (strcmp(g_looks[i].f[j].name, g_looks[0].f[j].name) != 0) return 53;
    }
    return 0;
}

/* The apps with stored looks, in display order: names into the text (malloc'd, *text). The count, or minus 50..53. */
static int load_apps(char** text, const char** apps) {
    char path[LOOK_PATH];
    char *s, *l;
    int why = disk_state(), n = 0;
    *text = 0;
    if (why) return -why;
    snprintf(path, sizeof path, "%s/index.txt", kLooks);
    s = *text = load_text(path, &why);
    if (!s) return -why;
    if (!(l = line(&s)) || strcmp(l, "ID6LOOKS 1") != 0) return -53;
    while ((l = line(&s)) != 0) {
        if (!*l) continue;
        if (n == LOOK_MAX_APPS || strncmp(l, "app ", 4) != 0 || !is_id(l + 4, 24)) return -53;
        apps[n++] = l + 4;
    }
    return n;
}

/* ---------- the notes ---------- */
static void note_path(char* path, const char* app, const char* which) { snprintf(path, LOOK_PATH, "%s/%s.%s", kNotes, app, which); }
/* The look a note names, "" when there is none. */
static void note_read(const char* app, const char* which, char* id) {
    char path[LOOK_PATH];
    unsigned char buf[41];
    long n;
    note_path(path, app, which);
    n = kind(path, 0) == K_FILE ? read_file(path, buf, 40) : -1;
    id[0] = 0;
    if (n <= 0) return;
    buf[n] = 0;
    buf[strcspn((char*)buf, "\r\n")] = 0;
    if (is_id((char*)buf, 32)) strcpy(id, (char*)buf);
}
static int note_write(const char* app, const char* which, const char* id) {
    char path[LOOK_PATH], text[40];
#ifdef ACCENT_HOST_TEST
    { const char* f = getenv("LOOK_TEST_FAIL_NOTE"); if (f && !strcmp(f, !strcmp(which, "look") ? "marker" : which)) return -1; }
#endif
    note_path(path, app, which);
    if (kind(path, 0) == K_LINK || kind(kNotes, 0) == K_LINK) return -1;
    mkdir(kNotes, 0755);
    snprintf(text, sizeof text, "%s\n", id);
    return replace_file(path, (const unsigned char*)text, (long)strlen(text), 0);
}

/* ---------- --set ---------- */
/* The app's folder is a real one and holds the files the stored looks were built for. 0, 56, 57 or 64. */
static int app_fits(const char* dir) {
    char path[LOOK_PATH];
    int i, k = kind(dir, 0);
    if (k != K_DIR) return k == K_LINK ? 57 : 64;
    for (i = 0; i < g_nneed; ++i) {
        snprintf(path, sizeof path, "%s/%s", dir, g_need[i].name);
        k = kind(path, 0);
        if (k == K_LINK) return 57;
        if (!is_file(path, &g_need[i])) { fprintf(stderr, "%s is not the file the stored looks were made for\n", path); return 56; }
    }
    return 0;
}

static int flash_room(const char* dir, double need) {
#ifdef ACCENT_HOST_TEST
    const char* f = getenv("LOOK_TEST_FLASH_FREE");
    (void)dir;
    return !f || atof(f) >= need;
#else
    struct statvfs s;
    return statvfs(dir, &s) != 0 || (double)s.f_bavail * (double)s.f_frsize >= need;   /* not known: the write says so */
#endif
}

/* The stored file to tmp (a new file beside dst, dst's owner and rights), checked as read and read back. 0, 36, 55, 58, 59. */
static int copy_checked(const char* src, const char* tmp, const char* dst, const lfile* f, int no) {
    acc_sha s;
    struct stat st;
    char hex[65];
    long n = 0, total = 0, back = 0, done;
    int in, out, result = 0;
#ifdef ACCENT_HOST_TEST
    const char *fw = getenv("LOOK_TEST_FAIL_WRITE"), *fb = getenv("LOOK_TEST_BAD_READBACK");
#endif
    (void)no;
    (void)dst;
    if (kind(src, &st) != K_FILE || (long)st.st_size != f->size) { fprintf(stderr, "%s: missing or not %ld bytes\n", src, f->size); return 55; }
    in = open(src, O_RDONLY | ACC_O_BINARY | O_NOFOLLOW);
    if (in < 0) { fprintf(stderr, "%s: %s\n", src, strerror(errno)); return 55; }
    out = open(tmp, O_WRONLY | O_CREAT | O_EXCL | ACC_O_BINARY | O_NOFOLLOW, 0644);
    if (out < 0) { fprintf(stderr, "%s: %s\n", tmp, strerror(errno)); close(in); return errno == ENOSPC ? 36 : 58; }
#ifndef ACCENT_HOST_TEST
    if (stat(dst, &st) != 0 || fchown(out, st.st_uid, st.st_gid) != 0 || fchmod(out, st.st_mode & 07777) != 0) result = 58;
#endif
    sha_start(&s);
    while (!result) {
        disk_wait(LOOK_DISK_WAIT_S);
        n = read_some(in, g_block, LOOK_BLOCK);
        if (n <= 0) break;
        sha_add(&s, g_block, n);
        total += n;
        if (total > f->size) break;
        for (done = 0; done < n && !result;) {
            ssize_t w = write(out, g_block + done, (size_t)(n - done));
#ifdef ACCENT_HOST_TEST
            if (fw && atoi(fw) == no) { w = -1; errno = getenv("LOOK_TEST_ENOSPC") ? ENOSPC : EIO; }
#endif
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) { result = w == 0 || errno == ENOSPC ? 36 : 58; fprintf(stderr, "%s: write failed (%s)\n", tmp, w ? strerror(errno) : "no room"); }
            else done += w;
        }
    }
    close(in);
    if (!result && fsync(out) != 0) { result = errno == ENOSPC ? 36 : 58; fprintf(stderr, "%s: %s\n", tmp, strerror(errno)); }
    if (close(out) != 0 && !result) result = 58;
    if (result) return result;
    sha_hex(&s, hex);
    if (n < 0 || total != f->size || strcmp(hex, f->sha) != 0) { fprintf(stderr, "%s: damaged\n", src); return 55; }
#ifdef ACCENT_HOST_TEST
    if (fb && atoi(fb) == no) { FILE* h = fopen(tmp, "r+b"); if (h) { fputc(g_block[0] ^ 0x5a, h); fclose(h); } }
#endif
    if (hash_file(tmp, hex, &back) != 0 || back != f->size || strcmp(hex, f->sha) != 0) { fprintf(stderr, "%s: did not read back\n", tmp); return 59; }
    return 0;
}

static int set_look(const char* app, const char* want) {
    char dir[LOOK_PATH], dst[LOOK_PATH], src[LOOK_PATH], use[40], pending[40];
    const look* L = 0;
    int i, j, k, n = 0, todo[LOOK_MAX_FILES], result = load_app(app);
    double need = LOOK_MARGIN;
    if (result) return result;
    snprintf(dir, sizeof dir, "%s/%s", kApps, app);
    if ((result = app_fits(dir)) != 0) return result;
    for (i = 0; i < g_nlooks; ++i) if (!strcmp(g_looks[i].id, want)) L = &g_looks[i];
    if (!L) return 54;
    for (i = 0; i < L->nf; ++i) {
        snprintf(dst, sizeof dst, "%s/%s", dir, L->f[i].name);
        k = kind(dst, 0);
        if (k == K_LINK) return 57;
        if (k != K_FILE) { fprintf(stderr, "%s: the app has no such file\n", dst); return 56; }   /* never a file the app did not have */
        if (!is_file(dst, &L->f[i])) { todo[n++] = i; need += (double)L->f[i].size; }
    }
    note_read(app, "look", use);
    note_read(app, "pending", pending);
    if (n && !flash_room(dir, need)) return 36;
    for (j = 0; j < n && !result; ++j) {
        const lfile* f = &L->f[todo[j]];
        snprintf(dst, sizeof dst, "%s/%s", dir, f->name);
        snprintf(src, sizeof src, "%s/%s/%s/%s", kLooks, app, want, f->name);
        snprintf(g_tmp[j], LOOK_PATH, "%s.look-new", dst);
        unlink(g_tmp[j]);   /* a power cut's leftover; O_EXCL below never writes through anything still there */
        result = copy_checked(src, g_tmp[j], dst, f, j + 1);
    }
    disk_wait(0);   /* the hard disk is not read from here on */
    if (!result && n && note_write(app, "pending", want) != 0) result = 60;
    if (result) { drop_temps(); return result; }
    if (!n && !strcmp(use, want) && !pending[0]) return 4;
    for (j = 0; j < n; ++j) {
        snprintf(dst, sizeof dst, "%s/%s", dir, L->f[todo[j]].name);
#ifdef ACCENT_HOST_TEST
        { const char* f = getenv("LOOK_TEST_FAIL_RENAME"); if (f && atoi(f) == j + 1) break; }
#endif
        if (rename(g_tmp[j], dst) != 0) { fprintf(stderr, "%s: rename failed (%s)\n", dst, strerror(errno)); break; }
        g_tmp[j][0] = 0;
    }
    if (j < n) {
        fprintf(stderr, "%s: the change to %s stopped part way; every file is whole; run it again to finish\n", app, want);
        for (k = 0; k < n; ++k) fprintf(stderr, "%s: %s\n", k < j ? "new" : "old", L->f[todo[k]].name);
        drop_temps();
        sync();
        return 61;
    }
    sync();
    if (note_write(app, "look", want) != 0) { note_write(app, "pending", want); return 62; }
    note_path(dst, app, "pending");
    remove(dst);
    return 0;
}

/* ---------- --list, --status, --verify ---------- */
/* 1 when the app is installed (a real folder) and its index is a good one. */
static int app_listed(const char* app) {
    char dir[LOOK_PATH];
    snprintf(dir, sizeof dir, "%s/%s", kApps, app);
    return kind(dir, 0) == K_DIR && load_app(app) == 0;
}

static int list_apps(int status) {
    const char* apps[LOOK_MAX_APPS];
    char use[40], pending[40];
    char* text;
    int i, j, shown = 0, n = load_apps(&text, apps);
    if (status) {
        for (i = 0; i < n; ++i) shown += app_listed(apps[i]);
        printf("disk=%s apps=%d\n", n == -50 ? "no" : n == -52 ? "notready" : "yes", shown);
        return 0;
    }
    if (n < 0) return -n;
    for (i = 0; i < n; ++i) {
        if (!app_listed(apps[i])) continue;
        note_read(apps[i], "look", use);
        note_read(apps[i], "pending", pending);
        printf("app %s %s %s", apps[i], use[0] ? use : "?", pending[0] ? pending : "-");
        /* the name the page shows (app_listed left this app's index loaded); a look no longer stored: its id */
        for (j = 0; j < g_nlooks && strcmp(g_looks[j].id, use) != 0; ++j) {}
        if (use[0]) printf(" %s", j < g_nlooks ? g_looks[j].shown : use);
        printf("\n");
    }
    return 0;
}

/* The app's looks whose files are all on the disk at their length (their bytes are checked by --verify and --set). */
static int list_looks(const char* app) {
    char path[LOOK_PATH], use[40];
    struct stat st;
    int i, j, result = load_app(app);
    if (result) return result;
    snprintf(path, sizeof path, "%s/%s", kApps, app);
    if ((result = app_fits(path)) != 0) return result;
    note_read(app, "look", use);
    for (i = 0; i < g_nlooks; ++i) {
        const look* L = &g_looks[i];
        for (j = 0; j < L->nf; ++j) {
            snprintf(path, sizeof path, "%s/%s/%s/%s", kLooks, app, L->id, L->f[j].name);
            disk_wait(LOOK_DISK_WAIT_S);
            if (kind(path, &st) != K_FILE || (long)st.st_size != L->f[j].size) break;
        }
        if (j == L->nf) printf("look %s %s %s\n", L->id, !strcmp(L->id, use) ? "*" : "-", L->shown);
    }
    return 0;
}

static int verify(void) {
    const char* apps[LOOK_MAX_APPS];
    char path[LOOK_PATH];
    char* text;
    int a, i, j, result = 0, good = 0, n = load_apps(&text, apps);
    if (n < 0) return -n;
#ifdef __QNX__
    setprio(0, 5);   /* up to 900 MB read and hashed while iDrive runs (tHMI_App is 10): it and the disk work for it go first */
#endif
    for (a = 0; a < n; ++a) {
        const int bad = load_app(apps[a]);
        if (bad == 52) return 52;
        if (bad) { printf("bad %s/index.txt\n", apps[a]); result = 53; continue; }
        for (i = 0; i < g_nlooks; ++i) for (j = 0; j < g_looks[i].nf; ++j) {
            snprintf(path, sizeof path, "%s/%s/%s/%s", kLooks, apps[a], g_looks[i].id, g_looks[i].f[j].name);
            if (is_file(path, &g_looks[i].f[j])) ++good;
            else { printf("bad %s/%s/%s\n", apps[a], g_looks[i].id, g_looks[i].f[j].name); if (!result) result = 55; }
        }
    }
    if (!result) printf("ok %d\n", good);
    return result;
}

int main(int argc, char** argv) {
    int result;
    (void)run_mount; (void)partition_read_only; (void)file_is; (void)sha_is;   /* system_file.h's, not needed here */
    snprintf(kApps, sizeof kApps, "%s", "/var/opt/hmi/data/ID5/Plugins");
    snprintf(kNotes, sizeof kNotes, "%s", "/var/opt/hmi/data/ID5/MTools-look");
    snprintf(kMount, sizeof kMount, "%s", "/mnt/data");
#ifdef ACCENT_HOST_TEST
    {
        const char* root = getenv("LOOK_TEST_ROOT");
        if (!root || strlen(root) > 300) return 2;
        snprintf(kApps, sizeof kApps, "%s/Plugins", root);
        snprintf(kNotes, sizeof kNotes, "%s/MTools-look", root);
        snprintf(kMount, sizeof kMount, "%s/data", root);
    }
#endif
    snprintf(kLooks, sizeof kLooks, "%s/ID6Looks", kMount);
#ifndef _WIN32
    signal(SIGALRM, disk_late);
#endif
    if (argc == 2 && !strcmp(argv[1], "--list")) result = list_apps(0);
    else if (argc == 2 && !strcmp(argv[1], "--status")) result = list_apps(1);
    else if (argc == 2 && !strcmp(argv[1], "--verify")) result = verify();
    else if (argc == 3 && !strcmp(argv[1], "--list") && is_id(argv[2], 24)) result = list_looks(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "--set") && is_id(argv[2], 24) && is_id(argv[3], 32)) result = set_look(argv[2], argv[3]);
    else return 2;
    disk_wait(0);
    fflush(stdout);
    return result;
}
