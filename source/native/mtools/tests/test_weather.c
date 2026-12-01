/* PC test for src/weather.h (the snow / rain the car draws): runs the real scene code, checks its rules, and with
 * an output folder renders frames the way the car's shaders do (premultiplied "over" blending, soft round flakes)
 * onto a dark iDrive-grey background, as PPM pictures.
 *   cc -O2 -Isrc tests/test_weather.c -lm -o test_weather && ./test_weather [OUTDIR] */
#include <stdio.h>
#include <stdlib.h>
#include "weather.h"

enum { W = 1280, H = 480 };
static float img[H][W][3];
static int fails;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void over(int x, int y, float r, float g, float b, float a) {   /* premultiplied source over */
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    img[y][x][0] = r + img[y][x][0] * (1.0f - a);
    img[y][x][1] = g + img[y][x][1] * (1.0f - a);
    img[y][x][2] = b + img[y][x][2] * (1.0f - a);
}
static void tri(const wx_vtx* a, const wx_vtx* b, const wx_vtx* c) {
    float minx = fminf(a->x, fminf(b->x, c->x)), maxx = fmaxf(a->x, fmaxf(b->x, c->x));
    float miny = fminf(a->y, fminf(b->y, c->y)), maxy = fmaxf(a->y, fmaxf(b->y, c->y));
    float d = (b->y - c->y) * (a->x - c->x) + (c->x - b->x) * (a->y - c->y);
    int x, y;
    if (fabsf(d) < 1e-6f) return;
    for (y = (int)floorf(miny); y <= (int)ceilf(maxy); ++y)
        for (x = (int)floorf(minx); x <= (int)ceilf(maxx); ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float l0 = ((b->y - c->y) * (px - c->x) + (c->x - b->x) * (py - c->y)) / d;
            float l1 = ((c->y - a->y) * (px - c->x) + (a->x - c->x) * (py - c->y)) / d, l2 = 1.0f - l0 - l1;
            if (l0 < 0 || l1 < 0 || l2 < 0) continue;
            over(x, y, l0 * a->r + l1 * b->r + l2 * c->r, l0 * a->g + l1 * b->g + l2 * c->g,
                 l0 * a->b + l1 * b->b + l2 * c->b, l0 * a->a + l1 * b->a + l2 * c->a);
        }
}
static void flake(const wx_point* p) {   /* the car's point shader: a = alpha * clamp((1 - d.d) * 2) */
    int x, y, r = (int)(p->size / 2.0f) + 1;
    for (y = (int)p->y - r; y <= (int)p->y + r; ++y)
        for (x = (int)p->x - r; x <= (int)p->x + r; ++x) {
            float dx = (x + 0.5f - p->x) / (p->size / 2.0f), dy = (y + 0.5f - p->y) / (p->size / 2.0f);
            float a = p->alpha * fmaxf(0.0f, fminf(1.0f, (1.0f - dx * dx - dy * dy) * 2.0f));
            over(x, y, 0.97f * a, 0.98f * a, a, a);
        }
}
static void render(const wx_scene* s, const char* path) {
    FILE* f;
    int i, x, y;
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x) { img[y][x][0] = 8 / 255.0f; img[y][x][1] = 9 / 255.0f; img[y][x][2] = 11 / 255.0f; }
    for (i = 0; i + 2 < s->ntris; i += 3) tri(&s->tris[i], &s->tris[i + 1], &s->tris[i + 2]);
    for (i = 0; i < s->npoints; ++i) flake(&s->points[i]);
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x) {
            unsigned char c[3];
            for (i = 0; i < 3; ++i) c[i] = (unsigned char)(fminf(1.0f, img[y][x][i]) * 255.0f + 0.5f);
            fwrite(c, 1, 3, f);
        }
    fclose(f);
}

static wx_scene sc;

static void run(int mode, const char* outdir, const char* name) {
    const float dt = mode == WX_SNOW ? 1.0f / 20.0f : 1.0f / 30.0f;
    int seen = 0, lit = 0;
    float t, maxg = 0.0f;
    int built = 0, gone = 0, i, j, last[WX_SPOTS], frame = 0, maxv = 0, maxs = 0;
    wx_init(&sc, mode, W, H, 140, 777u);
    for (i = 0; i < WX_SPOTS; ++i) last[i] = 0;
    for (t = 0.0f; t < 900.0f; t += dt, ++frame) {   /* 15 minutes */
        wx_step(&sc, dt);
        wx_build(&sc);
        if (sc.ntris > maxv) maxv = sc.ntris;
        if (sc.nsplash > maxs) maxs = sc.nsplash;
        for (i = 0; i < sc.nmeteors; ++i) {   /* meteors: count each one that lights up */
            if (sc.meteors[i].age >= 0.0f && sc.meteors[i].age < dt) ++seen;
            if (sc.meteors[i].age >= 0.0f) ++lit;
        }
        CHECK(sc.ntris % 3 == 0 && sc.ntris < WX_MAX_VERTS, "%s: %d vertices (buffer %d)", name, sc.ntris, WX_MAX_VERTS);
        for (i = 0; i < sc.ntris; ++i)
            if (!(sc.tris[i].x > -400 && sc.tris[i].x < W + 400 && sc.tris[i].y > -400 && sc.tris[i].y < H + (mode == WX_METEOR ? 400 : 50) &&
                  sc.tris[i].a >= 0.0f && sc.tris[i].a <= 1.0f)) {
                if (fails < 5) CHECK(0, "%s: bad vertex %d/%d at t=%.1f: x %.1f y %.1f a %.3f rgb %.3f %.3f %.3f", name, i,
                                     sc.ntris, t, sc.tris[i].x, sc.tris[i].y, sc.tris[i].a, sc.tris[i].r, sc.tris[i].g, sc.tris[i].b);
                else ++fails;
                break;
            }
        for (i = 0; i < WX_SPOTS; ++i) {
            const wx_spot* p = &sc.spots[i];
            if (p->phase == 2 && last[i] != 2) ++built;
            if (p->phase == 0 && last[i] == 3) ++gone;
            last[i] = p->phase;
            for (j = i + 1; j < WX_SPOTS; ++j)   /* spots never overlap */
                if (p->phase && sc.spots[j].phase && p->hw > 0 && sc.spots[j].hw > 0)
                    CHECK(fabsf(p->cx - sc.spots[j].cx) >= p->hw + sc.spots[j].hw, "%s: spots %d and %d overlap", name, i, j);
        }
        for (i = 0; i < W; i += 7) if (wx_ground(&sc, (float)i) > maxg) maxg = wx_ground(&sc, (float)i);
        if (outdir && (frame % (int)(30.0f / dt) == 0 || (t > 200.0f && t < 200.0f + dt * 8))) {
            char path[512];
            snprintf(path, sizeof path, "%s/%s_%04d.ppm", outdir, name, frame);
            if ((frame / (int)(30.0f / dt)) % 2 == 0 || t > 200.0f) render(&sc, path);
        }
    }
    if (mode == WX_METEOR) {
        printf("%s: %d meteors in 15 min (%.1f a minute), on average %.1f on screen; max %d vertices; ground %.1f px\n",
               name, seen, seen / 15.0f, (float)lit / frame, maxv, maxg);
        CHECK(seen > 15 * 60 && seen < 15 * 400, "%s: %d meteors in 15 min", name, seen);
        CHECK(maxg == 0.0f && built == 0, "%s: meteors must leave nothing at the bottom", name);
        return;
    }
    printf("%s: %d spots built up and %d went away in 15 min; highest %.1f px; max %d vertices, %d splashes\n",
           name, built, gone, maxg, maxv, maxs);
    CHECK(built >= 6 && gone >= 5, "%s: spots should come and go (built %d, gone %d)", name, built, gone);
    CHECK(maxg > 15.0f && maxg <= 36.0f, "%s: highest mound / deepest puddle %.1f px", name, maxg);
}

int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : 0;
    run(WX_SNOW, out, "snow");
    run(WX_RAIN, out, "rain");
    run(WX_METEOR, out, "meteor");
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
