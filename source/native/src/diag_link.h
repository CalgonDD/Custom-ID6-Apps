/* The diagnostic link every worker uses: HSFZ to the gateway, or the MOST UDS tunnel when HSFZ cannot be
 * reached. One link per process, used from one thread. */
#ifndef DIAG_LINK_H
#define DIAG_LINK_H

#include <signal.h>
#include <stdint.h>

enum { DIAG_AUTO, DIAG_HSFZ, DIAG_MOST };   /* transport */
enum { DIAG_LOOP, DIAG_ONESHOT };           /* kind */
/* any_ecu: allow MOST requests to ECUs other than the DME. Only the DME has been seen answering
   through the tunnel; MCodes sets this to find out which other modules do. Zero (the memset default)
   keeps a worker DME-only on MOST. */
struct diag_link_cfg { const char *host; unsigned port; int transport; int kind;
                       const char *dsi_name; int session; int any_ecu;
                       int log_answers; };   /* each request's first answer, and every change of it, as an event */
struct diag_link {
    struct diag_link_cfg cfg;
    int fd, lock;                     /* HSFZ connection and lease lock, -1 when closed */
    int held;                         /* diag_link_hold()'s lease on MOST, else -1 */
    int on_most, most_usable, lost;
    int busy;                         /* the last request's -3: another worker held the link, the car was not asked */
    int hsfz_seen;                    /* HSFZ has connected: never switch to MOST */
    unsigned hsfz_fails;              /* failed HSFZ connects in a row */
    uint64_t retry_at, lease_until, most_retry_at;
    uint64_t most_yield_until;        /* a loop worker on MOST waits until then before its next request */
};

extern volatile sig_atomic_t diag_running;          /* cleared by SIGINT and SIGTERM */
void diag_link_init(struct diag_link *, const struct diag_link_cfg *);
/* SIGINT/SIGTERM clear diag_running, arming alarm(15) once MOST has been used; SIGPIPE is ignored and
   SIGALRM keeps its default action. */
void diag_link_signals(void);
/* 1 when usable (HSFZ connected or MOST up), 0 not yet. Connects, retries and switches to MOST. */
int  diag_link_up(struct diag_link *);
/* The UDS reply length; -1 link lost; -2 negative reply, *negative holding its code; -3 this request failed
   but the link is kept (MOST only). */
int  diag_link_request(struct diag_link *, unsigned ecu, const unsigned char *uds, unsigned n,
                       const unsigned char *prefix, unsigned pn, unsigned char *reply, unsigned cap,
                       unsigned timeout_ms, unsigned *negative);
/* A loop worker's requests that belong together: on MOST the lease is kept between them (HSFZ keeps it anyway).
   0 when another worker has it. Always release after a 1. */
int  diag_link_hold(struct diag_link *);
void diag_link_release(struct diag_link *);
void diag_link_drop(struct diag_link *);       /* HSFZ: release fd+lock, retry later; MOST: no-op */
int  diag_link_on_most(const struct diag_link *);
/* A gauge worker found no OBD gateway and went to the MOST tunnel; cleared when one connects again. */
int  diag_link_hsfz_unreachable(void);
int  diag_link_busy(const struct diag_link *);   /* the last -3 was a busy link, not a silent car */
/* MOST link gone, or HSFZ gone after having worked in this process: a loop worker should exit 1
   so the plugin restarts it and the fresh process can choose MOST. */
int  diag_link_lost(const struct diag_link *);
/* Session mode on HSFZ: 1 when the lease should go to a waiting worker; the link has then released it
   and backs off. 0 on MOST. */
int  diag_link_should_yield(struct diag_link *, uint64_t now);
/* Wait ms between requests; a held HSFZ link answers the gateway's alive checks meanwhile (issue 87).
   -1 when the gateway closed the link (it is dropped). */
int  diag_link_wait(struct diag_link *, unsigned ms);
void diag_link_tick(struct diag_link *);       /* arms the 60 s loop alarm while on MOST */
void diag_link_close(struct diag_link *);      /* bounded shutdown */
/* Plain HSFZ, for workers that never use MOST: a connected fd or -1, and one request on it with
   diag_link_request's return values, without -3. Both stop early once diag_running is cleared. */
int  diag_hsfz_connect(const char *host, unsigned port);
int  diag_hsfz_exchange(int fd, unsigned ecu, const unsigned char *uds, unsigned n,
                        const unsigned char *prefix, unsigned pn, unsigned char *reply, unsigned cap,
                        unsigned timeout_ms, unsigned *negative);
/* A transport event: stderr, the system log (QNX) and ID6_DATA_ROOT/MOST-events.txt (64 KiB, one
   .previous kept), which the installer's diagnostics pull collects. For rare events only. */
void diag_link_event(const struct diag_link *, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* One-shot: hold the lease for the run, retrying up to 3000 ms. 0 when not held, errno from the last try. */
int  diag_link_reserve_oneshot(struct diag_link *);

#endif
