/* screen_fake.h: HOST TESTS ONLY (never built for QNX: src/mshift_screen.c includes it under #ifndef __QNX__).
 * Stand-ins for libscreen and LayerManagerControl. With SCREEN_FAKE_DIR set, every posted frame is written to
 * $SCREEN_FAKE_DIR/frame.ppm (premultiplied colour over black), the post count and whether the last frame was fully
 * see-through to posts.txt, and every LayerManagerControl command to lmc.log. The render order starts as 0x100. */
#ifndef SCREEN_FAKE_H
#define SCREEN_FAKE_H

static uint32_t *fake_px[2];
/* Window size (property 40) and buffer size (property 5) as set; like libscreen, buffers without their own size
 * take the window's. Frames are written at the buffer size. */
static int fake_win_w = SL_W, fake_win_h = SL_H, fake_buf_w = 0, fake_buf_h = 0, fake_w = SL_W, fake_h = SL_H;
static unsigned fake_posts = 0;
static char fake_order[200] = "256(0x100)";

static const char *fake_dir(void) {
    const char *d = getenv("SCREEN_FAKE_DIR");
    return d ? d : ".";
}

static void fake_append(const char *name, const char *text) {
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s", fake_dir(), name);
    if ((f = fopen(path, "a")) != 0) { fputs(text, f); fputc('\n', f); fclose(f); }
}

static int fake_runner(const char *cmd, char *out, size_t size) {
    const char *k;
    fake_append("lmc.log", cmd);
    out[0] = 0;
    if ((k = strstr(cmd, "render order ")) != 0 && strstr(cmd, "set layer")) {
        unsigned ids[SL_MAX_ORDER];
        int n = 0, i;
        size_t used = 0;
        const char *p = k + 13;
        while (*p && *p != ' ' && n < SL_MAX_ORDER) {
            char *end;
            ids[n++] = (unsigned)strtoul(p, &end, 16);
            p = *end == ',' ? end + 1 : end;
        }
        fake_order[0] = 0;
        for (i = 0; i < n; ++i)
            used += (size_t)snprintf(fake_order + used, sizeof fake_order - used, "%s%u(0x%x)", i ? ", " : "", ids[i], ids[i]);
    } else if (strstr(cmd, "get layer")) {
        /* SCREEN_FAKE_LAYER="WxH": the layer's size, as LayerManagerControl prints it (unset: not printed). */
        const char *sz = getenv("SCREEN_FAKE_LAYER");
        unsigned w = 0, h = 0;
        if (sz && sscanf(sz, "%ux%u", &w, &h) == 2)
            snprintf(out, size, "layer 2147483648 (0x80000000)\n  original size: x=%u, y=%u\n"
                     "  surface render order: %s,\n", w, h, fake_order);
        else
            snprintf(out, size, "layer 2147483648 (0x80000000)\n  surface render order: %s,\n", fake_order);
    } else if (strstr(cmd, "get surface")) {
        snprintf(out, size, "surface 1301 (0x515)\n  native surface: 42\n");
    }
    return 0;
}

static int fake_create_context(void **ctx, int flags) { (void)flags; *ctx = (void *)1; return 0; }
static int fake_destroy_context(void *ctx) { (void)ctx; return 0; }
static int fake_create_window_type(void **win, void *ctx, int type) { (void)ctx; (void)type; *win = (void *)2; return 0; }
static int fake_destroy_window(void *win) { (void)win; free(fake_px[0]); free(fake_px[1]); fake_px[0] = fake_px[1] = 0; return 0; }
static int fake_create_window_buffers(void *win, int count) {
    (void)win; (void)count;
    fake_w = fake_buf_w ? fake_buf_w : fake_win_w;
    fake_h = fake_buf_h ? fake_buf_h : fake_win_h;
    fake_px[0] = (uint32_t *)calloc((size_t)fake_w * fake_h, 4);
    fake_px[1] = (uint32_t *)calloc((size_t)fake_w * fake_h, 4);
    return fake_px[0] && fake_px[1] ? 0 : -1;
}
static int fake_set_window_iv(void *win, int prop, const int *val) {
    (void)win;
    if (prop == 40) { fake_win_w = val[0]; fake_win_h = val[1]; }
    if (prop == 5) { fake_buf_w = val[0]; fake_buf_h = val[1]; }
    return 0;
}
static int fake_set_window_cv(void *win, int prop, int len, const char *val) { (void)win; (void)prop; (void)len; (void)val; return 0; }
static int fake_get_window_pv(void *win, int prop, void **val) { (void)win; (void)prop; val[0] = &fake_px[0]; val[1] = &fake_px[1]; return 0; }
static int fake_get_buffer_pv(void *buf, int prop, void **val) { (void)prop; *val = *(uint32_t **)buf; return 0; }
static int fake_post_window(void *win, void *buf, int count, const int *rects, int flags) {
    const uint32_t *px = *(uint32_t **)buf;
    char path[512], line[64];
    FILE *f;
    int i, clear = 1;
    (void)win; (void)count; (void)rects; (void)flags;
    snprintf(path, sizeof path, "%s/frame.ppm", fake_dir());
    if ((f = fopen(path, "wb")) != 0) {
        fprintf(f, "P6\n%d %d\n255\n", fake_w, fake_h);
        for (i = 0; i < fake_w * fake_h; ++i) {
            unsigned char rgb[3] = {(unsigned char)(px[i] >> 16), (unsigned char)(px[i] >> 8), (unsigned char)px[i]};
            if (px[i]) clear = 0;
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
    ++fake_posts;
    snprintf(path, sizeof path, "%s/posts.txt", fake_dir());
    if ((f = fopen(path, "w")) != 0) {
        snprintf(line, sizeof line, "%u %s\n", fake_posts, clear ? "clear" : "picture");
        fputs(line, f);
        fclose(f);
    }
    return 0;
}

static int fake_bind(sl_api *s) {
    s->create_context = fake_create_context;
    s->destroy_context = fake_destroy_context;
    s->create_window_type = fake_create_window_type;
    s->destroy_window = fake_destroy_window;
    s->create_window_buffers = fake_create_window_buffers;
    s->set_window_iv = fake_set_window_iv;
    s->set_window_cv = fake_set_window_cv;
    s->get_window_pv = fake_get_window_pv;
    s->get_buffer_pv = fake_get_buffer_pv;
    s->post_window = fake_post_window;
    return 0;
}

static void fake_setup(sl_layer *l) { l->run = fake_runner; }

#endif
