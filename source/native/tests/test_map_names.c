// The shared reader of <App>-map-names (src/map_names.h; 2026-12-27): line i names button i, then an optional
// "shown=N". Anything wrong with the file gives every button and the usual names; nothing can break a page.
#include "map_names.h"
#include <assert.h>

static const char* kFile = "build/test-map-names.txt";
static char names[5][9], four[4][11];
static void put(const char* text, size_t size) {
    FILE* f = fopen(kFile, "wb");
    assert(f && fwrite(text, 1, size, f) == size && fclose(f) == 0);
}
static int load5(const char* text) {
    put(text, strlen(text));
    memset(names, 'x', sizeof names);
    return map_names_load(kFile, names[0], 5, sizeof names[0], 8);
}
static int blank5(void) {
    int i;
    for (i = 0; i < 5; ++i) if (names[i][0]) return 0;
    return 1;
}

int main(void) {
    char longLine[320], junk[200];
    unsigned i;
    // no file: every button, no names
    remove(kFile);
    memset(names, 'x', sizeof names);
    assert(map_names_load(kFile, names[0], 5, sizeof names[0], 8) == 5 && blank5());
    // BM3's file, as bm3.cpp read it before: an empty line keeps the usual name, other bytes are dropped, 10 at most
    put("Street\n\nRace\tGas 123456789\n", 27);
    memset(four, 'x', sizeof four);
    assert(map_names_load(kFile, four[0], 4, sizeof four[0], 10) == 4);
    assert(!strcmp(four[0], "Street") && !four[1][0] && !strcmp(four[2], "RaceGas 12") && !four[3][0]);
    // MG Flasher's: five names, then how many are shown
    assert(load5("Street\n\nRace\n\n\nshown=3\n") == 3);
    assert(!strcmp(names[0], "Street") && !names[1][0] && !strcmp(names[2], "Race") && !names[3][0] && !names[4][0]);
    assert(load5("Street\r\n\r\nRace\r\n\r\n\r\nshown=3\r\n") == 3 && !strcmp(names[0], "Street") && !strcmp(names[2], "Race"));
    assert(load5("a\nb\nc\nd\nLongName9\n") == 5 && !strcmp(names[4], "LongName") && !strcmp(names[0], "a"));
    assert(load5("a\n\n\n\n\nshown=1") == 1 && !strcmp(names[0], "a"));   // no last line end
    assert(load5("a\n\n\n\n\nshown=5\n") == 5 && !strcmp(names[0], "a"));
    // a count that is not 1..5 is a damaged file: every button, the usual names
    assert(load5("a\n\n\n\n\nshown=0\n") == 5 && blank5());
    assert(load5("a\n\n\n\n\nshown=6\n") == 5 && blank5());
    assert(load5("a\n\n\n\n\nshown=3x\n") == 5 && blank5());
    assert(load5("a\n\n\n\n\nshown=\n") == 5 && blank5());
    assert(load5("a\n\n\n\n\nshown=33333333333333333333\n") == 5 && blank5());
    // not the count line: ignored (the fifth line is a name, and so cut and kept)
    assert(load5("a\n\n\n\n\nShown=3\n") == 5 && !strcmp(names[0], "a"));
    assert(load5("a\n\n\n\nshown=3\n") == 5 && !strcmp(names[4], "shown=3"));
    assert(load5("a\n\n\n\n\n\nshown=3\n") == 5 && !strcmp(names[0], "a"));
    // a 300-letter line cannot spill into the next button: the file is damaged
    memset(longLine, 'W', 300); strcpy(longLine + 300, "\nRace\n");
    assert(load5(longLine) == 5 && blank5());
    assert(load5("") == 5 && blank5());
    // junk: no crash, and only letters the screen has ever get through
    for (i = 0; i < sizeof junk; ++i) junk[i] = (char)(i * 37u + 11u);
    put(junk, sizeof junk);
    memset(names, 0, sizeof names);
    assert(map_names_load(kFile, names[0], 5, sizeof names[0], 8) == 5);
    for (i = 0; i < sizeof names; ++i) { char c = ((const char*)names)[i]; assert(c == 0 || (c >= ' ' && c <= '~')); }
    for (i = 0; i < 5; ++i) assert(names[i][8] == 0);
    remove(kFile);
    puts("map names: ok");
    return 0;
}
