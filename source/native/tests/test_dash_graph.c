/* The "last 8 seconds" history graphs (src/dash_view.h, 2026-12-22): the pack's optional graphs section, what a
 * sample is (a step picture or the number in a text), the 25-sample history with gaps, and the drawing inside the
 * graph's box only. Run from native/. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "dash_view.h"

enum { W = 320, H = 200 };
#define BG 0xFF101010u
#define LINE 0xFF40E080u
#define FILL 0x40104020u

static sp_pack pack;
static dv_tables tables;
static dv_history hist;
static uint32_t image[SP_MAX_MODEL];
static char text[SP_MAX_MODEL][DV_TEXT_MAX + 1];
static uint32_t frame[W * H], before[W * H];

/* A version-2 pack with no pictures, texts or letters, then `extra` words; returns dv_parse's answer. */
static int parse(const uint32_t *extra, size_t n) {
    uint32_t *w = (uint32_t *)malloc((9 + n) * 4u);
    const uint32_t head[9] = {SP_MAGIC, 2, BG, 0, 0, 0, 0, 0, 0};
    int rc;
    assert(w);
    memcpy(w, head, sizeof head);
    if (n) memcpy(w + 9, extra, n * 4u);
    sp_free(&pack);
    rc = sp_parse(&pack, w, 9 + n);
    assert(rc == 0);
    return dv_parse(&pack, &tables);
}

/* One graph: slot 7, box 100,50 200x80. */
static int one(uint32_t kind, uint32_t first, uint32_t count, uint32_t steps, int x, int y, int w, int h) {
    uint32_t g[12] = {1, 7, kind, first, count, steps, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, LINE, FILL};
    return parse(g, 12);
}

static void clear(void) {
    int i;
    for (i = 0; i < W * H; ++i) frame[i] = BG;
    memcpy(before, frame, sizeof frame);
}

static unsigned count_in(uint32_t colour, int x0, int y0, int x1, int y1) {
    unsigned n = 0;
    int x, y;
    for (y = y0; y < y1; ++y)
        for (x = x0; x < x1; ++x) n += frame[y * W + x] == colour;
    return n;
}

static void nothing_outside(int bx, int by, int bw, int bh) {
    int x, y;
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x)
            if (x < bx || y < by || x >= bx + bw || y >= by + bh) assert(frame[y * W + x] == before[y * W + x]);
}

static void parsing(void) {
    uint32_t many[1 + 17 * 11], g[12] = {1, 7, 1, 0, 0, 0, 100, 50, 200, 80, LINE, FILL};
    unsigned i;
    assert(parse(0, 0) == 0 && tables.ngraphs == 0);            /* no section: as before */
    assert(one(0, 58100, 21, 21, 100, 50, 200, 80) == 0 && tables.ngraphs == 1);
    assert(tables.graphs[0].slot == 7 && tables.graphs[0].kind == 0 && tables.graphs[0].first == 58100 &&
           tables.graphs[0].count == 21 && tables.graphs[0].steps == 21 && tables.graphs[0].x == 100 &&
           tables.graphs[0].y == 50 && tables.graphs[0].w == 200 && tables.graphs[0].h == 80 &&
           tables.graphs[0].line == LINE && tables.graphs[0].fill == FILL);
    assert(one(1, 0, 0, 0, 100, 50, 200, 80) == 0);             /* a number graph needs no steps */
    assert(one(3, 0, 0, 0, 100, 50, 200, 80) != 0);             /* unknown kind */
    assert(one(2, 9, 4, 0, 100, 50, 200, 80) == 0);             /* a track shape: texts 7..10, the dot in 9 */
    assert(one(2, 9, 0, 0, 100, 50, 200, 80) != 0);             /* a shape with no texts */
    assert(one(2, 9, 9, 0, 100, 50, 200, 80) != 0);             /* more than 8 */
    assert(one(2, SP_MAX_MODEL, 4, 0, 100, 50, 200, 80) != 0);  /* no such dot slot */
    assert(one(0, 58100, 21, 0, 100, 50, 200, 80) != 0);        /* picture steps: none */
    assert(one(1, 0, 0, 0, 100, 50, 0, 80) != 0);               /* no width */
    assert(one(1, 0, 0, 0, 100, 50, 200, 7) != 0);              /* too low for the dot */
    assert(one(1, 0, 0, 0, -1, 50, 200, 80) != 0);              /* off the screen */
    assert(one(1, 0, 0, 0, 100, 50, 5000, 80) != 0);
    g[1] = SP_MAX_MODEL;
    assert(parse(g, 12) != 0);                                  /* no such slot */
    g[1] = 7;
    assert(parse(g, 11) != 0 && parse(g, 13) != 0);             /* cut short; something after it */
    memset(many, 0, sizeof many);
    many[0] = 17;
    for (i = 0; i < 17; ++i) memcpy(many + 1 + 11 * i, g + 1, 11 * 4u);
    assert(parse(many, 1 + 17 * 11) != 0);                      /* more than 16 */
    many[0] = 16;
    assert(parse(many, 1 + 16 * 11) == 0 && tables.ngraphs == 16);
}

static void sampling(void) {
    const dv_graph *g = &tables.graphs[0];
    uint64_t now = 1000;
    int i;
    assert(one(0, 58100, 42, 21, 100, 50, 200, 80) == 0);       /* two picture sets of 21 steps */
    image[7] = 58105; assert(dv_graph_value(g, image, text) == 5);
    image[7] = 58100 + 21 + 3; assert(dv_graph_value(g, image, text) == 3);
    image[7] = 58099; assert(dv_graph_value(g, image, text) == DV_NONE);
    image[7] = 58142; assert(dv_graph_value(g, image, text) == DV_NONE);
    image[7] = 0; assert(dv_graph_value(g, image, text) == DV_NONE);

    assert(one(1, 0, 0, 0, 100, 50, 200, 80) == 0);
    strcpy(text[7], "22.5"); assert(dv_graph_value(g, image, text) == 22500);
    strcpy(text[7], "-3.25 psi"); assert(dv_graph_value(g, image, text) == -3250);
    strcpy(text[7], "88"); assert(dv_graph_value(g, image, text) == 88000);
    strcpy(text[7], "0.1239"); assert(dv_graph_value(g, image, text) == 123);
    strcpy(text[7], "2611 psi"); assert(dv_graph_value(g, image, text) == 2611000);
    strcpy(text[7], "--"); assert(dv_graph_value(g, image, text) == DV_NONE);
    strcpy(text[7], "-"); assert(dv_graph_value(g, image, text) == DV_NONE);
    strcpy(text[7], ""); assert(dv_graph_value(g, image, text) == DV_NONE);
    strcpy(text[7], "psi 5"); assert(dv_graph_value(g, image, text) == DV_NONE);

    /* one sample every 333 ms, the newest last; a page that is not up, or shows no number, leaves a gap */
    dv_history_clear(&hist);
    for (i = 0; i < DV_GRAPH_N; ++i) assert(hist.v[0][i] == DV_NONE);
    strcpy(text[7], "10");
    assert(dv_sample(&tables, &hist, image, text, now) == 1);
    assert(dv_sample(&tables, &hist, image, text, now + 100) == 0);
    assert(dv_sample(&tables, &hist, image, text, now + 332) == 0);
    strcpy(text[7], "--");
    assert(dv_sample(&tables, &hist, image, text, now + 333) == 1);
    strcpy(text[7], "-12.5");
    assert(dv_sample(&tables, &hist, image, text, now + 666) == 1);
    assert(dv_sample(&tables, &hist, 0, text, now + 999) == 1);
    strcpy(text[7], "11");
    assert(dv_sample(&tables, &hist, image, text, now + 1332) == 1);
    assert(hist.v[0][DV_GRAPH_N - 1] == 11000 && hist.v[0][DV_GRAPH_N - 2] == DV_NONE &&
           hist.v[0][DV_GRAPH_N - 3] == -12500 && hist.v[0][DV_GRAPH_N - 4] == DV_NONE &&
           hist.v[0][DV_GRAPH_N - 5] == 10000 && hist.v[0][DV_GRAPH_N - 6] == DV_NONE);
    for (i = 0; i < 40; ++i) dv_sample(&tables, &hist, image, text, now + 2000 + 333u * (unsigned)i);
    assert(hist.v[0][0] == 11000);                              /* 25 kept, the oldest first */
    assert(parse(0, 0) == 0 && dv_sample(&tables, &hist, image, text, now + 99999) == 0);   /* no graphs: no samples */
}

static void drawing(void) {
    int i, x, y;
    assert(parse(0, 0) == 0);                                   /* a page without graphs: untouched */
    clear();
    dv_graphs(&tables, &hist, frame, W, W, H);
    assert(memcmp(frame, before, sizeof frame) == 0);

    assert(one(1, 0, 0, 0, 100, 50, 200, 80) == 0);
    dv_history_clear(&hist);                                    /* no sample yet: nothing */
    dv_graphs(&tables, &hist, frame, W, W, H);
    assert(memcmp(frame, before, sizeof frame) == 0);

    for (i = 0; i < DV_GRAPH_N; ++i) hist.v[0][i] = 1000 * i;   /* a steady rise: low at the left, high at the right */
    dv_graphs(&tables, &hist, frame, W, W, H);
    nothing_outside(100, 50, 200, 80);
    assert(count_in(LINE, 100, 50, 300, 130) > 200);
    assert(count_in(LINE, 100, 110, 130, 130) > 0 && count_in(LINE, 100, 50, 130, 90) == 0);   /* left end: low */
    assert(count_in(LINE, 270, 50, 300, 70) > 0 && count_in(LINE, 270, 100, 300, 130) == 0);   /* right end: high */
    assert(count_in(LINE, 290, 50, 300, 60) >= 20);             /* the dot at the newest sample */
    for (x = 104; x < 296; ++x) {                               /* in every column: line, then fill down to the box's foot */
        for (y = 50; frame[y * W + x] != LINE; ++y) assert(y < 129 && frame[y * W + x] == BG);
        assert(frame[129 * W + x] == sp_over(FILL, BG));
    }

    clear();                                                    /* a gap: nothing in its columns */
    for (i = 10; i < 15; ++i) hist.v[0][i] = DV_NONE;
    dv_graphs(&tables, &hist, frame, W, W, H);
    nothing_outside(100, 50, 200, 80);
    assert(count_in(BG, 185, 50, 210, 130) == 25 * 80);
    assert(count_in(LINE, 100, 50, 170, 130) > 0 && count_in(LINE, 220, 50, 300, 130) > 0);

    clear();                                                    /* all the same: the line at mid height */
    for (i = 0; i < DV_GRAPH_N; ++i) hist.v[0][i] = -5000;
    dv_graphs(&tables, &hist, frame, W, W, H);
    assert(count_in(LINE, 100, 85, 280, 95) > 300 && count_in(LINE, 100, 50, 280, 85) == 0 &&
           count_in(LINE, 100, 95, 280, 130) == 0);

    assert(one(0, 58100, 21, 21, 100, 50, 200, 80) == 0);       /* picture steps: a fixed range, 0 at the foot */
    clear();
    for (i = 0; i < DV_GRAPH_N; ++i) hist.v[0][i] = 20;
    dv_graphs(&tables, &hist, frame, W, W, H);
    assert(count_in(LINE, 100, 50, 280, 60) > 300 && count_in(LINE, 100, 60, 280, 130) == 0);

    assert(one(1, 0, 0, 0, 250, 150, 200, 80) == 0);            /* a box past the frame's edge: clipped, no crash */
    clear();
    for (i = 0; i < DV_GRAPH_N; ++i) hist.v[0][i] = (i % 5) * 1000000;
    dv_graphs(&tables, &hist, frame, W, W, H);
    nothing_outside(250, 150, 70, 50);
    assert(count_in(LINE, 250, 150, W, H) > 0);
}

/* one point of a kind 2 shape: x * 512 + y in 3 characters */
static void put(char *out, unsigned x, unsigned y) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const unsigned v = x * 512u + y;
    out[0] = a[v >> 12 & 63]; out[1] = a[v >> 6 & 63]; out[2] = a[v & 63]; out[3] = 0;
}

static void shapes(void) {
    unsigned i;
    assert(one(2, 12, 2, 0, 100, 50, 100, 100) == 0);           /* texts 7 and 8, the dot in 12 */
    memset(text, 0, sizeof text);
    clear();
    dv_paths(&tables, text, frame, W, W, H);                    /* no points: nothing */
    assert(memcmp(frame, before, sizeof frame) == 0);
    /* a square, corners (0,0) (511,0) (511,511) (0,511), the first chunk; then garbage the screen must skip */
    put(text[7], 0, 0); put(text[7] + 3, 511, 0); put(text[7] + 6, 511, 511); put(text[7] + 9, 0, 511);
    strcpy(text[8], "!!");
    dv_paths(&tables, text, frame, W, W, H);
    nothing_outside(100, 50, 100, 100);
    assert(count_in(LINE, 100, 50, 200, 58) > 60);              /* the top edge */
    assert(count_in(LINE, 100, 142, 200, 150) > 60);            /* the bottom edge */
    assert(count_in(LINE, 100, 50, 108, 150) > 60);             /* the left edge: the loop closes */
    assert(count_in(LINE, 120, 70, 180, 130) == 0);             /* inside: empty */
    assert(count_in(FILL, 0, 0, W, H) == 0);
    put(text[12], 256, 256);                                    /* the car: a dot in the middle */
    clear();
    dv_paths(&tables, text, frame, W, W, H);
    {
        unsigned dot = 0;
        for (i = 0; i < (unsigned)(W * H); ++i) dot += frame[i] == sp_over(FILL, BG) || frame[i] == FILL;
        assert(dot >= 20 && count_in(BG, 145, 95, 156, 106) < 121);
    }
    assert(one(2, 12, 2, 0, 250, 150, 200, 80) == 0);           /* past the frame's edge: clipped, no crash */
    clear();
    dv_paths(&tables, text, frame, W, W, H);
    nothing_outside(250, 150, 70, 50);
    assert(one(1, 0, 0, 0, 100, 50, 200, 80) == 0);             /* a history graph is never drawn as a shape */
    clear();
    dv_paths(&tables, text, frame, W, W, H);
    assert(memcmp(frame, before, sizeof frame) == 0);
}

int main(void) {
    parsing();
    shapes();
    sampling();
    drawing();
    sp_free(&pack);
    printf("dash graphs: section parsed and checked; samples, gaps and the drawing inside its box.\n");
    return 0;
}
