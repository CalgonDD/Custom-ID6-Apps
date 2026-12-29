/* accent_core.h: the MTools accent colour, recoloured from BMW's own factory files
 * (2026-12-07).
 * Kept free of QNX calls so the exact same code is tested on the PC (tests/test_accent_core.c), where it must
 * reproduce the emulator reference files (#0066FF) byte for byte (scenes, shaders) and pixel for pixel (arrows).
 *
 * The iDrive accent orange lives in 14 files under ro/bmw/id6l/widgetasset (found with emulator tests):
 *   8 scene.pbx  - named colours CO_* as 3 little-endian float32 (R, G, B)
 *   2 shaders    - the thin outline: mat_frame.vert.shd / mat_frame4.vert.shd (SGX USSE code + stored floats)
 *   4 PNGs       - the side arrows, orange drawn in
 * The rule is the emulator reference's (make_accent_all.py): every orange-family colour (hue 0-60 or
 * 340-360 degrees, saturation >= 0.3) moves to the chosen hue, keeping its own saturation and brightness scaled by
 * the chosen colour's. Greys and everything else stay as they are. The maths below is Python's colorsys, step for
 * step, in double precision, so the float32 results are identical. */
#ifndef MTOOLS_ACCENT_CORE_H
#define MTOOLS_ACCENT_CORE_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "sha256.h"

/* ---------- the 14 files: where they live and BMW's factory sha256 (identical in all four BMW versions
 * 007_001_016, 007_030_001, 007_039_008, 007_047_001; checked 2026-12-07) ---------- */
enum { ACC_SCENE, ACC_SHADER, ACC_PNG, ACC_SHADER_M, ACC_FILL };   /* _M: made from mat_frame4, see below */
typedef struct {
    const char* rel;      /* below .../data/ro/ */
    const char* flat;     /* backup file name */
    int kind;
    int optional;         /* 1: changed when it is BMW's, else left alone (never stops the colour) */
    const char* sha;      /* BMW factory sha256, hex */
} acc_file;

/* 2026-12-14: + 15 optional files. The CarPlay pad's selected/touched pictures have the glow drawn in.
 * The M theme (ro/bmwm, shown on M cars) has its own
 * copies of 7 scenes, the 4 arrows and the CarPlay pad, all checked against one car's stock 007 files only: on
 * another version they are skipped. Its thin outline is another shader, which keeps seven reds in shared registers:
 * most colours cannot be made in it. It gets the recoloured mat_frame4 instead (ACC_SHADER_M, issue 28), which has the
 * same attributes and the same outputs in the same places; only usr_modality (which red) is missing. Not car-tested.
 * 2026-12-16 (shown on the emulator): + the M theme's pad arrow, the
 * CarPlay panel's tab (common/, both themes; its blue file not seen on any screen yet) and
 * four fill programs (ACC_FILL) that add a fixed red (0.13, 0.03, 0.03) to the bar while the knob is pressed, in both
 * themes. 2026-12-18 (on a car, M theme): with that red made 0 the real graphics chip draws no row fill at all (the
 * emulator still did); BMW's file put back brought it back. So they are written as BMW's, which also repairs a car
 * that has v2.0.1's edit. Only the pressed tint stays red. */
#define ACC_B "bmw/id6l/widgetasset/"
#define ACC_M "bmwm/id6l/widgetasset/"
#define ACC_NFILES 36
#define ACC_FRAME4 9   /* mat_frame4.vert.shd in the list */
static const acc_file kAccFiles[ACC_NFILES] = {
    {ACC_B "controller/scene.pbx", "controller__scene.pbx", ACC_SCENE, 0,
     "1c024823f93eb42b750059080341aef4615eb66887047318b60ff8e143d0c9d8"},
    {ACC_B "cursor/Cursor/scene.pbx", "cursor_Cursor__scene.pbx", ACC_SCENE, 0,
     "fa7014cafac54d9b59505d752624053211f701c66395450916da037de9c16afe"},
    {ACC_B "cursor/CursorBG/scene.pbx", "cursor_CursorBG__scene.pbx", ACC_SCENE, 0,
     "69f9015bc2d9b8f81cfceb77194e979ebe912d8a6149ff02f44ea33c770a4085"},
    {ACC_B "pad/scene.pbx", "pad__scene.pbx", ACC_SCENE, 0,
     "afd1792f0e91c8321086ef6ae29a3bb5de49c8636070dd5eaafd70d5f81f9cb3"},
    {ACC_B "progressbar_pad_asset/scene.pbx", "progressbar_pad_asset__scene.pbx", ACC_SCENE, 0,
     "65271f5a8d4112b503cebe32282862fde94ee48cadcc7df79bd613b9e6d90004"},
    {ACC_B "progressbar_player_asset/scene.pbx", "progressbar_player_asset__scene.pbx", ACC_SCENE, 0,
     "a928e05691b4e4eb0515dca4ee1c55e8258939077e685323d02a37aff90e7fdb"},
    {ACC_B "progressbar_timeshift_bar/scene.pbx", "progressbar_timeshift_bar__scene.pbx", ACC_SCENE, 0,
     "aec2590beee5f0a1dc9dc3ba73cc35ee48a14419edfc8c8579a8d8397c4723ad"},
    {ACC_B "progressbar_volume_asset/scene.pbx", "progressbar_volume_asset__scene.pbx", ACC_SCENE, 0,
     "482c23628d026a5048ad0688751c0430bf9dd2a94a2c4fe6b9f4ff1d1d5f3590"},
    {ACC_B "cursor/Cursor/shaders/mat_frame.vert.shd", "cursor_Cursor_shaders__mat_frame.vert.shd", ACC_SHADER, 0,
     "6e02005a078d63336a621f4b95fe0b59c65ee17dcd0ec25851635e0231537525"},
    {ACC_B "cursor/Cursor/shaders/mat_frame4.vert.shd", "cursor_Cursor_shaders__mat_frame4.vert.shd", ACC_SHADER, 0,
     "37a553bc52c3d989fb65694998ddfc39a058b67e7f31c245968894f0770809f1"},
    {ACC_B "controller_arrow/bitmaps/49ad320bdddb5156tex_arrow_bitmap.png",
     "controller_arrow_bitmaps__49ad320bdddb5156tex_arrow_bitmap.png", ACC_PNG, 0,
     "dd7fbb32a71aca3366855516d9455505aa2af900edd6837e1e20c6a79c8cd665"},
    {ACC_B "controller_arrow/bitmaps/a9092c249d29cbc5tex_arrow_pressed_bitmap.png",
     "controller_arrow_bitmaps__a9092c249d29cbc5tex_arrow_pressed_bitmap.png", ACC_PNG, 0,
     "661408295a68d3a7cd003062137bc7afa28279621f00519c162cc0c68c912f13"},
    {ACC_B "controller_arrow/bitmaps/b95f00181d8a861ctex_arrow_speller_bitmap.png",
     "controller_arrow_bitmaps__b95f00181d8a861ctex_arrow_speller_bitmap.png", ACC_PNG, 0,
     "1aa4e68a8eb268053806df56a4ab5d9e02b9109cf56c9a93460095627baceecd"},
    {ACC_B "controller_arrow/bitmaps/30e145c5717b81a9tex_arrow_speller1_bitmap.png",
     "controller_arrow_bitmaps__30e145c5717b81a9tex_arrow_speller1_bitmap.png", ACC_PNG, 0,
     "6e25a0b7afe5656d856615f2a8dc1b51157e2c92eeb8f3a0206ee2f88378da61"},
    {ACC_B "AppleCarPlay_Pad/resources/carplay_selected.png", "AppleCarPlay_Pad_resources__carplay_selected.png", ACC_PNG, 1,
     "cd5fa9dde131291707522f66e1d75252b2147f4aee6099791591fb59b3d5392f"},
    {ACC_B "AppleCarPlay_Pad/resources/carplay_touch.png", "AppleCarPlay_Pad_resources__carplay_touch.png", ACC_PNG, 1,
     "8177f38b3a7ba2037aeab1e58f2d5b03d313bc53a01f901e798be9e319464935"},
    {ACC_M "controller/scene.pbx", "bmwm__controller__scene.pbx", ACC_SCENE, 1,
     "03829eec6c20a2c63913dffebb2379cd675717304a2c9befa775cc02263644d2"},
    {ACC_M "cursor/Cursor/scene.pbx", "bmwm__cursor_Cursor__scene.pbx", ACC_SCENE, 1,
     "d03af843f4df747cf23ca1427029502aa978515d728225895813ad34ae839bad"},
    {ACC_M "cursor/CursorBG/scene.pbx", "bmwm__cursor_CursorBG__scene.pbx", ACC_SCENE, 1,
     "0ffc414cadbfdaf321435e4d8808c8c823c3fca140850215ded3e443083d560e"},
    {ACC_M "pad/scene.pbx", "bmwm__pad__scene.pbx", ACC_SCENE, 1,
     "d9d1cd28f9ccfc50b0b72c6edd3ab3692ccea1535f9a67d76806f52e5b8ec233"},
    {ACC_M "progressbar_player_asset/scene.pbx", "bmwm__progressbar_player_asset__scene.pbx", ACC_SCENE, 1,
     "dfc0f3b4f25c8552dcee0d96cc6aea8fa27ee9f22bd87d382d0ffb04275aaa85"},
    {ACC_M "progressbar_timeshift_bar/scene.pbx", "bmwm__progressbar_timeshift_bar__scene.pbx", ACC_SCENE, 1,
     "3b2f53d73a7c569e1a452f842bf4aac55b56ea816ddf47f8d8a1d0a2ff5e461b"},
    {ACC_M "progressbar_volume_asset/scene.pbx", "bmwm__progressbar_volume_asset__scene.pbx", ACC_SCENE, 1,
     "b05f39936e3ab75a81259af587faab9611a91249cfa2b0e754525caf043a6934"},
    {ACC_M "controller_arrow/bitmaps/49ad320bdddb5156tex_arrow_bitmap.png", "bmwm__controller_arrow_bitmaps__49ad320bdddb5156tex_arrow_bitmap.png", ACC_PNG, 1,
     "dd449a28a9c5cf7fd112c46d74c74776b96c37f13969bd6dc75ab116c16a779b"},
    {ACC_M "controller_arrow/bitmaps/a9092c249d29cbc5tex_arrow_pressed_bitmap.png", "bmwm__controller_arrow_bitmaps__a9092c249d29cbc5tex_arrow_pressed_bitmap.png", ACC_PNG, 1,
     "7ae3f7625de2a34338e1a640003643762660e8dc1cfe3900412779daa88c6435"},
    {ACC_M "controller_arrow/bitmaps/b95f00181d8a861ctex_arrow_speller_bitmap.png", "bmwm__controller_arrow_bitmaps__b95f00181d8a861ctex_arrow_speller_bitmap.png", ACC_PNG, 1,
     "1aa4e68a8eb268053806df56a4ab5d9e02b9109cf56c9a93460095627baceecd"},
    {ACC_M "controller_arrow/bitmaps/30e145c5717b81a9tex_arrow_speller1_bitmap.png", "bmwm__controller_arrow_bitmaps__30e145c5717b81a9tex_arrow_speller1_bitmap.png", ACC_PNG, 1,
     "6e25a0b7afe5656d856615f2a8dc1b51157e2c92eeb8f3a0206ee2f88378da61"},
    {ACC_M "AppleCarPlay_Pad/resources/carplay_selected.png", "bmwm__AppleCarPlay_Pad_resources__carplay_selected.png", ACC_PNG, 1,
     "50d58d82adcb62451822647d436411ff1366623851bd6324d9433c0b531cc9ed"},
    {ACC_M "AppleCarPlay_Pad/resources/carplay_touch.png", "bmwm__AppleCarPlay_Pad_resources__carplay_touch.png", ACC_PNG, 1,
     "dd7768dafe43d39a430195f07f5b8f375773dfb5de9f9fd03842dfe4a477aac6"},
    {ACC_M "cursor/Cursor/shaders/mat_frame_M_GmbH.vert.shd", "bmwm__cursor_Cursor_shaders__mat_frame_M_GmbH.vert.shd",
     ACC_SHADER_M, 1, "a1e03c96bf6343501f27b8b4145cb6c629201310a7d3e1530b58ee4253de63c1"},
    {ACC_B "cursor/CursorBG/shaders/mat_bg.frag.shd", "cursor_CursorBG_shaders__mat_bg.frag.shd", ACC_FILL, 1,
     "9af0a57ef55d32dd32464f117c5d692b60c63e2d87e7986b733c7ac74eb4457e"},
    {ACC_B "pad/shaders/mat_bg.vert.shd", "pad_shaders__mat_bg.vert.shd", ACC_FILL, 1,
     "240187813ba83832958eff02017e8528da6494756ba57d4c3d4fd6984c6a0d93"},
    {ACC_M "cursor/CursorBG/shaders/mat_bg_M_GmbH.frag.shd", "bmwm__cursor_CursorBG_shaders__mat_bg_M_GmbH.frag.shd", ACC_FILL, 1,
     "79e2bd304a5773c7abdef6d21bb1d94ff23d2fc92b38594962e3da1b57c9776c"},
    {ACC_M "cursor/CursorBG/shaders/mat_bg_seeall_M.frag.shd", "bmwm__cursor_CursorBG_shaders__mat_bg_seeall_M.frag.shd", ACC_FILL, 1,
     "fa3bee9918d07e626fff3cffd5afb9ed98044d84fbddfe35b2579c1fcd2b5cd5"},
    {ACC_M "pad/bitmaps/1ccafa4b34055d16tex_arrow_m_bitmap.png", "bmwm__pad_bitmaps__1ccafa4b34055d16tex_arrow_m_bitmap.png", ACC_PNG, 1,
     "5176cb51490fbb06728302f80bf79f53b0503d643bf688998a9c640ddd769280"},
    {"common/widgetasset/AppleCarPlay_Panel/resources/lasche_touch.png", "common__AppleCarPlay_Panel_resources__lasche_touch.png",
     ACC_PNG, 1, "876950ae6510ffe7fe2dca15f632b492911106113830095b2c4b89d92747ff3c"},
};

enum { ACC_MAX_FILE = 64 * 1024 };   /* the biggest of the files is 34321 bytes */

static int acc_is_factory(int index, const unsigned char* data, long n) {
    char hex[65];
    acc_sha256_hex(data, n, hex);
    return strcmp(hex, kAccFiles[index].sha) == 0;
}

/* ---------- colour maths: Python colorsys, step for step ---------- */
static double acc_pymod1(double x) {   /* Python's x % 1.0 */
    double m = fmod(x, 1.0);
    if (m != 0.0 && m < 0.0) m += 1.0;
    return m;
}
static void acc_rgb_to_hsv(double r, double g, double b, double* h, double* s, double* v) {
    double maxc = r, minc = r, rangec, rc, gc, bc, hh;
    if (g > maxc) maxc = g;   /* Python max(): first of equal values; the value is what counts */
    if (b > maxc) maxc = b;
    if (g < minc) minc = g;
    if (b < minc) minc = b;
    *v = maxc;
    if (minc == maxc) { *h = 0.0; *s = 0.0; return; }
    rangec = maxc - minc;
    *s = rangec / maxc;
    rc = (maxc - r) / rangec;
    gc = (maxc - g) / rangec;
    bc = (maxc - b) / rangec;
    if (r == maxc) hh = bc - gc;
    else if (g == maxc) hh = 2.0 + rc - bc;
    else hh = 4.0 + gc - rc;
    *h = acc_pymod1(hh / 6.0);
}
static void acc_hsv_to_rgb(double h, double s, double v, double* r, double* g, double* b) {
    int i;
    double f, p, q, t;
    if (s == 0.0) { *r = *g = *b = v; return; }
    i = (int)(h * 6.0);
    f = (h * 6.0) - i;
    p = v * (1.0 - s);
    q = v * (1.0 - s * f);
    t = v * (1.0 - s * (1.0 - f));
    i = ((i % 6) + 6) % 6;
    switch (i) {
    case 0: *r = v; *g = t; *b = p; break;
    case 1: *r = q; *g = v; *b = p; break;
    case 2: *r = p; *g = v; *b = t; break;
    case 3: *r = p; *g = q; *b = v; break;
    case 4: *r = t; *g = p; *b = v; break;
    default: *r = v; *g = p; *b = q; break;
    }
}

/* The chosen colour. */
typedef struct {
    double r, g, b;      /* 0..1 */
    double h, s, v;      /* its HSV */
    /* the outline plan (test G outline_plan) */
    int free_is_g;       /* 1: G is the stored value, R the constant; 0: the other way round */
    double val;          /* the stored value */
    double other;        /* the other of R/G: 0 or 1 */
    double blue;         /* 0 or 1 */
    double out_r, out_g, out_b, err;   /* the outline it gives, and the largest difference from the colour */
} acc_target;

static double acc_rnd01(double x) { return x >= 0.5 ? 1.0 : 0.0; }

/* "0066FF" (no #). 0 if not six hex digits. */
static int acc_parse_target(const char* hex, acc_target* t) {
    unsigned v[3];
    int i, k;
    double mx, r, g, bl;
    if (!hex || strlen(hex) != 6) return 0;
    for (i = 0; i < 3; ++i) {
        v[i] = 0;
        for (k = 0; k < 2; ++k) {
            char c = hex[2 * i + k];
            unsigned d = c >= '0' && c <= '9' ? (unsigned)(c - '0') : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
                       : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10) : 99u;
            if (d > 15) return 0;
            v[i] = v[i] * 16 + d;
        }
    }
    t->r = v[0] / 255.0; t->g = v[1] / 255.0; t->b = v[2] / 255.0;
    acc_rgb_to_hsv(t->r, t->g, t->b, &t->h, &t->s, &t->v);
    mx = t->r;
    if (t->g > mx) mx = t->g;
    if (t->b > mx) mx = t->b;
    if (mx == 0.0) mx = 1.0;   /* Python: max(t) or 1.0 */
    r = t->r / mx; g = t->g / mx; bl = t->b / mx;
    t->free_is_g = fabs(g - acc_rnd01(g)) >= fabs(r - acc_rnd01(r));
    t->val = t->free_is_g ? g : r;
    t->other = t->free_is_g ? acc_rnd01(r) : acc_rnd01(g);
    t->blue = acc_rnd01(bl);
    t->out_r = t->free_is_g ? t->other : t->val;
    t->out_g = t->free_is_g ? t->val : t->other;
    t->out_b = t->blue;
    t->err = fabs(t->out_r - r);
    if (fabs(t->out_g - g) > t->err) t->err = fabs(t->out_g - g);
    if (fabs(t->out_b - bl) > t->err) t->err = fabs(t->out_b - bl);
    return 1;
}
/* The outline matches the colour (test G prints "exact" when the error is at most 0.06). */
static int acc_outline_exact(const acc_target* t) { return t->err <= 0.06; }

/* An orange-family colour (saturation at least smin) moved onto the target. 0 = leave it (not orange family). */
static int acc_remap(double r, double g, double b, const acc_target* t, double smin, double* nr, double* ng, double* nb) {
    double h, s, v, ns, nv;
    acc_rgb_to_hsv(r, g, b, &h, &s, &v);
    if (!(s >= smin && (h <= 60 / 360.0 || h >= 340 / 360.0))) return 0;
    ns = s * t->s; if (ns > 1.0) ns = 1.0;   /* Python min(1.0, x) */
    nv = v * t->v; if (nv > 1.0) nv = 1.0;
    acc_hsv_to_rgb(t->h, ns, nv, nr, ng, nb);
    return 1;
}

/* ---------- little/big-endian float32 ---------- */
static float acc_get_le_f32(const unsigned char* p) {
    uint32_t u = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static void acc_put_le_f32(unsigned char* p, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    p[0] = (unsigned char)u; p[1] = (unsigned char)(u >> 8); p[2] = (unsigned char)(u >> 16); p[3] = (unsigned char)(u >> 24);
}
static float acc_get_be_f32(const unsigned char* p) {
    uint32_t u = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static void acc_put_be_f32(unsigned char* p, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    p[0] = (unsigned char)(u >> 24); p[1] = (unsigned char)(u >> 16); p[2] = (unsigned char)(u >> 8); p[3] = (unsigned char)u;
}

/* ---------- scene.pbx: 0A <len> "CO_NAME" 12 11 2A 0F 0D <R> 15 <G> 1D <B> (test D) ----------
 * Also the plain names CO, CO<digit> and CA (2026-12-16): the glow, the pressed edge, the touch edges. */
/* The next colour at or after *i: returns p (the 0x12 tag; floats at p+5, p+10, p+15), or -1. *i moves past it. */
static long acc_scene_next(const unsigned char* buf, long n, long* i) {
    for (; *i + 2 < n; ++*i) {
        long len = buf[*i + 1], j, p;
        if (buf[*i] != 0x0a || len < 2 || len > 0x30 || *i + 2 + len + 19 > n) continue;
        if (memcmp(buf + *i + 2, "CO_", 3) != 0 && !(len == 2 && buf[*i + 2] == 'C' && (buf[*i + 3] == 'O' || buf[*i + 3] == 'A')) &&
            !(len == 3 && buf[*i + 2] == 'C' && buf[*i + 3] == 'O' && buf[*i + 4] >= '0' && buf[*i + 4] <= '9')) continue;
        for (j = 2; j < len; ++j) {
            unsigned char ch = buf[*i + 2 + j];
            if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_')) break;
        }
        if (j != len) continue;
        p = *i + 2 + len;
        if (buf[p] != 0x12 || buf[p + 1] != 0x11 || buf[p + 2] != 0x2a || buf[p + 3] != 0x0f || buf[p + 4] != 0x0d ||
            buf[p + 9] != 0x15 || buf[p + 14] != 0x1d) continue;
        *i = p + 19;
        return p;
    }
    return -1;
}
/* Recolours buf in place (n bytes). Returns the number of colours changed, or -1 if it has no colours at all. */
static int acc_scene(unsigned char* buf, long n, const acc_target* t) {
    long i = 0, p;
    int changed = 0, found = 0;
    while ((p = acc_scene_next(buf, n, &i)) >= 0) {
        double c[3], o[3];
        int k;
        ++found;
        for (k = 0; k < 3; ++k) {
            c[k] = acc_get_le_f32(buf + p + 5 + 5 * k);
            if (c[k] < 0.0) c[k] = 0.0;
            if (c[k] > 1.0) c[k] = 1.0;
        }
        if (acc_remap(c[0], c[1], c[2], t, 0.3, &o[0], &o[1], &o[2])) {
            for (k = 0; k < 3; ++k) acc_put_le_f32(buf + p + 5 + 5 * k, (float)o[k]);
            ++changed;
        }
    }
    return found ? changed : -1;
}

/* ---------- the outline shaders (tests E, F1, F2b) ----------
 * USSE instruction = lo word, hi word (little-endian); 12-bit source-1 swizzle, 3 bits per slot:
 *   sw = lo[15:21] | hi[2:3]<<7 | hi[18]<<9 | hi[21:22]<<10   (slot values: 0-3 = x y z w, 4 = {c4} 0.0, 5 = {c5} 1.0)
 * Red/green: vmul pa.xy, pa.{c5}x{c4}z (slot 0 red = {c5}, slot 1 green = the stored value).
 * Blue: the next instruction, vmul pa46.x, -#0.{c4}wxx (slot 0 = {c4}).
 * Stored values: big-endian float32 (0.29/0.30, mat_frame4 0.322). Offsets are in BMW's factory files. */
typedef struct { unsigned rg[3], blue[3], floats[4]; } acc_shader_map;
static const acc_shader_map kAccShaderMap[2] = {
    {{0x1ec, 0x1fc, 0x224}, {0x1f4, 0x204, 0x22c}, {0x37a, 0x38a, 0x39a, 0x3aa}},   /* mat_frame.vert.shd */
    {{0x204, 0x214, 0x25c}, {0x20c, 0x21c, 0x264}, {0x3bc, 0x3cc, 0x3dc, 0x3ec}},   /* mat_frame4.vert.shd */
};
static uint32_t acc_get_le32(const unsigned char* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void acc_put_le32(unsigned char* p, uint32_t u) {
    p[0] = (unsigned char)u; p[1] = (unsigned char)(u >> 8); p[2] = (unsigned char)(u >> 16); p[3] = (unsigned char)(u >> 24);
}
static unsigned acc_gsw(uint32_t lo, uint32_t hi) {
    return ((lo >> 15) & 0x7f) | ((hi >> 2) & 3) << 7 | ((hi >> 18) & 1) << 9 | ((hi >> 21) & 3) << 10;
}
static void acc_ssw(uint32_t* lo, uint32_t* hi, unsigned sw) {
    *lo = (*lo & ~(0x7fu << 15)) | (sw & 0x7f) << 15;
    *hi = (*hi & ~(3u << 2)) | ((sw >> 7) & 3) << 2;
    *hi = (*hi & ~(1u << 18)) | ((sw >> 9) & 1) << 18;
    *hi = (*hi & ~(3u << 21)) | ((sw >> 10) & 3) << 21;
}
static unsigned acc_sel(unsigned sw, int slot) { return (sw >> (3 * slot)) & 7; }
static unsigned acc_set_sel(unsigned sw, int slot, unsigned v) {
    return (sw & ~(7u << (3 * slot))) | (v & 7) << (3 * slot);
}
/* which: 0 = mat_frame, 1 = mat_frame4. buf must be BMW's factory file (n bytes). 0 ok, -1 not as expected. */
static int acc_shader(unsigned char* buf, long n, int which, const acc_target* t) {
    const acc_shader_map* m = &kAccShaderMap[which];
    const unsigned other_sel = t->other >= 0.5 ? 5u : 4u, blue_sel = t->blue >= 0.5 ? 5u : 4u;
    int i;
    for (i = 0; i < 3; ++i) {
        uint32_t lo, hi;
        unsigned sw, reg;
        if ((long)m->rg[i] + 8 > n || (long)m->blue[i] + 8 > n) return -1;
        lo = acc_get_le32(buf + m->rg[i]); hi = acc_get_le32(buf + m->rg[i] + 4);
        sw = acc_gsw(lo, hi);
        reg = acc_sel(sw, 1);
        if (acc_sel(sw, 0) != 5 || reg > 3) return -1;
        if (t->free_is_g) { sw = acc_set_sel(sw, 0, other_sel); sw = acc_set_sel(sw, 1, reg); }
        else { sw = acc_set_sel(sw, 0, reg); sw = acc_set_sel(sw, 1, other_sel); }
        acc_ssw(&lo, &hi, sw);
        acc_put_le32(buf + m->rg[i], lo); acc_put_le32(buf + m->rg[i] + 4, hi);
        lo = acc_get_le32(buf + m->blue[i]); hi = acc_get_le32(buf + m->blue[i] + 4);
        sw = acc_gsw(lo, hi);
        if (acc_sel(sw, 0) != 4) return -1;
        acc_ssw(&lo, &hi, acc_set_sel(sw, 0, blue_sel));
        acc_put_le32(buf + m->blue[i], lo); acc_put_le32(buf + m->blue[i] + 4, hi);
    }
    for (i = 0; i < 4; ++i) {
        double f, x;
        if ((long)m->floats[i] + 4 > n) return -1;
        f = acc_get_be_f32(buf + m->floats[i]);
        if (!(f > 0.28 && f < 0.33)) return -1;
        x = t->val * f / 0.29;
        if (x > 1.0) x = 1.0;
        acc_put_be_f32(buf + m->floats[i], (float)x);
    }
    return 0;
}

/* ---------- 8-bit RGBA PNG: decode, recolour, encode ---------- */
static unsigned acc_be32(const unsigned char* p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}
static void acc_put_be32(unsigned char* p, unsigned v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}
/* Decodes a non-interlaced 8-bit RGBA PNG with every chunk's CRC checked. *px = malloc'd w*h*4 (caller frees).
 * 1 ok, 0 not a picture we handle. */
static int acc_png_decode(const unsigned char* b, long n, unsigned* w, unsigned* h, unsigned char** px) {
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    long off = 8;
    unsigned char* raw = 0;
    unsigned long rawn = 0, row, x;
    z_stream z;
    int rc = Z_OK, ended = 0;
    *px = 0;
    if (n < 8 + 25 || memcmp(b, sig, 8) != 0 || acc_be32(b + 8) != 13 || memcmp(b + 12, "IHDR", 4) != 0) return 0;
    *w = acc_be32(b + 16); *h = acc_be32(b + 20);
    if (*w == 0 || *h == 0 || *w > 4096 || *h > 4096) return 0;
    if (b[24] != 8 || b[25] != 6 || b[26] != 0 || b[27] != 0 || b[28] != 0) return 0;
    rawn = (unsigned long)(*w * 4 + 1) * *h;
    raw = (unsigned char*)malloc(rawn + 1);
    if (!raw) return 0;
    memset(&z, 0, sizeof z);
    if (inflateInit(&z) != Z_OK) { free(raw); return 0; }
    z.next_out = raw;
    z.avail_out = (uInt)(rawn + 1);
    while (off + 12 <= n) {
        unsigned len = acc_be32(b + off);
        const unsigned char* type = b + off + 4;
        if (len > (unsigned)(n - off - 12)) break;
        if (acc_be32(b + off + 8 + len) != (unsigned)crc32(crc32(0L, Z_NULL, 0), type, len + 4)) break;
        if (memcmp(type, "IEND", 4) == 0) { ended = 1; break; }
        if (memcmp(type, "IDAT", 4) == 0 && len > 0 && rc != Z_STREAM_END) {
            z.next_in = (unsigned char*)(type + 4);
            z.avail_in = len;
            rc = inflate(&z, Z_NO_FLUSH);
            if (rc != Z_OK && rc != Z_STREAM_END) break;
        } else if (memcmp(type, "IDAT", 4) != 0 && !(type[0] & 0x20) && memcmp(type, "IHDR", 4) != 0) {
            break;   /* unknown critical chunk */
        }
        off += 12 + (long)len;
    }
    inflateEnd(&z);
    if (!ended || rc != Z_STREAM_END || z.total_out != rawn) { free(raw); return 0; }
    *px = (unsigned char*)malloc((unsigned long)*w * *h * 4);
    if (!*px) { free(raw); return 0; }
    for (row = 0; row < *h; ++row) {   /* undo the row filters (bpp 4) */
        unsigned char* line = raw + row * (*w * 4 + 1);
        unsigned char* cur = line + 1;
        const unsigned char* prev = row ? *px + (row - 1) * *w * 4 : 0;
        unsigned char* out = *px + row * *w * 4;
        unsigned ft = line[0];
        if (ft > 4) { free(raw); free(*px); *px = 0; return 0; }
        for (x = 0; x < *w * 4; ++x) {
            int a = x >= 4 ? out[x - 4] : 0, up = prev ? prev[x] : 0, c = (x >= 4 && prev) ? prev[x - 4] : 0;
            int v = cur[x];
            switch (ft) {
            case 1: v += a; break;
            case 2: v += up; break;
            case 3: v += (a + up) / 2; break;
            case 4: {
                int p = a + up - c, pa = abs(p - a), pb = abs(p - up), pc = abs(p - c);
                v += (pa <= pb && pa <= pc) ? a : (pb <= pc) ? up : c;
                break;
            }
            default: break;
            }
            out[x] = (unsigned char)v;
        }
    }
    free(raw);
    return 1;
}
static long acc_put_chunk(unsigned char* out, long n, const char* type, const unsigned char* data, unsigned len) {
    acc_put_be32(out + n, len);
    memcpy(out + n + 4, type, 4);
    if (len) memcpy(out + n + 8, data, len);
    acc_put_be32(out + n + 8 + len, (unsigned)crc32(crc32(0L, Z_NULL, 0), out + n + 4, len + 4));
    return n + 12 + (long)len;
}
/* The same layout as BMW's arrows: signature, IHDR (8-bit RGBA), one IDAT (zlib level 9, filter 0 rows), IEND.
 * Returns the size written into out (cap bytes), or 0. */
static long acc_png_encode(const unsigned char* px, unsigned w, unsigned h, unsigned char* out, long cap) {
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    unsigned char ihdr[13];
    unsigned long rawn = (unsigned long)(w * 4 + 1) * h, row;
    uLongf zlen;
    unsigned char *raw, *z;
    long n;
    raw = (unsigned char*)malloc(rawn);
    zlen = compressBound(rawn);
    z = (unsigned char*)malloc(zlen);
    if (!raw || !z) { free(raw); free(z); return 0; }
    for (row = 0; row < h; ++row) {
        raw[row * (w * 4 + 1)] = 0;
        memcpy(raw + row * (w * 4 + 1) + 1, px + row * w * 4, w * 4);
    }
    if (compress2(z, &zlen, raw, rawn, Z_BEST_COMPRESSION) != Z_OK || (long)(8 + 25 + 12 + zlen + 12) > cap) {
        free(raw); free(z); return 0;
    }
    acc_put_be32(ihdr, w); acc_put_be32(ihdr + 4, h);
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;
    memcpy(out, sig, 8);
    n = acc_put_chunk(out, 8, "IHDR", ihdr, 13);
    n = acc_put_chunk(out, n, "IDAT", z, (unsigned)zlen);
    n = acc_put_chunk(out, n, "IEND", 0, 0);
    free(raw); free(z);
    return n;
}
/* Python round(): half to even (rint in the default rounding mode). */
static unsigned char acc_to_byte(double x) {
    double r = rint(x * 255);
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    return (unsigned char)r;
}
/* Recolours RGBA pixels in place (test G do_png: only pixels with alpha, alpha kept). Returns pixels changed. */
static long acc_pixels(unsigned char* px, unsigned long count, const acc_target* t, double smin) {
    unsigned long i;
    long changed = 0;
    for (i = 0; i < count; ++i) {
        unsigned char* p = px + 4 * i;
        double r, g, b;
        if (!p[3]) continue;
        if (!acc_remap(p[0] / 255.0, p[1] / 255.0, p[2] / 255.0, t, smin, &r, &g, &b)) continue;
        p[0] = acc_to_byte(r); p[1] = acc_to_byte(g); p[2] = acc_to_byte(b);
        ++changed;
    }
    return changed;
}

/* ---------- one file: factory bytes in, recoloured bytes out, with every check ----------
 * in: BMW's factory file (must match its sha256). out: cap bytes. Returns the new size, or a negative code:
 *   -1 not the factory file   -2 not as expected inside   -3 the result failed its own check */
static long acc_make(int index, const unsigned char* in, long n, const acc_target* t, unsigned char* out, long cap) {
    const acc_file* f = &kAccFiles[index];
    long i;
    if (n <= 0 || n > ACC_MAX_FILE || !acc_is_factory(index, in, n)) return -1;
    if (f->kind == ACC_FILL) {   /* BMW's bytes (sha256 checked above): see ACC_FILL at the top */
        if (n > cap) return -2;
        memcpy(out, in, (size_t)n);
        return n;
    }
    if (f->kind == ACC_SCENE || f->kind == ACC_SHADER) {
        if (n > cap) return -2;
        memcpy(out, in, (size_t)n);
        if (f->kind == ACC_SCENE) {
            if (acc_scene(out, n, t) < 0) return -2;
            /* every changed byte must be one of a colour's 12 float bytes, found by walking the factory file */
            {
                unsigned char* ok = (unsigned char*)calloc((size_t)n, 1);
                long j = 0, p;
                int bad = 0;
                if (!ok) return -2;
                while ((p = acc_scene_next(in, n, &j)) >= 0) {
                    memset(ok + p + 5, 1, 4); memset(ok + p + 10, 1, 4); memset(ok + p + 15, 1, 4);
                }
                for (i = 0; i < n; ++i) if (out[i] != in[i] && !ok[i]) bad = 1;
                free(ok);
                if (bad) return -3;
            }
        } else {
            const int which = strstr(f->rel, "mat_frame4") ? 1 : 0;
            const acc_shader_map* m = &kAccShaderMap[which];
            if (acc_shader(out, n, which, t) != 0) return -2;
            for (i = 0; i < n; ++i) {
                int k, ok = 0;
                if (out[i] == in[i]) continue;
                for (k = 0; k < 3; ++k)
                    if ((i >= (long)m->rg[k] && i < (long)m->rg[k] + 8) || (i >= (long)m->blue[k] && i < (long)m->blue[k] + 8)) ok = 1;
                for (k = 0; k < 4; ++k) if (i >= (long)m->floats[k] && i < (long)m->floats[k] + 4) ok = 1;
                if (!ok) return -3;
            }
        }
        return n;
    } else {
        unsigned w, h, w2, h2;
        unsigned char *px = 0, *orig = 0, *back = 0;
        long size;
        unsigned long k;
        if (!acc_png_decode(in, n, &w, &h, &px)) return -2;
        orig = (unsigned char*)malloc((unsigned long)w * h * 4);
        if (!orig) { free(px); return -2; }
        memcpy(orig, px, (unsigned long)w * h * 4);
        acc_pixels(px, (unsigned long)w * h, t, strstr(f->rel, "AppleCarPlay_Pad/") ? 0.06 : 0.3);   /* its box has a faint brown tint */
        size = acc_png_encode(px, w, h, out, cap);
        /* the written picture must decode to exactly these pixels, same size, alpha untouched */
        if (size <= 0 || !acc_png_decode(out, size, &w2, &h2, &back) || w2 != w || h2 != h ||
            memcmp(back, px, (unsigned long)w * h * 4) != 0) size = -3;
        for (k = 0; size > 0 && k < (unsigned long)w * h; ++k) if (orig[4 * k + 3] != px[4 * k + 3]) size = -3;
        free(px); free(orig); free(back);
        return size;
    }
}

/* ---------- the Sport displays gauge (2026-12-27): BMW's own pictures of the two dials ----------
 * Which pair is drawn, plain or _m, comes from the car's coding, not from the theme: both are done. The _m rings are
 * silver and stay silver. The pictures are the same in all 13 supported versions (checked 2026-12-27). */
#define ACC_G "common/widgetasset/id5_sport_instruments/bitmaps/"
typedef struct { const char* rel; const char* flat; const char* sha; } acc_gauge_file;
enum { ACC_NGAUGE = 6 };
static const acc_gauge_file kAccGauge[ACC_NGAUGE] = {
    {ACC_G "090125ce8e89955btex_sporttube_inactive_bitmap.png", "gauge_inactive.png", "26799c7479af275244dd7245952d9d171723a76dcb1a10b83c42bb680feb6b12"},
    {ACC_G "2e14db34c88c32catex_sporttube_active_bitmap.png", "gauge_active.png", "a206a13bd953d50e93fac055e569aa574f49e1c8d7393d124195298f75c41c9b"},
    {ACC_G "9c734ac84b71fc61tex_cursor_bitmap.png", "gauge_cursor.png", "1c594eda59a61cef7a2de42c26277fcfa54a960fa459b1b0b88129671266f104"},
    {ACC_G "f612d95337ba0541tex_marker_bitmap.png", "gauge_marker.png", "305fa61f5e93922f93aa09cf1562b131046d04aa2902da9668d58bea12b0870d"},
    {ACC_G "9e62c0acadd18af5tex_cursor_m_bitmap.png", "gauge_cursor_m.png", "ddd1254035681f80b9a45b8ecb9684d8d7f88d3288c2a2b8fb1fbdf5e27330c2"},
    {ACC_G "30a9bdbf424133d5tex_marker_m_bitmap.png", "gauge_marker_m.png", "463155c05e48b6b91124d120e2c1efb3de5a843f256b2f42c0a34c33a42386d7"}};

/* Python's colorsys.hls_to_rgb, one channel. */
static double acc_hls_v(double m1, double m2, double hue) {
    hue = acc_pymod1(hue);
    if (hue < 1.0 / 6.0) return m1 + (m2 - m1) * hue * 6.0;
    if (hue < 0.5) return m2;
    if (hue < 2.0 / 3.0) return m1 + (m2 - m1) * (2.0 / 3.0 - hue) * 6.0;
    return m1;
}
/* The gauge's rule (2026-12-27, full strength): the colour's hue and saturation, the picture's own lightness;
 * whites and greys stay, alpha is never touched. */
static void acc_gauge_pixels(unsigned char* px, unsigned long count, const acc_target* t) {
    const double tmax = t->v, tmin = t->v - t->s * t->v, tl = (tmax + tmin) / 2.0;
    const double ts = tmax == tmin ? 0.0 : (tmax - tmin) / (tl <= 0.5 ? tmax + tmin : 2.0 - tmax - tmin);
    unsigned long i;
    for (i = 0; i < count; ++i) {
        unsigned char* p = px + 4 * i;
        double mx, mn, l, s, m1, m2;
        if (!p[3]) continue;
        mx = (p[0] > p[1] ? p[0] > p[2] ? p[0] : p[2] : p[1] > p[2] ? p[1] : p[2]) / 255.0;
        mn = (p[0] < p[1] ? p[0] < p[2] ? p[0] : p[2] : p[1] < p[2] ? p[1] : p[2]) / 255.0;
        if (mx == mn) continue;
        l = (mx + mn) / 2.0;
        s = (mx - mn) / (l <= 0.5 ? mx + mn : 2.0 - mx - mn) * ts;
        m2 = l <= 0.5 ? l * (1.0 + s) : l + s - l * s;
        m1 = 2.0 * l - m2;
        p[0] = acc_to_byte(acc_hls_v(m1, m2, t->h + 1.0 / 3.0));
        p[1] = acc_to_byte(acc_hls_v(m1, m2, t->h));
        p[2] = acc_to_byte(acc_hls_v(m1, m2, t->h - 1.0 / 3.0));
    }
}
/* BMW's picture in, the recoloured one out (malloc'd, *wn bytes), or 0: it must decode to exactly the pixels made. */
static unsigned char* acc_gauge_make(const unsigned char* in, long n, const acc_target* t, long* wn) {
    unsigned w, h, w2, h2;
    unsigned char *px = 0, *back = 0, *out = 0;
    long cap;
    if (!acc_png_decode(in, n, &w, &h, &px)) return 0;
    acc_gauge_pixels(px, (unsigned long)w * h, t);
    cap = (long)compressBound((unsigned long)(w * 4 + 1) * h) + 64;
    out = (unsigned char*)malloc((size_t)cap);
    *wn = out ? acc_png_encode(px, w, h, out, cap) : 0;
    if (*wn <= 0 || !acc_png_decode(out, *wn, &w2, &h2, &back) || w2 != w || h2 != h ||
        memcmp(back, px, (size_t)w * h * 4) != 0) { free(out); out = 0; }
    free(px); free(back);
    return out;
}

#endif
