/* dv_fit (src/dash_view.h, 2026-12-09): a label never draws past its box; too long a text is cut and ends "...".
 * Seen in a photo: MService's bar ran into the page counter and its item list off the screen. */
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include "dash_view.h"

static dv_font font;
static sp_pack pack;
static dv_tables tables;

/* Every shipped screen file loads in the screen program (GitHub issues 13 and 22, 2026-12-11: MHybrid's has 10 fonts,
 * the limit was 8, so its full screen failed on every car with "fail step=pack rc=-27"). Run from native/. */
static void every_pack_loads(void) {
    DIR *d = opendir("plugin");
    struct dirent *e;
    unsigned n = 0;
    assert(d);
    while ((e = readdir(d)) != 0) {
        char path[300];
        size_t len = strlen(e->d_name);
        int rc;
        if (len < 11 || strcmp(e->d_name + len - 11, "_screen.pak")) continue;
        snprintf(path, sizeof path, "plugin/%s", e->d_name);
        rc = sp_load(&pack, path);
        if (rc == 0) rc = dv_parse(&pack, &tables);
        if (rc != 0) fprintf(stderr, "%s: rc=%d\n", path, rc);
        assert(rc == 0);
        sp_free(&pack);
        ++n;
    }
    closedir(d);
    assert(n >= 18);   /* the folder was read: 18 apps on main (19 with M Memory) */
}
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
    /* App languages (2026-12-21): Japanese/Chinese letters are 3-byte UTF-8 and a font holds hundreds of them. */
    {
        const unsigned char *s = (const unsigned char *)"\xe6\x97\xa5" "A";   /* U+65E5 then 'A' */
        assert(dv_next(&s) == 0x65E5u);
        assert(dv_next(&s) == 'A');
    }
    glyph(0x65E5u, 10);
    dv_fit(&font, "A\xe6\x97\xa5" "AAAA", 29, out);   /* cuts between 3-byte code points */
    assert(!strcmp(out, "A\xe6\x97\xa5..."));
    assert(DV_MAX_GLYPHS >= 1024);
    every_pack_loads();
    printf("dash view: every plugin screen file loads; texts cut to their box with \"...\".\n");
    return 0;
}
