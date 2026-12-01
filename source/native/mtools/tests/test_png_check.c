/* PC test of the MTools picture check (src/png_check.h, the exact code mtools-picture-qnx runs on the car).
 * Builds PNGs in memory with zlib: valid ones must pass; damaged or wrong ones must be refused.
 *   cc -I../src test_png_check.c -lz -o test_png_check && ./test_png_check */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "png_check.h"

static unsigned char g_png[600 * 1024];
static unsigned char g_rawbuf[RAW_SIZE + 2000];

static size_t put32(unsigned char* p, unsigned v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
    return 4;
}
static size_t chunk(unsigned char* p, const char* type, const unsigned char* data, unsigned len) {
    size_t n = put32(p, len);
    memcpy(p + n, type, 4);
    if (len) memcpy(p + n + 4, data, len);
    n += 4 + len;
    n += put32(p + n, (unsigned)crc32(crc32(0L, Z_NULL, 0), p + 4, len + 4));
    return n;
}

enum { SPLIT_IDAT = 1, EMPTY_IDAT = 2, TEXT_CHUNK = 4, EXTRA_CRITICAL = 8, NOISE = 16, PROFILE_CHUNKS = 32 };

/* A PNG of w x h RGBA with `rows` rows of raw data, each row starting with `filter`. */
static size_t make_png(unsigned w, unsigned h, unsigned color_type, unsigned rows, unsigned char filter, int flags) {
    static unsigned char comp[RAW_SIZE * 2];
    unsigned char ihdr[13];
    uLongf clen = sizeof comp;
    size_t n = 0, raw = 0;
    unsigned r;
    for (r = 0; r < rows; ++r) {
        g_rawbuf[raw++] = filter;
        if (flags & NOISE) {   /* photo-like: every byte different, hardly compressible */
            unsigned i;
            for (i = 0; i < w * 4; ++i) g_rawbuf[raw + i] = (unsigned char)(rand() >> 7);
        } else {
            memset(g_rawbuf + raw, (int)(r & 0xff), w * 4);
        }
        raw += w * 4;
    }
    assert(compress(comp, &clen, g_rawbuf, raw) == Z_OK);
    memcpy(g_png, "\x89PNG\r\n\x1a\n", 8);
    n = 8;
    put32(ihdr, w); put32(ihdr + 4, h);
    ihdr[8] = 8; ihdr[9] = (unsigned char)color_type; ihdr[10] = ihdr[11] = ihdr[12] = 0;
    n += chunk(g_png + n, "IHDR", ihdr, 13);
    if (flags & TEXT_CHUNK) n += chunk(g_png + n, "tEXt", (const unsigned char*)"Comment\0x", 9);
    if (flags & PROFILE_CHUNKS) {   /* what photo editors add: gamma, a colour profile, pixel size, EXIF */
        static const unsigned char gama[4] = {0, 0, 0xB1, 0x8F}, phys[9] = {0, 0, 0x0B, 0x13, 0, 0, 0x0B, 0x13, 1};
        n += chunk(g_png + n, "gAMA", gama, 4);
        n += chunk(g_png + n, "iCCP", (const unsigned char*)"ICC\0\0xxxxxxxx", 13);
        n += chunk(g_png + n, "pHYs", phys, 9);
        n += chunk(g_png + n, "eXIf", (const unsigned char*)"MM\0*", 4);
    }
    if (flags & EXTRA_CRITICAL) n += chunk(g_png + n, "ABCD", (const unsigned char*)"x", 1);
    if (flags & SPLIT_IDAT) {
        n += chunk(g_png + n, "IDAT", comp, 10);
        if (flags & EMPTY_IDAT) n += chunk(g_png + n, "IDAT", comp, 0);
        n += chunk(g_png + n, "IDAT", comp + 10, (unsigned)clen - 10);
    } else {
        n += chunk(g_png + n, "IDAT", comp, (unsigned)clen);
    }
    n += chunk(g_png + n, "IEND", 0, 0);
    return n;
}

static int check(const char* what, size_t n, int expect) {
    int got = valid_picture(g_png, (long)n);
    printf("%-46s %s\n", what, got ? "VALID" : "refused");
    return got == expect;
}

/* canonical_picture() (src/png_check.h): the file written to the car. It must pass the full check, unpack to the
 * same bytes, have exactly the factory picture's layout (IHDR, pHYs, cHRM, one IDAT with zlib header 78 DA,
 * IEND), fit the tool's 512 KB limit, and come out byte-identical when rewritten again. */
static unsigned char g_pixels[RAW_SIZE], g_canon1[RAW_SIZE + RAW_SIZE / 50 + 4096], g_canon2[sizeof g_canon1];
static int check_canonical(const char* what, const unsigned char* png, size_t n) {
    static const char* const layout[] = {"IHDR", "pHYs", "cHRM", "IDAT", "IEND"};
    long c1 = 0, c2, off = 8;
    int good = valid_picture(png, (long)n), k = 0;
    if (!good) { printf("%-46s input refused\n", what); return 0; }
    memcpy(g_pixels, g_raw, RAW_SIZE);
    c1 = canonical_picture(g_canon1, (long)sizeof g_canon1);
    good = c1 > 0 && c1 <= 512 * 1024 && valid_picture(g_canon1, c1) && memcmp(g_pixels, g_raw, RAW_SIZE) == 0;
    while (good && off < c1) {
        unsigned len = be32(g_canon1 + off);
        if (k >= 5 || memcmp(g_canon1 + off + 4, layout[k], 4) != 0) good = 0;
        if (good && k == 3 && (g_canon1[off + 8] != 0x78 || g_canon1[off + 9] != 0xDA)) good = 0;
        off += 12 + (long)len;
        ++k;
    }
    good = good && k == 5 && off == c1;
    if (good) {
        c2 = canonical_picture(g_canon2, (long)sizeof g_canon2);   /* g_raw still holds the same pixels */
        good = c2 == c1 && memcmp(g_canon1, g_canon2, (size_t)c1) == 0;
    }
    printf("%-46s %s (%ld -> %ld bytes)\n", what, good ? "REWRITTEN" : "BAD REWRITE", (long)n, c1);
    return good;
}

int main(int argc, char** argv) {
    size_t n;
    int ok = 1;
    ok &= check("378x243 RGBA", make_png(PIC_W, PIC_H, 6, PIC_H, 0, 0), 1);
    ok &= check("378x243 RGBA, text chunk, split + empty IDAT", make_png(PIC_W, PIC_H, 6, PIC_H, 4, SPLIT_IDAT | EMPTY_IDAT | TEXT_CHUNK), 1);
    ok &= check("wrong width (2 px narrow)", make_png(PIC_W - 2, PIC_H, 6, PIC_H, 0, 0), 0);
    ok &= check("RGB, not RGBA", make_png(PIC_W, PIC_H, 2, PIC_H, 0, 0), 0);
    ok &= check("one row too many of picture data", make_png(PIC_W, PIC_H, 6, PIC_H + 1, 0, 0), 0);
    ok &= check("one row too few of picture data", make_png(PIC_W, PIC_H, 6, PIC_H - 1, 0, 0), 0);
    ok &= check("row filter 7 (valid are 0-4)", make_png(PIC_W, PIC_H, 6, PIC_H, 7, 0), 0);
    ok &= check("unknown critical chunk", make_png(PIC_W, PIC_H, 6, PIC_H, 0, EXTRA_CRITICAL), 0);
    n = make_png(PIC_W, PIC_H, 6, PIC_H, 0, 0);
    g_png[n / 2] ^= 0xff;                                   /* one damaged byte: the chunk CRC no longer matches */
    ok &= check("one damaged byte (CRC mismatch)", n, 0);
    n = make_png(PIC_W, PIC_H, 6, PIC_H, 0, 0);
    {   /* damage the compressed data but recompute the CRC: must fail on inflate, not on the CRC */
        size_t idat = 8 + 25;
        unsigned len = be32(g_png + idat);
        g_png[idat + 8 + 5] ^= 0x55;
        put32(g_png + idat + 8 + len, (unsigned)crc32(crc32(0L, Z_NULL, 0), g_png + idat + 4, len + 4));
    }
    ok &= check("damaged data with a matching CRC", n, 0);
    n = make_png(PIC_W, PIC_H, 6, PIC_H, 0, 0);
    ok &= check("truncated (no IEND)", n - 12, 0);
    n = make_png(PIC_W, PIC_H, 6, PIC_H, 4, SPLIT_IDAT | EMPTY_IDAT | TEXT_CHUNK | PROFILE_CHUNKS);
    ok &= check_canonical("rewrite: extras, split + empty IDAT, Paeth", g_png, n);
    n = make_png(PIC_W, PIC_H, 6, PIC_H, 1, NOISE);
    ok &= check_canonical("rewrite: photo-like picture data, Sub rows", g_png, n);
    n = make_png(PIC_W, PIC_H, 6, PIC_H, 0, 0);
    ok &= check_canonical("rewrite: plain picture", g_png, n);
    if (argc > 1) {   /* optional: a real picture, e.g. the car's factory id6hero_f22.png (not in git) */
        FILE* f = fopen(argv[1], "rb");
        size_t got = f ? fread(g_png, 1, sizeof g_png, f) : 0;
        if (f) fclose(f);
        ok &= check(argv[1], got, 1);
        ok &= check_canonical("rewrite of that picture", g_png, got);
    }
    printf(ok ? "png_check: all cases as expected\n" : "png_check: FAILED\n");
    return ok ? 0 : 1;
}
