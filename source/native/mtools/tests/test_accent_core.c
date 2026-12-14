/* PC test for src/accent_core.h (MTools accent colour, 2026-12-07).
 *
 *   test_accent_core FACTORY_DIR TEST_G_DIR
 *       FACTORY_DIR = accent_test/factory/id6l_widgetasset (BMW's 14 files, flat names)
 *       TEST_G_DIR  = accent_test/emulator_results_2026-12-07/test_G_one_colour/files_blue_0066FF
 *     Checks: sha256 of every factory file; #0066FF reproduces test G byte for byte (8 scenes, 2 shaders) and
 *     pixel for pixel (4 arrows); a changed factory file is refused; colour parsing and outline plans.
 *   test_accent_core FACTORY_DIR --make OUT_DIR RRGGBB
 *     Writes the 14 recoloured files (flat names) for tests/accent_reference.py to compare with test G's Python. */
#include <stdio.h>
#include "../src/accent_core.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(c, ...) do { if (c) ++g_pass; else { ++g_fail; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static long load(const char* dir, const char* name, unsigned char* buf, long cap) {
    char path[1024];
    FILE* f;
    long n;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    f = fopen(path, "rb");
    if (!f) return -1;
    n = (long)fread(buf, 1, (size_t)cap, f);
    fclose(f);
    return n;
}

static unsigned char g_in[ACC_MAX_FILE], g_out[ACC_MAX_FILE * 2], g_ref[ACC_MAX_FILE * 2];

static int make_all(const char* fac, const char* outdir, const char* hex) {
    acc_target t;
    int i;
    if (!acc_parse_target(hex, &t)) return 2;
    for (i = 0; i < ACC_NFILES; ++i) {
        if (kAccFiles[i].optional) continue;   /* test G has the 14 only (tests/test_accent_tool.py does the rest) */
        char path[1024];
        FILE* f;
        long n = load(fac, kAccFiles[i].flat, g_in, sizeof g_in), m;
        m = acc_make(i, g_in, n, &t, g_out, sizeof g_out);
        if (m <= 0) { printf("make %s failed %ld\n", kAccFiles[i].flat, m); return 1; }
        snprintf(path, sizeof path, "%s/%s", outdir, kAccFiles[i].flat);
        f = fopen(path, "wb");
        if (!f) return 1;
        fwrite(g_out, 1, (size_t)m, f);
        fclose(f);
    }
    printf("outline %.4f %.4f %.4f err %.4f %s\n", t.out_r, t.out_g, t.out_b, t.err, acc_outline_exact(&t) ? "exact" : "approx");
    return 0;
}

int main(int argc, char** argv) {
    acc_target t;
    int i;
    if (argc == 5 && !strcmp(argv[2], "--make")) return make_all(argv[1], argv[3], argv[4]);
    if (argc != 3) { printf("usage: test_accent_core FACTORY_DIR TEST_G_DIR\n"); return 2; }

    /* sha256 known answers */
    {
        char hex[65];
        acc_sha256_hex((const unsigned char*)"", 0, hex);
        CHECK(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "sha256 empty %s", hex);
        acc_sha256_hex((const unsigned char*)"abc", 3, hex);
        CHECK(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha256 abc %s", hex);
        acc_sha256_hex((const unsigned char*)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, hex);
        CHECK(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "sha256 448-bit %s", hex);
    }

    /* colour parsing and outline plans (design 0.11: all named colours exact except Emerald and Rose) */
    CHECK(!acc_parse_target("0066F", &t) && !acc_parse_target("0066FG", &t) && !acc_parse_target(0, &t), "bad hex refused");
    {
        static const struct { const char* hex; int exact; } named[] = {
            {"FF0000", 1}, {"FF2000", 1}, {"FFBF00", 1}, {"FFD700", 1}, {"FFFF00", 1}, {"80FF00", 1}, {"00C000", 1},
            {"00C878", 0}, {"00B4B4", 1}, {"00FFFF", 1}, {"0099FF", 1}, {"0066FF", 1}, {"0040FF", 1}, {"4000FF", 1},
            {"8000FF", 1}, {"A000FF", 1}, {"FF00FF", 1}, {"FF80FF", 1}, {"FF3070", 0}, {"FFFFFF", 1}, {"C0C8D0", 1},
            {"E0F0FF", 1}};
        for (i = 0; i < (int)(sizeof named / sizeof named[0]); ++i) {
            CHECK(acc_parse_target(named[i].hex, &t) && acc_outline_exact(&t) == named[i].exact, "outline %s exact=%d err %.3f",
                  named[i].hex, acc_outline_exact(&t), t.err);
        }
        acc_parse_target("0066FF", &t);
        CHECK(t.free_is_g && fabs(t.val - 0.4) < 1e-12 && t.other == 0.0 && t.blue == 1.0, "0066FF plan");
    }

    /* the factory files and test G */
    CHECK(acc_parse_target("0066FF", &t), "parse 0066FF");
    for (i = 0; i < ACC_NFILES; ++i) {
        if (kAccFiles[i].optional) continue;   /* test G has the 14 only (tests/test_accent_tool.py does the rest) */
        long n = load(argv[1], kAccFiles[i].flat, g_in, sizeof g_in), m, r;
        CHECK(n > 0 && acc_is_factory(i, g_in, n), "%s is BMW's factory file", kAccFiles[i].flat);
        m = acc_make(i, g_in, n, &t, g_out, sizeof g_out);
        CHECK(m > 0, "%s made (%ld)", kAccFiles[i].flat, m);
        r = load(argv[2], kAccFiles[i].rel + strlen(ACC_B), g_ref, sizeof g_ref);
        CHECK(r > 0, "test G file %s", kAccFiles[i].rel);
        if (m <= 0 || r <= 0) continue;
        if (kAccFiles[i].kind != ACC_PNG) {
            CHECK(m == r && memcmp(g_out, g_ref, (size_t)m) == 0, "%s identical to test G", kAccFiles[i].rel);
        } else {
            unsigned w1, h1, w2, h2;
            unsigned char *a = 0, *b = 0;
            CHECK(acc_png_decode(g_out, m, &w1, &h1, &a) && acc_png_decode(g_ref, r, &w2, &h2, &b) && w1 == w2 &&
                  h1 == h2 && memcmp(a, b, (size_t)w1 * h1 * 4) == 0, "%s same pixels as test G", kAccFiles[i].rel);
            free(a); free(b);
        }
        /* one byte changed anywhere: refused as not factory */
        g_in[n / 2] ^= 1;
        CHECK(acc_make(i, g_in, n, &t, g_out, sizeof g_out) == -1, "%s with one byte changed is refused", kAccFiles[i].flat);
    }
    /* the factory orange itself (#FF5500, BMW's CO_ORANGE reference) leaves an orange accent */
    {
        long n = load(argv[1], kAccFiles[1].flat, g_in, sizeof g_in), m;
        acc_parse_target("FF5500", &t);
        m = acc_make(1, g_in, n, &t, g_out, sizeof g_out);
        CHECK(m == n, "FF5500 cursor scene made");
    }
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
