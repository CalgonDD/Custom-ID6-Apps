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
 */
#ifndef SCREEN_PACK_H
#define SCREEN_PACK_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SP_MAGIC 0x3150534Du   /* "MSP1" */
#define SP_MAX_MODEL 256u

typedef struct { uint32_t model; int x, y, w, h; } sp_comp;
typedef struct { uint32_t id; int ox, oy, cw, ch; const uint32_t *rows; } sp_image;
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
    size_t nwords;             /* the whole file, in words */
} sp_pack;

static void sp_free(sp_pack *p) {
    free(p->words);
    free(p->comps);
    free(p->images);
    memset(p, 0, sizeof *p);
}

static int sp_image_cmp(const void *a, const void *b) {
    uint32_t x = ((const sp_image *)a)->id, y = ((const sp_image *)b)->id;
    return x < y ? -1 : x > y;
}

/* Takes ownership of words[0..n). Returns 0, or a negative code naming what is wrong (the pack is then empty). */
static int sp_parse(sp_pack *p, uint32_t *words, size_t n) {
    size_t at = 6, i;
    unsigned nmodels;
    memset(p, 0, sizeof *p);
    p->words = words;
    if (n < 6 || words[0] != SP_MAGIC || (words[1] != 1u && words[1] != 2u)) { sp_free(p); return -1; }
    p->version = words[1];
    p->background = words[2];
    p->ncomp = words[3];
    nmodels = words[4];
    p->nimages = words[5];
    if (p->ncomp > 512u || nmodels > SP_MAX_MODEL || p->nimages > 4096u) { sp_free(p); return -2; }
    p->comps = (sp_comp *)calloc(p->ncomp ? p->ncomp : 1u, sizeof *p->comps);
    p->images = (sp_image *)calloc(p->nimages ? p->nimages : 1u, sizeof *p->images);
    if (!p->comps || !p->images) { sp_free(p); return -3; }
    for (i = 0; i < p->ncomp; ++i, at += 5) {
        if (at + 5 > n || words[at] >= SP_MAX_MODEL) { sp_free(p); return -4; }
        p->comps[i].model = words[at];
        p->comps[i].x = (int32_t)words[at + 1];
        p->comps[i].y = (int32_t)words[at + 2];
        p->comps[i].w = (int)words[at + 3];
        p->comps[i].h = (int)words[at + 4];
    }
    for (i = 0; i < nmodels; ++i, at += 2) {
        if (at + 2 > n || words[at] >= SP_MAX_MODEL) { sp_free(p); return -5; }
        p->defaults[words[at]] = words[at + 1];
    }
    for (i = 0; i < p->nimages; ++i) {
        sp_image *im = &p->images[i];
        int r;
        if (at + 5 > n) { sp_free(p); return -6; }
        im->id = words[at];
        im->ox = (int32_t)words[at + 1];
        im->oy = (int32_t)words[at + 2];
        im->cw = (int)words[at + 3];
        im->ch = (int)words[at + 4];
        at += 5;
        if (im->cw < 0 || im->ch < 0 || im->cw > 4096 || im->ch > 4096) { sp_free(p); return -7; }
        im->rows = words + at;
        for (r = 0; r < im->ch; ++r) {          /* walk the rows once to check every count stays inside the file */
            uint32_t spans, s;
            if (at >= n) { sp_free(p); return -8; }
            spans = words[at++];
            for (s = 0; s < spans; ++s) {
                uint32_t count;
                if (at + 2 > n) { sp_free(p); return -8; }
                count = words[at + 1];
                if (words[at] > (uint32_t)im->cw || count > (uint32_t)im->cw || at + 2 + count > n) { sp_free(p); return -9; }
                at += 2 + count;
            }
        }
    }
    if (p->version == 1u && at != n) { sp_free(p); return -10; }
    p->tail = at;
    p->nwords = n;
    qsort(p->images, p->nimages, sizeof *p->images, sp_image_cmp);
    return 0;
}

static int sp_load(sp_pack *p, const char *path) {
    FILE *f = fopen(path, "rb");
    long size;
    uint32_t *words;
    memset(p, 0, sizeof *p);
    if (!f) return -20;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) <= 0 || size % 4 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -21;
    }
    words = (uint32_t *)malloc((size_t)size);
    if (!words || fread(words, 1, (size_t)size, f) != (size_t)size) {
        free(words);
        fclose(f);
        return -22;
    }
    fclose(f);
    return sp_parse(p, words, (size_t)size / 4u);
}

static const sp_image *sp_find(const sp_pack *p, uint32_t id) {
    unsigned lo = 0, hi = p->nimages;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2u;
        if (p->images[mid].id < id) lo = mid + 1u;
        else hi = mid;
    }
    return lo < p->nimages && p->images[lo].id == id ? &p->images[lo] : 0;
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
            uint32_t skip = q[0], count = q[1], i;
            const uint32_t *src = q + 2;
            px += (int)skip;
            if (row)
                for (i = 0; i < count; ++i) {
                    int px2 = px + (int)i;
                    if (px2 >= 0 && px2 < w) row[px2] = sp_over(src[i], row[px2]);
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
