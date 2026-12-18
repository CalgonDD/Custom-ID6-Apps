#ifndef MTOOLS_SHA256_H
#define MTOOLS_SHA256_H
#include <stdint.h>
#include <string.h>
/* ---------- sha256 (FIPS 180-4) ---------- */
typedef struct { uint32_t h[8]; uint64_t len; unsigned char buf[64]; unsigned n; } acc_sha;
static const uint32_t kShaK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98,
    0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8,
    0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
    0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
    0xc67178f2};
#define ACC_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void acc_sha_block(acc_sha* s, const unsigned char* p) {
    uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; ++i) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (i = 16; i < 64; ++i)
        w[i] = (ACC_ROR(w[i - 2], 17) ^ ACC_ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] +
               (ACC_ROR(w[i - 15], 7) ^ ACC_ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; ++i) {
        t1 = h + (ACC_ROR(e, 6) ^ ACC_ROR(e, 11) ^ ACC_ROR(e, 25)) + ((e & f) ^ (~e & g)) + kShaK[i] + w[i];
        t2 = (ACC_ROR(a, 2) ^ ACC_ROR(a, 13) ^ ACC_ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
/* hex out: 65 bytes */
static void acc_sha256_hex(const unsigned char* data, long n, char* hex) {
    static const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    acc_sha s;
    unsigned char pad[128];
    long i;
    unsigned k, padn;
    memcpy(s.h, init, sizeof init);
    for (i = 0; i + 64 <= n; i += 64) acc_sha_block(&s, data + i);
    padn = (unsigned)(n - i);
    memset(pad, 0, sizeof pad);
    memcpy(pad, data + i, padn);
    pad[padn] = 0x80;
    k = padn + 1 + 8 <= 64 ? 64 : 128;
    for (s.len = (uint64_t)n * 8, i = 0; i < 8; ++i) pad[k - 1 - i] = (unsigned char)(s.len >> (8 * i));
    acc_sha_block(&s, pad);
    if (k == 128) acc_sha_block(&s, pad + 64);
    for (i = 0; i < 32; ++i) {
        static const char d[] = "0123456789abcdef";
        unsigned char byte = (unsigned char)(s.h[i / 4] >> (24 - 8 * (i % 4)));
        hex[2 * i] = d[byte >> 4];
        hex[2 * i + 1] = d[byte & 15];
    }
    hex[64] = 0;
}
#endif
