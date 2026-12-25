#define _POSIX_C_SOURCE 200809L
#include "diag_link.h"
#include "diagnostic_lease.h"
#include "gauge_core.h"
#include "most/dsi_abi.h"
#include "most/dsi_client.h"
#include "most/most_link.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/slog.h>
#include <sys/slogcodes.h>
#endif

#ifndef ID6_DATA_ROOT
#define ID6_DATA_ROOT "/var/opt/hmi/data/ID5"
#endif
#define EVENT_LOG ID6_DATA_ROOT "/MOST-events.txt"
/* Issue 44: this car's OBD gateway was unreachable and MOST worked, so the next worker tries HSFZ once, not 5
   times (4-9 s), before MOST. Written when MOST opens after failed connects, removed when HSFZ connects. */
#define HSFZ_MARKER ID6_DATA_ROOT "/HSFZ-unreachable"
enum { EVENT_LOG_MAX = 64 * 1024 };

volatile sig_atomic_t diag_running = 1;

/* Workers' stderr is /dev/null in the field (diagnostic_worker.h's launch()), and the system log is a
   ring buffer that can roll over before anyone pulls it, so transport events go to all three: stderr
   (for --trace runs by hand), the system log, and a small file the diagnostics pull collects. Events
   are rare (once per worker start, switch or loss), so opening the file each time costs nothing. */
void diag_link_event(const struct diag_link *l, const char *fmt, ...) {
    const char *name = l && l->cfg.dsi_name ? l->cfg.dsi_name : "worker";
    char msg[200];
    struct stat st;
    va_list ap;
    FILE *f;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", msg);
#ifdef __QNX__
    slogf(_SLOG_SETCODE(_SLOGC_TEST, 0), _SLOG_WARNING, "[diag_link] %s: %s", name, msg);
#endif
    if (stat(EVENT_LOG, &st) == 0 && st.st_size > EVENT_LOG_MAX) rename(EVENT_LOG, EVENT_LOG ".previous");
    f = fopen(EVENT_LOG, "a");
    if (!f) return;
    /* Wall clock (may be unset on the head unit), monotonic ms, pid, worker, event. */
    fprintf(f, "%ld %llu %d %s %s\n", (long)time(0), (unsigned long long)bd_mono_ms(), (int)getpid(), name, msg);
    fclose(f);
}

static int ready(int fd, short events, uint64_t deadline) {
    struct pollfd p;
    int rc;
    p.fd = fd; p.events = events; p.revents = 0;
    while (diag_running) {
        uint64_t now = bd_mono_ms();
        if (now >= deadline) return 0;
        rc = poll(&p, 1, (int)(deadline - now));
        if (rc < 0 && errno == EINTR) continue;
        return rc > 0 && (p.revents & events);
    }
    return 0;
}
static int transfer(int fd, unsigned char *buf, size_t n, int sending, uint64_t deadline) {
    while (n && diag_running) {
        ssize_t k;
        if (!ready(fd, sending ? POLLOUT : POLLIN, deadline)) return 0;
        k = sending ? send(fd, buf, n, 0) : recv(fd, buf, n, 0);
        if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (k <= 0) return 0;
        buf += k; n -= (size_t)k;
    }
    return n == 0;
}
int diag_hsfz_connect(const char *host, unsigned port) {
    struct sockaddr_in a;
    int fd, error = 0, no_delay = 1;
    socklen_t len = sizeof error;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return -1;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof no_delay);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) { close(fd); return -1; }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) {
        close(fd); return -1;
    }
    if (!ready(fd, POLLOUT, bd_mono_ms() + 1000) ||
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) || error) {
        close(fd); return -1;
    }
    return fd;
}

/* Callers supply the UDS service, target, and response prefix. */
int diag_hsfz_exchange(int fd, unsigned ecu, const unsigned char *uds, unsigned uds_size,
                       const unsigned char *prefix, unsigned prefix_size,
                       unsigned char *reply, unsigned reply_size, unsigned timeout_ms,
                       unsigned *negative) {
    unsigned char request[8+128] = {0,0,0,0,0,1,0xf4,0};   /* MDPF writes a 100-byte block (2026-12-16) */
    unsigned char header[6], body[4096];
    uint64_t deadline = bd_mono_ms() + timeout_ms;
    if (uds_size > sizeof request - 8) return -1;
    request[3] = (unsigned char)(uds_size+2);
    request[7] = (unsigned char)ecu;
    memcpy(request+8,uds,uds_size);
    *negative=0;
    if (!transfer(fd,request,8+uds_size,1,deadline)) return -1;
    while (diag_running) {
        uint32_t len;
        unsigned ctrl;
        if (!transfer(fd,header,6,0,deadline)) return -1;
        len=((uint32_t)header[0]<<24)|((uint32_t)header[1]<<16)|((uint32_t)header[2]<<8)|header[3];
        ctrl=((unsigned)header[4]<<8)|header[5];
        if (len>sizeof body || !transfer(fd,body,len,0,deadline)) return -1;
        if (ctrl==0x12) {
            unsigned char alive[8]={0,0,0,2,0,0x13,0,0xf4};
            if (!transfer(fd,alive,8,1,deadline)) return -1;
            continue;
        }
        if (ctrl!=1 || len<3 || body[0]!=ecu || body[1]!=0xf4) continue;
        if (len==5 && body[2]==0x7f && body[3]==uds[0]) {
            if (body[4]==0x78) continue;
            *negative=body[4];
            return -2;
        }
        if (len-2<prefix_size || memcmp(body+2,prefix,prefix_size)) continue;
        if (len-2>reply_size) return -1;
        memcpy(reply,body+2,len-2);
        return (int)(len-2);
    }
    return -1;
}

#ifndef DIAG_LOOP_WATCHDOG_S
#define DIAG_LOOP_WATCHDOG_S 60   /* build/mstrobe-most-watchdog sets 2 to test that every request restarts it */
#endif
/* A DSI send has no timeout, so once MOST is in use SIGALRM's default action bounds every loop and the
 * shutdown. */
enum { LOOP_FAILS_TO_MOST = 5, MOST_OPEN_MS = 2000, MOST_RETRY_MS = 30000, MOST_WAIT_MIN_MS = 2000,
       LOOP_WATCHDOG_S = DIAG_LOOP_WATCHDOG_S, STOP_WATCHDOG_S = 15, LOOP_LEASE_WAIT_MS = 300, ONESHOT_LEASE_WAIT_MS = 3000,
       LEASE_POLL_MS = 20, MOST_YIELD_MS = 100,
       HSFZ_LOST_AFTER = 10 };   /* failed reconnects in a row after HSFZ had worked (~3 s at 300 ms) */
static volatile sig_atomic_t most_armed;

static void stop(int sig) {
    (void)sig;
    if (diag_running && most_armed) alarm(STOP_WATCHDOG_S); /* first signal only */
    diag_running = 0;
}

void diag_link_signals(void) {
    struct sigaction sa;
    sigset_t alarm_set;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = stop;
    sigaction(SIGINT, &sa, 0); sigaction(SIGTERM, &sa, 0);
    signal(SIGPIPE, SIG_IGN); signal(SIGALRM, SIG_DFL);
    sigemptyset(&alarm_set); sigaddset(&alarm_set, SIGALRM);
    sigprocmask(SIG_UNBLOCK, &alarm_set, 0);
}

void diag_link_init(struct diag_link *l, const struct diag_link_cfg *cfg) {
    memset(l, 0, sizeof *l);
    l->cfg = *cfg;
    if (l->cfg.transport == DIAG_MOST) l->cfg.host = 0;
    l->fd = l->lock = l->held = -1;
    l->most_usable = 1;
}

static void pause_until(uint64_t until) {
    uint64_t now;
    while (diag_running && (now = bd_mono_ms()) < until) poll(0, 0, (int)(until - now));
}

/* The lease, retrying while another worker holds it. errno is the last try's. */
static int take_lease(unsigned wait_ms) {
    uint64_t until = bd_mono_ms() + wait_ms;
    /* A one-shot waits up to 3 s (was 2 s) for another app to release the gateway, and
       the last poll is clamped to the deadline instead of overshooting it. */
    for (;;) {
        int lock = reserve_gateway();
        uint64_t now;
        if (lock >= 0 || errno != EADDRINUSE || !diag_running) return lock;
        now = bd_mono_ms();
        if (now >= until) return lock;
        poll(0, 0, until - now < LEASE_POLL_MS ? (int)(until - now) : LEASE_POLL_MS);
    }
}

int diag_link_reserve_oneshot(struct diag_link *l) {
    if (l->lock < 0) l->lock = take_lease(ONESHOT_LEASE_WAIT_MS);
    return l->lock >= 0;
}

/* 1 when the tunnel is up. A failed open is closed here; when that close cannot stop the DSI thread, or the
 * library is missing, MOST stays off for this process. */
static int open_most(struct diag_link *l) {
    enum most_open_rc rc;
    most_armed = 1;
    alarm(LOOP_WATCHDOG_S);
    if (l->cfg.dsi_name) dsi_client_set_name(l->cfg.dsi_name);
    most_set_running(&diag_running);
    rc = most_open(MOST_OPEN_MS);
    if (rc == MOST_UP) {
        diag_link_event(l, "transport: MOST (after %u failed HSFZ connects%s)", l->hsfz_fails,
                        l->cfg.host ? "" : ", no HSFZ host");
        return 1;
    }
    if (rc == MOST_NO_LIBRARY)
        diag_link_event(l, "MOST open failed: no library (%s)", most_dsi_error());
    else
        diag_link_event(l, "MOST open failed: %s", rc == MOST_NO_TARGET ? "no target" : "no server");
    if (rc == MOST_NO_LIBRARY) l->most_usable = 0;
    alarm(STOP_WATCHDOG_S);
    if (most_close() != 0) l->most_usable = 0;
    if (diag_running) alarm(0);
    return 0;
}

int diag_link_up(struct diag_link *l) {
    int oneshot = l->cfg.kind == DIAG_ONESHOT, session = l->cfg.session && !oneshot;
    uint64_t now = bd_mono_ms();
    if (l->on_most) return !l->lost;
    if (l->fd >= 0) return 1;
    if (l->cfg.host && now >= l->retry_at) {
        if (session) l->lock = reserve_gateway();
        if (!session || l->lock >= 0) {
            l->fd = diag_hsfz_connect(l->cfg.host, l->cfg.port);
            l->hsfz_fails = l->fd < 0 ? l->hsfz_fails+1 : 0;
            if (l->fd >= 0 && !l->hsfz_seen) {
                l->hsfz_seen = 1;
                remove(HSFZ_MARKER);
                diag_link_event(l, "transport: HSFZ %s", l->cfg.host);
            }
            if (l->fd < 0 && session) {
                release_gateway(&l->fd, &l->lock);
                l->retry_at = bd_mono_ms()+DIAGNOSTIC_RETRY_MS;
            } else if (session) l->lease_until = bd_mono_ms()+DIAGNOSTIC_LEASE_MS;
        }
    }
    if (l->fd >= 0) return 1;
    /* HSFZ worked earlier in this process and is now gone (e.g. the OBD plug was pulled mid-drive).
       Report the link lost so a loop worker exits and the plugin starts a fresh process, which is
       free to choose MOST. hsfz_fails resets on every successful connect, so a short gateway hiccup
       does not trip this. */
    if (l->hsfz_seen && l->cfg.transport == DIAG_AUTO && l->hsfz_fails >= HSFZ_LOST_AFTER) {
        if (!l->lost) diag_link_event(l, "HSFZ lost after working; exiting for a fresh worker");
        l->lost = 1;
        return 0;
    }
    /* Once HSFZ has connected, this process stays on it until the check above gives it up. */
    if (l->most_usable && !l->hsfz_seen && l->cfg.transport != DIAG_HSFZ && diag_running &&
        now >= l->most_retry_at &&
        (!l->cfg.host || l->hsfz_fails >= (oneshot || access(HSFZ_MARKER, F_OK) == 0 ? 1u : (unsigned)LOOP_FAILS_TO_MOST))) {
        l->on_most = open_most(l);
        if (l->on_most) {
            if (l->cfg.host) { FILE *f = fopen(HSFZ_MARKER, "w"); if (f) fclose(f); }
            return 1;
        }
        if (oneshot) l->most_usable = 0;
        l->most_retry_at = bd_mono_ms()+MOST_RETRY_MS;
        l->hsfz_fails = 0;
    }
    return 0;
}

/* Gives a MOST lease back, stepping aside if another worker asked for it meanwhile. */
static void give_lease(struct diag_link *l, int lock) {
    char waiting;
    if (recv(lock, &waiting, sizeof waiting, 0) > 0) l->most_yield_until = bd_mono_ms() + MOST_YIELD_MS;
    close(lock);
}

int diag_link_hold(struct diag_link *l) {
    if (!l->on_most || l->cfg.kind != DIAG_LOOP) return 1;
    pause_until(l->most_yield_until);   /* a yield does not count against the 300 ms */
    return (l->held = take_lease(LOOP_LEASE_WAIT_MS)) >= 0;
}

void diag_link_release(struct diag_link *l) {
    if (l->held >= 0) give_lease(l, l->held);
    l->held = -1;
}

/* Only DME 0x12 has been seen through the tunnel; other ECUs only with cfg.any_ecu. Loop workers hold the lease for each request and step
 * aside when a waiter showed up; a one-shot worker already holds it for the run. */
static int most_request_link(struct diag_link *l, unsigned ecu, const unsigned char *uds, unsigned n,
                             const unsigned char *prefix, unsigned pn, unsigned char *reply, unsigned cap,
                             unsigned timeout_ms, unsigned *negative) {
    size_t len = 0;
    enum most_rc rc;
    diag_link_tick(l);   /* each request restarts the watchdog: one-shot jobs (a long pattern, a slow reset) have no loop to do it */
    int lock = -1;
    l->busy = 0;
    if (l->lost) return -1;
    if (!diag_running || (ecu != MOST_ECU_DME && !l->cfg.any_ecu) || n == 0 || n > 128) return -3;
    if (l->cfg.kind == DIAG_LOOP && l->held < 0) {
        pause_until(l->most_yield_until);
        if ((lock = take_lease(LOOP_LEASE_WAIT_MS)) < 0) { l->busy = 1; return -3; }
    }
    rc = most_request_wait((uint8_t)ecu, uds, n, reply, cap, &len,
                           timeout_ms > MOST_WAIT_MIN_MS ? timeout_ms : MOST_WAIT_MIN_MS);
    if (lock >= 0) give_lease(l, lock);
    if (rc == MOST_CLOSED) {
        if (!l->lost) diag_link_event(l, "MOST link lost");
        l->lost = 1;
        return -1;
    }
    if (rc != MOST_REPLY) return -3;
    if (len >= 3 && reply[0] == 0x7f) { *negative = reply[2]; return -2; }
    if (len < pn || memcmp(reply, prefix, pn)) return -3;
    return (int)len;
}

/* cfg.log_answers: what the car answered to each request, once and again when the outcome changes, so a diagnostics
   pull shows why a gauge is empty (issue 18). Data bytes after the echo, at most 8. */
static void log_answer(const struct diag_link *l, unsigned ecu, const unsigned char *uds, unsigned n, unsigned pn,
                       const unsigned char *reply, int rc, unsigned negative) {
    enum { SEEN = 64, LINES = 100 };   /* shortcut: per worker run, enough for every gauge; then it stops logging */
    static struct { uint32_t key; int outcome; } seen[SEEN];
    static unsigned used, lines;
    const int outcome = rc >= 0 ? 1 : rc == -2 ? (int)(0x100 | negative) : rc == -3 && l->busy ? -4 : rc;
    uint32_t key = 2166136261u ^ ecu;
    char ask[40] = "", text[40] = "";
    unsigned i, k;
    for (i = 0; i < n; ++i) key = (key * 16777619u) ^ uds[i];
    for (k = 0; k < used && seen[k].key != key; ++k) {}
    if (k < used && seen[k].outcome == outcome) return;
    if (k == SEEN || lines == LINES) return;
    if (k == used) ++used;
    seen[k].key = key; seen[k].outcome = outcome; ++lines;
    for (i = 0; i < n && i < 8; ++i) snprintf(ask + 3 * i, 4, " %02X", uds[i]);
    if (rc == -2) snprintf(text, sizeof text, " refused %02X", negative);
    else if (rc < 0) snprintf(text, sizeof text, "%s", rc == -1 ? " link lost" : l->busy ? " link busy" : " no answer");
    else for (i = pn; i < (unsigned)rc && i < pn + 8; ++i) snprintf(text + 3 * (i - pn), 4, " %02X", reply[i]);
    diag_link_event(l, "%02X <%s:%s", ecu, ask, text);
}

int diag_link_request(struct diag_link *l, unsigned ecu, const unsigned char *uds, unsigned n,
                      const unsigned char *prefix, unsigned pn, unsigned char *reply, unsigned cap,
                      unsigned timeout_ms, unsigned *negative) {
    int rc;
    *negative = 0;
    if (!l->on_most && l->fd < 0) return -1;
    rc = l->on_most ? most_request_link(l, ecu, uds, n, prefix, pn, reply, cap, timeout_ms, negative)
                    : diag_hsfz_exchange(l->fd, ecu, uds, n, prefix, pn, reply, cap, timeout_ms, negative);
    if (l->cfg.log_answers) log_answer(l, ecu, uds, n, pn, reply, rc, *negative);
    return rc;
}

/* A one-shot worker keeps its lease for the run. */
void diag_link_drop(struct diag_link *l) {
    if (l->on_most) return;
    if (l->cfg.kind == DIAG_ONESHOT) {
        if (l->fd >= 0) close(l->fd);
        l->fd = -1;
        return;
    }
    release_gateway(&l->fd, &l->lock);
    if (l->cfg.session) l->retry_at = bd_mono_ms()+DIAGNOSTIC_RETRY_MS;
}

/* Issue 87: when another tester connects the gateway asks every connection whether it is alive (ctrl 0x12). An idle
   link used to answer only at its next request, up to 3 s later on MTemps, and that loses connections. */
int diag_link_wait(struct diag_link *l, unsigned ms) {
    const uint64_t end = bd_mono_ms() + ms;
    while (diag_running) {
        const uint64_t now = bd_mono_ms();
        const int wait = end - now > 100 ? 100 : (int)(end - now);
        struct pollfd p;
        if (now >= end) break;
        p.fd = l->on_most ? -1 : l->fd;
        p.events = POLLIN;
        p.revents = 0;
        if (p.fd < 0) { poll(0, 0, wait); continue; }
        if (poll(&p, 1, wait) > 0) {
            unsigned char header[6], body[4096];
            const uint64_t deadline = bd_mono_ms() + 500;
            uint32_t len;
            if (!transfer(l->fd, header, 6, 0, deadline)) { diag_link_drop(l); return -1; }
            len = ((uint32_t)header[0] << 24) | ((uint32_t)header[1] << 16) | ((uint32_t)header[2] << 8) | header[3];
            if (len > sizeof body || !transfer(l->fd, body, len, 0, deadline)) { diag_link_drop(l); return -1; }
            if (header[4] == 0 && header[5] == 0x12) {
                unsigned char alive[8] = {0, 0, 0, 2, 0, 0x13, 0, 0xf4};
                if (!transfer(l->fd, alive, 8, 1, deadline)) { diag_link_drop(l); return -1; }
            }   /* anything else unasked (a late reply) is dropped, as the request path does */
        }
    }
    return 0;
}

int diag_link_hsfz_unreachable(void) { return access(HSFZ_MARKER, F_OK) == 0; }
int diag_link_busy(const struct diag_link *l) { return l->busy; }
int diag_link_on_most(const struct diag_link *l) { return l->on_most; }
int diag_link_lost(const struct diag_link *l) { return l->lost; }

int diag_link_should_yield(struct diag_link *l, uint64_t now) {
    if (l->on_most || l->fd < 0 || !l->cfg.session || l->cfg.kind != DIAG_LOOP ||
        !gateway_should_yield(l->lock, now, l->lease_until)) return 0;
    release_gateway(&l->fd, &l->lock);
    l->retry_at = now+DIAGNOSTIC_YIELD_MS;
    return 1;
}

void diag_link_tick(struct diag_link *l) {
    if (l->on_most) alarm(diag_running ? LOOP_WATCHDOG_S : STOP_WATCHDOG_S);
}

void diag_link_close(struct diag_link *l) {
    release_gateway(&l->fd, &l->lock);
    if (most_armed) {
        alarm(STOP_WATCHDOG_S);
        if (most_close() == 0 && diag_running) alarm(0);
    }
    l->on_most = 0;
}
