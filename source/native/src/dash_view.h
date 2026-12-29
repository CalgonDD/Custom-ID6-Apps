/* dash_view.h: the full-screen dashboards of MTemps, MBoost and MLaunch (2026-11-27).
 * One program (src/dash_screen.c) draws any of them from its version-2 picture pack
 * (tools/make_dash_pack.py) and the values the app's plugin sends: the picture of each image model and the text of
 * each label model of the app's main page, exactly what the plugin used to write to the iDrive page.
 *
 * Pack version 2 = version 1 (src/screen_pack.h: components by slot, defaults, pictures) followed by, all uint32:
 *   map:   count, then (app model id, slot)             the plugin's model ids -> the pack's component slots
 *   texts: count, then (slot, x, top, w, font, alert_font, align, alert_slot, alert_image)
 *          one label: drawn at `top` (already the text's top), left at x, centred in w (align 1) or right-aligned
 *          in w (align 2, 2026-11-27); with
 *          alert_font when the image slot alert_slot shows alert_image (MBoost's banner turns light red)
 *   fonts: count, then per font: id, glyph count, then per glyph: code point, advance, then a picture as in
 *          version 1 (ox, oy, cw, ch, rows), its box relative to the pen at the text's top
 *   graphs (optional, 2026-12-22: the looks' "last 8 seconds" history): count (at most 16), then per graph
 *          (slot, kind, first, count, steps, x, y, w, h, line, fill); x, y int32, the box at least 8 x 8 and inside
 *          4096 x 4096, line / fill premultiplied 0xAARRGGBB. What is sampled, DV_GRAPH_N times in 8 s:
 *          kind 0  the picture shown in `slot`: idx = picture - first, valid when 0 <= idx < count; value = idx % steps
 *                  on a fixed range 0..steps-1
 *          kind 1  the number the slot's text starts with ("-12.5 psi"), x1000; the range is the window's lowest to
 *                  highest. The history is kept and drawn here, in the screen program: nothing new runs in iDrive.
 *          kind 2  (2026-12-23) not a history: a closed shape from the texts of slots slot..slot+count-1
 *                  (count 1..8), 3 characters a point (x * 512 + y, 0..511 each, in the alphabet below), drawn in
 *                  `line` 2 px wide; `first` is the slot of one more such text, the car: a dot in `fill`. dv_paths().
 * Plain C, host-tested through tests/test_dash_screen.py. */
#ifndef DASH_VIEW_H
#define DASH_VIEW_H

#include <stdint.h>
#include <string.h>
#include "screen_pack.h"

enum { DV_MAX_GRAPHS = 16, DV_GRAPH_N = 25, DV_GRAPH_MS = 333 };
#define DV_NONE INT32_MIN   /* no sample: a gap in the line */
enum { DV_MAX_MAP = 256, DV_MAX_TEXTS = 128, /* 2026-12-23; MDrive has 94 */ DV_MAX_FONTS = 16, DV_MAX_GLYPHS = 1024, DV_TEXT_MAX = 127 }   /* fonts 16: MHybrid has 10 (issue 13, 2026-12-11; was 8). 127: MTools' picture messages (2026-11-27; was 47). Glyphs 1024: app languages, Japanese/Chinese (2026-12-21; was 128;
 * shortcut: a fixed array per font, about 48 KB per font slot - allocate per font if the car runs short of memory) */;

typedef struct { uint32_t code; int advance; sp_image pic; } dv_glyph;
typedef struct { uint32_t id; unsigned n; dv_glyph glyphs[DV_MAX_GLYPHS]; } dv_font;
typedef struct { uint32_t slot; int x, top, w; uint32_t font, alert_font, align, alert_slot, alert_image; } dv_text;
typedef struct { uint32_t slot, kind, first, count, steps; int x, y, w, h; uint32_t line, fill; } dv_graph;
typedef struct {
    unsigned nmap, ntexts, nfonts, ngraphs;
    uint32_t map_model[DV_MAX_MAP], map_slot[DV_MAX_MAP];
    dv_text texts[DV_MAX_TEXTS];
    dv_font fonts[DV_MAX_FONTS];
    dv_graph graphs[DV_MAX_GRAPHS];
} dv_tables;
/* Each graph's last DV_GRAPH_N samples, the newest last. */
typedef struct { int32_t v[DV_MAX_GRAPHS][DV_GRAPH_N]; uint64_t last; } dv_history;

/* Reads one version-1 style picture at words[*at]; 0 = ok. */
static inline int dv_picture(const uint32_t *words, size_t n, size_t *at, sp_image *im) {
    int r;
    if (*at + 4 > n) return -1;
    im->ox = (int32_t)words[*at];
    im->oy = (int32_t)words[*at + 1];
    im->cw = (int)words[*at + 2];
    im->ch = (int)words[*at + 3];
    *at += 4;
    if (im->cw < 0 || im->ch < 0 || im->cw > 4096 || im->ch > 4096) return -2;
    im->rows = words + *at;
    for (r = 0; r < im->ch; ++r) {
        uint32_t spans, s;
        if (*at >= n) return -3;
        spans = words[(*at)++];
        for (s = 0; s < spans; ++s) {
            uint32_t count;
            if (*at + 2 > n) return -3;
            count = words[*at + 1];
            if (words[*at] > (uint32_t)im->cw || count > (uint32_t)im->cw || *at + 2 + count > n) return -4;
            *at += 2 + count;
        }
    }
    return 0;
}

/* The version-2 sections of a loaded pack. 0 = ok (a version-1 pack gives empty tables). */
static inline int dv_parse(const sp_pack *p, dv_tables *t) {
    const uint32_t *w = p->words;
    const size_t nwords = p->nwords;
    size_t at = p->tail;
    unsigned i, f;
    memset(t, 0, sizeof *t);
    if (p->version != 2u) return 0;
    if (at >= nwords) return -20;
    t->nmap = w[at++];
    if (t->nmap > DV_MAX_MAP || at + 2u * t->nmap > nwords) return -21;
    for (i = 0; i < t->nmap; ++i, at += 2) {
        t->map_model[i] = w[at];
        t->map_slot[i] = w[at + 1];
        if (t->map_slot[i] >= SP_MAX_MODEL) return -22;
    }
    if (at >= nwords) return -23;
    t->ntexts = w[at++];
    if (t->ntexts > DV_MAX_TEXTS || at + 9u * t->ntexts > nwords) return -24;
    for (i = 0; i < t->ntexts; ++i, at += 9) {
        dv_text *x = &t->texts[i];
        x->slot = w[at];
        x->x = (int32_t)w[at + 1];
        x->top = (int32_t)w[at + 2];
        x->w = (int32_t)w[at + 3];
        x->font = w[at + 4];
        x->alert_font = w[at + 5];
        x->align = w[at + 6];
        x->alert_slot = w[at + 7];
        x->alert_image = w[at + 8];
        if (x->slot >= SP_MAX_MODEL || x->alert_slot >= SP_MAX_MODEL) return -25;
    }
    if (at >= nwords) return -26;
    t->nfonts = w[at++];
    if (t->nfonts > DV_MAX_FONTS) return -27;
    for (f = 0; f < t->nfonts; ++f) {
        dv_font *font = &t->fonts[f];
        if (at + 2 > nwords) return -28;
        font->id = w[at];
        font->n = w[at + 1];
        at += 2;
        if (font->n > DV_MAX_GLYPHS) return -29;
        for (i = 0; i < font->n; ++i) {
            int rc;
            if (at + 2 > nwords) return -30;
            font->glyphs[i].code = w[at];
            font->glyphs[i].advance = (int32_t)w[at + 1];
            at += 2;
            if ((rc = dv_picture(w, nwords, &at, &font->glyphs[i].pic)) != 0) return -31;
        }
    }
    if (at == nwords) return 0;   /* no graphs section */
    t->ngraphs = w[at++];
    if (t->ngraphs > DV_MAX_GRAPHS || at + 11u * t->ngraphs != nwords) { t->ngraphs = 0; return -32; }
    for (i = 0; i < t->ngraphs; ++i, at += 11) {
        dv_graph *g = &t->graphs[i];
        g->slot = w[at];
        g->kind = w[at + 1];
        g->first = w[at + 2];
        g->count = w[at + 3];
        g->steps = w[at + 4];
        g->x = (int32_t)w[at + 5];
        g->y = (int32_t)w[at + 6];
        g->w = (int32_t)w[at + 7];
        g->h = (int32_t)w[at + 8];
        g->line = w[at + 9];
        g->fill = w[at + 10];
        if (g->slot >= SP_MAX_MODEL || g->kind > 2u || (g->kind == 0u && (g->steps < 1u || g->steps > 4096u)) ||
            (g->kind == 2u && (g->count < 1u || g->count > 8u || g->slot + g->count > SP_MAX_MODEL || g->first >= SP_MAX_MODEL)) ||
            g->x < 0 || g->y < 0 || g->w < 8 || g->h < 8 || g->w > 4096 - g->x || g->h > 4096 - g->y) {
            t->ngraphs = 0;
            return -33;
        }
    }
    return 0;
}

/* The pack slot of an app model id, or -1. */
static inline int dv_slot(const dv_tables *t, uint32_t model) {
    unsigned i;
    for (i = 0; i < t->nmap; ++i)
        if (t->map_model[i] == model) return (int)t->map_slot[i];
    return -1;
}

static inline const dv_font *dv_font_by_id(const dv_tables *t, uint32_t id) {
    unsigned i;
    for (i = 0; i < t->nfonts; ++i)
        if (t->fonts[i].id == id) return &t->fonts[i];
    return 0;
}

static inline const dv_glyph *dv_glyph_for(const dv_font *f, uint32_t code) {
    unsigned i;
    for (i = 0; i < f->n; ++i)
        if (f->glyphs[i].code == code) return &f->glyphs[i];
    for (i = 0; i < f->n; ++i)
        if (f->glyphs[i].code == '?') return &f->glyphs[i];
    return 0;
}

/* Next code point of UTF-8 (1-3 bytes: every letter of the 12 app languages) or Latin-1 text (a lone byte >= 0x80 is
 * taken as Latin-1, e.g. '\xb0' for the degree). */
static uint32_t dv_next(const unsigned char **s) {
    const unsigned char *p = *s;
    uint32_t c = *p++;
    if (c >= 0xC2 && c <= 0xDF && (*p & 0xC0) == 0x80) c = ((c & 0x1Fu) << 6) | (*p++ & 0x3Fu);
    else if (c >= 0xE0 && c <= 0xEF && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) {
        c = ((c & 0x0Fu) << 12) | ((p[0] & 0x3Fu) << 6) | (p[1] & 0x3Fu);
        p += 2;
    }
    *s = p;
    return c;
}

static inline int dv_width(const dv_font *f, const char *text) {
    const unsigned char *s = (const unsigned char *)text;
    int width = 0;
    while (*s) {
        const dv_glyph *g = dv_glyph_for(f, dv_next(&s));
        if (g) width += g->advance;
    }
    return width;
}

/* text cut to fit w pixels (2026-12-09; seen in a photo: MService's bar ran into the page counter and its item list
 * off the screen): unchanged if it fits, else the longest start (cut between characters, trailing spaces dropped)
 * that leaves room for "...", then "..."; empty if not even "..." fits. */
static inline void dv_fit(const dv_font *f, const char *text, int w, char out[DV_TEXT_MAX + 1]) {
    const unsigned char *s = (const unsigned char *)text;
    size_t keep = 0;
    int width = 0;
    const int dots = dv_width(f, "...");
    if (dv_width(f, text) <= w) {
        strncpy(out, text, DV_TEXT_MAX);
        out[DV_TEXT_MAX] = 0;
        return;
    }
    while (*s) {
        const dv_glyph *g = dv_glyph_for(f, dv_next(&s));
        width += g ? g->advance : 0;
        if (width + dots > w) break;
        keep = (size_t)(s - (const unsigned char *)text);
    }
    while (keep && text[keep - 1] == ' ') --keep;
    if (dots > w) { out[0] = 0; return; }
    if (keep > DV_TEXT_MAX - 3) keep = DV_TEXT_MAX - 3;
    memcpy(out, text, keep);
    memcpy(out + keep, "...", 4);
}

/* Draws every label that has text, over the pictures sp_compose() drew. */
static inline void dv_texts(const dv_tables *t, const uint32_t *image_for, char text_for[][DV_TEXT_MAX + 1], uint32_t *dst,
                     int stride, int w, int h) {
    unsigned i;
    for (i = 0; i < t->ntexts; ++i) {
        const dv_text *x = &t->texts[i];
        const char *text = text_for[x->slot];
        char fitted[DV_TEXT_MAX + 1];
        const dv_font *f;
        const unsigned char *s;
        int pen;
        if (!text[0]) continue;
        f = dv_font_by_id(t, (x->alert_image && image_for[x->alert_slot] == x->alert_image) ? x->alert_font : x->font);
        if (!f) continue;
        dv_fit(f, text, x->w, fitted);
        text = fitted;
        pen = x->x + (x->align == 1u ? (x->w - dv_width(f, text)) / 2 : x->align == 2u ? x->w - dv_width(f, text) : 0);
        s = (const unsigned char *)text;
        while (*s) {
            const dv_glyph *g = dv_glyph_for(f, dv_next(&s));
            if (!g) continue;
            sp_blit(&g->pic, pen, x->top, dst, stride, w, h);
            pen += g->advance;
        }
    }
}

/* ---- history graphs ---- */
#ifndef __QNX__
static int dv_demo;   /* host previews only (dash-screen --demo-history): every graph starts full */
#endif

static inline void dv_history_clear(dv_history *hist) {
    unsigned g, i;
    for (g = 0; g < DV_MAX_GRAPHS; ++g)
        for (i = 0; i < DV_GRAPH_N; ++i) hist->v[g][i] = DV_NONE;
    hist->last = 0;
}

/* What a graph would sample from the page now, or DV_NONE. */
static inline int32_t dv_graph_value(const dv_graph *g, const uint32_t *image_for, char text_for[][DV_TEXT_MAX + 1]) {
    const char *s = text_for[g->slot];
    int32_t n = 0, frac = 0, scale = 100;
    int neg, digits = 0;
    if (g->kind == 0u) {
        const uint32_t idx = image_for[g->slot] - g->first;
        return idx < g->count ? (int32_t)(idx % g->steps) : DV_NONE;
    }
    while (*s == ' ') ++s;
    neg = *s == '-';
    s += neg;
    for (; *s >= '0' && *s <= '9'; ++s, ++digits)
        if (n < 100000) n = n * 10 + (*s - '0');   /* shortcut: numbers stop growing past 999999, none of the apps' get near */
    if (!digits) return DV_NONE;
    if (*s == '.')
        for (++s; *s >= '0' && *s <= '9'; ++s, scale /= 10) frac += (*s - '0') * scale;
    n = n * 1000 + frac;
    return neg ? -n : n;
}

/* Every DV_GRAPH_MS each graph's history moves one place and takes what the page shows now (image_for 0: the page is
 * not up, a gap). 1 = a sample was taken: draw again. */
static inline int dv_sample(const dv_tables *t, dv_history *hist, const uint32_t *image_for, char text_for[][DV_TEXT_MAX + 1],
                     uint64_t now) {
    unsigned g;
    if (!t->ngraphs || now - hist->last < DV_GRAPH_MS) return 0;
    hist->last = now;
    for (g = 0; g < t->ngraphs; ++g) {
        int32_t *v = hist->v[g];
        if (t->graphs[g].kind == 2u) continue;   /* a shape: dv_paths */
        memmove(v, v + 1, (DV_GRAPH_N - 1) * sizeof *v);
        v[DV_GRAPH_N - 1] = image_for ? dv_graph_value(&t->graphs[g], image_for, text_for) : DV_NONE;
#ifndef __QNX__
        if (dv_demo && v[DV_GRAPH_N - 1] != DV_NONE) {   /* a fixed gentle rise to the value now */
            const int32_t cur = v[DV_GRAPH_N - 1];
            const int64_t a = t->graphs[g].kind == 0u ? (int64_t)t->graphs[g].steps - 1 : cur ? (cur < 0 ? -(int64_t)cur : cur) : 1000;
            int i;
            for (i = 0; i < DV_GRAPH_N - 1; ++i) {
                const int back = DV_GRAPH_N - 1 - i;
                const int64_t was = cur - a * 3 * back * back / (10 * (DV_GRAPH_N - 1) * (DV_GRAPH_N - 1));
                v[i] = (int32_t)(t->graphs[g].kind == 0u && was < 0 ? 0 : was);
            }
        }
#endif
    }
    return 1;
}

static inline void dv_graph_px(const dv_graph *g, int px, int py, uint32_t colour, uint32_t *dst, int stride, int w, int h) {
    uint32_t *p;
    if (px < g->x || py < g->y || px >= g->x + g->w || py >= g->y + g->h || px >= w || py >= h) return;
    p = dst + (size_t)py * (size_t)stride + px;
    *p = sp_over(colour, *p);
}

/* Draws every graph that has a sample, over the pictures and under the texts: the fill under the line, the 2 px
 * line, a dot (radius 3) at the newest sample, all inside the graph's box (the line keeps 3 px from its edges). */
static inline void dv_graphs(const dv_tables *t, const dv_history *hist, uint32_t *dst, int stride, int w, int h) {
    unsigned g;
    for (g = 0; g < t->ngraphs; ++g) {
        const dv_graph *k = &t->graphs[g];
        const int32_t *v = hist->v[g];
        int64_t lo = 0, hi = (int64_t)k->steps - 1;
        int i, any = 0, run = 0, prev = 0, ys[DV_GRAPH_N];
        if (k->kind == 2u) continue;
        for (i = 0; i < DV_GRAPH_N; ++i) {
            if (v[i] == DV_NONE) continue;
            if (k->kind == 1u && (!any || v[i] < lo)) lo = v[i];
            if (k->kind == 1u && (!any || v[i] > hi)) hi = v[i];
            any = 1;
        }
        if (!any) continue;
        for (i = 0; i < DV_GRAPH_N; ++i)
            ys[i] = hi > lo && v[i] != DV_NONE ? k->y + k->h - 4 - (int)((v[i] - lo) * (k->h - 7) / (hi - lo)) : k->y + 3 + (k->h - 7) / 2;
        for (i = 0; i < DV_GRAPH_N; ++i) {
            const int x0 = k->x + 3 + i * (k->w - 7) / (DV_GRAPH_N - 1);
            const int last = i + 1 == DV_GRAPH_N || v[i + 1] == DV_NONE;
            const int x1 = last ? x0 + 1 : k->x + 3 + (i + 1) * (k->w - 7) / (DV_GRAPH_N - 1);
            int px, py;
            if (v[i] == DV_NONE) { run = 0; continue; }
            for (px = x0; px < x1; ++px) {
                const int y = last ? ys[i] : ys[i] + (ys[i + 1] - ys[i]) * (px - x0) / (x1 - x0);
                if (!run) prev = y;
                run = 1;
                for (py = prev < y ? prev : y; py <= (prev > y ? prev : y) + 1; ++py) dv_graph_px(k, px, py, k->line, dst, stride, w, h);
                for (; py < k->y + k->h; ++py) dv_graph_px(k, px, py, k->fill, dst, stride, w, h);
                prev = y;
            }
        }
        if (v[DV_GRAPH_N - 1] != DV_NONE) {
            int dx, dy;
            for (dy = -3; dy <= 3; ++dy)
                for (dx = -3; dx <= 3; ++dx)
                    if (dx * dx + dy * dy <= 10)
                        dv_graph_px(k, k->x + k->w - 4 + dx, ys[DV_GRAPH_N - 1] + dy, k->line, dst, stride, w, h);
        }
    }
}

/* ---- kind 2: a closed shape ---- */
static inline int dv_b64(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '-' ? 62 : c == '_' ? 63 : -1;
}
/* One point at s: 1 and its place in the box (3 px from its edges). */
static inline int dv_point(const dv_graph *k, const char *s, int *px, int *py) {
    const int a = dv_b64(s[0]), b = a < 0 ? -1 : dv_b64(s[1]), c = b < 0 ? -1 : dv_b64(s[2]);
    unsigned v, x, y;
    if (c < 0) return 0;
    v = (unsigned)a << 12 | (unsigned)b << 6 | (unsigned)c;
    x = v / 512u;
    y = v % 512u;
    if (x > 511u) return 0;
    *px = k->x + 3 + (int)(x * (unsigned)(k->w - 7) / 511u);
    *py = k->y + 3 + (int)(y * (unsigned)(k->h - 7) / 511u);
    return 1;
}
static inline void dv_dot2(const dv_graph *k, int x, int y, uint32_t colour, uint32_t *dst, int stride, int w, int h) {
    dv_graph_px(k, x, y, colour, dst, stride, w, h);
    dv_graph_px(k, x + 1, y, colour, dst, stride, w, h);
    dv_graph_px(k, x, y + 1, colour, dst, stride, w, h);
    dv_graph_px(k, x + 1, y + 1, colour, dst, stride, w, h);
}
/* Every kind-2 graph: its shape, closed, then the car's dot. A character outside the alphabet ends that text. Over
 * the pictures and under the texts, inside the box only. */
static inline void dv_paths(const dv_tables *t, char text_for[][DV_TEXT_MAX + 1], uint32_t *dst, int stride, int w, int h) {
    unsigned g, c;
    for (g = 0; g < t->ngraphs; ++g) {
        const dv_graph *k = &t->graphs[g];
        int fx = 0, fy = 0, lx = 0, ly = 0, have = 0, x, y;
        if (k->kind != 2u) continue;
        for (c = 0; c < k->count; ++c) {
            const char *s = text_for[k->slot + c];
            for (; s[0] && s[1] && s[2] && dv_point(k, s, &x, &y); s += 3) {
                if (!have) { fx = lx = x; fy = ly = y; have = 1; }
                {   /* the segment from the last point, a step at a time */
                    const int dx = x - lx, dy = y - ly, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
                    int i;
                    for (i = 0; i <= n; ++i)
                        dv_dot2(k, lx + (n ? dx * i / n : 0), ly + (n ? dy * i / n : 0), k->line, dst, stride, w, h);
                }
                lx = x;
                ly = y;
            }
        }
        if (have) {   /* close the loop */
            const int dx = fx - lx, dy = fy - ly, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
            int i;
            for (i = 0; i <= n; ++i) dv_dot2(k, lx + (n ? dx * i / n : 0), ly + (n ? dy * i / n : 0), k->line, dst, stride, w, h);
        }
        if (have && dv_point(k, text_for[k->first], &x, &y)) {   /* no shape, no car: two shapes may share the dot's text */
            int dx, dy;
            for (dy = -5; dy <= 5; ++dy)
                for (dx = -5; dx <= 5; ++dx)
                    if (dx * dx + dy * dy <= 25) dv_graph_px(k, x + dx, y + dy, k->fill, dst, stride, w, h);
        }
    }
}

#endif
