// HOST TEST DOUBLE ONLY (tests/test_mtools_accent_plugin.cpp): programs are not started; each "start" is recorded
// and the test decides when it ends and with which exit code.
#ifndef MTOOLS_HOST_SPAWN_H
#define MTOOLS_HOST_SPAWN_H
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
struct FakeJob { pid_t pid; char args[512]; bool done; int code; };
extern FakeJob fake_jobs[4096];
extern unsigned fake_job_count;
static inline pid_t mtools_spawn(const char* const* argv, const char*) {
    if (fake_job_count >= 4096) return -1;
    FakeJob& j = fake_jobs[fake_job_count];
    j.args[0] = 0;
    for (unsigned i = 0; argv[i]; ++i) { strcat(j.args, argv[i]); if (argv[i + 1]) strcat(j.args, " "); }
    j.done = false;
    j.code = 0;
    j.pid = static_cast<pid_t>(1000 + fake_job_count++);
    return j.pid;
}
static inline int mtools_reap(pid_t child, int* exit_code) {
    for (unsigned i = 0; i < fake_job_count; ++i)
        if (fake_jobs[i].pid == child) { if (!fake_jobs[i].done) return 0; *exit_code = fake_jobs[i].code; return 1; }
    *exit_code = -1;
    return 1;
}
#endif
