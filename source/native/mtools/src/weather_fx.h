/* weather_fx.h: the snowman and the effects added 2026-12-18 (owner, docs/superpowers/specs/
 * 2026-12-18-mtools-effects-design.md). Included by weather.h after its drawing helpers; plain C, no graphics calls,
 * so tests/test_weather.c runs the very code the car runs.
 *
 *   snowman    snow only, bottom-left (WX_SNOWMAN_X): base, body, head, eyes and buttons, carrot nose, built over a
 *              few minutes (faster in heavy snow), stays, melts, builds again.
 *   leaves     autumn leaves (veined, two-sided) tumbling in a gusting wind, piling up in leafy heaps along the bottom
 *   blossom    pink petals with a notched tip, fluttering on the wind
 *   fireflies  glowing dots wandering, each glowing up slowly and fading, with a soft halo
 *   warp       stars streaming out from the screen centre, white, ice blue and a few warm ones
 *   aurora     curtains of light with rippling rays, green below fading to violet, over slowly twinkling stars
 *   fog        soft banks drifting at different speeds, wispy at the edges
 *   fireworks  rockets, then bursts (full spheres or rings, often two colours) that open over 0.4 s, white-hot first,
 *              droop and cool to embers, leaving a faint haze (never a flash)
 *   bubbles    soap bubbles: a rainbow rim, a window reflection, wobbling; popping into droplets
 *   confetti   strips, squares and a few shiny ones, flipping and fluttering (dark back, catching the light)
 *   lights     fairy lights: glass bulbs on a gently swaying wire, a slow wave of brightness travelling along
 *   bats       bats with scalloped wings, flapping then gliding, near ones bigger
 *
 * Every effect keeps its pieces in s->bits; what each wx_bit field means depends on the effect (noted per effect). */
#ifndef WEATHER_FX_H
#define WEATHER_FX_H

static float wx_clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

/* A solid disc: colour `in` at the middle, `out` at the rim (a triangle fan), alpha a everywhere. */
static void wx_disc(wx_scene* s, float x, float y, float r, const float* in, const float* out, float a) {
    float px = x + r, py = y;
    int i;
    if (r <= 0.2f || a <= 0.0f || s->ntris + 16 * 3 > WX_MAX_VERTS) return;
    for (i = 1; i <= 16; ++i) {
        float t = 6.2832f * (float)i / 16.0f, qx = x + cosf(t) * r, qy = y + sinf(t) * r;
        wx_v(s, x, y, in[0], in[1], in[2], a);
        wx_v(s, px, py, out[0], out[1], out[2], a);
        wx_v(s, qx, qy, out[0], out[1], out[2], a);
        px = qx; py = qy;
    }
}
static void wx_tri(wx_scene* s, float x0, float y0, float x1, float y1, float x2, float y2, const float* c, float a) {
    if (a <= 0.0f || s->ntris + 3 > WX_MAX_VERTS) return;
    wx_v(s, x0, y0, c[0], c[1], c[2], a);
    wx_v(s, x1, y1, c[0], c[1], c[2], a);
    wx_v(s, x2, y2, c[0], c[1], c[2], a);
}
/* A rectangle of half-size hw x hh turned by `angle`. */
static void wx_rect(wx_scene* s, float x, float y, float hw, float hh, float angle, const float* c, float a) {
    const float ux = cosf(angle), uy = sinf(angle);
    float p0[6] = {x - ux * hw + uy * hh, y - uy * hw - ux * hh, c[0], c[1], c[2], a};
    float p1[6] = {x + ux * hw + uy * hh, y + uy * hw - ux * hh, c[0], c[1], c[2], a};
    float p2[6] = {x - ux * hw - uy * hh, y - uy * hw + ux * hh, c[0], c[1], c[2], a};
    float p3[6] = {x + ux * hw - uy * hh, y + uy * hw + ux * hh, c[0], c[1], c[2], a};
    if (a > 0.0f) wx_quad(s, p0, p1, p2, p3);
}

/* ---- the snowman ---- */
#define WX_SNOWMAN_STAY 360.0f
static void wx_snowman_init(wx_scene* s) {
    wx_snowman* m = &s->snowman;
    m->x = WX_SNOWMAN_X;
    m->phase = 0; m->t = 0.0f; m->stage = 0.0f; m->wait = 20.0f;   /* the snow gets going first */
    m->build = s->level == WX_HEAVY ? 120.0f : s->level == WX_LIGHT ? 270.0f : 180.0f;
    m->melt = 30.0f;
}
static void wx_snowman_step(wx_scene* s, float dt) {
    wx_snowman* m = &s->snowman;
    m->t += dt;
    switch (m->phase) {
    case 0: if (m->t >= m->wait) { m->phase = 1; m->t = 0.0f; } return;
    case 1:
        m->stage = 5.0f * fminf(1.0f, m->t / m->build);
        if (m->t >= m->build) { m->phase = 2; m->t = 0.0f; }
        return;
    case 2: if (m->t >= WX_SNOWMAN_STAY) { m->phase = 3; m->t = 0.0f; } return;
    default:
        if (m->t >= m->melt) { m->phase = 0; m->t = 0.0f; m->stage = 0.0f; m->wait = 60.0f; }
        return;
    }
}
static void wx_build_snowman(wx_scene* s) {
    static const float in[3] = {0.98f, 0.99f, 1.0f}, out[3] = {0.80f, 0.85f, 0.95f};
    static const float coal[3] = {0.10f, 0.10f, 0.12f}, carrot[3] = {1.0f, 0.55f, 0.10f};
    const wx_snowman* m = &s->snowman;
    float part[5], melt, scale, alpha, sink, rb, rm, rh, yb, ym, yh, x = m->x;
    int i;
    if (m->stage <= 0.0f) return;
    for (i = 0; i < 5; ++i) part[i] = wx_clamp01(m->stage - (float)i);
    melt = m->phase == 3 ? 1.0f - wx_clamp01(m->t / m->melt) : 1.0f;
    scale = 0.5f + 0.5f * melt;
    alpha = 0.95f * melt;
    sink = (1.0f - melt) * 20.0f;
    rb = 34.0f * part[0] * scale; rm = 25.0f * part[1] * scale; rh = 18.0f * part[2] * scale;
    yb = s->h - rb * 0.8f + sink;
    ym = yb - rb * 0.8f - rm * 0.75f;
    yh = ym - rm * 0.8f - rh * 0.75f;
    wx_disc(s, x, yb, rb, in, out, alpha);
    wx_disc(s, x, ym, rm, in, out, alpha);
    wx_disc(s, x, yh, rh, in, out, alpha);
    if (part[3] > 0.0f) {   /* coal eyes and three buttons */
        const float a = alpha * part[3];
        wx_disc(s, x - rh * 0.35f, yh - rh * 0.2f, 2.6f * scale, coal, coal, a);
        wx_disc(s, x + rh * 0.35f, yh - rh * 0.2f, 2.6f * scale, coal, coal, a);
        for (i = -1; i <= 1; ++i) wx_disc(s, x, ym + (float)i * rm * 0.4f, 2.8f * scale, coal, coal, a);
    }
    if (part[4] > 0.0f)     /* the carrot grows out of the face */
        wx_tri(s, x + rh * 0.1f, yh - 2.0f, x + rh * 0.1f, yh + 3.0f, x + rh * 0.1f + 14.0f * part[4] * scale, yh + 1.0f,
               carrot, alpha);
}

/* ---- the newer effects (reworked 2026-12-18 for quality: depth, real shapes, soft light; still nothing flashes) ---- */
/* How many pieces each effect has at Light / Medium / Heavy (fireworks: bursts at a time, WX_SPARKS + 1 bits each). */
static int wx_fx_count(int mode, int level) {
    static const int n[WX_MODES][3] = {
        {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
        {25, 50, 90},     /* leaves */
        {40, 80, 150},    /* blossom */
        {15, 30, 55},     /* fireflies */
        {60, 120, 220},   /* warp stars */
        {2, 3, 4},        /* aurora curtains */
        {3, 5, 7},        /* fog banks */
        {1, 2, 4},        /* fireworks at a time */
        {10, 20, 40},     /* bubbles */
        {60, 120, 220},   /* confetti */
        {18, 26, 36},     /* fairy light bulbs */
        {3, 6, 10},       /* bats */
    };
    return mode >= 0 && mode < WX_MODES ? n[mode][level] : 0;
}
#define WX_SPARKS 60

static float wx_hash(unsigned n) {   /* a fixed "random" 0..1 for things that must not change frame to frame */
    n = (n << 13) ^ n;
    n = n * (n * n * 15731u + 789221u) + 1376312589u;
    return (float)(n & 0x7fffffffu) / 2147483647.0f;
}
static float wx_smooth(float e0, float e1, float v) { const float t = wx_clamp01((v - e0) / (e1 - e0)); return t * t * (3.0f - 2.0f * t); }
static void wx_mix(float* out, const float* a, const float* b, float t) {
    out[0] = a[0] + (b[0] - a[0]) * t; out[1] = a[1] + (b[1] - a[1]) * t; out[2] = a[2] + (b[2] - a[2]) * t;
}
static void wx_colour(wx_bit* b, const float (*pal)[3], int count, wx_scene* s) {
    const int c = (int)(wx_rnd(s) * ((float)count - 0.001f));
    b->r = pal[c][0]; b->g = pal[c][1]; b->b = pal[c][2];
}
/* A filled ellipse (radii rx, ry, turned by ang) as a fan of `segs` triangles: colour/alpha `ci`/`ai` in the middle,
   `co`/`ao` at the rim. A soft glow is ao = 0. */
static void wx_fan(wx_scene* s, float x, float y, float rx, float ry, float ang, int segs, const float* ci, float ai,
                   const float* co, float ao) {
    const float ca = cosf(ang), sa = sinf(ang);
    float px = x + ca * rx, py = y + sa * rx;
    int i;
    if ((ai <= 0.003f && ao <= 0.003f) || rx <= 0.1f || s->ntris + segs * 3 > WX_MAX_VERTS) return;
    for (i = 1; i <= segs; ++i) {
        const float t = 6.2832f * (float)i / (float)segs, ex = cosf(t) * rx, ey = sinf(t) * ry;
        const float qx = x + ca * ex - sa * ey, qy = y + sa * ex + ca * ey;
        wx_v(s, x, y, ci[0], ci[1], ci[2], ai);
        wx_v(s, px, py, co[0], co[1], co[2], ao);
        wx_v(s, qx, qy, co[0], co[1], co[2], ao);
        px = qx; py = qy;
    }
}
/* A shape given as an outline (local x along `ang`, y across), filled as a fan from local (cx, 0). */
static void wx_shape(wx_scene* s, float x, float y, float ang, const float (*pts)[2], int n, float cx, const float* ci,
                     const float* co, float a) {
    const float ca = cosf(ang), sa = sinf(ang), mx = x + ca * cx, my = y + sa * cx;
    int i;
    if (a <= 0.003f || s->ntris + n * 3 > WX_MAX_VERTS) return;
    for (i = 0; i < n; ++i) {
        const float* p = pts[i];
        const float* q = pts[(i + 1) % n];
        wx_v(s, mx, my, ci[0], ci[1], ci[2], a);
        wx_v(s, x + ca * p[0] - sa * p[1], y + sa * p[0] + ca * p[1], co[0], co[1], co[2], a);
        wx_v(s, x + ca * q[0] - sa * q[1], y + sa * q[0] + ca * q[1], co[0], co[1], co[2], a);
    }
}

/* A leaf: pointed oval, lighter in the middle, a darker midrib and stem. flip: the turn about its long axis
   (edge-on at cos 0; the paler, duller back shows when cos < 0). */
static void wx_leaf(wx_scene* s, float x, float y, float len, float wid, float ang, float flip, const float* col, float a,
                    int detail) {
    const float c = cosf(flip), w = wid * fabsf(c) + 0.4f, ca = cosf(ang), sa = sinf(ang);
    const float pts[6][2] = {{len, 0.0f}, {0.35f * len, w * 0.95f}, {-0.45f * len, w * 0.75f},
                             {-len, 0.0f}, {-0.45f * len, -w * 0.75f}, {0.35f * len, -w * 0.95f}};
    float face[3], ci[3], co[3], vein[3];
    const float grey[3] = {0.55f, 0.42f, 0.30f};
    wx_mix(face, col, grey, c < 0.0f ? 0.35f : 0.0f);
    ci[0] = fminf(1.0f, face[0] * 1.15f + 0.05f); ci[1] = fminf(1.0f, face[1] * 1.15f + 0.04f); ci[2] = face[2] * 1.1f;
    co[0] = face[0] * 0.8f; co[1] = face[1] * 0.78f; co[2] = face[2] * 0.75f;
    vein[0] = face[0] * 0.5f; vein[1] = face[1] * 0.45f; vein[2] = face[2] * 0.4f;
    wx_shape(s, x, y, ang, pts, 6, -0.1f * len, ci, co, a);
    if (!detail) return;
    wx_soft_line(s, x - ca * len, y - sa * len, x + ca * len * 0.85f, y + sa * len * 0.85f, 0.7f, vein, a * 0.55f, a * 0.25f);
    wx_soft_line(s, x - ca * len, y - sa * len, x - ca * len * 1.4f, y - sa * len * 1.4f, 0.9f, vein, a, a);   /* the stem */
}
/* A blossom petal: teardrop with a small notch at the tip, deeper pink at the base, nearly white at the edge. */
static void wx_petal(wx_scene* s, float x, float y, float len, float wid, float ang, float flip, float a) {
    static const float base[3] = {0.98f, 0.55f, 0.70f}, edge[3] = {1.0f, 0.90f, 0.94f}, back[3] = {0.93f, 0.78f, 0.84f};
    const float c = cosf(flip), w = wid * (0.25f + 0.75f * fabsf(c));
    const float pts[10][2] = {{-len, 0.0f}, {-0.3f * len, 0.6f * w}, {0.3f * len, w}, {0.8f * len, 0.75f * w},
                              {1.0f * len, 0.3f * w}, {0.8f * len, 0.0f}, {1.0f * len, -0.3f * w},
                              {0.8f * len, -0.75f * w}, {0.3f * len, -w}, {-0.3f * len, -0.6f * w}};
    wx_shape(s, x, y, ang, pts, 10, -0.35f * len, c < 0.0f ? back : base, edge, a);
}

/* A new piece for the current effect; `anywhere`: placed anywhere on the screen (the first frame), else at its start.
   z is depth (0 far: smaller, dimmer, slower; 1 near). */
static void wx_fx_new(wx_scene* s, wx_bit* b, int anywhere) {
    static const float leaf[6][3] = {{0.93f, 0.48f, 0.12f}, {0.80f, 0.20f, 0.10f}, {0.62f, 0.36f, 0.14f},
                                     {0.92f, 0.70f, 0.18f}, {0.86f, 0.33f, 0.09f}, {0.55f, 0.52f, 0.16f}};
    static const float bright[7][3] = {{0.95f, 0.22f, 0.30f}, {1.0f, 0.82f, 0.15f}, {0.25f, 0.82f, 0.40f},
                                       {0.25f, 0.55f, 1.0f}, {1.0f, 0.42f, 0.78f}, {1.0f, 0.55f, 0.12f}, {0.6f, 0.4f, 1.0f}};
    static const float gold[2][3] = {{1.0f, 0.82f, 0.38f}, {0.85f, 0.88f, 0.95f}};
    static const float sky[3][3] = {{0.25f, 1.0f, 0.55f}, {0.20f, 0.95f, 0.75f}, {0.40f, 1.0f, 0.45f}};
    const float w = s->w, h = s->h;
    memset(b, 0, sizeof *b);
    b->phase = wx_rnd(s) * 6.2832f;
    b->z = wx_rnd(s);
    switch (s->mode) {
    case WX_LEAVES:    /* size: half length; spin: flip speed; angle: the flip; life: turn in the plane */
        b->x = wx_range(s, -40.0f, w); b->y = anywhere ? wx_rnd(s) * h : -20.0f - wx_rnd(s) * 60.0f;
        b->size = 7.0f + b->z * 8.0f; b->vx = wx_range(s, -10.0f, 25.0f); b->vy = 30.0f + b->z * 40.0f;
        b->spin = wx_range(s, 1.5f, 4.0f) * (wx_rnd(s) < 0.5f ? -1.0f : 1.0f); b->angle = wx_rnd(s) * 6.2832f;
        b->life = wx_rnd(s) * 6.2832f; b->alpha = 0.6f + 0.38f * b->z;
        wx_colour(b, leaf, 6, s);
        b->r *= 0.7f + 0.3f * b->z; b->g *= 0.7f + 0.3f * b->z; b->b *= 0.7f + 0.3f * b->z;
        break;
    case WX_BLOSSOM:
        if (anywhere) { b->x = wx_rnd(s) * w; b->y = wx_rnd(s) * h; }
        else if (wx_rnd(s) < 0.6f) { b->x = wx_range(s, -100.0f, w); b->y = -10.0f; }
        else { b->x = -10.0f; b->y = wx_rnd(s) * h * 0.7f; }
        b->size = 3.5f + b->z * 4.0f; b->vx = 20.0f + b->z * 40.0f; b->vy = 14.0f + b->z * 24.0f;
        b->spin = wx_range(s, 1.0f, 3.0f); b->angle = wx_rnd(s) * 6.2832f; b->life = wx_rnd(s) * 6.2832f;
        b->alpha = 0.55f + 0.4f * b->z;
        break;
    case WX_CONFETTI:   /* angle: the flip; life: turn in the plane; state: 0 strip, 1 square, 2 shiny */
        b->x = wx_rnd(s) * w; b->y = anywhere ? wx_rnd(s) * h : -10.0f - wx_rnd(s) * 40.0f;
        b->size = 3.0f + b->z * 4.0f; b->vx = wx_range(s, -15.0f, 15.0f); b->vy = 55.0f + b->z * 55.0f;
        b->spin = wx_range(s, 3.0f, 8.0f); b->angle = wx_rnd(s) * 6.2832f; b->life = wx_rnd(s) * 6.2832f;
        b->alpha = 0.65f + 0.33f * b->z;
        b->state = wx_rnd(s) < 0.12f ? 2 : wx_rnd(s) < 0.35f ? 1 : 0;
        if (b->state == 2) wx_colour(b, gold, 2, s); else wx_colour(b, bright, 7, s);
        break;
    case WX_FIREFLIES:  /* life: blink period; spin: how long it lives; size: glow radius */
        b->x = wx_rnd(s) * w; b->y = wx_range(s, h * 0.2f, h * 0.88f);
        b->size = 6.0f + b->z * 10.0f; b->life = wx_range(s, 2.5f, 5.0f); b->spin = wx_range(s, 25.0f, 45.0f);
        b->vx = wx_range(s, 0.3f, 0.7f); b->vy = wx_range(s, 0.2f, 0.5f);   /* wander rates */
        b->age = anywhere ? wx_rnd(s) * b->spin : 0.0f;
        break;
    case WX_WARP:       /* x: distance from the centre; angle: direction; size: brightness; state: tint */
        b->angle = wx_rnd(s) * 6.2832f;
        b->x = anywhere ? wx_rnd(s) * w * 0.5f : wx_rnd(s) * 40.0f;
        b->size = wx_range(s, 0.45f, 1.0f);
        b->state = wx_rnd(s) < 0.65f ? 0 : wx_rnd(s) < 0.75f ? 1 : 2;   /* white, ice blue, faint warm */
        break;
    case WX_AURORA:     /* y: top of the curtain; size: its height; vx: wave speed */
        b->y = wx_range(s, h * 0.03f, h * 0.10f); b->size = wx_range(s, h * 0.16f, h * 0.24f);
        b->vx = wx_range(s, 0.10f, 0.25f); b->alpha = wx_range(s, 0.28f, 0.40f);
        wx_colour(b, sky, 3, s);
        break;
    case WX_FOG:        /* y: middle of the bank; size: its thickness; vx: drift */
        b->size = wx_range(s, 50.0f, 90.0f);
        b->y = fminf(wx_range(s, h * 0.58f, h * 0.92f), h - b->size * 0.3f);
        b->vx = (6.0f + b->z * 16.0f) * (wx_rnd(s) < 0.5f ? -1.0f : 1.0f); b->alpha = 0.10f + 0.12f * b->z;
        break;
    case WX_BUBBLES:    /* size: radius; angle: the height where it pops; state 1 = popped (age since) */
        b->size = (10.0f + wx_rnd(s) * 14.0f) * (0.6f + 0.4f * b->z);
        b->x = wx_rnd(s) * w; b->y = anywhere ? wx_range(s, h * 0.3f, h) : h + b->size * 0.8f;
        b->vy = -(20.0f + b->z * 35.0f);
        b->angle = wx_range(s, h * 0.05f, h * 0.6f);
        break;
    case WX_BATS:       /* age < 0: waiting off the screen; y: the path's middle; size: half the wingspan; angle: flap */
        b->vx = (70.0f + b->z * 90.0f) * (wx_rnd(s) < 0.5f ? -1.0f : 1.0f);
        b->x = b->vx > 0.0f ? -50.0f : w + 50.0f;
        if (anywhere) b->x = wx_rnd(s) * w;
        b->y = wx_range(s, h * 0.12f, h * 0.6f); b->size = 14.0f + b->z * 18.0f;
        b->life = wx_range(s, 1.2f, 2.2f);   /* flapping time before a glide */
        b->age = anywhere ? 0.0f : -wx_range(s, 0.0f, 6.0f);
        break;
    default: break;
    }
}

static void wx_firework_wait(wx_scene* s, wx_bit* rocket, int first) {
    memset(rocket, 0, sizeof *rocket);
    rocket->state = 0;
    rocket->age = -wx_range(s, first ? 0.0f : 0.6f, first ? 2.0f : 2.6f);
}
static void wx_firework_launch(wx_scene* s, wx_bit* rocket) {
    static const float pal[7][3] = {{1.0f, 0.78f, 0.30f}, {1.0f, 0.30f, 0.30f}, {0.35f, 1.0f, 0.45f}, {0.40f, 0.60f, 1.0f},
                                    {0.85f, 0.40f, 1.0f}, {1.0f, 0.95f, 0.85f}, {0.30f, 0.95f, 1.0f}};
    rocket->state = 1;
    rocket->x = wx_range(s, s->w * 0.12f, s->w * 0.88f); rocket->y = s->h + 10.0f;
    rocket->vy = -wx_range(s, 330.0f, 420.0f); rocket->vx = wx_range(s, -25.0f, 25.0f);
    rocket->angle = wx_range(s, s->h * 0.14f, s->h * 0.42f);   /* where it bursts */
    rocket->size = wx_range(s, 150.0f, 230.0f);                  /* burst speed: how wide it opens */
    rocket->spin = wx_rnd(s) < 0.25f ? 1.0f : 0.0f;              /* 1: a ring burst, else a full sphere */
    wx_colour(rocket, pal, 7, s);
    {   /* the inner colour: often a second one */
        const int c = (int)(wx_rnd(s) * 6.999f);
        rocket->phase = (float)c;
    }
}
static void wx_firework_burst(wx_scene* s, wx_bit* rocket) {
    static const float pal[7][3] = {{1.0f, 0.78f, 0.30f}, {1.0f, 0.30f, 0.30f}, {0.35f, 1.0f, 0.45f}, {0.40f, 0.60f, 1.0f},
                                    {0.85f, 0.40f, 1.0f}, {1.0f, 0.95f, 0.85f}, {0.30f, 0.95f, 1.0f}};
    const float* inner = pal[(int)rocket->phase];
    int i;
    rocket->state = 2; rocket->age = 0.0f;
    for (i = 1; i <= WX_SPARKS; ++i) {
        wx_bit* p = rocket + i;
        const float t = 6.2832f * (float)i / WX_SPARKS + wx_range(s, -0.05f, 0.05f), u = wx_range(s, -1.0f, 1.0f);
        const float v = rocket->size * (rocket->spin > 0.5f ? wx_range(s, 0.95f, 1.0f) : sqrtf(1.0f - u * u)) * wx_range(s, 0.9f, 1.05f);
        const int in = rocket->spin < 0.5f && v < rocket->size * 0.55f;
        memset(p, 0, sizeof *p);
        p->x = rocket->x; p->y = rocket->y; p->vx = cosf(t) * v + rocket->vx; p->vy = sinf(t) * v + rocket->vy * 0.2f;
        p->life = wx_range(s, 1.6f, 2.3f);
        p->r = in ? inner[0] : rocket->r; p->g = in ? inner[1] : rocket->g; p->b = in ? inner[2] : rocket->b;
    }
}
/* A spark's brightness at its age: opens over 0.4 s (no flash), holds, then fades. */
static float wx_spark_bright(const wx_bit* p) {
    const float in = wx_smooth(0.0f, 0.4f, p->age), out = 1.0f - wx_smooth(p->life * 0.45f, p->life, p->age);
    return in * out;
}

static void wx_fx_init(wx_scene* s) {
    static const float pal[6][3] = {{1.0f, 0.22f, 0.18f}, {0.25f, 1.0f, 0.35f}, {0.30f, 0.50f, 1.0f}, {1.0f, 0.78f, 0.25f},
                                    {1.0f, 0.40f, 0.75f}, {1.0f, 0.86f, 0.62f}};
    int i, n = wx_fx_count(s->mode, s->level);
    if (s->mode == WX_FIREWORKS) {
        s->nbits = n * (WX_SPARKS + 1);
        for (i = 0; i < n; ++i) wx_firework_wait(s, &s->bits[i * (WX_SPARKS + 1)], 1);
        return;
    }
    if (n > WX_MAX_BITS) n = WX_MAX_BITS;
    s->nbits = n;
    for (i = 0; i < n; ++i) {
        wx_fx_new(s, &s->bits[i], 1);
        if (s->mode == WX_LIGHTS) {   /* evenly along the wire, the colours in turn */
            s->bits[i].x = ((float)i + 0.5f) / (float)n * s->w;
            s->bits[i].r = pal[i % 6][0]; s->bits[i].g = pal[i % 6][1]; s->bits[i].b = pal[i % 6][2];
        }
    }
}

static void wx_fx_step(wx_scene* s, float dt) {
    int i, k;
    const float w = s->w, h = s->h, t = s->time;
    const float gust = 22.0f * sinf(t * 0.21f) + 14.0f * sinf(t * 0.57f + 1.3f) + 8.0f * sinf(t * 1.31f + 0.4f);   /* the wind */
    if (s->mode == WX_FIREWORKS) {
        for (k = 0; k + WX_SPARKS < s->nbits; k += WX_SPARKS + 1) {
            wx_bit* r = &s->bits[k];
            r->age += dt;
            if (r->state == 0) { if (r->age >= 0.0f) wx_firework_launch(s, r); continue; }
            if (r->state == 1) {
                r->vy *= 1.0f - 0.9f * dt;   /* slows as it climbs */
                r->x += r->vx * dt; r->y += r->vy * dt;
                if (r->y <= r->angle || r->vy > -70.0f) wx_firework_burst(s, r);
                continue;
            }
            {
                int alive = 0;
                for (i = 1; i <= WX_SPARKS; ++i) {
                    wx_bit* p = r + i;
                    const float drag = 1.0f - 1.1f * dt;
                    p->age += dt;
                    p->vx *= drag; p->vy = p->vy * drag + 55.0f * dt;   /* gravity: the burst droops */
                    p->x += p->vx * dt; p->y += p->vy * dt;
                    if (p->age < p->life) alive = 1;
                }
                if (!alive && r->age > 3.2f) wx_firework_wait(s, r, 0);   /* the smoke has gone too */
            }
        }
        return;
    }
    for (i = 0; i < s->nbits; ++i) {
        wx_bit* b = &s->bits[i];
        switch (s->mode) {
        case WX_LEAVES: {
            const float flat = fabsf(cosf(b->angle));   /* a leaf lying flat falls slower and drifts more */
            b->x += (b->vx + gust * (0.5f + b->z) + 28.0f * sinf(t * 1.1f + b->phase) * flat) * dt;
            b->y += b->vy * (0.55f + 0.45f * (1.0f - flat)) * dt;
            b->angle += b->spin * dt;
            b->life += 0.6f * sinf(t * 0.9f + b->phase) * dt;
            if (b->y > h + 20.0f || (b->x >= 0.0f && b->x < w && b->y > h - wx_ground(s, b->x) + 2.0f) || b->x < -80.0f ||
                b->x > w + 80.0f)
                wx_fx_new(s, b, 0);   /* fell off, or landed on a pile */
            break;
        }
        case WX_BLOSSOM:
            b->x += (b->vx + gust * (0.4f + b->z) + 12.0f * sinf(t * 1.1f + b->phase)) * dt;
            b->y += (b->vy + 14.0f * sinf(t * 1.7f + b->phase)) * dt;
            b->angle += b->spin * dt;
            b->life += 0.8f * sinf(t * 0.7f + b->phase) * dt;
            if (b->x > w + 20.0f || b->y > h + 20.0f) wx_fx_new(s, b, 0);
            break;
        case WX_CONFETTI: {
            const float flat = fabsf(cosf(b->angle));
            b->x += (b->vx + 0.4f * gust + 30.0f * sinf(t * 2.0f + b->phase) * flat) * dt;
            b->y += b->vy * (0.5f + 0.5f * (1.0f - flat)) * dt;
            b->angle += b->spin * dt;
            b->life += 1.2f * sinf(t * 1.3f + b->phase) * dt;
            if (b->y > h + 20.0f) wx_fx_new(s, b, 0);
            break;
        }
        case WX_FIREFLIES:
            b->x += (14.0f * sinf(t * b->vx + b->phase) + 8.0f * sinf(t * b->vx * 2.3f + b->phase * 1.7f)) * dt;
            b->y += (10.0f * sinf(t * b->vy + b->phase * 1.3f) + 5.0f * cosf(t * b->vy * 2.9f + b->phase) - 2.5f) * dt;
            b->age += dt;
            if (b->age > b->spin || b->x < -30.0f || b->x > w + 30.0f || b->y < h * 0.05f || b->y > h - 10.0f) wx_fx_new(s, b, 0);
            break;
        case WX_WARP:
            b->x += (30.0f + b->x * 1.6f) * dt;
            {   /* gone once its tail has left the screen */
                const float d = b->x - (3.0f + b->x * 0.16f), tx = w * 0.5f + cosf(b->angle) * d, ty = h * 0.5f + sinf(b->angle) * d;
                if (tx < 0.0f || tx > w || ty < 0.0f || ty > h) wx_fx_new(s, b, 0);
            }
            break;
        case WX_BUBBLES:
            if (b->state == 0) {
                b->y += b->vy * dt;
                b->x += (14.0f * cosf(t * 1.2f + b->phase) + 0.3f * gust) * dt;
                if (b->y <= b->angle) { b->state = 1; b->age = 0.0f; }
            } else if ((b->age += dt) >= 0.6f) {
                wx_fx_new(s, b, 0);
            }
            break;
        case WX_BATS:
            b->age += dt;
            if (b->age < 0.0f) break;
            b->x += b->vx * dt;
            {   /* flap for a while, then glide with the wings held out, then flap again */
                const float cyc = fmodf(b->age, b->life + 0.9f);
                if (cyc < b->life) b->angle += (9.0f + 4.0f * b->z) * dt;
                else {   /* glide: ease the wings to just above level */
                    const float target = 0.2014f + 6.2832f * floorf(b->angle / 6.2832f + 0.5f);
                    b->angle += (target - b->angle) * fminf(1.0f, 4.0f * dt);
                }
            }
            if ((b->vx > 0.0f && b->x > w + 60.0f) || (b->vx < 0.0f && b->x < -60.0f)) wx_fx_new(s, b, 0);
            break;
        default: break;   /* aurora, fog and lights move with s->time alone */
        }
    }
}

static void wx_build_pile(wx_scene* s, const wx_spot* p) {   /* a heap of fallen leaves: a dark body, leaves on top */
    static const float leaf[6][3] = {{0.93f, 0.48f, 0.12f}, {0.80f, 0.20f, 0.10f}, {0.62f, 0.36f, 0.14f},
                                     {0.92f, 0.70f, 0.18f}, {0.86f, 0.33f, 0.09f}, {0.55f, 0.52f, 0.16f}};
    const unsigned seed = (unsigned)(p - s->spots) * 977u + (unsigned)p->cx;
    float a = wx_amount(p), fade = p->phase == 3 ? 0.3f + 0.7f * a : 1.0f, prev[2] = {0, 0};
    int i, n;
    if (p->phase == 0 || p->hw <= 0.0f || a <= 0.01f) return;
    for (i = 0; i <= WX_SPOT_SEGS; ++i) {
        float x = p->cx - p->hw + 2.0f * p->hw * (float)i / WX_SPOT_SEGS, hgt = wx_mound(p, x) * 0.85f;
        float y = s->h - hgt;
        if (i > 0) {
            float q0[6] = {prev[0], prev[1], 0.46f, 0.26f, 0.10f, 0.95f * fade}, q1[6] = {x, y, 0.46f, 0.26f, 0.10f, 0.95f * fade};
            float q2[6] = {prev[0], s->h, 0.20f, 0.11f, 0.05f, 0.95f * fade}, q3[6] = {x, s->h, 0.20f, 0.11f, 0.05f, 0.95f * fade};
            wx_quad(s, q0, q1, q2, q3);
        }
        prev[0] = x; prev[1] = y;
    }
    n = (int)(p->hw * 0.45f);
    for (i = 0; i < n; ++i) {   /* leaves lying in and on the heap, fixed for this heap */
        const float u = wx_hash(seed + (unsigned)i * 7u), v = wx_hash(seed + (unsigned)i * 7u + 1u);
        const float x = p->cx - p->hw * 0.92f + 1.84f * p->hw * u, hgt = wx_mound(p, x) * 0.85f;
        const float* c = leaf[(int)(wx_hash(seed + (unsigned)i * 7u + 2u) * 5.999f)];
        if (hgt < 2.5f) continue;
        wx_leaf(s, x, s->h - hgt * (0.25f + 0.8f * v), 6.0f + 3.0f * wx_hash(seed + (unsigned)i * 7u + 3u), 3.6f,
                wx_hash(seed + (unsigned)i * 7u + 4u) * 6.2832f, 0.3f, c, fade * (0.75f + 0.25f * v), 0);
    }
}

static void wx_build_aurora(wx_scene* s, const wx_bit* b) {
    static const float top[3] = {0.66f, 0.30f, 0.95f};
    const float t = s->time, base = b->alpha * (0.8f + 0.2f * sinf(t * 0.25f + b->phase)), c[3] = {b->r, b->g, b->b};
    float prev[4][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}}, px = 0.0f;
    int i, j;
    for (i = 0; i <= 64; ++i) {   /* vertical rays: brightness rippling along the curtain */
        const float x = s->w * (float)i / 64.0f, edge = powf(sinf(3.14159f * (float)i / 64.0f), 0.5f);
        const float yt = b->y + 20.0f * sinf(x / 190.0f + t * b->vx + b->phase) + 9.0f * sinf(x / 71.0f - t * b->vx * 1.9f);
        const float yb = yt + b->size * (0.78f + 0.22f * sinf(x / 110.0f + b->phase + t * 0.3f));
        const float ray = 0.45f + 0.55f * (0.5f + 0.5f * sinf(x / 13.0f + t * 0.6f + b->phase)) *
                                         (0.5f + 0.5f * sinf(x / 37.0f - t * 0.35f + b->phase * 2.0f));
        const float a = base * edge * ray;
        /* four rows: violet fading out at the top, violet glow, bright green lower edge, nothing just below */
        const float row[4][2] = {{yt, 0.0f}, {yt + (yb - yt) * 0.45f, a * 0.45f}, {yb - (yb - yt) * 0.18f, a}, {yb, 0.0f}};
        if (i > 0)
            for (j = 0; j < 3; ++j) {
                const float* ca = j == 0 || j == 1 ? top : c;
                const float* cb = j == 0 ? top : c;
                float q0[6] = {px, prev[j][0], ca[0], ca[1], ca[2], prev[j][1]}, q1[6] = {x, row[j][0], ca[0], ca[1], ca[2], row[j][1]};
                float q2[6] = {px, prev[j + 1][0], cb[0], cb[1], cb[2], prev[j + 1][1]};
                float q3[6] = {x, row[j + 1][0], cb[0], cb[1], cb[2], row[j + 1][1]};
                wx_quad(s, q0, q1, q2, q3);
            }
        for (j = 0; j < 4; ++j) { prev[j][0] = row[j][0]; prev[j][1] = row[j][1]; }
        px = x;
    }
}
static void wx_build_sky(wx_scene* s) {   /* faint stars behind the aurora, twinkling slowly */
    static const float star[3] = {0.85f, 0.9f, 1.0f};
    int i;
    for (i = 0; i < 70; ++i) {
        const float x = wx_hash(11u + (unsigned)i * 3u) * s->w, y = wx_hash(12u + (unsigned)i * 3u) * s->h * 0.42f;
        const float tw = 0.5f + 0.5f * sinf(s->time * (0.6f + wx_hash(13u + (unsigned)i * 3u)) + (float)i);
        wx_fan(s, x, y, 1.6f, 1.6f, 0.0f, 6, star, (0.18f + 0.3f * wx_hash(14u + (unsigned)i)) * (0.55f + 0.45f * tw), star, 0.0f);
    }
}

static void wx_build_fog(wx_scene* s, const wx_bit* b) {
    static const float grey[3] = {0.74f, 0.77f, 0.83f}, core[3] = {0.82f, 0.84f, 0.88f};
    const float t = s->time, drift = b->vx * t;
    float prev[5][2];
    int i, j;
    for (i = 0; i <= 64; ++i) {   /* five rows: nothing, soft, dense, soft, nothing - wisps from layered waves */
        const float x = s->w * (float)i / 64.0f, xs = x + drift;
        const float wisp = 0.5f + 0.25f * sinf(xs / 140.0f + b->phase) + 0.15f * sinf(xs / 53.0f - t * 0.13f) +
                           0.10f * sinf(xs / 23.0f + t * 0.21f + b->phase);
        const float c = b->y + 10.0f * sinf(xs / 210.0f + b->phase + t * 0.07f), hh = b->size * (0.42f + 0.12f * sinf(xs / 90.0f + b->phase));
        const float a = fminf(0.34f, b->alpha * (0.35f + 0.75f * wisp));
        const float row[5][2] = {{c - hh, 0.0f}, {c - hh * 0.45f, a * 0.55f}, {c, a}, {c + hh * 0.45f, a * 0.7f}, {c + hh, 0.0f}};
        if (i > 0)
            for (j = 0; j < 4; ++j) {   /* the middle rows a little brighter */
                const float* ca = j >= 1 ? core : grey;
                const float* cb = j + 1 <= 3 ? core : grey;
                const float px = x - s->w / 64.0f;
                float q0[6] = {px, prev[j][0], ca[0], ca[1], ca[2], prev[j][1]}, q1[6] = {x, row[j][0], ca[0], ca[1], ca[2], row[j][1]};
                float q2[6] = {px, prev[j + 1][0], cb[0], cb[1], cb[2], prev[j + 1][1]};
                float q3[6] = {x, row[j + 1][0], cb[0], cb[1], cb[2], row[j + 1][1]};
                wx_quad(s, q0, q1, q2, q3);
            }
        for (j = 0; j < 5; ++j) { prev[j][0] = row[j][0]; prev[j][1] = row[j][1]; }
    }
}

/* Fairy lights: the wire's height at x (three swags along the top edge, swaying very gently). */
static float wx_wire_y(const wx_scene* s, float x) {
    const float u = x / s->w * 3.0f;
    return 10.0f + (30.0f + 2.0f * sinf(s->time * 0.5f + floorf(u))) * sinf(3.14159f * (u - floorf(u)));
}

static void wx_build_bat(wx_scene* s, const wx_bit* b) {
    float col[3];
    const float z = b->size, dir = b->vx > 0.0f ? 1.0f : -1.0f, f = sinf(b->angle);
    const float x = b->x, y = b->y + 34.0f * sinf(s->time * 0.7f + b->phase) + 10.0f * sinf(s->time * 1.9f + b->phase);
    const float tipy = -z * 0.75f * f, span = z * (0.88f + 0.12f * cosf(b->angle * 2.0f)), shade = 0.26f + 0.12f * b->z;
    int side;
    if (b->age < 0.0f) return;
    col[0] = shade; col[1] = shade * 0.86f; col[2] = shade * 1.15f;
    wx_fan(s, x, y + z * 0.05f, z * 0.13f, z * 0.24f, 0.0f, 8, col, 0.95f, col, 0.95f);                 /* body */
    wx_fan(s, x + dir * z * 0.02f, y - z * 0.22f, z * 0.10f, z * 0.10f, 0.0f, 8, col, 0.95f, col, 0.95f);  /* head */
    wx_tri(s, x - z * 0.08f, y - z * 0.26f, x - z * 0.02f, y - z * 0.27f, x - z * 0.07f, y - z * 0.42f, col, 0.95f);   /* ears */
    wx_tri(s, x + z * 0.08f, y - z * 0.26f, x + z * 0.02f, y - z * 0.27f, x + z * 0.07f, y - z * 0.42f, col, 0.95f);
    for (side = -1; side <= 1; side += 2) {   /* a wing: shoulder, wrist, three finger tips, scalloped between */
        const float sx = (float)side;
        const float shx = x + sx * z * 0.10f, shy = y - z * 0.10f;
        const float wrx = x + sx * span * 0.45f, wry = y + tipy * 0.6f - z * 0.18f;
        const float t1x = x + sx * span, t1y = y + tipy;
        const float t2x = x + sx * span * 0.78f, t2y = y + tipy * 0.6f + z * 0.30f;
        const float t3x = x + sx * span * 0.45f, t3y = y + tipy * 0.3f + z * 0.38f;
        const float s1x = x + sx * span * 0.80f, s1y = y + tipy * 0.7f + z * 0.12f;
        const float s2x = x + sx * span * 0.58f, s2y = y + tipy * 0.45f + z * 0.20f;
        const float s3x = x + sx * span * 0.28f, s3y = y + tipy * 0.15f + z * 0.22f;
        wx_tri(s, shx, shy, wrx, wry, t1x, t1y, col, 0.95f);
        wx_tri(s, wrx, wry, t1x, t1y, s1x, s1y, col, 0.95f);
        wx_tri(s, wrx, wry, s1x, s1y, t2x, t2y, col, 0.95f);
        wx_tri(s, wrx, wry, t2x, t2y, s2x, s2y, col, 0.95f);
        wx_tri(s, wrx, wry, s2x, s2y, t3x, t3y, col, 0.95f);
        wx_tri(s, shx, shy, wrx, wry, t3x, t3y, col, 0.95f);
        wx_tri(s, shx, shy, t3x, t3y, s3x, s3y, col, 0.95f);
        wx_tri(s, shx, shy, s3x, s3y, x, y + z * 0.22f, col, 0.95f);
    }
}

static void wx_build_bubble(wx_scene* s, const wx_bit* b) {
    static const float white[3] = {1.0f, 1.0f, 1.0f}, film[3] = {0.75f, 0.85f, 1.0f};
    const float t = s->time, r = b->size, wob = 0.06f * sinf(t * 4.0f + b->phase);
    const float rx = r * (1.0f + wob), ry = r * (1.0f - wob), a0 = 0.35f + 0.25f * b->z;
    float pin[2] = {0, 0}, prim[2] = {0, 0}, pout[2] = {0, 0}, pcol[3] = {0, 0, 0};
    int i;
    for (i = 0; i <= 20; ++i) {   /* the film: a faint tint inside, a rainbow rim, nothing outside */
        const float ang = 6.2832f * (float)i / 20.0f, ca = cosf(ang), sa = sinf(ang);
        const float hue = ang + t * 0.6f + b->phase;
        float col[3];
        col[0] = 0.65f + 0.35f * sinf(hue); col[1] = 0.65f + 0.35f * sinf(hue + 2.1f); col[2] = 0.75f + 0.25f * sinf(hue + 4.2f);
        if (i > 0) {
            const float rim = a0 * (0.75f + 0.25f * sa);   /* a little stronger at the bottom */
            float q0[6] = {pin[0], pin[1], film[0], film[1], film[2], 0.05f}, q1[6] = {b->x + ca * rx * 0.8f, b->y + sa * ry * 0.8f, film[0], film[1], film[2], 0.05f};
            float q2[6] = {prim[0], prim[1], pcol[0], pcol[1], pcol[2], rim}, q3[6] = {b->x + ca * rx, b->y + sa * ry, col[0], col[1], col[2], rim};
            float q4[6] = {pout[0], pout[1], pcol[0], pcol[1], pcol[2], 0.0f}, q5[6] = {b->x + ca * rx * 1.08f, b->y + sa * ry * 1.08f, col[0], col[1], col[2], 0.0f};
            wx_quad(s, q0, q1, q2, q3);
            wx_quad(s, q2, q3, q4, q5);
        }
        pin[0] = b->x + ca * rx * 0.8f; pin[1] = b->y + sa * ry * 0.8f;
        prim[0] = b->x + ca * rx; prim[1] = b->y + sa * ry;
        pout[0] = b->x + ca * rx * 1.08f; pout[1] = b->y + sa * ry * 1.08f;
        pcol[0] = col[0]; pcol[1] = col[1]; pcol[2] = col[2];
    }
    {   /* the window reflection, top left, and a small one bottom right */
        float px = b->x + cosf(3.6f) * rx * 0.68f, py = b->y + sinf(3.6f) * ry * 0.68f;
        for (i = 1; i <= 4; ++i) {
            const float ang = 3.6f + 0.25f * (float)i, qx = b->x + cosf(ang) * rx * 0.68f, qy = b->y + sinf(ang) * ry * 0.68f;
            wx_soft_line(s, px, py, qx, qy, 1.1f + r * 0.04f, white, 0.55f * a0 * 1.6f, 0.55f * a0 * 1.6f);
            px = qx; py = qy;
        }
        wx_fan(s, b->x + rx * 0.45f, b->y + ry * 0.5f, r * 0.10f, r * 0.10f, 0.0f, 8, white, 0.5f * a0, white, 0.0f);
    }
}

static void wx_fx_build(wx_scene* s) {
    static const float star_c[3][3] = {{1.0f, 1.0f, 1.0f}, {0.70f, 0.85f, 1.0f}, {1.0f, 0.85f, 0.70f}};
    static const float white[3] = {1.0f, 1.0f, 1.0f}, wire[3] = {0.20f, 0.22f, 0.18f}, cap[3] = {0.28f, 0.28f, 0.26f};
    static const float fly_halo[3] = {0.70f, 1.0f, 0.30f}, fly_core[3] = {1.0f, 1.0f, 0.72f}, smoke[3] = {0.55f, 0.55f, 0.6f};
    static const float ember[3] = {1.0f, 0.38f, 0.10f}, ring[3] = {0.80f, 0.90f, 1.0f}, warp_glow[3] = {0.35f, 0.45f, 0.9f};
    const float t = s->time, cx = s->w * 0.5f, cy = s->h * 0.5f;
    int i, k;
    if (s->mode == WX_LEAVES) for (i = 0; i < WX_SPOTS; ++i) wx_build_pile(s, &s->spots[i]);
    if (s->mode == WX_AURORA) wx_build_sky(s);
    if (s->mode == WX_WARP) wx_fan(s, cx, cy, 110.0f, 80.0f, 0.0f, 16, warp_glow, 0.10f, warp_glow, 0.0f);   /* where they come from */
    if (s->mode == WX_LIGHTS)   /* the wire first, under the bulbs */
        for (i = 1; i <= 96; ++i) {
            const float x0 = s->w * (float)(i - 1) / 96.0f, x1 = s->w * (float)i / 96.0f;
            wx_soft_line(s, x0, wx_wire_y(s, x0), x1, wx_wire_y(s, x1), 0.9f, wire, 0.9f, 0.9f);
        }
    if (s->mode == WX_FIREWORKS) {
        for (k = 0; k + WX_SPARKS < s->nbits; k += WX_SPARKS + 1) {
            const wx_bit* r = &s->bits[k];
            const float col[3] = {r->r, r->g, r->b};
            if (r->state == 1) {   /* the rising rocket: a short dim trail and a few falling embers */
                wx_soft_line(s, r->x - r->vx * 0.08f, r->y - r->vy * 0.08f, r->x, r->y, 1.3f, ember, 0.0f, 0.45f);
                wx_fan(s, r->x, r->y, 3.0f, 3.0f, 0.0f, 8, white, 0.55f, ember, 0.0f);
                for (i = 1; i <= 4; ++i)
                    wx_fan(s, r->x + 3.0f * sinf((float)i * 2.3f + t * 9.0f), r->y - r->vy * 0.03f * (float)i, 1.3f, 1.3f, 0.0f, 6,
                           ember, 0.35f / (float)i, ember, 0.0f);
            } else if (r->state == 2) {
                const float haze = 0.05f * wx_smooth(0.0f, 0.6f, r->age) * (1.0f - wx_smooth(1.2f, 3.2f, r->age));
                wx_fan(s, r->x, r->y + r->age * 6.0f, r->size * 0.6f, r->size * 0.5f, 0.0f, 16, smoke, haze, smoke, 0.0f);
                for (i = 1; i <= WX_SPARKS; ++i) {
                    const wx_bit* p = r + i;
                    const float b = p->age < p->life ? wx_spark_bright(p) : 0.0f;
                    const float own[3] = {p->r, p->g, p->b};
                    float c[3], hot[3];
                    if (b <= 0.01f) continue;
                    wx_mix(hot, white, own, wx_smooth(0.0f, 0.45f, p->age));   /* white-hot, then its colour */
                    wx_mix(c, hot, ember, 0.6f * wx_smooth(p->life * 0.55f, p->life, p->age));  /* cooling at the end */
                    wx_soft_line(s, p->x - p->vx * 0.16f, p->y - p->vy * 0.16f - 3.0f, p->x, p->y, 1.7f, c, 0.0f, 0.75f * b);
                    wx_fan(s, p->x, p->y, 6.0f, 6.0f, 0.0f, 8, c, 0.55f * b, c, 0.0f);
                    wx_fan(s, p->x, p->y, 1.8f, 1.8f, 0.0f, 6, white, b, c, 0.4f * b);
                }
            }
            (void)col;
        }
        return;
    }
    for (i = 0; i < s->nbits; ++i) {
        const wx_bit* b = &s->bits[i];
        const float col[3] = {b->r, b->g, b->b};
        switch (s->mode) {
        case WX_LEAVES: wx_leaf(s, b->x, b->y, b->size, b->size * 0.48f, b->life, b->angle, col, b->alpha, b->z > 0.35f); break;
        case WX_BLOSSOM: wx_petal(s, b->x, b->y, b->size, b->size * 0.62f, b->life, b->angle, b->alpha); break;
        case WX_CONFETTI: {
            const float c = cosf(b->angle), lift = 0.75f + 0.25f * c * c + (b->state == 2 ? 0.3f * powf(fabsf(c), 8.0f) : 0.0f);
            float face[3];
            face[0] = fminf(1.0f, col[0] * (c < 0.0f ? 0.62f : lift)); face[1] = fminf(1.0f, col[1] * (c < 0.0f ? 0.62f : lift));
            face[2] = fminf(1.0f, col[2] * (c < 0.0f ? 0.62f : lift));
            if (b->state == 1) wx_rect(s, b->x, b->y, b->size * 0.42f * fabsf(c) + 0.5f, b->size * 0.42f, b->life, face, b->alpha);
            else wx_rect(s, b->x, b->y, b->size * 0.32f * fabsf(c) + 0.5f, b->size * 0.75f, b->life, face, b->alpha);
            break;
        }
        case WX_FIREFLIES: {   /* a slow glow: rises over 0.6 s, holds, fades over a second, rests dim */
            const float ph = fmodf(t + b->phase * b->life, b->life);
            const float on = wx_smooth(0.0f, 0.6f, ph) * (1.0f - wx_smooth(1.1f, 2.1f, ph));
            const float glow = (0.08f + 0.92f * on) * wx_clamp01(b->age) * wx_clamp01(b->spin - b->age);
            wx_fan(s, b->x, b->y, b->size * 2.6f, b->size * 2.6f, 0.0f, 12, fly_halo, 0.07f * glow, fly_halo, 0.0f);
            wx_fan(s, b->x, b->y, b->size, b->size, 0.0f, 12, fly_halo, 0.32f * glow, fly_halo, 0.0f);
            wx_fan(s, b->x, b->y, 1.6f + 1.4f * b->z, 1.6f + 1.4f * b->z, 0.0f, 8, fly_core, glow, fly_halo, 0.3f * glow);
            break;
        }
        case WX_WARP: {
            const float d = b->x, l = 3.0f + d * 0.16f, ux = cosf(b->angle), uy = sinf(b->angle);
            const float a = wx_smooth(0.0f, 90.0f, d) * b->size;
            const float* c = star_c[b->state];
            wx_soft_line(s, cx + ux * (d - l), cy + uy * (d - l), cx + ux * d, cy + uy * d, 2.6f + d * 0.004f, c, 0.0f, 0.22f * a);
            wx_soft_line(s, cx + ux * (d - l * 0.8f), cy + uy * (d - l * 0.8f), cx + ux * d, cy + uy * d, 0.7f + d * 0.0015f, c, 0.0f, 0.95f * a);
            if (d > 200.0f) wx_fan(s, cx + ux * d, cy + uy * d, 2.2f, 2.2f, 0.0f, 8, white, 0.8f * a, c, 0.0f);
            break;
        }
        case WX_AURORA: wx_build_aurora(s, b); break;
        case WX_FOG: wx_build_fog(s, b); break;
        case WX_BUBBLES:
            if (b->state == 0) wx_build_bubble(s, b);
            else {   /* popped: the film snaps away in 0.15 s, a few droplets fly out and fall */
                const float film = 1.0f - wx_smooth(0.0f, 0.15f, b->age), drops = 1.0f - wx_smooth(0.1f, 0.6f, b->age);
                if (film > 0.0f) wx_fan(s, b->x, b->y, b->size * 1.1f, b->size * 1.1f, 0.0f, 16, ring, 0.0f, ring, 0.25f * film);
                for (k = 0; k < 8; ++k) {
                    const float a = 6.2832f * (float)k / 8.0f + b->phase, rr = b->size * (0.9f + b->age * 3.0f);
                    wx_fan(s, b->x + cosf(a) * rr, b->y + sinf(a) * rr + 60.0f * b->age * b->age, 1.8f, 1.8f, 0.0f, 6, ring,
                           0.55f * drops, ring, 0.0f);
                }
            }
            break;
        case WX_LIGHTS: {   /* a slow wave of brightness travels along the string; each bulb a little its own way */
            const float wave = 0.5f + 0.5f * sinf(t * 1.1f - (float)i * 0.55f), own = 0.5f + 0.5f * sinf(t * 6.2832f / (3.0f + b->phase) + b->phase);
            const float glow = 0.35f + 0.65f * (0.7f * wave + 0.3f * own);
            const float wy = wx_wire_y(s, b->x), sway = 0.12f * sinf(t * 0.9f + b->phase), bx = b->x + sinf(sway) * 9.0f, by = wy + 9.0f;
            float hot[3];
            wx_mix(hot, col, white, 0.55f * glow);
            wx_fan(s, bx, by + 2.0f, 30.0f, 26.0f, 0.0f, 16, col, 0.10f * glow, col, 0.0f);   /* the light it throws */
            wx_fan(s, bx, by + 2.0f, 15.0f, 15.0f, 0.0f, 12, col, 0.30f * glow, col, 0.0f);
            wx_rect(s, b->x + sinf(sway) * 3.0f, wy + 3.5f, 2.0f, 2.6f, 1.5708f + sway, cap, 0.95f);           /* the cap */
            wx_fan(s, bx, by + 2.0f, 5.5f, 3.6f, 1.5708f + sway, 12, hot, 0.55f + 0.45f * glow, col, 0.75f + 0.2f * glow);   /* the glass */
            break;
        }
        case WX_BATS: wx_build_bat(s, b); break;
        default: break;
        }
    }
}

#endif
