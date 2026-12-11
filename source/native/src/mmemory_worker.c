/* mmemory-qnx: M Memory's worker (docs/superpowers/specs/2026-12-11-mmemory-design.md, Phase 1). Read-only.
 *
 *   mmemory-qnx --record [SECONDS]   record the M Drive values for SECONDS (default and at most 300)
 *
 * Stdout, one line each, read by src/mmemory.cpp: "M up" | "M none" | "A <FKT> <HEX>" | "L <seconds left>" |
 * "E <text>", and "DONE" always last. SIGTERM/SIGINT/SIGHUP end the recording early (Stop, app exit). It only
 * sends Gets, once a second (no Notification: GitHub issue 24). Every 05.00 message goes to MMemory-log.txt (moved to .previous above 256 KiB),
 * which Pull diagnostics collects. */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "mm_record.h"

#ifndef ID6_DATA_ROOT
#define ID6_DATA_ROOT "/var/opt/hmi/data/ID5"
#endif
#define MM_LOG ID6_DATA_ROOT "/MMemory-log.txt"
enum { MM_MAX_SECONDS = 300, MM_LOG_MAX = 256 * 1024 };

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

static void out_line(void *u, const char *line) { (void)u; printf("%s\n", line); fflush(stdout); }

int main(int argc, char **argv)
{
    unsigned long seconds = MM_MAX_SECONDS;
    struct sigaction sa;
    struct stat st;
    char *end = 0;
    char stamp[32];
    time_t now = time(0);
    struct tm utc;
    FILE *log;

    if (argc < 2 || argc > 3 || strcmp(argv[1], "--record")) return 2;
    if (argc == 3) {
        seconds = strtoul(argv[2], &end, 10);
        if (!*argv[2] || *end || seconds == 0) return 2;
        if (seconds > MM_MAX_SECONDS) seconds = MM_MAX_SECONDS;
    }
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, 0);
    sigaction(SIGINT, &sa, 0);
    sigaction(SIGHUP, &sa, 0);
    sa.sa_handler = SIG_IGN;   /* the plugin closes the pipe when it is destroyed: still send the Clear */
    sigaction(SIGPIPE, &sa, 0);

    if (stat(MM_LOG, &st) == 0 && st.st_size > MM_LOG_MAX) rename(MM_LOG, MM_LOG ".previous");
    log = fopen(MM_LOG, "a");
    if (log) {
        gmtime_r(&now, &utc);
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &utc);
        fprintf(log, "\n== %s UTC: M Memory recording, %lu s (read-only)\n", stamp, seconds);
        fflush(log);
    }
    mm_record((unsigned)seconds, log, out_line, 0, &g_stop);
    if (log) {
        fprintf(log, "== recording ended%s\n", g_stop ? " (stopped)" : "");
        fclose(log);
    }
    out_line(0, "DONE");
    return 0;
}
