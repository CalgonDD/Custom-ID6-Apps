/* The page is drawn in ordinary memory and copied into the window's buffer, on every screen size. Drawing (blending)
 * straight in the window's buffer took 121-157 ms a page on 1280x480 cars against 47-54 ms on the 1440x540 ones, which
 * already drew in ordinary memory (MApps "drawn" lines, car logs 2026-12-10 to 19). */
#define _XOPEN_SOURCE 600
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include "screen_layer.h"
#include "screen_fake.h"

/* The car's first answer to "get layer" is lost; from the second on it names a 1440x540 screen. */
static int asked;
static int late_runner(const char *cmd, char *out, size_t size) {
    if (strstr(cmd, "get layer") && ++asked == 1) { out[0] = 0; return -1; }
    return fake_runner(cmd, out, size);
}
static void wide_screen(void) {
    sl_api api;
    sl_layer l;
    uint32_t *page;
    int i;
    setenv("SCREEN_FAKE_LAYER", "1440x540", 1);
    memset(&l, 0, sizeof l);
    l.api = &api;
    l.surface = 1301;
    l.run = late_runner;
    assert(fake_bind(&api) == 0 && sl_open(&l) == 0);
    assert(l.lw == 1440 && l.lh == 540 && l.fx == 0 && l.fy == 0 && l.fw == 1440 && l.fh == 540);
    page = sl_back(&l);
    for (i = 0; i < SL_W * SL_H; ++i) page[i] = 0xff204060u;
    i = (int)l.back;
    assert(sl_post(&l) == 0);
    page = l.px[i];
    for (i = 0; i < 1440 * 540; ++i) assert(page[i] == 0xff204060u);   /* every point of the screen, no edge left */
    sl_close(&l);
    unsetenv("SCREEN_FAKE_LAYER");
}

int main(void) {
    sl_api api;
    sl_layer l;
    int i, turn;
    setenv("SCREEN_FAKE_DIR", "build", 1);
    memset(&l, 0, sizeof l);
    l.api = &api;
    l.surface = 1301;
    fake_setup(&l);
    assert(fake_bind(&api) == 0 && sl_open(&l) == 0);
    assert(l.lw == SL_W && l.lh == SL_H);
    for (turn = 1; turn <= 3; ++turn) {
        uint32_t *page = sl_back(&l);
        const unsigned shown = l.back;
        assert(page != l.px[0] && page != l.px[1]);
        for (i = 0; i < SL_W * SL_H; ++i) page[i] = 0xff000000u + (uint32_t)(i * turn);
        assert(sl_post(&l) == 0);
        assert(memcmp(l.px[shown], page, (size_t)SL_W * SL_H * 4u) == 0);   /* what is posted is the whole page */
    }
    sl_hide(&l);
    for (i = 0; i < SL_W * SL_H; ++i) assert(!l.px[l.back ^ 1u][i]);        /* hidden: see-through */
    sl_close(&l);
    wide_screen();
    puts("screen layer: drawn in ordinary memory, posted whole; 1440x540 filled to every edge, also when the first size answer is lost.");
    return 0;
}
