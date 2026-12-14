/* PC test for mtools_reap (include/mtools_spawn.h). GitHub issue #4 (NBTevo_X20511I): on that car something else in
 * the iDrive process collects children, so waitpid() on MTools' still-running screen program failed with ECHILD,
 * MTools took it as ended, started it again every 5 s and hid the full-screen page. A running process that waitpid
 * cannot see (here: a grandchild) must count as running; once it is gone it must count as ended.
 *   cc -Iinclude tests/test_mtools_reap.c -o test_mtools_reap && ./test_mtools_reap */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
/* QNX's spawn() names, so the real header compiles on the PC (mtools_spawn itself is not run here). */
struct inheritance { unsigned long flags; sigset_t sigdefault, sigmask; };
#define SPAWN_SETSIGDEF 1
#define SPAWN_SETSIGMASK 2
static pid_t spawn(const char* p, int n, const int* f, const struct inheritance* i, char* const* a, char* const* e) {
    (void)p; (void)n; (void)f; (void)i; (void)a; (void)e; return -1;
}
#include "mtools_spawn.h"

static int fails;
#define CHECK(c, what) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, what); } } while (0)

int main(void) {
    int fd[2], code = 0;
    pid_t mid, grandchild;
    if (pipe(fd) < 0) return 2;
    mid = fork();
    if (mid == 0) {   /* starts a grandchild that sleeps, tells the parent its pid, and leaves */
        pid_t g = fork();
        if (g == 0) { sleep(2); _exit(0); }
        if (write(fd[1], &g, sizeof g) != (ssize_t)sizeof g) _exit(1);
        _exit(0);
    }
    if (read(fd[0], &grandchild, sizeof grandchild) != (ssize_t)sizeof grandchild) return 2;
    waitpid(mid, 0, 0);
    CHECK(mtools_reap(grandchild, &code) == 0, "a running program waitpid cannot see counts as running");
    sleep(3);
    CHECK(mtools_reap(grandchild, &code) == 1 && code == -1, "once it is gone it counts as ended");
    puts(fails ? "mtools reap: FAILED" : "mtools reap: ok");
    return fails ? 1 : 0;
}
