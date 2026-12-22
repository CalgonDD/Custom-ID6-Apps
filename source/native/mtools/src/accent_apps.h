/* accent_apps.h: the accent colour on OUR apps' buttons (2026-12-07, design MTOOLS_ACCENT_COLOUR_DESIGN_2026-12-07.md
 * 0.12; owner: "the gauges themselves can be excluded from the accents. Just buttons" / "or even just the outline of
 * buttons in our custom apps"). Plain C on top of accent_core.h, no file access (src/accent_tool.c does that), so it
 * is tested on the PC (tests/test_accent_apps.c).
 *
 * What changes is listed, picture by picture, in accent-apps.map (tools/make_accent_maps.py, shipped with MTools):
 *   MTOOLS-ACCENT-APPS 1
 *   file <App> <file name> <sha256 of the file as installed>
 *   pic <App> <file name> <zip entry name | pack picture id> <g|r|w> <span count>
 *   <y> <x> <count>                       (the pixels to change: spans, in the picture's own coordinates)
 *   end
 * g: test G's rule (orange family -> the accent colour), only on the listed pixels: the "Active"/"On" frame and badge
 *    of a button (the pixels where the button differs from its not-active twin and are orange).
 * r: the knob ring (the outline round the button the knob is on, blue in our design): the whole picture, every
 *    pixel of the ring's blue family moved onto the accent colour (the ring's own blue becomes exactly the colour).
 * w: a white knob ring (MGFlasher): the whole picture takes the accent colour, its light and dark kept.
 * Files: <App>_ALL_Images.zip (iDrive's pictures: 8-bit RGBA PNGs) and <App>_screen.pak (src/screen_pack.h).
 * Nothing else in either file changes. */
#ifndef MTOOLS_ACCENT_APPS_H
#define MTOOLS_ACCENT_APPS_H

#include "accent_core.h"

/* ---------- the knob ring rule ---------- */
static const unsigned char kAccRingRgb[3] = {96, 170, 236};   /* tools/fs_tiles.py RING */
static int acc_ring(double r, double g, double b, const acc_target* t, double* nr, double* ng, double* nb) {
    double h, s, v, rh, rs, rv, ns, nv;
    acc_rgb_to_hsv(r, g, b, &h, &s, &v);
    if (!(s >= 0.2 && h >= 180 / 360.0 && h <= 240 / 360.0)) return 0;
    acc_rgb_to_hsv(kAccRingRgb[0] / 255.0, kAccRingRgb[1] / 255.0, kAccRingRgb[2] / 255.0, &rh, &rs, &rv);
    ns = s * t->s / rs; if (ns > 1.0) ns = 1.0;
    nv = v * t->v / rv; if (nv > 1.0) nv = 1.0;
    acc_hsv_to_rgb(t->h, ns, nv, nr, ng, nb);
    return 1;
}
static int acc_white(double r, double g, double b, const acc_target* t, double* nr, double* ng, double* nb) {
    double h, s, v;
    acc_rgb_to_hsv(r, g, b, &h, &s, &v);
    acc_hsv_to_rgb(t->h, t->s, v * t->v, nr, ng, nb);
    return 1;
}
/* One 8-bit straight (not premultiplied) colour through rule 'g', 'r' or 'w'. */
static void acc_rule(unsigned char* rgb, char kind, const acc_target* t) {
    double r, g, b;
    int hit = kind == 'r' ? acc_ring(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0, t, &r, &g, &b)
            : kind == 'w' ? acc_white(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0, t, &r, &g, &b)
                          : acc_remap(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0, t, 0.3, &r, &g, &b);
    if (!hit) return;
    rgb[0] = acc_to_byte(r); rgb[1] = acc_to_byte(g); rgb[2] = acc_to_byte(b);
}

/* ---------- the map ---------- */
typedef struct { char app[32], file[64], sha[65]; } acc_mfile;
typedef struct { int file; char key[40]; char kind; long span0, nspans; } acc_mpic;
typedef struct {
    acc_mfile* files; int nfiles;
    acc_mpic* pics; int npics;
    long* spans; long nspans;   /* y, x, count triples */
} acc_map;

static void acc_map_free(acc_map* m) { free(m->files); free(m->pics); free(m->spans); memset(m, 0, sizeof *m); }

static int acc_safe_name(const char* s) {   /* letters, digits, . _ - only (they become paths) */
    if (!*s || s[0] == '.') return 0;
    for (; *s; ++s)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' ||
              *s == '_' || *s == '-')) return 0;
    return 1;
}

/* Parses the map text (n bytes, need not end in 0). 1 ok, 0 not a map we understand. */
static int acc_map_parse(const char* text, long n, acc_map* m) {
    long at = 0, line_no = 0, want_spans = 0;
    int ended = 0;
    long cap_f = 16, cap_p = 64, cap_s = 4096;
    memset(m, 0, sizeof *m);
    m->files = (acc_mfile*)malloc(sizeof(acc_mfile) * (size_t)cap_f);
    m->pics = (acc_mpic*)malloc(sizeof(acc_mpic) * (size_t)cap_p);
    m->spans = (long*)malloc(sizeof(long) * (size_t)cap_s * 3);
    if (!m->files || !m->pics || !m->spans) { acc_map_free(m); return 0; }
    while (at < n && !ended) {
        char line[256];
        long len = 0;
        while (at < n && text[at] != '\n') { if (len < 255) line[len++] = text[at]; ++at; }
        ++at;
        if (len >= 255) { acc_map_free(m); return 0; }
        if (len && line[len - 1] == '\r') --len;
        line[len] = 0;
        ++line_no;
        if (line_no == 1) { if (strcmp(line, "MTOOLS-ACCENT-APPS 1") != 0) { acc_map_free(m); return 0; } continue; }
        if (want_spans) {
            long y, x, c;
            char extra;
            if (sscanf(line, "%ld %ld %ld %c", &y, &x, &c, &extra) != 3 || y < 0 || x < 0 || c <= 0 || y > 4096 ||
                x + c > 4096) { acc_map_free(m); return 0; }
            if (m->nspans == cap_s) {
                long* s2;
                cap_s *= 2;
                s2 = (long*)realloc(m->spans, sizeof(long) * (size_t)cap_s * 3);
                if (!s2) { acc_map_free(m); return 0; }
                m->spans = s2;
            }
            m->spans[3 * m->nspans] = y; m->spans[3 * m->nspans + 1] = x; m->spans[3 * m->nspans + 2] = c;
            ++m->nspans;
            --want_spans;
            continue;
        }
        if (!strcmp(line, "end")) { ended = 1; continue; }
        if (!strncmp(line, "file ", 5)) {
            acc_mfile f;
            if (sscanf(line + 5, "%31s %63s %64s", f.app, f.file, f.sha) != 3 || strlen(f.sha) != 64 ||
                !acc_safe_name(f.app) || !acc_safe_name(f.file)) { acc_map_free(m); return 0; }
            if (m->nfiles == cap_f) {
                acc_mfile* f2;
                cap_f *= 2;
                f2 = (acc_mfile*)realloc(m->files, sizeof(acc_mfile) * (size_t)cap_f);
                if (!f2) { acc_map_free(m); return 0; }
                m->files = f2;
            }
            m->files[m->nfiles++] = f;
            continue;
        }
        if (!strncmp(line, "pic ", 4)) {
            char app[32], file[64], key[40], kind[4];
            long count;
            int i, found = 0;
            acc_mpic p;
            if (sscanf(line + 4, "%31s %63s %39s %3s %ld", app, file, key, kind, &count) != 5 || count < 0 ||
                (strcmp(kind, "g") != 0 && strcmp(kind, "r") != 0 && strcmp(kind, "w") != 0) || !acc_safe_name(key)) { acc_map_free(m); return 0; }
            snprintf(p.key, sizeof p.key, "%s", key);
            p.kind = kind[0];
            p.span0 = m->nspans;
            p.nspans = count;
            /* 2026-12-09: one file may be listed in several versions (MStrobe's pack per car picture): the picture
             * belongs to every one of them, sharing the spans that follow. */
            for (i = 0; i < m->nfiles; ++i) {
                if (strcmp(m->files[i].app, app) != 0 || strcmp(m->files[i].file, file) != 0) continue;
                p.file = i;
                if (m->npics == cap_p) {
                    acc_mpic* p2;
                    cap_p *= 2;
                    p2 = (acc_mpic*)realloc(m->pics, sizeof(acc_mpic) * (size_t)cap_p);
                    if (!p2) { acc_map_free(m); return 0; }
                    m->pics = p2;
                }
                m->pics[m->npics++] = p;
                ++found;
            }
            if (!found) { acc_map_free(m); return 0; }
            want_spans = count;
            continue;
        }
        if (len) { acc_map_free(m); return 0; }
    }
    if (!ended || want_spans) { acc_map_free(m); return 0; }
    return 1;
}

/* 1 if pixel (x, y) of picture p is listed ('r' and 'w' pictures: every pixel). */
static void acc_mask(const acc_map* m, const acc_mpic* p, unsigned char* mask, long w, long h) {
    long i;
    if (p->kind != 'g' && p->nspans == 0) { memset(mask, 1, (size_t)(w * h)); return; }
    memset(mask, 0, (size_t)(w * h));
    for (i = 0; i < p->nspans; ++i) {
        const long* s = m->spans + 3 * (p->span0 + i);
        long x;
        if (s[0] >= h) continue;
        for (x = s[1]; x < s[1] + s[2] && x < w; ++x) mask[s[0] * w + x] = 1;
    }
}

/* ---------- full-screen pack: recoloured in place ---------- */
static uint32_t acc_le32(const unsigned char* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
/* Premultiplied 0xAARRGGBB through a rule (straight colour = round-to-nearest unpremultiply, as tools do). */
static uint32_t acc_pak_pixel(uint32_t px, char kind, const acc_target* t) {
    unsigned a = px >> 24, k;
    unsigned char c[3];
    if (!a) return px;
    for (k = 0; k < 3; ++k) {
        unsigned v = (px >> (16 - 8 * k)) & 255u;
        v = (v * 255u + a / 2u) / a;
        c[k] = (unsigned char)(v > 255u ? 255u : v);
    }
    acc_rule(c, kind, t);
    return (uint32_t)a << 24 | (uint32_t)((c[0] * a + 127u) / 255u) << 16 | (uint32_t)((c[1] * a + 127u) / 255u) << 8 |
           (uint32_t)((c[2] * a + 127u) / 255u);
}
/* Recolours file index fi's listed pictures in the pack buf (n bytes). Returns pictures changed, or -1 the pack is
 * not as expected, -2 a listed picture is missing, -3 out of memory. */
static long acc_pak_walk(unsigned char* buf, long n, const acc_map* m, int fi, const acc_target* t, unsigned char* mark);
static long acc_pak_recolour(unsigned char* buf, long n, const acc_map* m, int fi, const acc_target* t) {
    return acc_pak_walk(buf, n, m, fi, t, 0);
}
/* With mark (n / 4 bytes, zeroed): sets mark[w] for every word a recolour of this pack may change, changes nothing. */
static long acc_pak_walk(unsigned char* buf, long n, const acc_map* m, int fi, const acc_target* t, unsigned char* mark) {
    long words = n / 4, at, i, done = 0, wanted = 0;
    unsigned ncomp, nmod, nimg, k;
    if (n % 4 || words < 6 || acc_le32(buf) != 0x3150534Du) return -1;
    ncomp = acc_le32(buf + 12); nmod = acc_le32(buf + 16); nimg = acc_le32(buf + 20);
    if (ncomp > 512u || nmod > 256u || nimg > 4096u) return -1;
    at = 6 + 5L * ncomp + 2L * nmod;
    for (i = 0; i < m->npics; ++i) if (m->pics[i].file == fi) ++wanted;
    for (k = 0; k < nimg; ++k) {
        uint32_t id, cw, ch, r;
        const acc_mpic* p = 0;
        unsigned char* mask = 0;
        char key[16];
        if (at + 5 > words) return -1;
        id = acc_le32(buf + 4 * at); cw = acc_le32(buf + 4 * (at + 3)); ch = acc_le32(buf + 4 * (at + 4));
        at += 5;
        snprintf(key, sizeof key, "%u", (unsigned)id);
        for (i = 0; i < m->npics; ++i) if (m->pics[i].file == fi && !strcmp(m->pics[i].key, key)) p = &m->pics[i];
        if (ch & 0x80000000u) {   /* a compressed picture (src/screen_pack.h, 2026-12-19): never one we recolour */
            if (p || at + 2 > words) return -1;
            at += 2 + ((long)acc_le32(buf + 4 * (at + 1)) + 3) / 4;
            if (at > words) return -1;
            continue;
        }
        if (cw > 4096u || ch > 4096u) return -1;
        if (p && cw && ch) {
            mask = (unsigned char*)malloc((size_t)cw * ch);
            if (!mask) return -3;
            acc_mask(m, p, mask, (long)cw, (long)ch);
        }
        for (r = 0; r < ch; ++r) {
            uint32_t spans, s, x = 0;
            if (at >= words) { free(mask); return -1; }
            spans = acc_le32(buf + 4 * at++);
            for (s = 0; s < spans; ++s) {
                uint32_t skip, count, c;
                if (at + 2 > words) { free(mask); return -1; }
                skip = acc_le32(buf + 4 * at); count = acc_le32(buf + 4 * (at + 1));
                at += 2;
                x += skip;
                if (x + count > cw || at + (long)count > words) { free(mask); return -1; }
                if (mask) {
                    for (c = 0; c < count; ++c)
                        if (mask[r * cw + x + c] && mark) mark[at + (long)c] = 1;
                        else if (mask[r * cw + x + c]) {
                            unsigned char* q = buf + 4 * (at + (long)c);
                            const uint32_t v = acc_pak_pixel(acc_le32(q), p->kind, t);
                            acc_put_le32(q, v);
                        }
                }
                x += count;
                at += (long)count;
            }
        }
        free(mask);
        if (p) ++done;
    }
    return done == wanted ? done : -2;
}

/* 1 if live is the original pack recoloured by us: same size, and it differs only in words a recolour may change.
 * Anything else (another version of the app, e.g. MHD Live's V2 look) is not ours to overwrite. */
static int acc_pak_ours(unsigned char* orig, long on, const unsigned char* live, long ln, const acc_map* m, int fi) {
    unsigned char* mark;
    long w, words = on / 4;
    int ours = 1;
    if (ln != on || on % 4) return 0;
    mark = (unsigned char*)calloc((size_t)words, 1);
    if (!mark) return 0;
    if (acc_pak_walk(orig, on, m, fi, 0, mark) < 0) ours = 0;
    for (w = 0; ours && w < words; ++w)
        if (!mark[w] && memcmp(orig + 4 * w, live + 4 * w, 4) != 0) ours = 0;
    free(mark);
    return ours;
}

/* ---------- iDrive picture zip: rebuilt with the listed PNGs recoloured ---------- */
static unsigned acc_le16(const unsigned char* p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static void acc_put_le16(unsigned char* p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }

typedef struct { const unsigned char* cen; const unsigned char* name; unsigned nlen, method, flags; uint32_t crc, csize, usize, lho; } acc_zent;

/* The central directory: *count entries into ents (cap). 1 ok. */
static int acc_zip_entries(const unsigned char* in, long n, acc_zent* ents, unsigned cap, unsigned* count) {
    long e, at;
    unsigned i, total;
    for (e = n - 22; e >= 0 && e >= n - 22 - 65535; --e) if (acc_le32(in + e) == 0x06054b50u) break;
    if (e < 0 || e < n - 22 - 65535) return 0;
    total = acc_le16(in + e + 10);
    at = (long)acc_le32(in + e + 16);
    if (total > cap || at < 0 || at > e) return 0;
    for (i = 0; i < total; ++i) {
        acc_zent* z = &ents[i];
        if (at + 46 > e || acc_le32(in + at) != 0x02014b50u) return 0;
        z->cen = in + at;
        z->flags = acc_le16(in + at + 8);
        z->method = acc_le16(in + at + 10);
        z->crc = acc_le32(in + at + 16);
        z->csize = acc_le32(in + at + 20);
        z->usize = acc_le32(in + at + 24);
        z->nlen = acc_le16(in + at + 28);
        z->lho = acc_le32(in + at + 42);
        z->name = in + at + 46;
        if ((z->method != 0 && z->method != 8) || (z->flags & 1) || at + 46 + (long)z->nlen > e) return 0;
        if ((long)z->lho + 30 > n || acc_le32(in + z->lho) != 0x04034b50u) return 0;
        {
            const long data = (long)z->lho + 30 + acc_le16(in + z->lho + 26) + acc_le16(in + z->lho + 28);
            if (data + (long)z->csize > n) return 0;
        }
        at += 46 + (long)z->nlen + acc_le16(in + at + 30) + acc_le16(in + at + 32);
    }
    *count = total;
    return 1;
}
static const unsigned char* acc_zent_data(const unsigned char* in, const acc_zent* z) {
    return in + z->lho + 30 + acc_le16(in + z->lho + 26) + acc_le16(in + z->lho + 28);
}
/* An entry's bytes (malloc'd, *n), CRC checked. */
static unsigned char* acc_zent_read(const unsigned char* in, const acc_zent* z) {
    unsigned char* out = (unsigned char*)malloc(z->usize ? z->usize : 1u);
    const unsigned char* data = acc_zent_data(in, z);
    if (!out) return 0;
    if (z->method == 0) {
        if (z->csize != z->usize) { free(out); return 0; }
        memcpy(out, data, z->usize);
    } else {
        z_stream s;
        int rc;
        memset(&s, 0, sizeof s);
        if (inflateInit2(&s, -15) != Z_OK) { free(out); return 0; }
        s.next_in = (unsigned char*)data; s.avail_in = z->csize;
        s.next_out = out; s.avail_out = z->usize;
        rc = inflate(&s, Z_FINISH);
        inflateEnd(&s);
        if (rc != Z_STREAM_END || s.total_out != z->usize) { free(out); return 0; }
    }
    if ((uint32_t)crc32(crc32(0L, Z_NULL, 0), out, z->usize) != z->crc) { free(out); return 0; }
    return out;
}
/* Raw deflate, level 9 (malloc'd, *outn). */
static unsigned char* acc_deflate(const unsigned char* in, unsigned long n, unsigned long* outn) {
    z_stream s;
    unsigned long cap = compressBound(n) + 64;
    unsigned char* out = (unsigned char*)malloc(cap);
    if (!out) return 0;
    memset(&s, 0, sizeof s);
    if (deflateInit2(&s, Z_BEST_COMPRESSION, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) { free(out); return 0; }
    s.next_in = (unsigned char*)in; s.avail_in = (uInt)n;
    s.next_out = out; s.avail_out = (uInt)cap;
    if (deflate(&s, Z_FINISH) != Z_STREAM_END) { deflateEnd(&s); free(out); return 0; }
    *outn = s.total_out;
    deflateEnd(&s);
    return out;
}

/* One PNG with picture p's pixels recoloured; the result is decoded again and must give exactly those pixels. */
static unsigned char* acc_png_recolour(const unsigned char* png, long n, const acc_map* m, const acc_mpic* p,
                                       const acc_target* t, long* outn) {
    unsigned w, h, w2, h2;
    unsigned char *px = 0, *mask = 0, *out = 0, *back = 0;
    unsigned long i, cap;
    long made;
    if (!acc_png_decode(png, n, &w, &h, &px)) return 0;
    mask = (unsigned char*)malloc((size_t)w * h);
    if (!mask) { free(px); return 0; }
    acc_mask(m, p, mask, (long)w, (long)h);
    for (i = 0; i < (unsigned long)w * h; ++i)
        if (mask[i] && px[4 * i + 3]) acc_rule(px + 4 * i, p->kind, t);
    free(mask);
    cap = compressBound((unsigned long)(w * 4 + 1) * h) + 128;
    out = (unsigned char*)malloc(cap);
    made = out ? acc_png_encode(px, w, h, out, (long)cap) : 0;
    if (made <= 0 || !acc_png_decode(out, made, &w2, &h2, &back) || w2 != w || h2 != h ||
        memcmp(back, px, (size_t)w * h * 4) != 0) {
        free(px); free(out); free(back); return 0;
    }
    free(px); free(back);
    *outn = made;
    return out;
}

enum { ACC_ZIP_MAX_ENTRIES = 4096 };
/* A zip entry name as the map names it: "57010.png" -> "57010". */
static void acc_zip_key(char* name) {
    const size_t n = strlen(name);
    if (n > 4 && !strcmp(name + n - 4, ".png")) name[n - 4] = 0;
}
/* Rebuilds the zip with file fi's listed PNGs recoloured (every other entry copied as it is). Returns the new zip
 * (malloc'd, *outn) or 0; *changed = pictures recoloured. Every listed picture must be there. */
static unsigned char* acc_zip_recolour(const unsigned char* in, long n, const acc_map* m, int fi, const acc_target* t,
                                       long* outn, long* changed) {
    static acc_zent ents[ACC_ZIP_MAX_ENTRIES];
    unsigned count, i;
    unsigned long cap = (unsigned long)n * 2 + 65536, at = 0, cen_at, cen_size;
    unsigned char* out;
    uint32_t* offsets;
    long wanted = 0, done = 0, k;
    unsigned char** newdata;
    unsigned long* newlen;
    uint32_t *newcrc, *newusize;
    if (!acc_zip_entries(in, n, ents, ACC_ZIP_MAX_ENTRIES, &count)) return 0;
    for (k = 0; k < m->npics; ++k) if (m->pics[k].file == fi) ++wanted;
    newdata = (unsigned char**)calloc(count ? count : 1u, sizeof *newdata);
    newlen = (unsigned long*)calloc(count ? count : 1u, sizeof *newlen);
    newcrc = (uint32_t*)calloc(count ? count : 1u, sizeof *newcrc);
    newusize = (uint32_t*)calloc(count ? count : 1u, sizeof *newusize);
    offsets = (uint32_t*)calloc(count ? count : 1u, sizeof *offsets);
    out = 0;
    if (!newdata || !newlen || !newcrc || !newusize || !offsets) goto fail;
    for (i = 0; i < count; ++i) {   /* the recoloured entries first (so the size is known) */
        const acc_mpic* p = 0;
        unsigned char *raw, *png;
        long pngn = 0;
        char name[64];
        if (ents[i].nlen >= sizeof name) continue;
        memcpy(name, ents[i].name, ents[i].nlen);
        name[ents[i].nlen] = 0;
        acc_zip_key(name);
        for (k = 0; k < m->npics; ++k) if (m->pics[k].file == fi && !strcmp(m->pics[k].key, name)) p = &m->pics[k];
        if (!p) continue;
        raw = acc_zent_read(in, &ents[i]);
        if (!raw) goto fail;
        png = acc_png_recolour(raw, (long)ents[i].usize, m, p, t, &pngn);
        free(raw);
        if (!png) goto fail;
        newcrc[i] = (uint32_t)crc32(crc32(0L, Z_NULL, 0), png, (uInt)pngn);
        newusize[i] = (uint32_t)pngn;
        newdata[i] = acc_deflate(png, (unsigned long)pngn, &newlen[i]);
        free(png);
        if (!newdata[i]) goto fail;
        cap += newlen[i];
        ++done;
    }
    if (done != wanted) goto fail;
    out = (unsigned char*)malloc(cap);
    if (!out) goto fail;
    for (i = 0; i < count; ++i) {
        const acc_zent* z = &ents[i];
        const int recoloured = newdata[i] != 0;
        const unsigned long clen = recoloured ? newlen[i] : z->csize;
        offsets[i] = (uint32_t)at;
        acc_put_le32(out + at, 0x04034b50u);
        memcpy(out + at + 4, z->cen + 6, 2);                       /* version needed */
        acc_put_le16(out + at + 6, z->flags & ~8u);
        acc_put_le16(out + at + 8, recoloured ? 8u : z->method);
        memcpy(out + at + 10, z->cen + 12, 4);                     /* time, date */
        acc_put_le32(out + at + 14, recoloured ? newcrc[i] : z->crc);
        acc_put_le32(out + at + 18, (uint32_t)clen);
        acc_put_le32(out + at + 22, recoloured ? newusize[i] : z->usize);
        acc_put_le16(out + at + 26, z->nlen);
        acc_put_le16(out + at + 28, 0);
        memcpy(out + at + 30, z->name, z->nlen);
        at += 30 + z->nlen;
        memcpy(out + at, recoloured ? newdata[i] : acc_zent_data(in, z), clen);
        at += clen;
    }
    cen_at = at;
    for (i = 0; i < count; ++i) {
        const acc_zent* z = &ents[i];
        const int recoloured = newdata[i] != 0;
        acc_put_le32(out + at, 0x02014b50u);
        memcpy(out + at + 4, z->cen + 4, 4);                       /* made by, needed */
        acc_put_le16(out + at + 8, z->flags & ~8u);
        acc_put_le16(out + at + 10, recoloured ? 8u : z->method);
        memcpy(out + at + 12, z->cen + 12, 4);
        acc_put_le32(out + at + 16, recoloured ? newcrc[i] : z->crc);
        acc_put_le32(out + at + 20, recoloured ? (uint32_t)newlen[i] : z->csize);
        acc_put_le32(out + at + 24, recoloured ? newusize[i] : z->usize);
        acc_put_le16(out + at + 28, z->nlen);
        acc_put_le16(out + at + 30, 0);
        acc_put_le16(out + at + 32, 0);
        acc_put_le16(out + at + 34, 0);
        memcpy(out + at + 36, z->cen + 36, 6);                     /* internal, external attributes */
        acc_put_le32(out + at + 42, offsets[i]);
        memcpy(out + at + 46, z->name, z->nlen);
        at += 46 + z->nlen;
    }
    cen_size = at - cen_at;
    acc_put_le32(out + at, 0x06054b50u);
    acc_put_le16(out + at + 4, 0); acc_put_le16(out + at + 6, 0);
    acc_put_le16(out + at + 8, count); acc_put_le16(out + at + 10, count);
    acc_put_le32(out + at + 12, (uint32_t)cen_size);
    acc_put_le32(out + at + 16, (uint32_t)cen_at);
    acc_put_le16(out + at + 20, 0);
    at += 22;
    for (i = 0; i < count; ++i) free(newdata[i]);
    free(newdata); free(newlen); free(newcrc); free(newusize); free(offsets);
    *outn = (long)at;
    *changed = done;
    return out;
fail:
    if (newdata) for (i = 0; i < count; ++i) free(newdata[i]);
    free(newdata); free(newlen); free(newcrc); free(newusize); free(offsets); free(out);
    return 0;
}

/* The rebuilt zip, checked: same entry names in the same order, every entry reads back with its CRC, and every
 * entry not listed is byte-identical to the original. 1 ok. */
static int acc_zip_check(const unsigned char* orig, long on, const unsigned char* made, long mn, const acc_map* m, int fi) {
    static acc_zent a[ACC_ZIP_MAX_ENTRIES], b[ACC_ZIP_MAX_ENTRIES];
    unsigned na, nb, i;
    long k;
    if (!acc_zip_entries(orig, on, a, ACC_ZIP_MAX_ENTRIES, &na) || !acc_zip_entries(made, mn, b, ACC_ZIP_MAX_ENTRIES, &nb) ||
        na != nb) return 0;
    for (i = 0; i < na; ++i) {
        unsigned char *x, *y;
        int listed = 0;
        char name[64];
        if (a[i].nlen != b[i].nlen || memcmp(a[i].name, b[i].name, a[i].nlen) != 0 || a[i].nlen >= sizeof name) return 0;
        memcpy(name, a[i].name, a[i].nlen);
        name[a[i].nlen] = 0;
        acc_zip_key(name);
        for (k = 0; k < m->npics; ++k) if (m->pics[k].file == fi && !strcmp(m->pics[k].key, name)) listed = 1;
        y = acc_zent_read(made, &b[i]);
        if (!y) return 0;
        if (!listed) {
            x = acc_zent_read(orig, &a[i]);
            if (!x || a[i].usize != b[i].usize || memcmp(x, y, a[i].usize) != 0) { free(x); free(y); return 0; }
            free(x);
        }
        free(y);
    }
    return 1;
}

#endif
