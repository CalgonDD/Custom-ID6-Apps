/* screen_layer.h: one full-screen QNX Screen window on top of the iDrive picture, for the full-screen dashboards
 * (2026-11-26). It is the route a display test proved on this car (2026-11-18: sharp,
 * correctly placed, 24-26 fps, restored every time, colour order 0xAARRGGBB), made reusable:
 *
 *   sl_open()     Screen context + a window the size of iDrive's layer with id string SCREEN_SURFACE, two buffers.
 *                 The programs always draw 1280x480 (sl_back); on another layer size sl_post scales that into the
 *                 fitted place (sl_fit_region), the rest see-through.
 *   sl_show()     first time: a transparent first post (creates the LayerManager surface), source/destination
 *                 region, opacity; every time: our surface first in the HMI layer's render order (keeping all
 *                 others), visibility 1.
 *   sl_post()     one finished frame.
 *   sl_hide()     a fully transparent frame FIRST (immediate, no external command: whatever iDrive shows
 *                 underneath - the camera, a warning - is visible at once), then visibility 0.
 *   sl_restore()  our id out of the CURRENT render order (never an empty order), visibility 0. Safe to repeat.
 *
 * The render order is only changed after it was read; no read, nothing touched. Libraries are opened at run time
 * (the SDK has no Screen header); the API table and the command runner are replaceable for host tests. */
#ifndef SCREEN_LAYER_H
#define SCREEN_LAYER_H

#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef SL_LMC
#define SL_LMC "/opt/sys/bin/LayerManagerControl"
#endif
#define SL_ENV "LD_LIBRARY_PATH=/opt/sys/lib:/fs/sda0/opt/sys/lib:/lib:/fs/sda0/lib:/usr/lib "
#define SL_HMI_LAYER "0x80000000"
enum { SL_W = 1280, SL_H = 480, SL_MAX_ORDER = 16 };

/* QNX Screen numbers on this unit's libscreen. */
enum {
    SL_APPLICATION_CONTEXT = 0, SL_APPLICATION_WINDOW = 0, SL_PROPERTY_BUFFER_SIZE = 5, SL_PROPERTY_FORMAT = 14,
    SL_PROPERTY_ID_STRING = 20, SL_PROPERTY_POINTER = 34, SL_PROPERTY_POSITION = 35, SL_PROPERTY_RENDER_BUFFERS = 37,
    SL_PROPERTY_SIZE = 40, SL_PROPERTY_USAGE = 48, SL_FORMAT_RGBA8888 = 8, SL_USAGE_NATIVE = 1,
    SL_USAGE_WRITE = 4
};

typedef struct {
    int (*create_context)(void **ctx, int flags);
    int (*destroy_context)(void *ctx);
    int (*create_window_type)(void **win, void *ctx, int type);
    int (*destroy_window)(void *win);
    int (*create_window_buffers)(void *win, int count);
    int (*set_window_iv)(void *win, int prop, const int *val);
    int (*set_window_cv)(void *win, int prop, int len, const char *val);
    int (*get_window_pv)(void *win, int prop, void **val);
    int (*get_buffer_pv)(void *buf, int prop, void **val);
    int (*post_window)(void *win, void *buf, int count, const int *rects, int flags);
} sl_api;

typedef int (*sl_runner)(const char *cmd, char *out, size_t size);
typedef void (*sl_logger)(const char *text);

typedef struct {
    const sl_api *api;
    sl_runner run;
    sl_logger log;
    unsigned surface;
    void *ctx, *win, *bufs[2];
    uint32_t *px[2];
    unsigned back;        /* the buffer to draw next */
    int surface_ready;    /* LayerManager surface made and given its regions */
    int shown;
    int lw, lh;           /* window and buffer size = iDrive's layer (0 before sl_open) */
    int fx, fy, fw, fh;   /* where the 1280x480 picture goes in it */
    uint32_t *frame;      /* the 1280x480 drawing, in ordinary memory: blending straight in the window's buffer took
                             three times as long (2026-12-21); 0 only if there was no memory for it on a 1280x480 layer */
    int *xmap, *ymap;     /* source column / row of each fitted column / row, x 256 (low byte: weight of the next) */
} sl_layer;

static void sl_logf(const sl_layer *l, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void sl_logf(const sl_layer *l, const char *fmt, ...) {
    char text[400];
    va_list ap;
    if (!l->log) return;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    l->log(text);
}

static void sl_sleep_ms(unsigned ms) {
    struct timespec t;
    t.tv_sec = ms / 1000u;
    t.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&t, &t) < 0 && errno == EINTR) {}
}

__attribute__((unused)) static int sl_popen_runner(const char *cmd, char *out, size_t size) {
    FILE *p = popen(cmd, "r");
    size_t used = 0;
    if (!p) { out[0] = 0; return -1; }
    while (used + 1 < size) {
        size_t got = fread(out + used, 1, size - 1 - used, p);
        if (!got) break;
        used += got;
    }
    out[used] = 0;
    if (used + 1 >= size) { char sink[256]; while (fread(sink, 1, sizeof sink, p)) {} }
    return pclose(p);
}

static int sl_lm(const sl_layer *l, char *out, size_t size, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static int sl_lm(const sl_layer *l, char *out, size_t size, const char *fmt, ...) {
    char args[1024], cmd[1200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(args, sizeof args, fmt, ap);
    va_end(ap);
    snprintf(cmd, sizeof cmd, SL_ENV SL_LMC " %s 2>&1", args);
    return l->run(cmd, out, size);
}

/* Ids from "surface render order: 256(0x100), 1281(0x501)," (-1: no such line, then nothing may change). */
static int sl_parse_order(const char *dump, unsigned *ids, int max) {
    const char *k = strstr(dump, "surface render order:");
    int n = 0;
    if (!k) return -1;
    k += strlen("surface render order:");
    while (*k && *k != '\n' && n < max) {
        if (*k >= '0' && *k <= '9') {
            char *end;
            unsigned long v = strtoul(k, &end, 10);
            if (*end == 'x' || *end == 'X') v = strtoul(k, &end, 16);
            ids[n++] = (unsigned)v;
            k = end;
            if (*k == '(') { while (*k && *k != ')' && *k != '\n') ++k; }
        } else {
            ++k;
        }
    }
    return n;
}

static int sl_format_order(const unsigned *ids, int n, char *out, size_t size) {
    size_t used = 0;
    int i;
    out[0] = 0;
    for (i = 0; i < n; ++i) {
        int w = snprintf(out + used, size - used, "%s0x%x", i ? "," : "", ids[i]);
        if (w < 0 || (size_t)w >= size - used) return 0;
        used += (size_t)w;
    }
    return 1;
}

static int sl_without(unsigned *ids, int n, unsigned id) {
    int i, m = 0;
    for (i = 0; i < n; ++i)
        if (ids[i] != id) ids[m++] = ids[i];
    return m;
}

static int sl_read_order(const sl_layer *l, unsigned *ids, int max) {
    char out[2048];
    int n;
    sl_lm(l, out, sizeof out, "get layer " SL_HMI_LAYER);
    n = sl_parse_order(out, ids, max);
    if (n < 0) sl_logf(l, "render_order_unreadable");
    return n;
}

/* Our id out of the current render order (only if it is in it), surface hidden. */
static int sl_restore(const sl_layer *l) {
    unsigned ids[SL_MAX_ORDER];
    char list[200], out[1024];
    int n = sl_read_order(l, ids, SL_MAX_ORDER), m;
    if (n >= 0) {
        m = sl_without(ids, n, l->surface);
        if (m != n) {
            if (!m) { ids[0] = 0x100u; m = 1; }   /* only ours was left: the iDrive picture */
            sl_format_order(ids, m, list, sizeof list);
            sl_lm(l, out, sizeof out, "set layer " SL_HMI_LAYER " render order %s", list);
            sl_logf(l, "restore render_order=%s", list);
        }
    }
    sl_lm(l, out, sizeof out, "set surface %u visibility 0", l->surface);
    return n >= 0;
}

/* Where our 1280x480 picture goes on iDrive's layer (2026-12-09, GitHub issue 6: a 1440x540 750Li showed it in
 * the top-left corner). The layer's size is its "original size" (the snow program reads the same; the owner's car:
 * 1280x480). Fitted exactly as the installer fits the pages over it (display.go scaleLayout): as large as fits,
 * never stretched, centred, with the same integer arithmetic so picture and page line up. Unknown: 1280x480. */
static void sl_fit_region(sl_layer *l) {
    char out[2048];
    const char *k;
    unsigned lw = 0, lh = 0;
    int tries;
    for (tries = 0; tries < 3; ++tries) {   /* one lost answer would leave a 1440x540 screen partly empty (2026-12-21) */
        sl_lm(l, out, sizeof out, "get layer " SL_HMI_LAYER);
        k = strstr(out, "original size:");
        if (k && sscanf(k, "original size: x=%u, y=%u", &lw, &lh) == 2 && lw >= 640 && lh >= 240 && lw <= 4096 && lh <= 4096)
            break;
        lw = SL_W, lh = SL_H;
    }
    l->lw = (int)lw;
    l->lh = (int)lh;
    l->fw = l->lw < l->lh * SL_W / SL_H ? l->lw : l->lh * SL_W / SL_H;
    l->fh = l->lh < l->lw * SL_H / SL_W ? l->lh : l->lw * SL_H / SL_W;
    l->fx = (l->lw - l->fw) / 2;
    l->fy = (l->lh - l->fh) / 2;
    sl_logf(l, "layer %ux%u picture %d,%d %dx%d", lw, lh, l->fx, l->fy, l->fw, l->fh);
}

/* Pixel centre i of n mapped onto a source of size src, in 1/256 pixels, clamped so i and i+1 are both inside. */
static int sl_source(int i, int n, int src) {
    long long s = ((long long)(2 * i + 1) * src * 256) / (2LL * n) - 128;
    if (s < 0) s = 0;
    if (s > (long long)(src - 1) * 256) s = (long long)(src - 1) * 256;
    return (int)s;
}

/* a to b by w/256, all four 8-bit channels at once (two per 32-bit lane pair; 255 * 256 still fits 16 bits). */
static uint32_t sl_mix(uint32_t a, uint32_t b, unsigned w) {
    uint32_t rb = (((a & 0xff00ffu) * (256u - w) + (b & 0xff00ffu) * w) >> 8) & 0xff00ffu;
    uint32_t ag = ((((a >> 8) & 0xff00ffu) * (256u - w) + ((b >> 8) & 0xff00ffu) * w) >> 8) & 0xff00ffu;
    return rb | ag << 8;
}

/* Context, window and two buffers, the size of iDrive's layer (2026-12-10, GitHub issue 6: on the 750Li's
 * 1440x540 layer a 1280x480 window given a 1440x540 destination region stayed 1280x480 in the top-left corner;
 * MTools' snow, whose window is the layer's size, filled that screen). Nothing is on screen yet. 0 = ok. */
static int sl_open(sl_layer *l) {
    char idstr[16];
    int usage = SL_USAGE_NATIVE | SL_USAGE_WRITE, format = SL_FORMAT_RGBA8888, size[2], pos[2] = {0, 0};
    int i;
    sl_fit_region(l);
    size[0] = l->lw;
    size[1] = l->lh;
    l->frame = (uint32_t *)calloc((size_t)SL_W * SL_H, 4u);
    if (l->lw != SL_W || l->lh != SL_H) {
        l->xmap = (int *)malloc((size_t)l->fw * sizeof(int));
        l->ymap = (int *)malloc((size_t)l->fh * sizeof(int));
        if (!l->frame || !l->xmap || !l->ymap) {
            sl_logf(l, "fail step=scale_memory");
            return -1;
        }
        for (i = 0; i < l->fw; ++i) l->xmap[i] = sl_source(i, l->fw, SL_W);
        for (i = 0; i < l->fh; ++i) l->ymap[i] = sl_source(i, l->fh, SL_H);
        sl_logf(l, "scaled window %dx%d", l->lw, l->lh);
    }
    if (l->api->create_context(&l->ctx, SL_APPLICATION_CONTEXT) != 0 || !l->ctx) {
        sl_logf(l, "fail step=create_context errno=%d", errno);
        return -1;
    }
    if (l->api->create_window_type(&l->win, l->ctx, SL_APPLICATION_WINDOW) != 0 || !l->win) {
        sl_logf(l, "fail step=create_window errno=%d", errno);
        return -1;
    }
    snprintf(idstr, sizeof idstr, "%u", l->surface);
    l->api->set_window_cv(l->win, SL_PROPERTY_ID_STRING, (int)strlen(idstr), idstr);
    l->api->set_window_iv(l->win, SL_PROPERTY_USAGE, &usage);
    l->api->set_window_iv(l->win, SL_PROPERTY_FORMAT, &format);
    l->api->set_window_iv(l->win, SL_PROPERTY_BUFFER_SIZE, size);
    l->api->set_window_iv(l->win, SL_PROPERTY_SIZE, size);
    l->api->set_window_iv(l->win, SL_PROPERTY_POSITION, pos);
    if (l->api->create_window_buffers(l->win, 2) != 0) {
        sl_logf(l, "fail step=create_buffers errno=%d", errno);
        return -1;
    }
    l->api->get_window_pv(l->win, SL_PROPERTY_RENDER_BUFFERS, l->bufs);
    for (i = 0; i < 2; ++i) {
        void *p = 0;
        if (l->bufs[i]) l->api->get_buffer_pv(l->bufs[i], SL_PROPERTY_POINTER, &p);
        l->px[i] = (uint32_t *)p;
    }
    if (!l->px[0] || !l->px[1]) {
        sl_logf(l, "fail step=buffer_pointers");
        return -1;
    }
    memset(l->px[0], 0, (size_t)l->lw * l->lh * 4u);   /* outside the fitted place stays see-through */
    memset(l->px[1], 0, (size_t)l->lw * l->lh * 4u);
    return 0;
}

/* Where to draw the next 1280x480 frame (stride 1280): sl_post copies or scales it into the window's buffer (this
 * unit's libscreen has no buffer stride call, so buffers are stride = width). */
static uint32_t *sl_back(sl_layer *l) { return l->frame ? l->frame : l->px[l->back]; }

static int sl_post(sl_layer *l) {
    int rect[4] = {0, 0, l->lw, l->lh}, rc, x, y;
    if (l->frame && !l->xmap) {
        memcpy(l->px[l->back], l->frame, (size_t)SL_W * SL_H * 4u);
    } else if (l->frame) {   /* blended (bilinear) into the fitted place: nearest pixel doubled every 8th line on 1440x540
                         and made text look rough (GitHub issue 28, 2026-12-12) */
        uint32_t *dst = l->px[l->back];
        for (y = 0; y < l->fh; ++y) {
            uint32_t *row = dst + (size_t)(l->fy + y) * l->lw + l->fx;
            const int sy = l->ymap[y] >> 8, wy = l->ymap[y] & 255;
            const uint32_t *top = l->frame + (size_t)sy * SL_W, *bottom = wy ? top + SL_W : top;
            for (x = 0; x < l->fw; ++x) {
                const int sx = l->xmap[x] >> 8, wx = l->xmap[x] & 255, nx = wx ? sx + 1 : sx;
                row[x] = sl_mix(sl_mix(top[sx], top[nx], (unsigned)wx), sl_mix(bottom[sx], bottom[nx], (unsigned)wx),
                                (unsigned)wy);
            }
        }
    }
    rc = l->api->post_window(l->win, l->bufs[l->back], 1, rect, 0);
    l->back ^= 1u;
    return rc;
}

/* Makes our LayerManager surface (a see-through post) and sets its size and opacity; it stays out of iDrive's render
 * order, so nothing shows. The programs call it at start, while the plugin's show delay runs (2026-12-13: it took
 * ~120 ms of each first show, car trace 2026-12-10); sl_show calls it if that failed. 0 = ready. */
static int sl_prepare(sl_layer *l, int (*stop)(void *), void *stop_arg) {
    char out[2048];
    int i;
    if (l->surface_ready) return 0;
    memset(sl_back(l), 0, (size_t)SL_W * SL_H * 4u);
    i = sl_post(l);                                  /* transparent: makes the LayerManager surface */
    sl_logf(l, "first_post rc=%d", i);
    for (i = 0; i < 10; ++i) {
        const char *k;
        long long native = -1;
        if (stop && stop(stop_arg)) return -2;
        sl_lm(l, out, sizeof out,
              "set surface %u source region 0 0 %d %d; " SL_ENV SL_LMC " set surface %u destination region 0 0 %d %d; "
              SL_ENV SL_LMC " set surface %u opacity 1.0; " SL_ENV SL_LMC " get surface %u",
              l->surface, l->lw, l->lh, l->surface, l->lw, l->lh, l->surface, l->surface);
        k = strstr(out, "native surface:");
        if (k) native = strtoll(k + 15, 0, 10);
        if (native > 0 && native != 4294967295LL) {
            sl_logf(l, "surface_ready id=%u native=%lld tries=%d", l->surface, native, i + 1);
            l->surface_ready = 1;
            return 0;
        }
        sl_sleep_ms(200);
    }
    sl_logf(l, "fail step=surface_not_created");
    return -1;
}

/* Makes the layer visible; the caller has drawn and posts the frame right after. stop() is asked between the
 * slow steps, so a hide that arrives meanwhile cuts it short. 0 = shown. */
static int sl_show(sl_layer *l, int (*stop)(void *), void *stop_arg) {
    unsigned ids[SL_MAX_ORDER + 1], with[SL_MAX_ORDER + 1];
    char list[200], out[2048];
    int n, i = sl_prepare(l, stop, stop_arg);
    if (i != 0) return i;
    if (stop && stop(stop_arg)) return -2;
    n = sl_read_order(l, ids, SL_MAX_ORDER);
    if (n <= 0) {
        sl_logf(l, "refused reason=%s", n < 0 ? "no_render_order" : "empty_render_order");
        return -1;
    }
    if (stop && stop(stop_arg)) return -2;
    if (ids[0] != l->surface) {   /* one LayerManagerControl run for order and visibility (~65 ms each, car trace) */
        n = sl_without(ids, n, l->surface);
        with[0] = l->surface;
        for (i = 0; i < n; ++i) with[i + 1] = ids[i];
        sl_format_order(with, n + 1, list, sizeof list);
        sl_lm(l, out, sizeof out, "set layer " SL_HMI_LAYER " render order %s; " SL_ENV SL_LMC " set surface %u visibility 1",
              list, l->surface);
        sl_logf(l, "render_order_set %s", list);
    } else {
        sl_lm(l, out, sizeof out, "set surface %u visibility 1", l->surface);
    }
    l->shown = 1;
    return 0;
}

static void sl_hide(sl_layer *l) {
    char out[512];
    if (l->px[0] && l->win) {
        memset(sl_back(l), 0, (size_t)SL_W * SL_H * 4u);
        sl_post(l);                                      /* see-through at once */
    }
    /* Out of iDrive's render order too, not just invisible (2026-12-09): upstream iDriveDeck's full-screen apps only
     * show when the order is iDrive's picture alone. sl_show puts us back in front. */
    (void)out;
    sl_restore(l);
    l->shown = 0;
}

static void sl_close(sl_layer *l) {
    if (l->win) l->api->destroy_window(l->win);
    if (l->ctx) l->api->destroy_context(l->ctx);
    l->win = l->ctx = 0;
    l->px[0] = l->px[1] = 0;
    free(l->frame);
    free(l->xmap);
    free(l->ymap);
    l->frame = 0;
    l->xmap = l->ymap = 0;
}

/* Binds the real libscreen (it lives in /fs/sda0/lib on this unit). 0 = ok. */
__attribute__((unused)) static int sl_bind(sl_api *s) {
    static const char *const paths[] = {"libscreen.so.1", "/fs/sda0/lib/libscreen.so.1", "/lib/libscreen.so.1",
                                        "/usr/lib/libscreen.so.1", 0};
    void *h = 0;
    int i;
    for (i = 0; paths[i] && !h; ++i) h = dlopen(paths[i], RTLD_NOW);
    if (!h) return -1;
#define SL_SYM(field, name) do { void *f_ = dlsym(h, name); if (!f_) return -2; memcpy(&s->field, &f_, sizeof f_); } while (0)
    SL_SYM(create_context, "screen_create_context");
    SL_SYM(destroy_context, "screen_destroy_context");
    SL_SYM(create_window_type, "screen_create_window_type");
    SL_SYM(destroy_window, "screen_destroy_window");
    SL_SYM(create_window_buffers, "screen_create_window_buffers");
    SL_SYM(set_window_iv, "screen_set_window_property_iv");
    SL_SYM(set_window_cv, "screen_set_window_property_cv");
    SL_SYM(get_window_pv, "screen_get_window_property_pv");
    SL_SYM(get_buffer_pv, "screen_get_buffer_property_pv");
    SL_SYM(post_window, "screen_post_window");
#undef SL_SYM
    return 0;
}

#endif
