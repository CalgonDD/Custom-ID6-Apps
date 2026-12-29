/* screen_pack.h: the full-screen picture pack (tools/make_screen_pack.py) and the compositor that draws an app's
 * page from it (2026-11-26). Plain C, no allocation per frame, host-tested (tests/test_screen_pack.c).
 *
 * A pack is the app's iDrive page 100 as data: its image components in drawing order (model, box), each model's
 * layout default, and every picture the models can show, already premultiplied and cut to the parts that are not
 * fully transparent. The full-screen program composes the same page the iDrive page shows, so the look is the
 * approved design pixel for pixel; only the numbers it is given can be finer.
 *
 * File layout: every field is a little-endian uint32, so nothing is ever read from an unaligned address (an
 * unaligned NEON load is what crashed the PSP core on this head unit, 2026-11-21).
 *   magic "MSP1", version 1, background 0xAARRGGBB, component count, model count, image count
 *   components: model, x, y, w, h                       (x, y as int32)
 *   models:     model, default image id
 *   images:     id, ox, oy, cw, ch, then ch rows of: span count, then per span: skip, count, count pixels
 *               (pixels premultiplied 0xAARRGGBB - the colour order confirmed on the car, 2026-11-18)
 *   optional index (tools/pack_index.py, 2026-12-13), after everything above: per image id, ox, oy, cw, ch, word
 *               offset, length in words; then tail word, content words, image count, "MSPI". With it sp_load reads
 *               only the header, the sections after the images and the layout defaults' pictures; every other
 *               picture is read when first drawn or by sp_prefetch. Reading MTools' whole 10 MB pack first held
 *               its full screen back ~0.6 s (car trace 2026-12-10, launch -> begin 670 ms).
 *   compressed picture (2026-12-19: the apps filled the car's disk; tools/pack_index.py): id, ox, oy, cw,
 *               ch | SP_DEFLATED, row words, zlib bytes, then the zlib stream of the rows padded to whole words. It is
 *               inflated once, when first drawn, into its own malloc'd (aligned) buffer. The index entry gives the
 *               plain ch. Pictures MTools' accent tool recolours stay plain (it changes them in place).
 */
#ifndef SCREEN_PACK_H
#define SCREEN_PACK_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <zlib.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif
#define SP_MAGIC 0x3150534Du   /* "MSP1" */
#define SP_INDEX_MAGIC 0x4950534Du   /* "MSPI" */
#define SP_MAX_MODEL 256u
#define SP_DEFLATED 0x80000000u   /* in a picture record's ch: its rows are a zlib stream */

typedef struct { uint32_t model; int x, y, w, h; } sp_comp;
typedef struct {
    uint32_t id; int ox, oy, cw, ch; const uint32_t *rows;
    size_t at, len;   /* indexed pack: the record's place in words */
    int state;        /* 1 ready, 0 not read yet (indexed pack), -1 broken */
    uint32_t *owned;  /* a compressed picture's inflated rows (freed with the pack) */
} sp_image;
typedef struct {
    uint32_t *words;           /* the whole file (owned) */
    uint32_t background;
    sp_comp *comps;
    unsigned ncomp;
    uint32_t defaults[SP_MAX_MODEL];   /* 0 = model not in the pack */
    sp_image *images;          /* sorted by id */
    unsigned nimages;
    uint32_t version;          /* 1, or 2: more sections follow the images (src/dash_view.h reads them) */
    size_t tail;               /* version 2: the word where those sections start */
    size_t nwords;             /* the whole pack without its index, in words */
    int fd;                    /* indexed pack: open while pictures are still unread, else -1 */
    size_t read_words;         /* words read so far (traced) */
    unsigned next;             /* sp_prefetch: the next image to look at */
} sp_pack;

static void sp_free(sp_pack *p) {
    unsigned i;
    if (p->fd > 0) close(p->fd);   /* > 0: a never-loaded (zeroed) pack has fd 0 */
    for (i = 0; p->images && i < p->nimages; ++i) free(p->images[i].owned);
    free(p->words);
    free(p->comps);
    free(p->images);
    memset(p, 0, sizeof *p);
    p->fd = -1;
}

/* Walks ch rows of spans from words[*at], each inside a cw-wide box and inside words[0..n). 0 = fine. */
static int sp_rows(const uint32_t *words, size_t n, size_t *at, int cw, int ch) {
    int r;
    for (r = 0; r < ch; ++r) {
        uint32_t spans, s;
        if (*at >= n) return -8;
        spans = words[(*at)++];
        for (s = 0; s < spans; ++s) {
            uint32_t count;
            if (*at + 2 > n) return -8;
            count = words[*at + 1];
            if (words[*at] > (uint32_t)cw || count > (uint32_t)cw || *at + 2 + count > n) return -9;
            *at += 2 + count;
        }
    }
    return 0;
}

/* Header, components and models from words[0..n); *at = the first word after them. 0 = fine. */
static int sp_head(sp_pack *p, const uint32_t *words, size_t n, size_t *at) {
    size_t i;
    unsigned nmodels;
    *at = 6;
    if (n < 6 || words[0] != SP_MAGIC || (words[1] != 1u && words[1] != 2u)) return -1;
    p->version = words[1];
    p->background = words[2];
    p->ncomp = words[3];
    nmodels = words[4];
    p->nimages = words[5];
    if (p->ncomp > 512u || nmodels > SP_MAX_MODEL || p->nimages > 4096u) return -2;
    p->comps = (sp_comp *)calloc(p->ncomp ? p->ncomp : 1u, sizeof *p->comps);
    p->images = (sp_image *)calloc(p->nimages ? p->nimages : 1u, sizeof *p->images);
    if (!p->comps || !p->images) return -3;
    for (i = 0; i < p->ncomp; ++i, *at += 5) {
        if (*at + 5 > n || words[*at] >= SP_MAX_MODEL) return -4;
        p->comps[i].model = words[*at];
        p->comps[i].x = (int32_t)words[*at + 1];
        p->comps[i].y = (int32_t)words[*at + 2];
        p->comps[i].w = (int)words[*at + 3];
        p->comps[i].h = (int)words[*at + 4];
    }
    for (i = 0; i < nmodels; ++i, *at += 2) {
        if (*at + 2 > n || words[*at] >= SP_MAX_MODEL) return -5;
        p->defaults[words[*at]] = words[*at + 1];
    }
    return 0;
}

/* A compressed picture's rows: words[*at] = row words, zlib bytes, then the stream. Inflates into im->owned and
 * checks the rows; *at = the first word after the record. 0 = fine. */
static int sp_inflate(sp_image *im, const uint32_t *words, size_t n, size_t *at) {
    uint32_t raw, zbytes;
    size_t zwords, got;
    uLongf out;
    if (*at + 2 > n) return -15;
    raw = words[*at];
    zbytes = words[*at + 1];
    zwords = (zbytes + 3u) / 4u;
    if (raw == 0 || raw > 4096u * 4097u || *at + 2 + zwords > n) return -15;
    im->owned = (uint32_t *)malloc((size_t)raw * 4u);
    if (!im->owned) return -3;
    out = (uLongf)raw * 4u;
    got = 0;
    if (uncompress((Bytef *)im->owned, &out, (const Bytef *)(words + *at + 2), zbytes) != Z_OK || out != raw * 4u ||
        sp_rows(im->owned, raw, &got, im->cw, im->ch) != 0 || got != raw) {
        free(im->owned);
        im->owned = 0;
        return -16;
    }
    im->rows = im->owned;
    *at += 2 + zwords;
    return 0;
}

static int sp_image_cmp(const void *a, const void *b) {
    uint32_t x = ((const sp_image *)a)->id, y = ((const sp_image *)b)->id;
    return x < y ? -1 : x > y;
}

/* Takes ownership of words[0..n). Returns 0, or a negative code naming what is wrong (the pack is then empty). */
static int sp_parse(sp_pack *p, uint32_t *words, size_t n) {
    size_t at, i;
    int rc;
    p->words = words;
    p->fd = -1;
    if ((rc = sp_head(p, words, n, &at)) != 0) { sp_free(p); return rc; }
    for (i = 0; i < p->nimages; ++i) {
        sp_image *im = &p->images[i];
        if (at + 5 > n) { sp_free(p); return -6; }
        im->id = words[at];
        im->ox = (int32_t)words[at + 1];
        im->oy = (int32_t)words[at + 2];
        im->cw = (int)words[at + 3];
        im->ch = (int)(words[at + 4] & ~SP_DEFLATED);
        at += 5;
        if (im->cw < 0 || im->ch < 0 || im->cw > 4096 || im->ch > 4096) { sp_free(p); return -7; }
        im->rows = words + at;
        im->state = 1;
        rc = (words[at - 1] & SP_DEFLATED) ? sp_inflate(im, words, n, &at) : sp_rows(words, n, &at, im->cw, im->ch);
        if (rc != 0) { sp_free(p); return rc; }
    }
    if (p->version == 1u && at != n) { sp_free(p); return -10; }
    p->tail = at;
    p->nwords = n;
    p->read_words = n;
    qsort(p->images, p->nimages, sizeof *p->images, sp_image_cmp);
    return 0;
}

static int sp_read(int fd, uint32_t *dst, size_t at, size_t words) {
    size_t done = 0;
    if (lseek(fd, (off_t)(at * 4u), SEEK_SET) < 0) return -1;
    while (done < words * 4u) {
        ssize_t got = read(fd, (char *)dst + done, words * 4u - done);
        if (got <= 0) return -1;
        done += (size_t)got;
    }
    return 0;
}

/* Reads one picture of an indexed pack and checks it against its index entry. 1 = ready. */
static int sp_ready(const sp_pack *cp, sp_image *im) {
    sp_pack *p = (sp_pack *)cp;   /* sp_find takes a const pack; only the lazily read pictures change */
    size_t at = 5;
    const uint32_t *w = p->words + im->at;
    if (im->state) return im->state > 0;
    im->state = -1;
    if (p->fd < 0 || sp_read(p->fd, p->words + im->at, im->at, im->len) != 0) return 0;
    p->read_words += im->len;
    if (w[0] != im->id || w[1] != (uint32_t)im->ox || w[2] != (uint32_t)im->oy || w[3] != (uint32_t)im->cw ||
        (w[4] & ~SP_DEFLATED) != (uint32_t)im->ch)
        return 0;
    im->rows = w + 5;
    if ((w[4] & SP_DEFLATED) ? sp_inflate(im, w, im->len, &at) != 0
                             : sp_rows(w, im->len, &at, im->cw, im->ch) != 0)
        return 0;
    if (at != im->len) {
        free(im->owned);
        im->owned = 0;
        return 0;
    }
    im->state = 1;
    return 1;
}

static const sp_image *sp_find(const sp_pack *p, uint32_t id) {
    unsigned lo = 0, hi = p->nimages;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2u;
        if (p->images[mid].id < id) lo = mid + 1u;
        else hi = mid;
    }
    if (lo >= p->nimages || p->images[lo].id != id) return 0;
    return sp_ready(p, &p->images[lo]) ? &p->images[lo] : 0;
}

/* An indexed pack (0), or 1 = no index (read it whole), or a negative code. */
static int sp_load_indexed(sp_pack *p, int fd, size_t size) {
    uint32_t foot[4], *index;
    size_t n, ni, tail, at, i, start;
    int rc;
    if (size % 4 || size < 16 * 4 || sp_read(fd, foot, size / 4 - 4, 4) != 0) return 1;
    if (foot[3] != SP_INDEX_MAGIC) return 1;
    tail = foot[0];
    n = foot[1];
    ni = foot[2];
    if (ni > 4096u || n < 6 || n + 7u * ni + 4u != size / 4 || tail > n) return -11;
    p->words = (uint32_t *)malloc(n * 4u);
    index = (uint32_t *)malloc((7u * ni + 1u) * 4u);
    if (!p->words || !index || sp_read(fd, index, n, 7u * ni) != 0) { free(index); return -12; }
    start = tail;
    for (i = 0; i < ni; ++i) if (index[7 * i + 5] < start) start = index[7 * i + 5];
    if (start < 6 || sp_read(fd, p->words, 0, start) != 0 || sp_read(fd, p->words + tail, tail, n - tail) != 0 ||
        (rc = sp_head(p, p->words, start, &at)) != 0 || at != start || p->nimages != ni) {
        free(index);
        return -13;
    }
    for (i = 0; i < ni; ++i) {
        sp_image *im = &p->images[i];
        const uint32_t *e = index + 7 * i;
        im->id = e[0];
        im->ox = (int32_t)e[1];
        im->oy = (int32_t)e[2];
        im->cw = (int)e[3];
        im->ch = (int)e[4];
        im->at = e[5];
        im->len = e[6];
        if (im->cw < 0 || im->ch < 0 || im->cw > 4096 || im->ch > 4096 || im->at < start || im->len < 5 ||
            im->at + im->len > tail) {
            free(index);
            return -14;
        }
    }
    free(index);
    if (p->version == 1u && tail != n) return -10;
    p->fd = fd;
    p->tail = tail;
    p->nwords = n;
    p->read_words = start + (n - tail) + 7u * ni + 4u;
    qsort(p->images, p->nimages, sizeof *p->images, sp_image_cmp);
    for (i = 0; i < SP_MAX_MODEL; ++i)   /* the page as designed: ready before the first "show" */
        if (p->defaults[i]) (void)sp_find(p, p->defaults[i]);
    return 0;
}

static int sp_load(sp_pack *p, const char *path) {
    int fd = open(path, O_RDONLY | O_BINARY), rc;
    off_t size;
    uint32_t *words;
    memset(p, 0, sizeof *p);
    p->fd = -1;
    if (fd < 0) return -20;
    if ((size = lseek(fd, 0, SEEK_END)) <= 0 || size % 4) {
        close(fd);
        return -21;
    }
    rc = sp_load_indexed(p, fd, (size_t)size);
    if (rc == 0) return 0;
    if (rc < 0) {
        close(fd);
        sp_free(p);
        return rc;
    }
    words = (uint32_t *)malloc((size_t)size);
    if (!words || sp_read(fd, words, 0, (size_t)size / 4u) != 0) {
        free(words);
        close(fd);
        return -22;
    }
    close(fd);
    return sp_parse(p, words, (size_t)size / 4u);
}

/* Reads up to about max_words more of the pictures not read yet (none for a pack read whole). 1 = more left. */
static int sp_prefetch(sp_pack *p, size_t max_words) {
    size_t done = 0;
    while (p->fd >= 0 && p->next < p->nimages && done < max_words) {
        sp_image *im = &p->images[p->next++];
        if (!im->state) { sp_ready(p, im); done += im->len; }
    }
    if (p->fd >= 0 && p->next >= p->nimages) { close(p->fd); p->fd = -1; }
    return p->fd >= 0;
}

/* dst = src over dst, both premultiplied 0xAARRGGBB. */
static uint32_t sp_over(uint32_t src, uint32_t dst) {
    uint32_t a = src >> 24, inv = 255u - a, rb, ag;
    if (a == 255u) return src;
    rb = (dst & 0x00FF00FFu) * inv;
    ag = ((dst >> 8) & 0x00FF00FFu) * inv;
    rb = ((rb + 0x00800080u + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
    ag = (ag + 0x00800080u + ((ag >> 8) & 0x00FF00FFu)) & 0xFF00FF00u;
    return src + (rb | ag);
}

/* Draws one picture with its box's top left at (x, y), over what dst already holds; anything outside is clipped. */
static void sp_blit(const sp_image *im, int x, int y, uint32_t *dst, int stride, int w, int h) {
    const uint32_t *q = im->rows;
    int r;
    for (r = 0; r < im->ch; ++r) {
        uint32_t spans = *q++, s;
        int py = y + im->oy + r, px = x + im->ox;
        uint32_t *row = (py >= 0 && py < h) ? dst + (size_t)py * (size_t)stride : 0;
        for (s = 0; s < spans; ++s) {
            uint32_t skip = q[0], count = q[1];
            const uint32_t *src = q + 2;
            px += (int)skip;
            if (row) {
                const int end = px + (int)count > w ? w - px : (int)count;
                int i = px < 0 ? -px : 0;
                for (; i < end; ++i) row[px + i] = sp_over(src[i], row[px + i]);
            }
            px += (int)count;
            q += 2 + count;
        }
    }
}

/* Draws the page: background, then every component's current picture (image_for[model], 0 = nothing) in order.
 * dst is w x h pixels with a row stride of `stride` pixels; anything outside it is clipped. */
static void sp_compose(const sp_pack *p, const uint32_t *image_for, uint32_t *dst, int stride, int w, int h) {
    unsigned c;
    int y;
    for (y = 0; y < h; ++y) {
        uint32_t *row = dst + (size_t)y * (size_t)stride;
        int x;
        for (x = 0; x < w; ++x) row[x] = p->background;
    }
    for (c = 0; c < p->ncomp; ++c) {
        const sp_comp *k = &p->comps[c];
        const sp_image *im = image_for[k->model] ? sp_find(p, image_for[k->model]) : 0;
        if (im) sp_blit(im, k->x, k->y, dst, stride, w, h);
    }
}

#endif
