/* mhd_view.h: what the full-screen MHDLive page shows (2026-11-27, owner-approved FULLSCREEN_MHD_DESIGN_2026-11-26.md),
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
 * edge) go; Classic's pack has none of these and keeps the fixed status line below. */
#ifndef MHD_VIEW_H
#define MHD_VIEW_H

#include <stdint.h>
#include <string.h>
#include "screen_pack.h"

enum {
    MV_TILES = 9, MV_FOCUS_NONE = 9,
    MV_RING_MODEL = 10, MV_TILE_MODEL = 20, MV_ADVANCE_MODEL = 128,
    MV_TILE_NONE = 58100, MV_TILE_ACTIVE = 58120, MV_RING = 58140, MV_GLYPH = 58200,
    MV_TEXT_TOP = 438, MV_TEXT_CENTRE = 640, MV_TEXT_MAX = 160,
    MV_STATUS_TOP_MODEL = 100, MV_STATUS_CENTRE_MODEL = 101, MV_READ_TOP_MODEL = 102, MV_READ_RIGHT_MODEL = 103,
    MV_DEGREE = 127
};

/* Which tile is "Active" for each group: map 1-4, exhaust 1-3 (OEM / Force Open / Force Closed), cooling 1 = off,
 * 2 = on (0 = not known: nothing active in that group). focus = the knob's tile, or MV_FOCUS_NONE. */
static void mv_models(uint32_t *image, unsigned focus, unsigned map, unsigned exhaust, unsigned cooling, int own_rings) {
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

/* The glyph slot of a byte: printable ASCII, 0xB0 = the "°" slot, anything else '?'. */
static unsigned char mv_slot(unsigned char c) {
    return c >= 32u && c <= 126u ? c : c == 0xB0u ? (unsigned char)MV_DEGREE : (unsigned char)'?';
}

static unsigned mv_advance(const sp_pack *p, unsigned char c) {
    return c >= 32u && c <= MV_DEGREE ? p->defaults[MV_ADVANCE_MODEL + c - 32u] : 0u;
}

/* One line of text, its top at `top`: centred on x, or with right set ending at x. Returns its width. */
static unsigned mv_line(const sp_pack *p, const char *text, int top, int x, int right, uint32_t *dst, int stride,
                        int w, int h) {
    unsigned width = 0, i, n = (unsigned)strlen(text);
    if (n > MV_TEXT_MAX) n = MV_TEXT_MAX;
    for (i = 0; i < n; ++i) width += mv_advance(p, mv_slot((unsigned char)text[i]));
    x -= right ? (int)width : (int)(width / 2u);
    if (x < 0) x = 0;
    for (i = 0; i < n; ++i) {
        unsigned char c = mv_slot((unsigned char)text[i]);
        const sp_image *g = sp_find(p, MV_GLYPH + c);
        if (g) sp_blit(g, x, top, dst, stride, w, h);
        x += (int)mv_advance(p, c);
    }
    return width;
}

/* The status line where the pack says (Classic: centred at the bottom); the readings only if the pack has a place. */
static unsigned mv_text(const sp_pack *p, const char *text, const char *readings, uint32_t *dst, int stride, int w,
                        int h) {
    const uint32_t *d = p->defaults;
    if (d[MV_READ_RIGHT_MODEL] && readings && *readings)
        mv_line(p, readings, (int)d[MV_READ_TOP_MODEL], (int)d[MV_READ_RIGHT_MODEL], 1, dst, stride, w, h);
    return mv_line(p, text, d[MV_STATUS_CENTRE_MODEL] ? (int)d[MV_STATUS_TOP_MODEL] : MV_TEXT_TOP,
                   d[MV_STATUS_CENTRE_MODEL] ? (int)d[MV_STATUS_CENTRE_MODEL] : MV_TEXT_CENTRE, 0, dst, stride, w, h);
}

#endif
