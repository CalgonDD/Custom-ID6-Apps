/* mhd_view.h: what the full-screen MHDLive page shows (2026-11-27, owner-approved FULLSCREEN_MHD_DESIGN_2026-11-26.md),
 * shared by the program (src/mhd_screen.c) and its pack builder (tools/make_mhd_fullscreen.py, which writes the same
 * numbers). Plain C; host-tested through tests/test_mhd_screen.py.
 *
 * The pack (src/screen_pack.h) holds, in drawing order: the header (MHD Tuning logo), the section captions, then per
 * tile k (0-8, knob order: Map 1-4, Exhaust OEM / Force Open / Force Closed, Max Cooling On / Off) the knob ring
 * (model 10+k, drawn under the tile) and the tile (model 20+k). The status line is drawn as text from the pack's
 * glyph pictures (58200 + character); each glyph's advance is the "default" of model 128 + (character - 32), a model
 * no component uses. */
#ifndef MHD_VIEW_H
#define MHD_VIEW_H

#include <stdint.h>
#include <string.h>
#include "screen_pack.h"

enum {
    MV_TILES = 9, MV_FOCUS_NONE = 9,
    MV_RING_MODEL = 10, MV_TILE_MODEL = 20, MV_ADVANCE_MODEL = 128,
    MV_TILE_NONE = 58100, MV_TILE_ACTIVE = 58120, MV_RING = 58140, MV_GLYPH = 58200,
    MV_TEXT_TOP = 438, MV_TEXT_CENTRE = 640, MV_TEXT_MAX = 160
};

/* Which tile is "Active" for each group: map 1-4, exhaust 1-3 (OEM / Force Open / Force Closed), cooling 1 = off,
 * 2 = on (0 = not known: nothing active in that group). focus = the knob's tile, or MV_FOCUS_NONE. */
static void mv_models(uint32_t *image, unsigned focus, unsigned map, unsigned exhaust, unsigned cooling) {
    int active[MV_TILES];
    unsigned k;
    for (k = 0; k < MV_TILES; ++k) active[k] = 0;
    if (map >= 1 && map <= 4) active[map - 1] = 1;
    if (exhaust >= 1 && exhaust <= 3) active[4 + exhaust - 1] = 1;
    if (cooling == 2) active[7] = 1;          /* Max Cooling On */
    else if (cooling == 1) active[8] = 1;     /* Max Cooling Off */
    for (k = 0; k < MV_TILES; ++k) {
        image[MV_TILE_MODEL + k] = (active[k] ? MV_TILE_ACTIVE : MV_TILE_NONE) + k;
        image[MV_RING_MODEL + k] = k == focus ? (uint32_t)MV_RING : 0u;
    }
}

static unsigned mv_advance(const sp_pack *p, unsigned char c) {
    return c >= 32u && c <= 126u ? p->defaults[MV_ADVANCE_MODEL + c - 32u] : 0u;
}

/* The status line: printable ASCII centred on MV_TEXT_CENTRE (anything else shows as '?'). Returns its width. */
static unsigned mv_text(const sp_pack *p, const char *text, uint32_t *dst, int stride, int w, int h) {
    unsigned width = 0, i, n = (unsigned)strlen(text);
    int x;
    if (n > MV_TEXT_MAX) n = MV_TEXT_MAX;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        width += mv_advance(p, c >= 32u && c <= 126u ? c : (unsigned char)'?');
    }
    x = MV_TEXT_CENTRE - (int)(width / 2u);
    if (x < 0) x = 0;
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        const sp_image *g;
        if (c < 32u || c > 126u) c = '?';
        g = sp_find(p, MV_GLYPH + c);
        if (g) sp_blit(g, x, MV_TEXT_TOP, dst, stride, w, h);
        x += (int)mv_advance(p, c);
    }
    return width;
}

#endif
