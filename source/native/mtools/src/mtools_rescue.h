// mtools_rescue.h: the freeze rescue every other app has (native/src/hmi_rescue.h), for MTools (2026-11-27).
//
// Why: the 2026-11-27 12:52 iDrive freeze. Its core shows one of iDrive's Looper threads inside
// MTools::invokeDataUpdate, waiting in bmw::PluginApp::updateModel(3, ...) - the Snow on screen checkbox write -
// straight after the owner switched snow on. updateModel blocks until the HMI thread takes the update; the rescue
// watches each of our writes and, if one is still running after 50 ms, briefly raises tHMI_App above the Loopers
// so it can take it (car test 2026-11-18: every stuck write freed). Logged to the shared HMI trace as "MTools ...".
#ifndef MTOOLS_RESCUE_H
#define MTOOLS_RESCUE_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "hmi_trace_protocol.h"

// One line to the shared HMI trace (UDP on loopback: never blocks), the same format the other apps' lines have.
static void trace_event(const char* app, const char* text) {
    static int fd = -1;
    char line[HMI_TRACE_PACKET];
    struct timespec wall, mono;
    struct sockaddr_in a;
    int n;
    if (fd < 0 && (fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return;
    clock_gettime(CLOCK_REALTIME, &wall);
    clock_gettime(CLOCK_MONOTONIC, &mono);
    n = snprintf(line, sizeof line, "wall=%lld.%03ld mono=%llu pid=%ld %s %s\n", (long long)wall.tv_sec,
                 (long)(wall.tv_nsec / 1000000), (unsigned long long)mono.tv_sec * 1000ull + mono.tv_nsec / 1000000,
                 (long)getpid(), app, text);
    if (n <= 0) return;
    if (n >= (int)sizeof line) n = (int)sizeof line - 1;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(HMI_TRACE_PORT);
    sendto(fd, line, (size_t)n, 0, (struct sockaddr*)&a, sizeof a);
}

#define HMI_RESCUE_APP "MTools"
#include "hmi_rescue.h"

#endif
