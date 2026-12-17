/* See memory_buttons.h. Never a Notification Set: one to 05.00 restarted an M6's head unit (GitHub issue 24). */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "memory_buttons.h"
#include "most/dsi_abi.h"
#include "most/dsi_client.h"

enum {
    FBLOCK = 0x15, INSTANCE = 0x0C, BUTTONS = 0xC02, OP_GET = 1, OP_STATUS = 0xC,
    ASK_MS = 200, UNANSWERED = 25,   /* 5 s without any answer: this car does not answer, stop asking */
    LOGGED = 40,                     /* changes written to the log */
    ASIDE_MS = 1300                  /* iDrive takes the preview off up to 1 s after the finger is gone */
};

static void (*g_log)(const char *text);

static struct {
    pthread_mutex_t mu;
    int gone, up, listed, touched, unanswered, refused, logged;
    uint16_t device;
    uint8_t last[8];
} g = {.mu = PTHREAD_MUTEX_INITIALIZER};

static void on_client(void *u, uint32_t client, uint16_t device) {
    (void)u; (void)client; (void)device;
    pthread_mutex_lock(&g.mu);
    g.up = 1;
    pthread_mutex_unlock(&g.mu);
}

static void on_down(void *u) {
    (void)u;
    pthread_mutex_lock(&g.mu);
    g.up = g.listed = g.touched = 0;
    pthread_mutex_unlock(&g.mu);
}

static void on_registry(void *u, const uint16_t *pairs, int n) {
    int i;
    (void)u;
    pthread_mutex_lock(&g.mu);
    for (i = 0; i < n; ++i)
        if (pairs[2 * i + 1] == (FBLOCK << 8 | INSTANCE)) { g.listed = 1; g.device = pairs[2 * i]; }
    i = g.listed;
    pthread_mutex_unlock(&g.mu);
    g_log(i ? "memory_buttons listed" : "memory_buttons not_listed");
}

static void on_message(void *u, uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                       const uint8_t *p, size_t n) {
    uint8_t now[8] = {0};
    char text[80] = "";
    size_t i;
    (void)u; (void)src; (void)dst;
    if (fb != FBLOCK || inst != INSTANCE || fkt != BUTTONS || op == OP_GET) return;
    memcpy(now, p, n < 8 ? n : 8);
    pthread_mutex_lock(&g.mu);
    if (g.logged < LOGGED && (!g.logged || op != OP_STATUS || memcmp(now, g.last, 8) != 0)) {
        ++g.logged;
        snprintf(text, sizeof text, "memory_buttons op=%X len=%u %02X %02X %02X %02X %02X %02X %02X %02X", op, (unsigned)n,
                 now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7]);
    }
    memcpy(g.last, now, 8);
    if (op == OP_STATUS) {
        g.unanswered = g.touched = 0;
        for (i = 0; i < 8; ++i)
            if (now[i] == 1 || now[i] == 2) g.touched = 1;
    } else {
        g.refused = 1;
    }
    pthread_mutex_unlock(&g.mu);
    if (text[0]) g_log(text);
}

static int ended(void) {
    int gone;
    pthread_mutex_lock(&g.mu);
    gone = g.gone;
    pthread_mutex_unlock(&g.mu);
    return gone;
}

static void *run(void *u) {
    const dsi_handlers_t h = {0, on_down, on_client, on_registry, 0, 0, 0, on_message};
    (void)u;
    dsi_client_run("MOSTSubSystem", &h, 0);
    pthread_mutex_lock(&g.mu);
    g.gone = 1;
    pthread_mutex_unlock(&g.mu);
    return 0;
}

/* The helper: reads '1' / '0' (picture wanted or not), writes 'T' every ASK_MS while a button is touched. Ends when
 * the picture program does. */
static void helper(int fd) {
    pthread_t thread;
    char wanted = 0, c;
    int running = 0, i;
    for (;;) {
        struct pollfd p = {fd, POLLIN, 0};
        if (poll(&p, 1, wanted ? ASK_MS : -1) < 0 && errno != EINTR) break;
        if (p.revents) {
            ssize_t n = read(fd, &c, 1);
            if (n == 0 || (n < 0 && errno != EINTR)) break;
            if (n == 1) wanted = c == '1';
            pthread_mutex_lock(&g.mu);
            g.touched = 0;   /* an old touch */
            pthread_mutex_unlock(&g.mu);
            continue;
        }
        if (!running) {   /* only once a picture is up: apps the knob merely passes never start it */
            if (most_dsi_bind() != 0) { g_log("memory_buttons no_most"); return; }
            dsi_client_set_name("id6buttons");
            if (pthread_create(&thread, 0, run, 0) != 0) return;
            running = 1;
        }
        if (ended()) return;
        pthread_mutex_lock(&g.mu);
        const int ask = g.up && g.listed && !g.refused && g.unanswered < UNANSWERED, touched = g.touched;
        const uint16_t device = g.device;
        const int silent = ask && ++g.unanswered == UNANSWERED;
        if (!ask) g.touched = 0;
        pthread_mutex_unlock(&g.mu);
        if (silent) g_log("memory_buttons no_answer");
        if (touched && write(fd, "T", 1) != 1) break;
        if (ask) dsi_send_to(device, FBLOCK, INSTANCE, BUTTONS, OP_GET, 0, 0);
    }
    if (!running) return;
    dsi_unregister_client();
    for (i = 0; i < 40 && !ended(); ++i) {
        dsi_client_stop();
        poll(0, 0, 50);
    }
}

void mb_start(memory_buttons *m, void (*log)(const char *text)) {
    int pair[2];
    pid_t child;
    memset(m, 0, sizeof *m);
    m->fd = -1;
    g_log = log;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return;
    child = fork();
    if (child == 0) {
        close(pair[0]);
        signal(SIGPIPE, SIG_IGN);
        signal(SIGTERM, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        helper(pair[1]);
        _exit(0);
    }
    close(pair[1]);
    if (child < 0 || fcntl(pair[0], F_SETFL, O_NONBLOCK) < 0 || fcntl(pair[0], F_SETFD, FD_CLOEXEC) < 0) {
        close(pair[0]);
        return;
    }
    m->fd = pair[0];
}

int mb_aside(memory_buttons *m, int wanted, uint64_t now_ms) {
    char text[16];
    ssize_t n;
    if (m->fd < 0) return 0;
    if (wanted != m->wanted) {
        m->wanted = wanted;
        m->aside_until = 0;
        n = write(m->fd, wanted ? "1" : "0", 1);   /* a helper that has gone is seen below */
    }
    while ((n = read(m->fd, text, sizeof text)) > 0)
        if (wanted) m->aside_until = now_ms + ASIDE_MS;
    if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {   /* no MOST here, or it ended */
        close(m->fd);
        m->fd = -1;
        return 0;
    }
    return now_ms < m->aside_until;
}
