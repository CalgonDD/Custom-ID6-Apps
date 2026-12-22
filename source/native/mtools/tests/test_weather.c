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
static void paint(const wx_scene* s) {   /* the frame into img, as the car draws it */
    int i, x, y;
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x) { img[y][x][0] = 8 / 255.0f; img[y][x][1] = 9 / 255.0f; img[y][x][2] = 11 / 255.0f; }
    for (i = 0; i + 2 < s->ntris; i += 3) tri(&s->tris[i], &s->tris[i + 1], &s->tris[i + 2]);
    for (i = 0; i < s->npoints; ++i) flake(&s->points[i]);
}
static void render(const wx_scene* s, const char* path) {
    FILE* f;
    int i, x, y;
    paint(s);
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

static void run(int mode, int level, const char* outdir, const char* name) {
    const float dt = mode == WX_SNOW ? 1.0f / 20.0f : 1.0f / 30.0f;
    int seen = 0, lit = 0;
    float t, maxg = 0.0f;
    int built = 0, gone = 0, i, j, last[WX_SPOTS], frame = 0, maxv = 0, maxs = 0;
    wx_init(&sc, mode, level, W, H, 777u);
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

/* The effects added 2026-12-18: every frame inside the vertex buffer and the screen, never empty for long, and
 * each effect's own rule. `minutes` of simulated time; with outdir, a frame every 2 s for the first 12 s. */
static void run_fx(int mode, int level, float minutes, const char* outdir) {
    const float dt = 1.0f / (float)wx_fps(mode);
    const char* name = wx_mode_name[mode];
    int frame = 0, shown = 0, after = 0, i, maxv = 0, bad = 0, built = 0, gone = 0, last[WX_SPOTS] = {0};
    float t, maxg = 0.0f;
    wx_init(&sc, mode, level, W, H, 4242u);
    for (t = 0.0f; t < minutes * 60.0f; t += dt, ++frame) {
        int lit = 0;
        wx_step(&sc, dt);
        wx_build(&sc);
        if (sc.ntris > maxv) maxv = sc.ntris;
        CHECK(sc.ntris % 3 == 0 && sc.ntris < WX_MAX_VERTS, "%s/%d: %d vertices", name, level, sc.ntris);
        for (i = 0; i < sc.ntris && !bad; ++i) {
            const wx_vtx* v = &sc.tris[i];
            const char* why = 0;
            if (!(v->x > -400 && v->x < W + 400 && v->y > -400 && v->y < H + (mode == WX_WARP || mode == WX_FIREWORKS ? 400 : 50) && v->a >= 0.0f && v->a <= 1.0f)) why = "off the screen";
            else if (mode == WX_AURORA && v->y > H * 0.45f) why = "aurora below the top 45%";
            else if (mode == WX_FOG && (v->y < H * 0.4f || v->a > 0.35f)) why = "fog too high or too thick";
            else if (mode == WX_LIGHTS && v->y > H * 0.2f) why = "fairy lights below the top 20%";
            else if (mode == WX_BATS && (v->r > 0.45f || v->g > 0.45f || v->b > 0.45f)) why = "bat too bright";
            if (why) { CHECK(0, "%s/%d: %s: vertex %d at t=%.1f x %.1f y %.1f a %.2f", name, level, why, i, t, v->x, v->y, v->a); bad = 1; }
            if (v->a > 0.05f) lit = 1;
        }
        if (t > 5.0f) { ++after; shown += lit; }
        for (i = 0; i < WX_SPOTS; ++i) {
            if (sc.spots[i].phase == 2 && last[i] != 2) ++built;
            if (sc.spots[i].phase == 0 && last[i] == 3) ++gone;
            last[i] = sc.spots[i].phase;
        }
        for (i = 0; i < W; i += 7) if (wx_ground(&sc, (float)i) > maxg) maxg = wx_ground(&sc, (float)i);
        if (outdir && level == WX_MEDIUM && t < 12.0f && frame % (int)(2.0f / dt) == 0) {
            char path[512];
            snprintf(path, sizeof path, "%s/%s_%04d.ppm", outdir, name, frame);
            render(&sc, path);
        }
    }
    printf("%s (%s): %d pieces, max %d vertices, shown %.0f%% of the time, ground %.1f px\n", name, wx_level_name[level],
           sc.nbits, maxv, 100.0f * shown / (after ? after : 1), maxg);
    CHECK(sc.nbits == (mode == WX_FIREWORKS ? wx_fx_count(mode, level) * (WX_SPARKS + 1) : wx_fx_count(mode, level)),
          "%s/%d: %d pieces", name, level, sc.nbits);
    CHECK(shown >= after * (mode == WX_FIREWORKS ? 0.5f : 0.95f), "%s/%d: shown only %d of %d frames", name, level, shown, after);
    if (mode == WX_LEAVES && minutes >= 15.0f)
        CHECK(built >= 4 && gone >= 3, "leaves: piles should come and go (built %d, gone %d)", built, gone);
    if (mode != WX_LEAVES) CHECK(maxg == 0.0f && built == 0, "%s: must leave nothing at the bottom", name);
}

/* No flashing (owner rule): over 20 s at Heavy, the whole picture's brightness never jumps between two frames. */
static void no_flash(int mode) {
    const float dt = 1.0f / (float)wx_fps(mode);
    float t, prev = -1.0f, worst = 0.0f;
    int x, y;
    wx_init(&sc, mode, WX_HEAVY, W, H, 99u);
    for (t = 0.0f; t < 20.0f; t += dt) {
        double sum = 0.0;
        wx_step(&sc, dt);
        wx_build(&sc);
        paint(&sc);
        for (y = 0; y < H; y += 2)
            for (x = 0; x < W; x += 2) sum += (img[y][x][0] + img[y][x][1] + img[y][x][2]) / 3.0f;
        sum /= (double)(W / 2) * (H / 2);
        if (prev >= 0.0f && fabsf((float)sum - prev) > worst) worst = fabsf((float)sum - prev);
        prev = (float)sum;
    }
    printf("%s: biggest brightness change between two frames %.4f\n", wx_mode_name[mode], worst);
    CHECK(worst <= 0.02f, "%s flashes: brightness jumped %.4f between two frames", wx_mode_name[mode], worst);
}

/* The snowman: bottom-left, built in stages, stays, melts, builds again; faster in heavy snow; no mound on it. */
static float snowman_full_at(int level, int check) {
    const float dt = 1.0f / 20.0f;
    float t, full = -1.0f, top = 0.0f;
    int melted = 0, again = 0, i;
    wx_init(&sc, WX_SNOW, level, W, H, 31u);
    for (t = 0.0f; t < 900.0f; t += dt) {
        wx_step(&sc, dt);
        if (sc.snowman.stage >= 5.0f && full < 0.0f) full = t;
        if (sc.snowman.stage > top) top = sc.snowman.stage;
        if (full >= 0.0f && sc.snowman.stage == 0.0f) melted = 1;
        if (melted && sc.snowman.stage > 0.0f) again = 1;
        for (i = 0; check && i < WX_SPOTS; ++i)
            if (sc.spots[i].phase && sc.spots[i].hw > 0.0f && sc.spots[i].cx - sc.spots[i].hw < WX_SNOWMAN_RIGHT) {
                CHECK(0, "a snow mound at %.0f overlaps the snowman", sc.spots[i].cx);
                check = 0;
            }
        if (check && fmodf(t, 10.0f) < dt) {
            wx_build(&sc);
            CHECK(sc.ntris < WX_MAX_VERTS, "snowman + mounds: %d vertices", sc.ntris);
        }
    }
    if (check) {
        CHECK(top >= 5.0f && melted && again, "snowman: full %d, melted %d, built again %d", top >= 5.0f, melted, again);
        CHECK(WX_SNOWMAN_RIGHT < W * 0.2f, "snowman not in the bottom-left corner");
    }
    return full;
}

/* Names, levels and how much of each effect a level gives (Medium = the look before levels existed). */
static void check_levels(void) {
    static const int flakes[3] = {70, 140, 260}, meteors[3] = {4, 7, 10};
    int lv, last = 0;
    CHECK(wx_mode_from_name("snow") == WX_SNOW && wx_mode_from_name("bats") == WX_BATS &&
          wx_mode_from_name("meteor") == WX_METEOR && wx_mode_from_name("x") == -1 && wx_mode_from_name(0) == -1,
          "mode names");
    CHECK(wx_level_from_name("light") == WX_LIGHT && wx_level_from_name("medium") == WX_MEDIUM &&
          wx_level_from_name("heavy") == WX_HEAVY && wx_level_from_name("loud") == -1 && wx_level_from_name(0) == -1,
          "level names");
    CHECK(wx_fps(WX_SNOW) == 20 && wx_fps(WX_RAIN) == 30 && wx_fps(WX_METEOR) == 30, "frame rates");
    for (lv = WX_LIGHT; lv <= WX_HEAVY; ++lv) {
        wx_init(&sc, WX_SNOW, lv, W, H, 1u);
        CHECK(sc.nflakes == flakes[lv], "snow level %d: %d flakes", lv, sc.nflakes);
        wx_init(&sc, WX_METEOR, lv, W, H, 1u);
        CHECK(sc.nmeteors == meteors[lv], "meteor level %d: %d meteors", lv, sc.nmeteors);
        wx_init(&sc, WX_RAIN, lv, W, H, 1u);
        CHECK(sc.ndrops > last, "rain level %d: %d drops", lv, sc.ndrops);
        if (lv == WX_MEDIUM) CHECK(sc.ndrops == 366, "rain medium: %d drops (was 366)", sc.ndrops);
        last = sc.ndrops;
    }
}

int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : 0;
    check_levels();
    run(WX_SNOW, WX_MEDIUM, out, "snow");
    run(WX_RAIN, WX_MEDIUM, out, "rain");
    run(WX_METEOR, WX_MEDIUM, out, "meteor");
    run(WX_SNOW, WX_HEAVY, out, "snow_heavy");
    run(WX_RAIN, WX_HEAVY, out, "rain_heavy");
    run(WX_METEOR, WX_HEAVY, out, "meteor_heavy");
    {
        int m, lv;
        float light, heavy;
        for (m = WX_LEAVES; m < WX_MODES; ++m)
            for (lv = WX_LIGHT; lv <= WX_HEAVY; ++lv) run_fx(m, lv, lv == WX_MEDIUM ? 15.0f : 2.0f, out);
        for (lv = WX_LIGHT; lv < WX_HEAVY; ++lv)   /* more of it at each level */
            for (m = WX_LEAVES; m < WX_MODES; ++m)
                CHECK(wx_fx_count(m, lv) < wx_fx_count(m, lv + 1), "%s: level %d not less than %d", wx_mode_name[m], lv, lv + 1);
        no_flash(WX_FIREWORKS);
        no_flash(WX_LIGHTS);
        no_flash(WX_FIREFLIES);
        snowman_full_at(WX_MEDIUM, 1);
        light = snowman_full_at(WX_LIGHT, 0);
        heavy = snowman_full_at(WX_HEAVY, 0);
        printf("snowman finished after %.0f s (light) / %.0f s (heavy)\n", light, heavy);
        CHECK(heavy > 0.0f && light > heavy, "heavy snow should build the snowman faster (light %.0f, heavy %.0f)", light, heavy);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
