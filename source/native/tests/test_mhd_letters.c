/* MHDLive's status line in another language (app languages, 2026-12-21): letters past ASCII come from the letters
 * the installer adds to the screen file (font 1 of a version-2 tail, src/dash_view.h); ASCII keeps its own pictures. */
#include <assert.h>
#include <stdio.h>
#include "mhd_view.h"

int main(void) {
    /* version 2, no components, model 161 ('A' advance) = 7, picture 58265 ('A') white; tail: font 1 with 'Ä' green */
    const uint32_t w[] = {SP_MAGIC, 2u, 0xFF000000u, 0u, 1u, 1u,
                          MV_ADVANCE_MODEL + 'A' - 32u, 7u,
                          MV_GLYPH + 'A', 0u, 0u, 1u, 1u, 1u, 0u, 1u, 0xFFFFFFFFu,
                          0u, 0u, 1u, 1u, 1u, 0xC4u, 5u, 0u, 0u, 1u, 1u, 1u, 0u, 1u, 0xFF00FF00u};
    const char *path = "build/test-mhd-letters.pak";
    FILE *f = fopen(path, "wb");
    sp_pack pack;
    uint32_t dst[32] = {0};
    assert(f && fwrite(w, sizeof w, 1, f) == 1);
    fclose(f);
    assert(sp_load(&pack, path) == 0);
    assert(mv_load_letters(&pack) == 0);
    assert(mv_line(&pack, "A\xc3\x84", 0, 6, 0, dst, 32, 32, 1) == 12u);   /* 7 + 5, centred on 6: starts at 0 */
    assert(dst[0] == 0xFFFFFFFFu && dst[7] == 0xFF00FF00u);
    memset(dst, 0, sizeof dst);
    assert(mv_line(&pack, "A\xd0\x96", 0, 0, 0, dst, 32, 32, 1) == 7u);   /* a letter it has not got: '?' (none here) */
    sp_free(&pack);
    puts("mhd letters: translated letters drawn from the added font, ASCII from its own pictures.");
    return 0;
}
