#ifndef MAP_NAMES_H
#define MAP_NAMES_H
/* <App>-map-names, written beside a tune app by the installer (map_names.go; BM3 2026-12-23, MHD and MG Flasher
   2026-12-27): line i is the user's name for map button i (empty = the usual name), then, for an app whose number
   of shown buttons can be chosen, "shown=N". One small read of a local file, no waiting and no retry. Only what the
   screen's letters have gets through (space to ~, at most max a name). Anything wrong with the file - too long, a
   count that is not 1..slots - gives every button and the usual names. Plain C89, also for C++98. */
#include <stdio.h>
#include <string.h>

/* names: slots rows of room bytes each (room > max), all cleared first. Returns how many buttons are shown. */
static int map_names_load(const char* path, char* names, int slots, int room, int max) {
    char buf[256], tail[8];
    size_t n, i;
    int line = 0, len = 0, tailLen = 0;
    FILE* f;
    memset(names, 0, (size_t)slots * (size_t)room);
    f = fopen(path, "rb");
    if (!f) return slots;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (n == sizeof buf) return slots;   /* the installer writes far less: damaged */
    for (i = 0; i < n; ++i) {
        const char c = buf[i];
        if (c == '\n') { ++line; len = 0; continue; }
        if (c < ' ' || c > '~') continue;
        if (line < slots) { if (len < max && len < room - 1) names[line * room + len++] = c; }
        else if (line == slots && tailLen < (int)sizeof tail) tail[tailLen++] = c;
    }
    if (tailLen < 6 || memcmp(tail, "shown=", 6) != 0) return slots;
    if (tailLen == 7 && tail[6] >= '1' && tail[6] <= '0' + slots) return tail[6] - '0';
    memset(names, 0, (size_t)slots * (size_t)room);
    return slots;
}
#endif
