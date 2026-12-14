/* dash_view.h: the full-screen dashboards of MTemps, MBoost and MLaunch (2026-11-27, step 2 of the owner-approved
 * FULLSCREEN_DESIGN_2026-11-26.md). One program (src/dash_screen.c) draws any of them from its version-2 picture pack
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
 * Plain C, host-tested through tests/test_dash_screen.py. */
#ifndef DASH_VIEW_H
#define DASH_VIEW_H

#include <stdint.h>
#include <string.h>
#include "screen_pack.h"

enum { DV_MAX_MAP = 256, DV_MAX_TEXTS = 64, DV_MAX_FONTS = 16, DV_MAX_GLYPHS = 128, DV_TEXT_MAX = 127 }   /* fonts 16: MHybrid has 10 (issue 13, 2026-12-11; was 8). 127: MTools' picture messages (2026-11-27; was 47) */;

typedef struct { uint32_t code; int advance; sp_image pic; } dv_glyph;
typedef struct { uint32_t id; unsigned n; dv_glyph glyphs[DV_MAX_GLYPHS]; } dv_font;
typedef struct { uint32_t slot; int x, top, w; uint32_t font, alert_font, align, alert_slot, alert_image; } dv_text;
typedef struct {
    unsigned nmap, ntexts, nfonts;
    uint32_t map_model[DV_MAX_MAP], map_slot[DV_MAX_MAP];
    dv_text texts[DV_MAX_TEXTS];
    dv_font fonts[DV_MAX_FONTS];
} dv_tables;

/* Reads one version-1 style picture at words[*at]; 0 = ok. */
static int dv_picture(const uint32_t *words, size_t n, size_t *at, sp_image *im) {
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
static int dv_parse(const sp_pack *p, dv_tables *t) {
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
    return at == nwords ? 0 : -32;
}

/* The pack slot of an app model id, or -1. */
static int dv_slot(const dv_tables *t, uint32_t model) {
    unsigned i;
    for (i = 0; i < t->nmap; ++i)
        if (t->map_model[i] == model) return (int)t->map_slot[i];
    return -1;
}

static const dv_font *dv_font_by_id(const dv_tables *t, uint32_t id) {
    unsigned i;
    for (i = 0; i < t->nfonts; ++i)
        if (t->fonts[i].id == id) return &t->fonts[i];
    return 0;
}

static const dv_glyph *dv_glyph_for(const dv_font *f, uint32_t code) {
    unsigned i;
    for (i = 0; i < f->n; ++i)
        if (f->glyphs[i].code == code) return &f->glyphs[i];
    for (i = 0; i < f->n; ++i)
        if (f->glyphs[i].code == '?') return &f->glyphs[i];
    return 0;
}

/* Next code point of UTF-8 or Latin-1 text (a lone byte >= 0x80 is taken as Latin-1, e.g. '\xb0' for the degree). */
static uint32_t dv_next(const unsigned char **s) {
    const unsigned char *p = *s;
    uint32_t c = *p++;
    if (c >= 0xC2 && c <= 0xDF && (*p & 0xC0) == 0x80) c = ((c & 0x1Fu) << 6) | (*p++ & 0x3Fu);
    *s = p;
    return c;
}

static int dv_width(const dv_font *f, const char *text) {
    const unsigned char *s = (const unsigned char *)text;
    int width = 0;
    while (*s) {
        const dv_glyph *g = dv_glyph_for(f, dv_next(&s));
        if (g) width += g->advance;
    }
    return width;
}

/* text cut to fit w pixels (2026-12-09; owner's photo: MService's bar ran into the page counter and its item list
 * off the screen): unchanged if it fits, else the longest start (cut between characters, trailing spaces dropped)
 * that leaves room for "...", then "..."; empty if not even "..." fits. */
static void dv_fit(const dv_font *f, const char *text, int w, char out[DV_TEXT_MAX + 1]) {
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
static void dv_texts(const dv_tables *t, const uint32_t *image_for, char text_for[][DV_TEXT_MAX + 1], uint32_t *dst,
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

#endif
