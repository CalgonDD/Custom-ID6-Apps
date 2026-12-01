/* png_check.h: the MTools picture check, kept free of QNX calls so the exact same code is tested on the PC
 * (tests/test_png_check.c). A picture the car's My vehicle page can show: PNG, 378x243, 8-bit RGBA. */
#ifndef MTOOLS_PNG_CHECK_H
#define MTOOLS_PNG_CHECK_H

#include <string.h>
#include <zlib.h>

enum { PIC_W = 378, PIC_H = 243 };   /* the car's 34 factory pictures are 378x243 (owner, 2026-11-27) */

static unsigned be32(const unsigned char* p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

/* The picture data must unpack to exactly this: one filter byte (0-4) plus 378 RGBA pixels per row, 243 rows. */
enum { RAW_ROW = 1 + PIC_W * 4, RAW_SIZE = RAW_ROW * PIC_H };
static unsigned char g_raw[RAW_SIZE + 1];

/* A picture the HMI can show here: PNG, 378x243, 8-bit RGBA, not interlaced, every chunk inside the file with
 * a correct CRC, ending in IEND, no critical chunk other than IHDR/IDAT/IEND, and IDAT that inflates to exactly
 * 378x243 RGBA with valid row filters. The full check (CRC + inflate, review 2026-11-27) means a damaged file
 * with a good header is never written into the system picture iDrive loads. */
static int valid_picture(const unsigned char* b, long n) {
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    long off = 8;
    int seen_idat = 0, idat_done = 0, rc = Z_OK, row;
    z_stream z;
    if (n < 8 + 25 + 12 || memcmp(b, sig, 8) != 0) return 0;
    if (be32(b + 8) != 13 || memcmp(b + 12, "IHDR", 4) != 0) return 0;
    if (be32(b + 16) != PIC_W || be32(b + 20) != PIC_H) return 0;
    if (b[24] != 8 || b[25] != 6 || b[26] != 0 || b[27] != 0 || b[28] != 0) return 0;
    memset(&z, 0, sizeof z);
    if (inflateInit(&z) != Z_OK) return 0;
    z.next_out = g_raw;
    z.avail_out = sizeof g_raw;   /* one spare byte: more data than a 378x243 picture fails below */
    while (off + 12 <= n) {
        unsigned len = be32(b + off);
        const unsigned char* type = b + off + 4;
        if (len > (unsigned)(n - off - 12)) break;
        if (be32(b + off + 8 + len) != (unsigned)crc32(crc32(0L, Z_NULL, 0), type, len + 4)) break;   /* bad CRC */
        if (memcmp(type, "IEND", 4) == 0) {
            inflateEnd(&z);
            if (!seen_idat || rc != Z_STREAM_END || z.total_out != RAW_SIZE) return 0;
            for (row = 0; row < PIC_H; ++row)
                if (g_raw[row * RAW_ROW] > 4) return 0;   /* PNG row filter types are 0-4 */
            return 1;
        }
        if (memcmp(type, "IDAT", 4) == 0) {
            if (idat_done) break;              /* IDAT chunks must be consecutive */
            seen_idat = 1;
            if (rc != Z_STREAM_END && len > 0) {   /* an empty IDAT is legal; inflate would report no progress */
                z.next_in = (unsigned char*)(type + 4);
                z.avail_in = len;
                rc = inflate(&z, Z_NO_FLUSH);
                if (rc != Z_OK && rc != Z_STREAM_END) break;
                if (rc == Z_OK && z.avail_out == 0) break;   /* more pixel data than 378x243 */
            }
        } else {
            if (seen_idat) idat_done = 1;
            if (!(type[0] & 0x20) && memcmp(type, "IHDR", 4) != 0) break;   /* unknown critical chunk */
        }
        off += 12 + (long)len;
    }
    inflateEnd(&z);
    return 0;
}

/* The picture rewritten into the factory picture's own layout (owner 2026-11-30: prevent a picture that iDrive
 * starts but cannot show, which could stop it at every start). The car's factory id6hero_f22.png (owner,
 * 2026-11-30) is: signature, IHDR (378x243, 8-bit RGBA, no interlace), pHYs, cHRM, ONE IDAT compressed at zlib
 * level 9 (header 78 DA), IEND; its rows use filters 0, 1, 2 and 4. This writes exactly that, with the factory
 * file's own pHYs and cHRM values. Nothing else from the user's file is kept: colour profiles, gamma, text,
 * EXIF and any other extra chunks, and whatever compressor settings the editor used, are all gone. The pixels
 * and row filters are exactly the ones valid_picture() just unpacked into g_raw.
 * Call only right after valid_picture() returned 1. Returns the new file's size, or 0 if it does not fit. */
static const unsigned char kFactoryPhys[9] = {0x00, 0x00, 0x0b, 0x13, 0x00, 0x00, 0x0b, 0x13, 0x01};
static const unsigned char kFactoryChrm[32] = {0x00, 0x00, 0x7a, 0x2a, 0x00, 0x00, 0x80, 0x8c, 0x00, 0x00, 0xfd,
                                               0xd0, 0x00, 0x00, 0x83, 0x24, 0x00, 0x00, 0x72, 0xe7, 0x00, 0x00,
                                               0xf5, 0xdb, 0x00, 0x00, 0x39, 0x95, 0x00, 0x00, 0x11, 0xfd};
static void put_be32(unsigned char* p, unsigned v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}
/* One PNG chunk at out + n (length, type, data, CRC of type + data). Returns the new end. */
static long put_chunk(unsigned char* out, long n, const char* type, const unsigned char* data, unsigned len) {
    put_be32(out + n, len);
    memcpy(out + n + 4, type, 4);
    if (len) memcpy(out + n + 8, data, len);
    put_be32(out + n + 8 + len, (unsigned)crc32(crc32(0L, Z_NULL, 0), out + n + 4, len + 4));
    return n + 12 + (long)len;
}
static unsigned char g_zbuf[RAW_SIZE + RAW_SIZE / 100 + 1024];
static long canonical_picture(unsigned char* out, long cap) {
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    static const unsigned char ihdr[13] = {0, 0, PIC_W >> 8, PIC_W & 0xff, 0, 0, PIC_H >> 8, PIC_H & 0xff,
                                           8, 6, 0, 0, 0};
    uLongf zlen = sizeof g_zbuf;
    long n = 0;
    if (compressBound(RAW_SIZE) > sizeof g_zbuf) return 0;
    if (compress2(g_zbuf, &zlen, g_raw, RAW_SIZE, Z_BEST_COMPRESSION) != Z_OK) return 0;
    if ((long)(8 + 25 + 21 + 44 + 12 + zlen + 12) > cap) return 0;
    memcpy(out, sig, 8);
    n = 8;
    n = put_chunk(out, n, "IHDR", ihdr, 13);
    n = put_chunk(out, n, "pHYs", kFactoryPhys, 9);
    n = put_chunk(out, n, "cHRM", kFactoryChrm, 32);
    n = put_chunk(out, n, "IDAT", g_zbuf, (unsigned)zlen);
    n = put_chunk(out, n, "IEND", 0, 0);
    return n;
}

#endif
