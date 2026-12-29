/* tr() (src/lang.h, app languages 2026-12-21): the installer's language file, and English whenever it cannot be used. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lang.h"

static void write_file(const char *path, const char *bytes, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) perror(path);
    assert(f);
    assert(fwrite(bytes, 1, n, f) == n);
    fclose(f);
}

static void reset(void) {
    free(lang_pairs_);
    lang_pairs_ = 0;
    lang_count_ = 0;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    char path[512];
    /* sorted by English bytes: "Gauge %u: %s" < "Oil temp" < "Speed %d km/h" */
    static const char good[] = "ID6LANG1 de\n"
                               "Gauge %u: %s\0Anzeige %u: %s\0"
                               "Oil temp\0\xc3\x96ltemp.\0"
                               "Speed %d km/h\0Tempo %s km/h\0";   /* wrong kind: must stay English */
    static const char unsorted[] = "ID6LANG1 de\nOil temp\0X\0Gauge\0Y\0";
    static const char cut[] = "ID6LANG1 de\nOil temp\0\xc3\x96ltemp.\0Speed\0";

    assert(!strcmp(tr("Oil temp"), "Oil temp"));            /* no file yet (ID6_LANG_FILE points nowhere): English */
    reset();

    snprintf(path, sizeof path, "%s/lang-test-good.bin", dir);   /* Windows keeps a mapped file locked */
    write_file(path, good, sizeof good - 1);
    lang_load_file(path);
    assert(lang_count_ == 3);
    assert(!strcmp(tr("Oil temp"), "\xc3\x96ltemp."));
    assert(!strcmp(tr("Gauge %u: %s"), "Anzeige %u: %s"));
    assert(!strcmp(tr("Speed %d km/h"), "Speed %d km/h"));  /* %s for %d: refused, English kept */
    assert(!strcmp(tr("Not in the file"), "Not in the file"));
    assert(tr(0) == 0 && !strcmp(tr(""), ""));
    reset();

    snprintf(path, sizeof path, "%s/lang-test-unsorted.bin", dir);   /* Windows keeps a mapped file locked */
    write_file(path, unsorted, sizeof unsorted - 1);
    lang_load_file(path);
    assert(lang_count_ == 0 && !strcmp(tr("Oil temp"), "Oil temp"));
    reset();

    snprintf(path, sizeof path, "%s/lang-test-cut.bin", dir);   /* Windows keeps a mapped file locked */
    write_file(path, cut, sizeof cut - 1);                  /* ends inside a pair: the whole file is out */
    lang_load_file(path);
    assert(lang_count_ == 0);
    reset();

    snprintf(path, sizeof path, "%s/lang-test-garbage.bin", dir);   /* Windows keeps a mapped file locked */
    write_file(path, "garbage", 7);
    lang_load_file(path);
    assert(lang_count_ == 0);

    assert(lang_same_specs("%d of %d", "%d von %d") && !lang_same_specs("%d of %d", "%d") &&
           lang_same_specs("100%% done", "100 %% fertig") && !lang_same_specs("%5.1f bar", "%.1f bar"));
    {
        char out[5];
        lang_copy(out, sizeof out, "AB\xe6\x97\xa5");          /* 5 bytes into 4: the 3-byte letter goes whole */
        assert(!strcmp(out, "AB"));
        lang_copy(out, sizeof out, "ABC");
        assert(!strcmp(out, "ABC"));
        lang_copy(out, sizeof out, "A\xc3\x96\xc3\x96");     /* cut after one 2-byte letter */
        assert(!strcmp(out, "A\xc3\x96"));
    }
    printf("lang: translations used when they are safe, English otherwise.\n");
    return 0;
}
