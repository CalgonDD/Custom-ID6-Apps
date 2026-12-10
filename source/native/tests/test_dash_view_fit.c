/* dv_fit (src/dash_view.h, 2026-12-09): a label never draws past its box; too long a text is cut and ends "...".
 * Owner's photo: MService's bar ran into the page counter and its item list off the screen. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "dash_view.h"

static dv_font font;
static void glyph(uint32_t code, int advance) {
    font.glyphs[font.n].code = code;
    font.glyphs[font.n++].advance = advance;
}
int main(void) {
    char out[DV_TEXT_MAX + 1];
    glyph('A', 10); glyph('B', 10); glyph('.', 3); glyph(' ', 5); glyph('?', 10);
    dv_fit(&font, "AAA", 30, out);                  /* fits exactly: unchanged */
    assert(!strcmp(out, "AAA"));
    dv_fit(&font, "AAAB", 30, out);                 /* 40 > 30: "AA" + "..." = 29 */
    assert(!strcmp(out, "AA..."));
    assert(dv_width(&font, out) <= 30);
    dv_fit(&font, "AB AB", 30, out);                /* no space left before the dots: "AB" + "..." */
    assert(!strcmp(out, "AB..."));
    dv_fit(&font, "AAAA", 5, out);                  /* not even "..." fits: nothing */
    assert(!strcmp(out, ""));
    dv_fit(&font, "A\xc2\xb0" "AAAA", 29, out);     /* cuts between code points, never inside one */
    assert(!strcmp(out, "A\xc2\xb0..."));
    printf("dash view: texts cut to their box with \"...\".\n");
    return 0;
}
