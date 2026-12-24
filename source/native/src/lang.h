/* App languages (2026-12-21, docs/superpowers/specs/2026-12-21-app-languages-design.md): tr("English") gives the
 * text in the language the installer chose, or the English itself when there is no translation.
 *
 * The installer writes ID6_DATA_ROOT/ID6-lang.bin for every language but English (English: no file):
 *   "ID6LANG1 <code>\n", then pairs of NUL-terminated UTF-8 strings (English, translation), sorted by the English
 *   bytes (strcmp order). tools/make_lang.py writes it.
 * The file is mapped read-only once per program (shared between the apps by the system) and searched in place. A
 * translation whose % placeholders differ from its English (count, order, kind) is skipped, so a bad line can never
 * crash an app: it shows the English. A damaged or unsorted file is ignored as a whole.
 *
 * Mark texts in tables (where tr() cannot run) with N_("...") and call tr() where they are shown. */
#ifndef ID6_LANG_H
#define ID6_LANG_H

#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef ID6_DATA_ROOT
#define ID6_DATA_ROOT "/var/opt/hmi/data/ID5"
#endif
#define ID6_LANG_FILE ID6_DATA_ROOT "/ID6-lang.bin"
#define N_(english) english

enum { LANG_MAX_PAIRS = 8192, LANG_MAX_BYTES = 4 << 20 };

typedef struct { const char *en, *tr; } lang_pair;
static lang_pair *lang_pairs_;
static unsigned lang_count_;
static pthread_once_t lang_once_ = PTHREAD_ONCE_INIT;

/* The next printf conversion of s from *at ("%%" skipped): its text in spec (e.g. "%5.1f"), 0 when none is left. */
static inline int lang_next_spec(const char *s, size_t *at, char spec[16]) {
    const char *p = s + *at;
    while ((p = strchr(p, '%')) != 0) {
        size_t n = strspn(p + 1, "-+ #0123456789.*hlLqjzt");
        if (p[1] == '%') { p += 2; continue; }
        if (!p[1 + n] || n + 2 > 15) return 0;
        memcpy(spec, p, n + 2);
        spec[n + 2] = 0;
        *at = (size_t)(p - s) + n + 2;
        return 1;
    }
    return 0;
}

/* 1 when both texts have the same conversions in the same order (a bad translation must not reach printf). */
static inline int lang_same_specs(const char *en, const char *tr) {
    size_t a = 0, b = 0;
    char x[16], y[16];
    for (;;) {
        const int more_en = lang_next_spec(en, &a, x), more_tr = lang_next_spec(tr, &b, y);
        if (more_en != more_tr) return 0;
        if (!more_en) return 1;
        if (strcmp(x, y)) return 0;
    }
}

/* Reads path into the table; nothing (English everywhere) when it is missing, too big, damaged or unsorted. */
static inline void lang_load_file(const char *path) {
    struct stat st;
    const char *base, *p, *end;
    unsigned n = 0;
    lang_pair *pairs;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    if (fstat(fd, &st) != 0 || st.st_size < 10 || st.st_size > LANG_MAX_BYTES) { close(fd); return; }
    base = (const char *)mmap(0, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (base == (const char *)MAP_FAILED) return;
    end = base + st.st_size;
    if (memcmp(base, "ID6LANG1 ", 9) != 0 || end[-1] != 0 || !(p = (const char *)memchr(base, '\n', (size_t)(end - base)))) {
        munmap((void *)base, (size_t)st.st_size);
        return;
    }
    pairs = (lang_pair *)calloc(LANG_MAX_PAIRS, sizeof *pairs);
    if (!pairs) { munmap((void *)base, (size_t)st.st_size); return; }
    for (++p; p < end && n < LANG_MAX_PAIRS;) {
        const char *en = p, *tr = p + strlen(p) + 1;
        if (tr >= end) break;                        /* an English with no translation after it: damaged */
        p = tr + strlen(tr) + 1;
        if (n && strcmp(pairs[n - 1].en, en) >= 0) { n = 0; break; }   /* unsorted or doubled: the whole file is out */
        pairs[n].en = en;
        pairs[n].tr = lang_same_specs(en, tr) && *tr ? tr : en;
        ++n;
    }
    if (p != end || !n) {                             /* damaged, or more lines than the table holds */
        free(pairs);
        munmap((void *)base, (size_t)st.st_size);
        return;
    }
    lang_pairs_ = pairs;
    lang_count_ = n;
}

static inline void lang_init_(void) {
    const char *path = getenv("ID6_LANG_FILE");   /* tests and the PC builds point elsewhere */
    lang_load_file(path && *path ? path : ID6_LANG_FILE);
}

static inline const char *tr(const char *english) {
    unsigned lo = 0, hi;
    if (!english || !*english) return english;
    pthread_once(&lang_once_, lang_init_);
    hi = lang_count_;
    while (lo < hi) {
        const unsigned mid = lo + (hi - lo) / 2;
        const int c = strcmp(lang_pairs_[mid].en, english);
        if (!c) return lang_pairs_[mid].tr;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return english;
}

/* Copies src into dst (size bytes with the NUL), cut between UTF-8 letters, never inside one. */
static inline void lang_copy(char *dst, size_t size, const char *src) {
    size_t n = src ? strlen(src) : 0;
    if (!size) return;
    if (n >= size) {
        n = size - 1;
        while (n && ((unsigned char)src[n] & 0xC0) == 0x80) --n;   /* src[n] starts the letter that did not fit */
    }
    if (n) memcpy(dst, src, n);
    dst[n] = 0;
}

#endif
