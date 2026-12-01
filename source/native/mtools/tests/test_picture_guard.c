/* PC test of the car picture's probation (src/picture_guard.h, the exact code mtools-picture-qnx runs).
 *   cc -I../src test_picture_guard.c -o test_picture_guard && ./test_picture_guard */
#include <stdio.h>
#include <string.h>

#include "picture_guard.h"

static int ok = 1;
static void expect(const char* what, int got, int want) {
    printf("%-60s %s\n", what, got == want ? "ok" : "WRONG");
    if (got != want) ok = 0;
}

/* One iDrive start as MTools and the tool see it: --started, then --healthy if it ran for a minute.
 * Returns 1 if this start put the factory picture back. */
static int start(const char* path, int runs_a_minute, int* probation_left) {
    guard_state s;
    int restored = 0;
    if (guard_read(path, &s)) {
        if (guard_on_start(&s)) { remove(path); restored = 1; }
        else guard_write(path, &s);
    }
    if (!restored && runs_a_minute && guard_read(path, &s)) {
        if (guard_on_healthy(&s)) remove(path); else guard_write(path, &s);
    }
    *probation_left = guard_read(path, &s);
    return restored;
}

int main(void) {
    const char* path = "test_picture_guard.probation";
    guard_state s = {0, 0};
    int left, i;
    FILE* f;

    remove(path);
    expect("no probation: a start does nothing", start(path, 0, &left), 0);
    expect("  and leaves no probation", left, 0);

    /* A picture that stops iDrive at every start: the 4th start puts the factory picture back. */
    guard_write(path, &s);
    for (i = 1; i <= GUARD_FAILED_STARTS; ++i)
        expect("crash loop: start within the count, no restore", start(path, 0, &left), 0);
    expect("crash loop: next start restores the factory picture", start(path, 0, &left), 1);
    expect("  and the probation is over", left, 0);

    /* A good picture: three healthy starts end the probation, nothing restored. */
    guard_write(path, &s);
    expect("good picture: healthy start 1", start(path, 1, &left), 0);
    expect("  probation still on", left, 1);
    expect("good picture: healthy start 2", start(path, 1, &left), 0);
    expect("good picture: healthy start 3", start(path, 1, &left), 0);
    expect("  probation over", left, 0);

    /* Short trips (ignition off within a minute) are forgiven by a healthy start in between. */
    guard_write(path, &s);
    expect("short trip 1", start(path, 0, &left), 0);
    expect("short trip 2", start(path, 0, &left), 0);
    expect("healthy start resets the count", start(path, 1, &left), 0);
    expect("short trip 3", start(path, 0, &left), 0);
    expect("short trip 4", start(path, 0, &left), 0);
    expect("short trip 5 (third in a row)", start(path, 0, &left), 0);
    expect("next start after three short ones in a row restores", start(path, 0, &left), 1);

    /* A damaged probation file counts as a fresh probation, never as "no probation". */
    f = fopen(path, "w");
    fputs("garbage", f);
    fclose(f);
    expect("damaged probation file still exists", guard_read(path, &s), 1);
    expect("  read as pending 0", s.pending, 0);
    remove(path);

    printf(ok ? "picture_guard: all cases as expected\n" : "picture_guard: FAILED\n");
    return ok ? 0 : 1;
}
