/* test_screen_pack_index.c: an indexed pack (tools/pack_index.py) reads only its first page at load, draws every
 * picture exactly as the same pack read whole, and a broken picture is skipped, not drawn (2026-12-13).
 * Compressed pictures (2026-12-19, the car's disk was full): the compressed pack, read lazily and read whole, draws
 * every picture exactly as the old uncompressed pack does, and that old pack still loads.
 * Usage: test-screen-pack-index <indexed compressed pack> <scratch dir> <the same pack, old uncompressed format> */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/screen_pack.h"

static uint32_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long size = 0;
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
    sp_pack plain, indexed, old;
    size_t old_n, packed = 0;
    uint32_t *old_w;
    assert(argc == 4);
    w = slurp(argv[1], &n);
    assert(w[n - 1] == SP_INDEX_MAGIC);
    old_w = slurp(argv[3], &old_n);
    assert(old_w[old_n - 1] != SP_INDEX_MAGIC && n * 4u < old_n);   /* old: no index, no compression, bigger */
    assert(sp_load(&old, argv[3]) == 0 && old.fd == -1);
    for (i = 0; i < old.nimages; ++i) assert(old.images[i].owned == 0);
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
    assert(indexed.nimages == old.nimages && indexed.ncomp == old.ncomp && indexed.version == old.version);
    assert(memcmp(indexed.defaults, old.defaults, sizeof old.defaults) == 0);
    assert(memcmp(indexed.words + indexed.tail, old.words + old.tail, (old.nwords - old.tail) * 4u) == 0);
    for (i = 0; i < plain.nimages; ++i) {
        const sp_image *a = sp_find(&plain, plain.images[i].id), *b = sp_find(&indexed, plain.images[i].id);
        const sp_image *c = sp_find(&old, plain.images[i].id);
        assert(a && b && c);
        same_picture(a, b);
        same_picture(c, b);   /* compressed (lazy and whole) == the old uncompressed pack, pixel for pixel */
        if (b->owned) ++packed;
    }
    printf("compressed pictures: %lu of %u; %lu bytes, was %lu\n", (unsigned long)packed, plain.nimages,
           (unsigned long)n * 4u, (unsigned long)old_n * 4u);
    assert(packed > 0);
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
    sp_free(&old);
    free(old_w);
    free(w);
    puts("screen pack index: ok");
    return 0;
}
