/* mhd_view.h: what the full-screen MHDLive page shows (2026-11-27),
 * shared by the program (src/mhd_screen.c) and its pack builder (tools/make_mhd_fullscreen.py, which writes the same
 * numbers). Plain C; host-tested through tests/test_mhd_screen.py.
 *
 * The pack (src/screen_pack.h) holds, in drawing order: the header (MHD Tuning logo), the section captions, then per
 * tile k (0-8, knob order: Map 1-4, Exhaust OEM / Force Open / Force Closed, Max Cooling On / Off) the knob ring
 * (model 10+k, drawn under the tile) and the tile (model 20+k). The status line is drawn as text from the pack's
 * glyph pictures (58200 + character); each glyph's advance is the "default" of model 128 + (character - 32), a model
 * no component uses.
 * V2 look (2026-12-11, tools/make_mhd_v2.py): its pack gives each tile its own ring (58140 + k), a "°" glyph (slot
 * 127, sent as byte 0xB0) and, in models 100-103, where the status line (top, centre) and the readings (top, right
 * edge) go; Classic's pack has none of these and keeps the fixed status line below.
 * The user's map names (2026-12-27, V2 only): the V2 pack has 20 px letters (MV_NAME_GLYPH + character, widths in
 * mv_name_advance_model); mv_names paints a named map button's own colour over its word and draws the name there.
 * Classic's pack has no such letters, so nothing is drawn over Classic's tiles. */
#ifndef MHD_VIEW_H
#define MHD_VIEW_H

#include <stdint.h>
#include <string.h>
#include "dash_view.h"   /* the letters of other languages (app languages, 2026-12-21) */

enum {
    MV_TILES = 9, MV_FOCUS_NONE = 9,
    MV_RING_MODEL = 10, MV_TILE_MODEL = 20, MV_ADVANCE_MODEL = 128,
    MV_TILE_NONE = 58100, MV_TILE_ACTIVE = 58120, MV_RING = 58140, MV_GLYPH = 58200,
    MV_TEXT_TOP = 438, MV_TEXT_CENTRE = 640, MV_TEXT_MAX = 160,
    MV_STATUS_TOP_MODEL = 100, MV_STATUS_CENTRE_MODEL = 101, MV_READ_TOP_MODEL = 102, MV_READ_RIGHT_MODEL = 103,
    MV_DEGREE = 127,
    MV_MAPS = 4, MV_NAME_MAX = 10,
    MV_NAME_GLYPH = 58400, MV_NAME_X = 46, MV_NAME_FILL = 40, MV_NAME_RIGHT = 275, MV_NAME_CELL = 32
};

/* Which tile is "Active" for each group: map 1-4, exhaust 1-3 (OEM / Force Open / Force Closed), cooling 1 = off,
 * 2 = on (0 = not known: nothing active in that group). focus = the knob's tile, or MV_FOCUS_NONE. */
static inline void mv_models(uint32_t *image, unsigned focus, unsigned map, unsigned exhaust, unsigned cooling, int own_rings) {
    int active[MV_TILES];
    unsigned k;
    for (k = 0; k < MV_TILES; ++k) active[k] = 0;
    if (map >= 1 && map <= 4) active[map - 1] = 1;
    if (exhaust >= 1 && exhaust <= 3) active[4 + exhaust - 1] = 1;
    if (cooling == 2) active[7] = 1;          /* Max Cooling On */
    else if (cooling == 1) active[8] = 1;     /* Max Cooling Off */
    for (k = 0; k < MV_TILES; ++k) {
        image[MV_TILE_MODEL + k] = (active[k] ? MV_TILE_ACTIVE : MV_TILE_NONE) + k;
        image[MV_RING_MODEL + k] = k == focus ? (uint32_t)MV_RING + (own_rings ? k : 0u) : 0u;
    }
}

/* Letters past ASCII (app languages, 2026-12-21): the installer adds the chosen language's letters to the screen file
 * as font 1 of a version-2 tail (src/dash_view.h). mv_load_letters reads them once, after sp_load. */
static dv_tables mv_letters;

static inline int mv_load_letters(const sp_pack *p) { return dv_parse(p, &mv_letters); }

/* The letter picture of a code point past ASCII, or 0 (then '?' is drawn). */
static inline const dv_glyph *mv_letter(uint32_t code) {
    const dv_font *f = dv_font_by_id(&mv_letters, 1u);
    unsigned i;
    for (i = 0; f && i < f->n; ++i)
        if (f->glyphs[i].code == code) return &f->glyphs[i];
    return 0;
}

/* The glyph slot of a byte: printable ASCII, 0xB0 = the "°" slot, anything else '?'. */
static inline unsigned char mv_slot(unsigned char c) {
    return c >= 32u && c <= 126u ? c : c == 0xB0u ? (unsigned char)MV_DEGREE : (unsigned char)'?';
}

static inline unsigned mv_advance(const sp_pack *p, unsigned char c) {
    return c >= 32u && c <= MV_DEGREE ? p->defaults[MV_ADVANCE_MODEL + c - 32u] : 0u;
}

/* One line of text, its top at `top`: centred on x, or with right set ending at x. Returns its width. */
static inline unsigned mv_line(const sp_pack *p, const char *text, int top, int x, int right, uint32_t *dst, int stride,
                        int w, int h) {
    unsigned width = 0, pass;
    for (pass = 0; pass < 2; ++pass) {   /* measure, then draw */
        const size_t len = strlen(text);
        const unsigned char *s = (const unsigned char *)text, *end = s + (len > MV_TEXT_MAX ? MV_TEXT_MAX : len);
        if (pass) {
            x -= right ? (int)width : (int)(width / 2u);
            if (x < 0) x = 0;
        }
        while (s < end && *s) {
            const uint32_t code = dv_next(&s);
            const dv_glyph *l = code > 126u && code != 0xB0u ? mv_letter(code) : 0;
            const unsigned char c = mv_slot(code > 255u ? (unsigned char)'?' : (unsigned char)code);
            const unsigned advance = l ? (unsigned)l->advance : mv_advance(p, c);
            if (!pass) {
                width += advance;
                continue;
            }
            if (l) sp_blit(&l->pic, x, top, dst, stride, w, h);
            else {
                const sp_image *g = sp_find(p, MV_GLYPH + c);
                if (g) sp_blit(g, x, top, dst, stride, w, h);
            }
            x += (int)advance;
        }
    }
    return width;
}

/* Where the pack keeps the width of a name letter (32..126): models no component uses, 29-99 and 224-247. */
static inline unsigned mv_name_advance_model(unsigned char c) {
    return c - 32u < 71u ? 29u + c - 32u : 224u + c - 32u - 71u;
}

/* The user's names for Map 1-4 (names: MV_MAPS rows of MV_NAME_MAX + 1, "" = the button's own word), drawn over the
 * composed page. For a named map: the button's own flat colour (taken beside its dot, so plain and Active both come
 * out right) over the old word, up to where the ACTIVE tag starts, then the name. A pack without the name letters
 * (Classic, an older V2 file): nothing. Returns how many names were drawn. */
static inline unsigned mv_names(const sp_pack *p, const char *names, uint32_t *dst, int stride, int w, int h) {
    unsigned k, c, n = 0;
    if (!sp_find(p, MV_NAME_GLYPH + 'A')) return 0;
    for (k = 0; k < MV_MAPS; ++k) {
        const char *name = names + k * (MV_NAME_MAX + 1);
        const sp_comp *tile = 0;
        int x, y, right;
        uint32_t fill;
        if (!name[0]) continue;
        for (c = 0; c < p->ncomp; ++c)
            if (p->comps[c].model == (uint32_t)MV_TILE_MODEL + k) tile = &p->comps[c];
        if (!tile || tile->x < 0 || tile->y < 0 || tile->x + MV_NAME_RIGHT > w || tile->y + tile->h > h || tile->h < 8) continue;
        fill = dst[(size_t)(tile->y + tile->h / 2) * (size_t)stride + (size_t)(tile->x + 38)];
        right = tile->x + MV_NAME_RIGHT;
        for (y = tile->y + 3; y < tile->y + tile->h - 3; ++y)
            for (x = tile->x + MV_NAME_FILL; x < right; ++x) dst[(size_t)y * (size_t)stride + (size_t)x] = fill;
        x = tile->x + MV_NAME_X;
        for (c = 0; c < MV_NAME_MAX && name[c]; ++c) {
            const unsigned char ch = (unsigned char)name[c];
            const sp_image *g;
            unsigned advance;
            if (ch < 32u || ch > 126u) continue;
            advance = p->defaults[mv_name_advance_model(ch)];
            if (x + (int)advance > right) break;
            g = sp_find(p, MV_NAME_GLYPH + ch);
            if (g) sp_blit(g, x, tile->y + (tile->h - 1) / 2 - MV_NAME_CELL / 2, dst, stride, w, h);
            x += (int)advance;
        }
        ++n;
    }
    return n;
}

/* The status line where the pack says (Classic: centred at the bottom); the readings only if the pack has a place. */
static inline unsigned mv_text(const sp_pack *p, const char *text, const char *readings, uint32_t *dst, int stride, int w,
                        int h) {
    const uint32_t *d = p->defaults;
    if (d[MV_READ_RIGHT_MODEL] && readings && *readings)
        mv_line(p, readings, (int)d[MV_READ_TOP_MODEL], (int)d[MV_READ_RIGHT_MODEL], 1, dst, stride, w, h);
    return mv_line(p, text, d[MV_STATUS_CENTRE_MODEL] ? (int)d[MV_STATUS_TOP_MODEL] : MV_TEXT_TOP,
                   d[MV_STATUS_CENTRE_MODEL] ? (int)d[MV_STATUS_CENTRE_MODEL] : MV_TEXT_CENTRE, 0, dst, stride, w, h);
}

#endif
