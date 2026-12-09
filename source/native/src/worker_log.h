/* worker_log.h: BM3's and MGFlasher's workers keep their "S > hex" / "S < hex" trace in a log file for Pull
 * diagnostics (install.go section "tuneapps"): the plugin starts a worker with stderr on /dev/null
 * (diagnostic_worker.h), so stderr is pointed at <data>/<APP>-log.txt instead. Past 256 KiB the log becomes
 * <APP>-log.txt.previous. If the file can't be opened, stderr stays as it was (the host tests). */
#ifndef WORKER_LOG_H
#define WORKER_LOG_H

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef ID6_DATA_ROOT
#define ID6_DATA_ROOT "/var/opt/hmi/data/ID5"
#endif

static void worker_log_open(const char *path, int argc, char **argv) {
    struct stat st;
    char previous[256];
    int fd, i;
    if (stat(path, &st) == 0 && st.st_size > 262144) {
        snprintf(previous, sizeof previous, "%s.previous", path);
        rename(path, previous);
    }
    fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    fflush(stderr);
    dup2(fd, 2);
    close(fd);
    fprintf(stderr, "=== %ld", (long)time(0));
    for (i = 1; i < argc; ++i) fprintf(stderr, " %s", argv[i]);
    fputc('\n', stderr);
}

#endif
