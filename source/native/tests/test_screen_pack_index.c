/* test_screen_pack_index.c: an indexed pack (tools/pack_index.py) reads only its first page at load, draws every
 * picture exactly as the same pack read whole, and a broken picture is skipped, not drawn (2026-12-13).
 * Usage: test-screen-pack-index <indexed pack> <scratch dir> */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/screen_pack.h"

static uint32_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long size;
    uint32_t *w;
    assert(f && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0);
    w = (uint32_t *)malloc((size_t)size);
    assert(w && fread(w, 1, (size_t)size, f) == (size_t)size);
    fclose(f);
    *n = (size_t)size / 4u;
    return w;
}

static void spit(const char *path, const uint32_t *w, size_t n) {
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(w, 4, n, f) == n);
    fclose(f);
}

static void same_picture(const sp_image *a, const sp_image *b) {
    static uint32_t fa[1280 * 480], fb[1280 * 480];
    memset(fa, 0, sizeof fa);
    memset(fb, 0, sizeof fb);
    sp_blit(a, 0, 0, fa, 1280, 1280, 480);
    sp_blit(b, 0, 0, fb, 1280, 1280, 480);
    assert(a->id == b->id && a->ox == b->ox && a->oy == b->oy && a->cw == b->cw && a->ch == b->ch);
    assert(memcmp(fa, fb, sizeof fa) == 0);
}

int main(int argc, char **argv) {
    char plain_path[512], broken_path[512];
    size_t n, i;
    uint32_t *w;
    sp_pack plain, indexed;
    assert(argc == 3);
    w = slurp(argv[1], &n);
    assert(w[n - 1] == SP_INDEX_MAGIC);
    snprintf(plain_path, sizeof plain_path, "%s/plain.pak", argv[2]);
    spit(plain_path, w, w[n - 3]);   /* the same pack without its index */

    assert(sp_load(&plain, plain_path) == 0 && plain.fd == -1 && plain.read_words == plain.nwords);
    assert(sp_load(&indexed, argv[1]) == 0 && indexed.fd > 0);
    printf("indexed load read %lu of %lu words\n", (unsigned long)indexed.read_words, (unsigned long)indexed.nwords);
    assert(indexed.read_words < indexed.nwords / 2u);   /* only the first page, not the whole pack */
    assert(indexed.nimages == plain.nimages && indexed.ncomp == plain.ncomp && indexed.tail == plain.tail &&
           indexed.nwords == plain.nwords && indexed.version == plain.version);
    assert(memcmp(indexed.defaults, plain.defaults, sizeof plain.defaults) == 0);
    assert(memcmp(indexed.words + indexed.tail, plain.words + plain.tail, (plain.nwords - plain.tail) * 4u) == 0);
    for (i = 0; i < plain.nimages; ++i) {
        const sp_image *a = sp_find(&plain, plain.images[i].id), *b = sp_find(&indexed, plain.images[i].id);
        assert(a && b);
        same_picture(a, b);
    }
    while (sp_prefetch(&indexed, 65536u)) {}
    assert(indexed.fd == -1 && indexed.read_words == indexed.nwords + 7u * indexed.nimages + 4u);
    sp_free(&indexed);

    /* a picture whose record does not match its index entry is skipped; the rest still draw */
    {
        const size_t entry = w[n - 3], at = w[entry + 7u + 5u];   /* the second picture's record (entries follow the pack) */
        w[at] ^= 0x80000000u;
    }
    snprintf(broken_path, sizeof broken_path, "%s/broken.pak", argv[2]);
    spit(broken_path, w, n);
    assert(sp_load(&indexed, broken_path) == 0);
    {
        const size_t entry = w[n - 3];
        assert(sp_find(&indexed, w[entry + 7u]) == 0);
        assert(sp_find(&indexed, w[entry]) != 0);
    }
    sp_free(&indexed);
    sp_free(&plain);
    free(w);
    puts("screen pack index: ok");
    return 0;
}
