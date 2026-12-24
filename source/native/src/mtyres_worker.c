/* mtyres-qnx: MTyres' tyre reader (docs/superpowers/plans/2026-12-15-mtyres-app.md, task 1).
 *   mtyres-qnx [--udp-port N]   every TYRE_PERIOD_MS: Get 05.00.C01/C02/C09 (only those the car did not send by
 *                               itself), then one struct tyre_frame to 127.0.0.1:N (default TYRE_FRAME_PORT)
 *   mtyres-qnx --once           one period, the frame printed as text (Pull diagnostics)
 * Read-only: plain MOST Gets to the head unit's own Vehicle FBlock 05.00, never a Notification Set (issue 24).
 * Ends on SIGTERM/SIGINT or when the plugin that started it is gone; the plugin restarts it with back-off. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "most_vehicle.h"
#include "tyre_frame.h"

static volatile sig_atomic_t stop_flag;
static void on_signal(int s) { (void)s; stop_flag = 1; }

struct out { int fd, once; pid_t parent; struct sockaddr_in to; };

static void print_frame(const struct tyre_frame *f)
{
    static const char *const have[] = {"none", "seen", "error"};
    printf("TYRE frame %u status %s %02X %02X %02X %02X %02X\n", (unsigned)f->seq, have[f->have_status % 3],
           f->status[0], f->status[1], f->status[2], f->status[3], f->status[4]);
    char t[4][8];
    printf("TYRE frame %u pressure %s %u %u %u %u (bar %s %s %s %s)\n", (unsigned)f->seq,
           have[f->have_press % 3], f->press[0], f->press[1], f->press[2], f->press[3],
           tyre_word_text(t[0], 8, f->press[0], 1), tyre_word_text(t[1], 8, f->press[1], 1),
           tyre_word_text(t[2], 8, f->press[2], 1), tyre_word_text(t[3], 8, f->press[3], 1));
    printf("TYRE frame %u temperature %s %u %u %u %u (C %s %s %s %s)\n", (unsigned)f->seq,
           have[f->have_temp % 3], f->temp[0], f->temp[1], f->temp[2], f->temp[3],
           tyre_word_text(t[0], 8, f->temp[0], 0), tyre_word_text(t[1], 8, f->temp[1], 0),
           tyre_word_text(t[2], 8, f->temp[2], 0), tyre_word_text(t[3], 8, f->temp[3], 0));
    fflush(stdout);
}

static void on_frame(const struct tyre_frame *f, void *u)
{
    struct out *o = u;
    if (o->once) { print_frame(f); stop_flag = 1; return; }
    (void)sendto(o->fd, f, sizeof *f, 0, (const struct sockaddr *)&o->to, sizeof o->to);
    if (getppid() != o->parent) stop_flag = 1;
}

int main(int argc, char **argv)
{
    struct out o;
    struct sigaction a;
    unsigned port = TYRE_FRAME_PORT;
    int i, rc;

    memset(&o, 0, sizeof o);
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--once")) o.once = 1;
        else if (!strcmp(argv[i], "--udp-port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else return 2;
    }
    if (!port || port > 65535) return 2;
    memset(&a, 0, sizeof a);
    a.sa_handler = on_signal;
    sigemptyset(&a.sa_mask);
    sigaction(SIGTERM, &a, 0);
    sigaction(SIGINT, &a, 0);
    o.parent = getppid();
    o.to.sin_family = AF_INET;
    o.to.sin_port = htons((unsigned short)port);
    o.to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!o.once && (o.fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return 1;
    rc = tyre_watch(TYRE_PERIOD_MS, on_frame, &o, &stop_flag);
    if (!o.once) close(o.fd);
    return rc == 0 ? 0 : 1;
}
