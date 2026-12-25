#define _POSIX_C_SOURCE 200809L
#include "gauge_core.h"
#include "diagnostic_lease.h"
#include "diag_link.h"
#include "gateway_selection.h"
#include "gearbox_temp.h"
#include "engine_family.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdarg.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "hmi_trace_sink.h"
#include "lang.h"

static volatile sig_atomic_t running = 1;
static uint64_t job_deadline;
/* Plain-HSFZ-only state (see the transfer()/connect_gw() guard below):
   only MCodes touches this now that MHDLive is fully on diag_link too
   (status and writes alike), since diag_link_request() tracks the link's
   own health instead. */
#if defined(DIAG_ONLY)
#include "most_vehicle.h"
#include "wheel_hold.h"
static int stream_failed;
/* "E <text>" for MCodes, which shows the text as it is: translated here (src/lang.h). */
static inline void error_line(const char *english, ...) {
    va_list ap;
    va_start(ap, english);
    fputs("E ", stdout);
    vprintf(tr(english), ap);
    va_end(ap);
    putchar('\n');
}
static const char *connection_host;
static unsigned connection_port;
#endif
#if defined(DIAG_ONLY) || defined(MHDLIVE_ONLY)
#ifndef ID6_DATA_ROOT
#define ID6_DATA_ROOT "/var/opt/hmi/data/ID5"
#endif
static const char flap_state_file[]=ID6_DATA_ROOT "/MCodes-flap-mode";
static const char mhd_exhaust_file[]=ID6_DATA_ROOT "/MHDLive-exhaust";

static unsigned state_digit(const char *path) {
    char c=0; FILE *f=fopen(path,"r");
    if (!f) return errno==ENOENT ? 0 : 9;
    if (fread(&c,1,1,f)!=1) c=0;
    fclose(f);
    return c>='0' && c<='4' ? (unsigned)(c-'0') : 9;
}
static int save_state(const char *path, unsigned value) {
    char temp[192]; FILE *f;
    if (state_digit(path)==value) return 1;
    if (snprintf(temp,sizeof temp,"%s.tmp%ld",path,(long)getpid()) >= (int)sizeof temp) return 0;
    f=fopen(temp,"w"); if (!f) return 0;
    if (fprintf(f,"%u\n",value)<0) { fclose(f); remove(temp); return 0; }
    if (fclose(f)!=0 || rename(temp,path)!=0) { remove(temp); return 0; }
    return 1;
}
#endif
/* diag_link.c's own diag_running (declared in diag_link.h) is a second flag,
   checked by diag_link_up()/diag_link_request() for the apps that use the
   MOST fallback below. Every worker now links diag_link.c (build.sh), so
   this symbol always resolves, even for the apps (MCodes) that never call
   into it - keeping one signal handler for the whole file instead of a
   second, easy-to-forget one per app. */
static volatile sig_atomic_t wheel_stop;   /* wheel_listen() ends once this is set (the opposite of running) */
static void stop(int sig) { (void)sig; running = 0; diag_running = 0; wheel_stop = 1; }

static int ready(int fd, short events, uint64_t deadline) {
    struct pollfd p;
    int rc;
    p.fd = fd; p.events = events; p.revents = 0;
    while (running) {
        uint64_t now = bd_mono_ms();
        if (job_deadline && deadline>job_deadline) deadline=job_deadline;
        if (now >= deadline) return 0;
        rc = poll(&p, 1, (int)(deadline - now));
        if (rc < 0 && errno == EINTR) continue;
        return rc > 0 && (p.revents & events);
    }
    return 0;
}
/* transfer()/connect_address() back plain HSFZ only (exchange() and
   connect_gw() below): MBoost, MShift and MHDLive (status and writes
   alike) go through diag_link_request()/diag_link_up() instead (see
   diag_link.h), so these would otherwise be unused (and fail -Werror) in
   those apps' builds. Only MCodes still uses them. */
#if defined(DIAG_ONLY)
static int transfer(int fd, unsigned char *buf, size_t n, int sending, uint64_t deadline) {
    while (n && running) {
        ssize_t k;
        if (!ready(fd, sending ? POLLOUT : POLLIN, deadline)) { stream_failed=1; return 0; }
        k = sending ? send(fd, buf, n, 0) : recv(fd, buf, n, 0);
        if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (k <= 0) { stream_failed=1; return 0; }
        buf += k; n -= (size_t)k;
    }
    if (n) stream_failed=1;
    return n == 0;
}
static int connect_address(const char *host, unsigned port) {
    struct sockaddr_in a;
    int fd, error = 0, no_delay = 1;
    socklen_t len = sizeof error;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (!running) { errno=ECANCELED; return -1; }
    if (!host || !*host || inet_pton(AF_INET, host, &a.sin_addr) != 1) { errno=EINVAL; return -1; }
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof no_delay);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) { close(fd); return -1; }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) {
        close(fd); return -1;
    }
    if (!ready(fd, POLLOUT, bd_mono_ms() + 1000)) {
        close(fd); errno=running ? ETIMEDOUT : ECANCELED; return -1;
    }
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) || error) {
        int saved=error ? error : errno;
        close(fd); errno=saved; return -1;
    }
    stream_failed=0;
    return fd;
}
#endif

#if defined(DIAG_ONLY)
static int connect_gw(const char *host, unsigned port);
#endif
static gateway_selection selected_gateway;
static const char* gateway_worker_path;

// A timed-out TCP transaction cannot be reused: a late or partial response has
// no transaction id. Close it before another request, preserving the UDP lease.
#if defined(DIAG_ONLY)
static int usable_connection(int *fd) {
    if (*fd>=0 && !stream_failed) return 1;
    if (*fd>=0) close(*fd);
    *fd=-1;
    if (!running || (job_deadline && bd_mono_ms()>=job_deadline)) return 0;
    *fd=connect_gw(connection_host,connection_port);
    return *fd>=0;
}

#endif
/* Finds the diagnostic gateway fresh over the ENET link: a UDP broadcast to
   169.254.255.255:6811 asking "who's there", matching a reply tagged
   DIAGADR10 - exactly what the installer's own discovery already does
   (source/enet.go's broadcast()) when it first finds the gateway to write
   into gateway-ip.txt. Rediscover at startup and after sustained connection
   failure; a successful connection validates a candidate before it is cached.
   Discovery cannot activate an inaccessible physical network. 1.8 s timeout, the installer's
   own value; returns 0 (host untouched) if nothing answers.
   Unlike the installer (which runs on a desktop PC that may have several
   network adapters and must pick the right one), this runs on the car's own
   head unit, with exactly one path to the gateway - so, like connect_gw()
   just below, this sends without binding to a particular local address and
   lets routing find it. */
/* The tag must be exactly DIAGADR10 (not followed by another digit, e.g. DIAGADR100), and
   the whole window is listened to: if two different gateways answer, nothing is trusted (returns 0). */
static int discover_gateway(char host[16]) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    int one = 1, found = 0, ambiguous = 0;
    struct in_addr first;
    struct sockaddr_in dest;
    unsigned char probe[6] = {0, 0, 0, 0, 0, 0x11};
    if (fd < 0) return 0;
    if (setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one)<0 ||
        fcntl(fd,F_SETFL,O_NONBLOCK)<0) { close(fd); return 0; }
    memset(&dest, 0, sizeof dest);
    dest.sin_family = AF_INET;
    dest.sin_port = htons(6811);
    dest.sin_addr.s_addr = htonl(0xa9fefffful);   /* 169.254.255.255 */
    if (sendto(fd, probe, sizeof probe, 0, (struct sockaddr *)&dest, sizeof dest) == (ssize_t)sizeof probe) {
        uint64_t deadline = bd_mono_ms() + 1800;
        first.s_addr = 0;
        while (!ambiguous && ready(fd, POLLIN, deadline)) {
            unsigned char buf[256];
            struct sockaddr_in from;
            socklen_t flen = sizeof from;
            ssize_t n = recvfrom(fd, buf, sizeof buf, 0, (struct sockaddr *)&from, &flen);
            int i;
            uint32_t reply_ip;
            if (n < 6 || buf[4] != 0 || buf[5] != 0x11) continue;
            /* Only trust a reply from an address that is itself a usable
               169.254.x.x host (matching enet.go's own usableIP check) -
               never write something else into gateway-ip.txt. */
            reply_ip = ntohl(from.sin_addr.s_addr);
            if (!gateway_usable(reply_ip)) continue;
            for (i = 6; i + 9 <= (int)n; ++i)
                if (!memcmp(buf + i, "DIAGADR10", 9) && !(i + 9 < (int)n && buf[i + 9] >= '0' && buf[i + 9] <= '9')) {
                    if (found && first.s_addr != from.sin_addr.s_addr) ambiguous = 1;
                    else { first = from.sin_addr; found = 1; }
                    break;
                }
        }
    }
    close(fd);
    if (!found || ambiguous) return 0;
    {
        const char *s = inet_ntoa(first);
        if (!s) return 0;
        strncpy(host, s, 15);
        host[15] = 0;
    }
    return 1;
}
/* Rewrites this worker's own gateway-ip.txt beside its binary (the same path
   installed_gateway() in diagnostic_worker.h computes), so the next run's
   fallback, if discovery ever fails, starts from the fresh address too.
   Written to a temporary file first and rename()d into place: a plain
   fopen(path,"w") truncates the real file immediately, so a process killed
   between that and the write (or fclose) left it empty - which, before
   installed_gateway() stopped treating a damaged file as a reason to
   refuse starting at all, could disable the whole recovery path this exists
   for. rename() within the same directory is atomic: a reader only ever
   sees the old content or the new, never a partial write. */
/* Used only by commit_selected_address() below (plain HSFZ, no MOST
   fallback): MBoost, MShift and MHDLive never write gateway-ip.txt back
   themselves - only MCodes does. */
#if defined(DIAG_ONLY)
static void refresh_gateway_file(const char *argv0, const char *host) {
    const char *slash = strrchr(argv0, '/');
    char path[192], tmp_path[208];
    FILE *file;
    if (!slash) return;
    if (snprintf(path, sizeof path, "%.*s/gateway-ip.txt",
                (int)(slash - argv0), argv0) >= (int)sizeof path) return;
    file=fopen(path,"r");
    if (file) {
        char previous[32];
        int same=fgets(previous,sizeof previous,file)!=0;
        fclose(file);
        if (same) {
            previous[strcspn(previous,"\r\n")]=0;
            if (!strcmp(previous,host)) return;
        }
    }
    if (snprintf(tmp_path, sizeof tmp_path, "%s.tmp%d", path, (int)getpid()) >= (int)sizeof tmp_path) return;
    file = fopen(tmp_path, "w");
    if (!file) return;
    fprintf(file, "%s\n", host);
    if (fclose(file) != 0) { remove(tmp_path); return; }
    if (rename(tmp_path, path) != 0) remove(tmp_path);
}
#endif
/* Discovery proposes a candidate. Persist only after an actual successful
 * diagnostic TCP open; keep the old endpoint for a bounded fallback attempt.
 * Re-discovery receives selected_gateway.selected itself, so gateway_select
 * copies it before resetting the choice. */
static const char *fresh_gateway(const char *argv0, const char *saved, char out[16]) {
    int found=discover_gateway(out);
    gateway_worker_path=argv0;
    gateway_select(&selected_gateway,saved,found ? out : 0);
    return selected_gateway.selected;
}

/* Plain HSFZ only, no MOST fallback: only MCodes' own jobs (scan/clear/
   battery/flap) use this now, keeping these writes off the MOST tunnel. MBoost, MShift and MHDLive
   (status and writes alike) use diag_link_request() instead (see
   diag_link.h), so this and exchange() below would otherwise be unused
   (and fail -Werror) in those three apps' own builds. */
#if defined(DIAG_ONLY)
struct gateway_open_context { unsigned port; };
static int open_selected_address(void* context,const char* address) {
    struct gateway_open_context* settings=(struct gateway_open_context*)context;
    return connect_address(address,settings->port);
}
static void commit_selected_address(void* context,const char* address) {
    (void)context;
    refresh_gateway_file(gateway_worker_path,address);
}
static int connect_gw(const char *host,unsigned port) {
    if (host==selected_gateway.selected) {
        struct gateway_open_context context;
        context.port=port;
        return gateway_open(&selected_gateway,&context,open_selected_address,commit_selected_address);
    }
    return connect_address(host,port);
}

/* The fixed callers below supply the UDS service, target, and response prefix. */
static int exchange(int fd, unsigned ecu, const unsigned char *uds, unsigned uds_size,
                    const unsigned char *prefix, unsigned prefix_size,
                    unsigned char *reply, unsigned reply_size, unsigned timeout_ms,
                    unsigned *negative) {
    /* 8-byte header + up to 8 bytes of UDS payload - MHDLive's own state
       readback (read_mhd_byte() below, 0x23 ReadMemoryByAddress: service +
       format byte + 4-byte address + 2-byte size = 8) is the longest
       request any caller sends; this used to allow only 4, silently
       rejecting that one and leaving its readback permanently unknown. */
    unsigned char request[16] = {0,0,0,0,0,1,0xf4,0};
    unsigned char header[6], body[4096];
    uint64_t deadline;
    if (uds_size > sizeof request - 8) return -1;
    if (stream_failed) return -1;
    deadline = bd_mono_ms() + timeout_ms;
    request[3] = (unsigned char)(uds_size+2);
    request[7] = (unsigned char)ecu;
    memcpy(request+8,uds,uds_size);
    *negative=0;
    if (!transfer(fd,request,8+uds_size,1,deadline)) return -1;
    while (running) {
        uint32_t len;
        unsigned ctrl;
        if (!transfer(fd,header,6,0,deadline)) return -1;
        len=((uint32_t)header[0]<<24)|((uint32_t)header[1]<<16)|((uint32_t)header[2]<<8)|header[3];
        ctrl=((unsigned)header[4]<<8)|header[5];
        if (len>sizeof body) { stream_failed=1; return -1; }
        if (!transfer(fd,body,len,0,deadline)) return -1;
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
#endif

static unsigned number(const char *s, unsigned lo, unsigned hi) {
    char *end; unsigned long n = strtoul(s, &end, 10);
    if (!*s || *end || n < lo || n > hi) { fprintf(stderr, "Invalid number: %s\n", s); exit(2); }
    return (unsigned)n;
}

#if defined(DIAG_ONLY)
/* MCodes app worker (mcodes-qnx): one job per run. Method from the
   MHD capture on this car and the BMW apps studied in
   Reference\Diagnostic_apps\Analysis (BMW_diagnostic_apps_comparison_2026-11-12.md).
   Scan and clear cover the engine (DME 0x12, and 0x13 on a V8/V12) only - see clear_dme(); scan-all reads every module and never clears.
   Output lines, read by the iDrive app (addresses hex, counts decimal):
     M <addr> <faults> <info>          module answered
     X <addr>                          module listed by the gateway but silent
     F <addr> <dtc> <status> <km>      fault memory entry (km -1 = unknown)
     I <addr> <dtc> <status>           info memory entry
     C <faults> <info>                 DME fault / info memory erase confirmed (1) or not (0)
     V <millivolts>                    battery voltage (OBD 01 42), -1 unknown
     P <E|P|-> <OK|NRC xx|NONE xx>     exhaust flap type and result
     E <message>                       problem, for the status line
     T                                  scan/clear stopped early - not every module in list was reached
     N MOST                             this job runs over the MOST tunnel (no OBD gateway)
     DONE
   Every request and reply is also written to /var/opt/hmi/data/ID5/MCodes-<job>.txt
   so the installer's diagnostics pull can bring real replies back for checking. */
static FILE *trace_file;
static unsigned char frame_body[4096];
/* Every one-shot job has an overall ceiling, including discovery, connecting
   and waiting for the lease. Scan/clear get 55 s, battery/flap 12 s, and a
   teardown release gets 20 s so an earlier forcing request can finish.
   Without this, a module that keeps answering "busy, wait" (7F xx 78) can
   stretch a single request past 40 s on its own (diag_request's own pending
   retries below), and scan() has no limit on how many modules it then tries
   - a clean no-fault scan of all 21 fallback modules already takes close to
   50 s with no margin at all. Every wait in this file is clamped to this
   deadline, so the whole job gives up instead of running past it. */
static unsigned printed_codes;
static int truncated_codes;
/* Set when the OBD gateway can't be reached and the job falls back to the MOST tunnel (see main()).
   Only the DME has been confirmed answering through the tunnel; every other module is tried, logged
   in the trace file, and - if silent - skipped for the rest of the run (most_silent), so a pass that
   only reaches the DME doesn't spend the tunnel's 2 s minimum wait on each silent module twice. */
static struct diag_link most_link;
static int use_most;
static unsigned char most_silent[256];

static void trace(const char *dir, unsigned ecu, const unsigned char *b, unsigned n) {
    unsigned i;
    if (!trace_file) return;
    fprintf(trace_file, "%s %02X", dir, ecu);
    for (i = 0; i < n; ++i) fprintf(trace_file, " %02X", b[i]);
    fputs("\n", trace_file);
    fflush(trace_file);
}
static void pause_ms(unsigned ms) {
    struct timespec t;
    t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L;
    if (job_deadline) {
        uint64_t now=bd_mono_ms();
        if (now>=job_deadline) return;
        if (ms>job_deadline-now) ms=(unsigned)(job_deadline-now);
        t.tv_sec=ms/1000; t.tv_nsec=(long)(ms%1000)*1000000L;
    }
    nanosleep(&t, 0);
}
/* HSFZ: 4-byte length, control 0001, tester F4, target, UDS. */
static int diag_send(int fd, unsigned ecu, const unsigned char *uds, unsigned n, uint64_t deadline) {
    unsigned char frame[8 + 32];
    if (n > 32) return 0;
    frame[0] = 0; frame[1] = 0; frame[2] = 0; frame[3] = (unsigned char)(n + 2);
    frame[4] = 0; frame[5] = 1; frame[6] = 0xf4; frame[7] = (unsigned char)ecu;
    memcpy(frame + 8, uds, n);
    trace(">", ecu, uds, n);
    return transfer(fd, frame, 8 + n, 1, deadline);
}
/* Next diagnostic reply addressed to the tester (body[0] = source). Answers the
   gateway's alive check; skips its echo of each request (control 0002).
   Returns the body length, 0 on timeout, -1 if the connection is unusable. */
static int diag_frame(int fd, uint64_t deadline) {
    unsigned char header[6];
    while (running) {
        uint32_t len;
        unsigned ctrl;
        if (!transfer(fd, header, 6, 0, deadline)) return 0;
        len = ((uint32_t)header[0] << 24) | ((uint32_t)header[1] << 16) | ((uint32_t)header[2] << 8) | header[3];
        ctrl = ((unsigned)header[4] << 8) | header[5];
        if (len > sizeof frame_body) { stream_failed=1; return -1; }
        if (!transfer(fd, frame_body, len, 0, deadline)) return 0;
        if (ctrl == 0x12) {
            unsigned char alive[8] = {0, 0, 0, 2, 0, 0x13, 0, 0xf4};
            if (!transfer(fd, alive, 8, 1, deadline)) return -1;
            continue;
        }
        if (ctrl == 1 && len >= 3 && frame_body[1] == 0xf4) return (int)len;
    }
    return 0;
}
/* One request to one module. Returns the positive reply length (copied from its
   service byte), -2 for a negative reply (*nrc), -1 for no answer. "Busy, wait"
   (7F xx 78) extends the wait by 7 s, as BimmerLink does. */
static int matching_reply(const unsigned char *q, unsigned qn, const unsigned char *r, unsigned rn) {
    unsigned prefix=1;
    if (!rn || r[0]!=(unsigned char)(q[0]+0x40)) return 0;
    if (q[0]==0x22) prefix=3;
    else if (q[0]==0x2f) prefix=4;
    else if (q[0]==0x31) prefix=4;
    else if (q[0]==0x19) prefix=qn>1 && q[1]==0x04 ? 5 : 2;
    return qn>=prefix && rn>=prefix && (prefix==1 || !memcmp(q+1,r+1,prefix-1));
}
/* diag_request() over the MOST tunnel: same return values, same reply rules (the prefix below is
   what matching_reply() checks), same trace lines. The tunnel waits at least 2 s and handles
   "busy, wait" itself (5 s cap); replies over 512 bytes (about 127 codes from one module) are
   dropped by the tunnel and show up here as no answer. */
static int most_diag_request(unsigned ecu, const unsigned char *uds, unsigned n,
                             unsigned char *reply, unsigned size, unsigned timeout_ms, unsigned *nrc) {
    unsigned char prefix[5];
    unsigned p=1, i;
    uint64_t now=bd_mono_ms();
    int r;
    *nrc=0;
    if (!running || ecu>0xff || most_silent[ecu]) return -1;
    if (job_deadline) {
        if (now>=job_deadline) return -1;
        if (timeout_ms>job_deadline-now) timeout_ms=(unsigned)(job_deadline-now);
    }
    if (uds[0]==0x22) p=3;
    else if (uds[0]==0x2f || uds[0]==0x31) p=4;
    else if (uds[0]==0x19) p=n>1 && uds[1]==0x04 ? 5 : 2;
    if (p>n) p=n;
    prefix[0]=(unsigned char)(uds[0]+0x40);
    for (i=1;i<p;++i) prefix[i]=uds[i];
    trace(">", ecu, uds, n);
    diag_link_tick(&most_link);   /* re-arms the 60 s SIGALRM bound: a DSI send has no timeout */
    r=diag_link_request(&most_link,ecu,uds,n,prefix,p,reply,size,timeout_ms,nrc);
    if (r>=0) { trace("<", ecu, reply, (unsigned)r); return r; }
    if (r==-2) {
        unsigned char negative[3]={0x7f,uds[0],(unsigned char)*nrc};
        trace("<", ecu, negative, 3);
        return -2;
    }
    if (trace_file) {
        fprintf(trace_file,"# %02X: no answer over MOST (%s)\n",ecu,
                r==-1 ? "link lost" : "timeout, tunnel refused, or reply over 512 bytes");
        fflush(trace_file);
    }
    /* The DME is never written off: flap() retries it with the other flap type after a miss. */
    if (r==-3 && ecu!=0x12) most_silent[ecu]=1;
    return -1;
}
static int diag_request(int *fd, unsigned ecu, const unsigned char *uds, unsigned n,
                        unsigned char *reply, unsigned size, unsigned timeout_ms, unsigned *nrc) {
    uint64_t deadline = bd_mono_ms() + timeout_ms;
    int len, pending = 0;
    if (use_most) return most_diag_request(ecu, uds, n, reply, size, timeout_ms, nrc);
    if (job_deadline && deadline > job_deadline) deadline = job_deadline;
    *nrc = 0;
    if (!usable_connection(fd)) return -1;
    if (!diag_send(*fd, ecu, uds, n, deadline)) return -1;
    while (running) {
        len = diag_frame(*fd, deadline);
        if (len <= 0) return -1;
        if (frame_body[0] != ecu) continue;
        trace("<", ecu, frame_body + 2, (unsigned)len - 2);
        if (len >= 5 && frame_body[2] == 0x7f && frame_body[3] == uds[0]) {
            if (frame_body[4] == 0x78 && pending++ < 6) {
                deadline = bd_mono_ms() + 7000;
                if (job_deadline && deadline > job_deadline) deadline = job_deadline;
                continue;
            }
            *nrc = frame_body[4];
            return -2;
        }
        if (frame_body[2] != (unsigned char)(uds[0] + 0x40)) continue;
        if (!matching_reply(uds,n,frame_body+2,(unsigned)len-2)) continue;
        if ((unsigned)len-2>size) return -3;
        memcpy(reply, frame_body + 2, (size_t)len - 2);
        return len - 2;
    }
    return -1;
}
/* Fault memory (19 02 0C: pending or confirmed, as every BMW app reads it) and, with want_info, the
   info memory (22 20 00, trace only) of one module. Returns the fault count, or -1 if the module did not answer. */
static int read_module(int *fd, unsigned addr, unsigned timeout_ms, int want_info) {
    const unsigned char faults_req[]={0x19,0x02,0x0c}, info_req[]={0x22,0x20,0x00};
    unsigned char reply[4094]; unsigned nrc; int n,i,faults=0;
    n=diag_request(fd,addr,faults_req,sizeof faults_req,reply,sizeof reply,timeout_ms,&nrc);
    if (n<3 || reply[1]!=0x02 || (n-3)%4) {
        printf("X %02X\n",addr);
        return -1;
    }
    for (i=3;i+4<=n;i+=4) {
        if (!(reply[i+3] & reply[2] & 0x0c)) continue;
        ++faults;
        if (printed_codes++<160)
            printf("F %02X %02X%02X%02X %02X -1\n",addr,reply[i],reply[i+1],reply[i+2],reply[i+3]);
        else truncated_codes=1;
    }
    // 22 20 00 is manufacturer-specific. Its record layout has not been
    // validated against this car's raw replies; preserve it in the trace,
    // rather than guessing four-byte records and reporting them as codes.
    if (want_info) diag_request(fd,addr,info_req,sizeof info_req,reply,sizeof reply,timeout_ms,&nrc);
    // -1 means info memory is unverified, independently of valid fault data.
    printf("M %02X %d -1\n",addr,faults);
    return faults;
}

/* Every module the gateway says is in this car (22 3F 07 to 0x10: 62 3F 07, a 16-bit count, then one address each),
   engine first. Returns the count; *from_gateway=0 when there is no usable list and the usual F/G-series addresses
   (BMW app tables and issue 34's F90 scan) stand in. */
static int module_list(int *fd, unsigned char *list, int size, int *from_gateway) {
    static const unsigned char usual[]={
        0x13,0x10,0x18,0x29,0x40,0x60,0x63,0x01,0x30,0x72,0x78,0x5e,0x1c,0x56,0x61,0x67,0x20,0x21,0x2a,0x35,0x37,0x3f,
        0x64,0x39,0x38,0x19,0x0d,0x0f,0x06,0x08,0x22,0x28,0x2c,0x43,0x44,0x50,0x53,0x59,0x5d,0x6d,0x6e,0x76};
    static const unsigned char list_req[]={0x22,0x3f,0x07};
    static unsigned char reply[4094];
    const unsigned char *from=usual;
    unsigned nrc;
    int i, j, count=1, n=diag_request(fd,0x10,list_req,sizeof list_req,reply,sizeof reply,2500,&nrc), m=(int)sizeof usual;
    *from_gateway = n>5 && reply[3]*256+reply[4]==n-5;
    if (*from_gateway) { from=reply+5; m=n-5; }
    list[0]=0x12;
    for (i=0;i<m && count<size;++i) {
        if (!from[i] || from[i]>=0xdf) continue;   /* DF/EF broadcast, F1-F5 testers: never asked */
        for (j=0;j<count && list[j]!=from[i];++j) {}
        if (j==count) list[count++]=from[i];
    }
    return count;
}
/* Issue 34: each module's fault memory, read only (19 02 0C); nothing is cleared. Unlike engine_job(), a silent module
   does not make the pass incomplete - it has its own X line. Returns 1 if every module was asked. */
static int scan_all(int *fd) {
    unsigned char list[64];
    int i, answered=0, from_gateway, count=module_list(fd,list,(int)sizeof list,&from_gateway);
    for (i=0;i<count && running;++i) {
        if (job_deadline && bd_mono_ms()>=job_deadline) break;
        if (read_module(fd,list[i],from_gateway ? 2500 : 1000,0)>=0) ++answered;
        fflush(stdout);
    }
    printf("R %d %d %d\n",count,answered,from_gateway);
    return running && i==count;
}

/* Engine only (DME 0x12, and 0x13 on a V8/V12 with two) - the owner's choice (2026-11-18):
   other modules' stored entries have no descriptions here and read as noise. So clearing erases the
   DME's fault memory (14 FF FF FF) and info memory (31 01 0F 06) only - sent to the DME itself, never
   to every module at once - and engine_job() then reads it again. Returns 1 if the clear was accepted. */
/* Clear, reworked (2026-11-20):
   - 15 s per clear (was 4 s: a DME that took longer could be reported as failed after it had cleared);
   - NRC 21 (busy) is retried once after 350 ms; a request with no answer is NEVER sent again, because it may
     have been carried out;
   - NRC 22 / 31 / 7E / 7F: the DME is put in its extended session (10 03), the clear sent there once, the codes
     read back in that same session, then the default session (10 01) restored;
   - still NRC 22: the standard OBD clear (04) once, in the default session;
   - a refusal is reported as an "E" line (shown in the page header) and the codes are still read back. */
static int clear_dme(int *fd, unsigned ecu, int *extended) {
    enum { CLEAR_MS = 15000 };
    const unsigned char erase[] = {0x14, 0xff, 0xff, 0xff}, erase_info[] = {0x31, 0x01, 0x0f, 0x06};
    const unsigned char extended_req[] = {0x10, 0x03}, default_req[] = {0x10, 0x01};
    unsigned char reply[16];
    unsigned nrc = 0;
    int n, ok, info = 0;
    n = diag_request(fd, ecu, erase, sizeof erase, reply, sizeof reply, CLEAR_MS, &nrc);
    if (n == -2 && nrc == 0x21 && running) {
        pause_ms(350);
        n = diag_request(fd, ecu, erase, sizeof erase, reply, sizeof reply, CLEAR_MS, &nrc);
    }
    if (n == -2 && (nrc == 0x22 || nrc == 0x31 || nrc == 0x7e || nrc == 0x7f) && running) {
        const unsigned first = nrc;
        unsigned session_nrc = 0;
        if (diag_request(fd, ecu, extended_req, sizeof extended_req, reply, sizeof reply, 2000, &session_nrc) >= 2) {
            *extended = 1;
            n = diag_request(fd, ecu, erase, sizeof erase, reply, sizeof reply, CLEAR_MS, &nrc);
        } else {
            nrc = first;
        }
    }
    /* Issue 9: several DMEs (the owner's B58 too) refuse 14 with NRC 22 through the head unit in both sessions. The
       standard OBD clear (04) goes through another path in the DME; unproven on a car, and the read-back below
       shows whether it worked. */
    if (n == -2 && nrc == 0x22 && running) {
        const unsigned char obd_clear[] = {0x04};
        unsigned obd_nrc = 0;
        if (*extended) {
            (void)diag_request(fd, ecu, default_req, sizeof default_req, reply, sizeof reply, 2000, &obd_nrc);
            *extended = 0;
        }
        if (diag_request(fd, ecu, obd_clear, sizeof obd_clear, reply, sizeof reply, CLEAR_MS, &obd_nrc) >= 0) n = 1;
    }
    ok = n >= 0;
    if (!ok) {
        if (ecu != 0x12 && n == -2)
            error_line(N_("Clear refused by the second DME (NRC %02X)."), nrc);
        else if (ecu != 0x12)
            error_line(N_("Clear of the second DME not confirmed (no answer)."));
        else if (n == -2 && (nrc == 0x22 || nrc == 0x83 || nrc == 0x88))
            /* Issue 9: a DME that answers reads but refuses clears is often not at full ignition (radio
               only); over MOST some DMEs may refuse a clear through the head unit, so suggest a cable. */
            error_line(use_most ? N_("Clear refused (NRC %02X). Ignition fully on, or try a cable.")
                                : N_("Clear refused (NRC %02X). Ignition fully on, engine off, in P."), nrc);
        else if (n == -2 && nrc == 0x33)
            error_line(N_("Clear refused (NRC 33): the DME wants authorised diagnostics."));
        else if (n == -2)
            error_line(N_("Clear refused by the DME (NRC %02X)."), nrc);
        else
            error_line(N_("Clear not confirmed (no answer). Codes read again below; check them before clearing again."));
    } else if (running) {
        info = diag_request(fd, ecu, erase_info, sizeof erase_info, reply, sizeof reply, CLEAR_MS, &nrc) >= 0;
    }
    printf("C %d %d\n", ok, info);
    return ok;
}

/* A V8/V12 has a second DME at 0x13 (issue 40). Asked every time with a tester present, which changes nothing: an
   answer is remembered for the flap too, and one seen before that is silent now is still read, so it counts as
   missing and not as clean. */
static const char flap_dme2_file[]=ID6_DATA_ROOT "/MCodes-flap-dme2";
static int dme2_there(int *fd) {
    const unsigned char present[] = {0x3e, 0x00};
    unsigned char reply[16];
    unsigned nrc;
    if (diag_request(fd, 0x13, present, sizeof present, reply, sizeof reply, 1000, &nrc) != -1) {
        (void)save_state(flap_dme2_file, 1);
        return 1;
    }
    return state_digit(flap_dme2_file) == 1;
}

/* Scan or clear + read back. Returns 0 if something was refused, or an engine computer could not be read - the
   caller must not treat that as a clean result. */
static int engine_job(int *fd, int clear) {
    static const unsigned char dmes[] = {0x12, 0x13}, default_req[] = {0x10, 0x01};
    unsigned char reply[16];
    unsigned nrc;
    int i, count = 0, answered = 0, ok = 1;
    for (i = 0; i < 2 && running; ++i) {
        int extended = 0;
        if (i && (!answered || !dme2_there(fd))) break;
        ++count;
        if (clear) {
            ok &= clear_dme(fd, dmes[i], &extended);
            pause_ms(500);
        }
        if (read_module(fd, dmes[i], 2500, 1) >= 0) ++answered;   /* in the extended session when the clear needed it */
        if (extended) (void)diag_request(fd, dmes[i], default_req, sizeof default_req, reply, sizeof reply, 2000, &nrc);
        fflush(stdout);
    }
    printf("R %d %d 1\n", count, answered);
    return ok && running && answered == count && !truncated_codes;
}

/* Battery voltage from the standard OBD reading; the BMW service and battery
   readings are only logged for now, until their layout is checked on the car. */
static void battery(int *fd) {
    static const unsigned char service_modules[] = {0x12, 0x29, 0x60, 0x78};
    static const unsigned char dme_reads[][3] = {{0x22, 0x40, 0x22}, {0x22, 0x40, 0x23}, {0x22, 0x58, 0x6a}, {0x22, 0x40, 0xaa}};
    unsigned char volt[] = {0x01, 0x42}, prefix[] = {0x41, 0x42}, service[] = {0x22, 0x10, 0x01}, reply[512];
    unsigned nrc;
    int n, i;
    n = use_most ? most_diag_request(0x12, volt, sizeof volt, reply, sizeof reply, 1500, &nrc)
                 : exchange(*fd, 0x12, volt, sizeof volt, prefix, sizeof prefix, reply, sizeof reply, 1500, &nrc);
    printf("V %d\n", n == 4 ? reply[2] * 256 + reply[3] : -1);
    for (i = 0; i < (int)sizeof service_modules; ++i)
        diag_request(fd, service_modules[i], service, sizeof service, reply, sizeof reply, 2500, &nrc);
    for (i = 0; i < (int)(sizeof dme_reads / sizeof dme_reads[0]); ++i)
        diag_request(fd, 0x12, dme_reads[i], 3, reply, sizeof reply, 2000, &nrc);
}

/* Exhaust flap through BMW's own output control on the DME (2F, as BimmerLink
   does it), so it works without MHD. 2F <id> 00 hands control back to the DME
   and also tells the flap type: 60FD = electric, 611E = regulated electric,
   60C1 = vacuum. mode 0 = car controls it, 1 = hold open, 2 = hold closed.

   Electric flap formats, one per DME family, from BMW's own description files
   (open = 10 % duty, closed = 90 %):
     1  2F 60 FD 03 HH LL      duty % x 100     MEVD17.2.3 B38/B48/B58, DME 8.
                                                PROVEN on the owner's B58 (03E8 open, 2328 closed).
     2  2F 60 FD 03 HH LL TT   duty % x 655.36, TT = hold time in s / 2 (FF = 510 s)
                                                MEVD17.2.x: N20, N55, N63TU, S63TU. The DME
                                                answers format 1 with NRC 13 (wrong length).
     3  2F 61 1E 03 HH LL      set-point % x 81.92   DME 8 regulated flap (G-series S58 reports:
                                                60FD refused with NRC 22).
     4  2F 60 FD 03 HH LL 0A FF   as format 2 with one byte more: the S55, which answers 1 and 2 with
                                                NRC 13. ISTA's own request, heard working on an F87
                                                (iDriveDeck PR 182).
   Formats 2 to 4 are unproven with our apps. The format that worked is kept in
   flap_variant_file, so a re-send skips the probe and a release hands back
   the right identifier. */
static const char flap_variant_file[]=ID6_DATA_ROOT "/MCodes-flap-variant";

/* V8/V12 cars have a second DME at 0x13 with the other bank's flap (GitHub issue 40, G11 750i: only one side
   moved). It gets the same command after the first DME answers; the result is the first DME's. Whether there is
   one is asked once (400 ms) and saved: 1 there, 2 not, so single-DME cars wait only on the first probe. */
static int flap_send(int *fd, unsigned char hi, unsigned char lo, const unsigned char *data, unsigned size, unsigned *nrc) {
    unsigned char request[8]={0x2f,hi,lo}, reply[16];
    unsigned dme2, nrc2;
    int n, m;
    memcpy(request+3,data,size);
    n = diag_request(fd,0x12,request,3+size,reply,sizeof reply,2000,nrc);
    dme2 = state_digit(flap_dme2_file);
    if ((n >= 3 || n == -2) && dme2 != 2 && running) {
        m = diag_request(fd,0x13,request,3+size,reply,sizeof reply,dme2 == 1 ? 2000u : 400u,&nrc2);
        if (dme2 != 1) (void)save_state(flap_dme2_file, m == -1 ? 2u : 1u);
    }
    return n;
}
static int flap_release(int *fd, unsigned char hi, unsigned char lo, unsigned *nrc) {
    static const unsigned char end[]={0x00};
    return flap_send(fd,hi,lo,end,1,nrc);
}
/* -4: the format could not be saved, so nothing was sent. */
static int flap_force(int *fd, unsigned variant, unsigned mode, unsigned *nrc) {
    static const unsigned char data[5][2][5]={
        {{0}},
        {{0x03,0x03,0xe8},      {0x03,0x23,0x28}},
        {{0x03,0x19,0x99,0xff}, {0x03,0xe6,0x66,0xff}},
        {{0x03,0x03,0x33},      {0x03,0x1c,0xcd}},
        {{0x03,0x19,0x99,0x0a,0xff}, {0x03,0xe6,0x66,0x0a,0xff}}};
    static const unsigned char size[5]={0,3,4,3,5};
    if (!save_state(flap_variant_file,variant)) return -4;
    return flap_send(fd,variant==3 ? 0x61 : 0x60,variant==3 ? 0x1e : 0xfd,data[variant][mode-1],size[variant],nrc);
}
static void flap_result(char type, int n, unsigned nrc) {
    if (n == -4) error_line(N_("Could not save flap ownership"));
    else if (n >= 3) printf("P %c OK\n", type);
    else if (n == -2) printf("P %c NRC %02X\n", type, nrc);
    else printf("P %c NONE 00\n", type);
}
static void flap(int *fd, unsigned mode) {
    unsigned char vacuum[5] = {0x03, 0xff, 0x00, 0xfe, 0xff};
    unsigned nrc = 0, other, refused;
    unsigned variant = state_digit(flap_variant_file), owner = state_digit(flap_state_file);
    int n, regulated = 0;
    char type = 'E';
    if (mode && state_digit(mhd_exhaust_file)>1) { error_line(N_("MHDLive is forcing the exhaust")); return; }
    if (mode == 0) {
        /* Hand back what was forced. NRC 31 = the DME has no regulated flap, so it was not forced there. */
        n = -1;
        if (variant == 3) n = flap_release(fd, 0x61, 0x1e, &nrc);
        if (variant != 3 || (n == -2 && nrc == 0x31)) {
            n = flap_release(fd, 0x60, 0xfd, &nrc);
            if (n >= 3 && variant == 9) (void)flap_release(fd, 0x61, 0x1e, &other);   /* format unknown: both */
            if (n < 3) n = flap_release(fd, 0x61, 0x1e, &nrc);
            if (n < 3) { type = 'P'; n = flap_release(fd, 0x60, 0xc1, &nrc); }
            if (n < 3) { printf("P - NONE %02X\n", nrc); return; }
        }
        if (n < 3) { flap_result(type, n, nrc); return; }
        if (save_state(flap_state_file,0) && save_state(flap_variant_file,0)) printf("P %c OK\n", type);
        else error_line(N_("Released; could not save flap ownership"));
        return;
    }
    if (!running) return;
    /* Already ours (re-sent every 15 s, or open <-> closed): the format is known, so no probe, which would
       briefly hand the flap back. */
    if ((owner == 1 || owner == 2) && variant >= 1 && variant <= 4) {
        if (!save_state(flap_state_file,mode)) { error_line(N_("Could not save flap ownership")); return; }
        flap_result('E', flap_force(fd, variant, mode, &nrc), nrc);
        return;
    }
    n = flap_release(fd, 0x60, 0xfd, &nrc);
    if (n < 3) { n = flap_release(fd, 0x61, 0x1e, &nrc); regulated = n >= 3; }
    if (n < 3) { type = 'P'; n = flap_release(fd, 0x60, 0xc1, &nrc); }
    if (n < 3) { printf("P - NONE %02X\n", nrc); return; }
    if (!running) return;
    if (!save_state(flap_state_file,mode)) { error_line(N_("Could not save flap ownership")); return; }
    if (type == 'P') {
        /* Vacuum flap: unchanged, never tested on a car. */
        if (!save_state(flap_variant_file,0)) { error_line(N_("Could not save flap ownership")); return; }
        vacuum[2] = (unsigned char)(mode == 1 ? 0 : 1);
        n = flap_send(fd, 0x60, 0xc1, vacuum, sizeof vacuum, &nrc);
    } else if (regulated) {
        n = flap_force(fd, 3, mode, &nrc);
    } else {
        n = flap_force(fd, 1, mode, &nrc);
        if (n == -2 && nrc == 0x13 && running) n = flap_force(fd, 2, mode, &nrc);
        if (n == -2 && nrc == 0x13 && running) n = flap_force(fd, 4, mode, &nrc);
        if (n == -2 && (nrc == 0x22 || nrc == 0x31) && running) {
            refused = nrc;
            n = flap_force(fd, 3, mode, &nrc);
            if (n == -2 && nrc == 0x31) nrc = refused;   /* no regulated flap either: report the 60FD refusal */
        }
    }
    /* A definite refusal forced nothing: not "ours", so no 15 s re-send and BM3 is not blocked (full review S4).
       A timeout keeps the mode: the force may have taken. */
    if (n == -2 && !save_state(flap_state_file,0)) { error_line(N_("Could not save flap ownership")); return; }
    flap_result(type, n, nrc);
}

/* The steering-wheel button (docs/superpowers/specs/2026-12-16-wheel-button-flap-design.md): listening only, no
   gateway. --wheel-probe: 40 s of every non-05.00 MOST message (Save Diagnostics). --wheel-learn: 20 s, prints
   "LEARNED <key>" for the first held button, else "NOTHING". --wheel <key>: until stopped (or the app is gone),
   "HOLD" for each hold of 1.5 s; the app moves the flap. */
struct wheel_run { int mode, learned; pid_t parent; struct wheel_learn learn; struct wheel_watch watch; };
static void on_wheel(uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n, uint64_t ms,
                     void *u) {
    struct wheel_run *r = u;
    struct wheel_key k;
    char text[64];
    if (!p) {   /* the listener's 100 ms tick */
        if (r->mode == 2 && wheel_watch_poll(&r->watch, ms)) { puts("HOLD"); fflush(stdout); }
        if (r->parent && getppid() != r->parent) wheel_stop = 1;
    } else if (r->mode == 1 && !r->learned && wheel_learn_msg(&r->learn, fb, inst, fkt, op, p, n, ms, &k) &&
               wheel_key_format(&k, text, sizeof text)) {
        printf("LEARNED %s\n", text);
        fflush(stdout);
        r->learned = 1;
        wheel_stop = 1;
    } else if (r->mode == 2 && wheel_watch_msg(&r->watch, fb, inst, fkt, op, p, n, ms)) {
        puts("HOLD");
        fflush(stdout);
    }
}
static int wheel_main(int argc, char **argv) {
    static struct wheel_run r;
    struct wheel_key k;
    int rc;
    memset(&r, 0, sizeof r);
    if (argc == 2 && !strcmp(argv[1], "--wheel-probe")) r.mode = 0;
    else if (argc == 2 && !strcmp(argv[1], "--wheel-learn")) { r.mode = 1; wheel_learn_init(&r.learn); }
    else if (argc == 3 && !strcmp(argv[1], "--wheel") && wheel_key_parse(argv[2], &k)) {
        r.mode = 2;
        wheel_watch_init(&r.watch, &k);
        r.parent = getppid();
    } else return 2;
    signal(SIGINT, stop); signal(SIGTERM, stop); signal(SIGPIPE, SIG_IGN);
    if (r.mode == 0) puts("WHEEL Steering-wheel buttons on MOST: every message but Vehicle 05.00 for 40 s (listen only)");
    rc = wheel_listen(r.mode == 0 ? 40u : r.mode == 1 ? 20u : 0u, on_wheel, &r, r.mode == 0, &wheel_stop);
    if (r.mode == 1 && !r.learned) puts("NOTHING");
    return rc == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc==2 && !strcmp(argv[1],"--hmi-trace")) return hmi_trace_sink();
    if (argc>=2 && !strncmp(argv[1],"--wheel",7)) return wheel_main(argc,argv);
    const char *host = 0, *job = 0;
    char path[96], fresh[16];
    unsigned port = 6801, flap_mode = 0;
    int engine_too = 0;
    int i, lock = -1, fd, tries, release_only=0, most_first=0;
    struct diag_link_cfg cfg;
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--host") && i + 1 < argc && !host) host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = number(argv[++i], 1, 65535);
        else if (!job && (!strcmp(argv[i], "--scan") || !strcmp(argv[i], "--scan-all") || !strcmp(argv[i], "--clear") || !strcmp(argv[i], "--battery"))) job = argv[i] + 2;
        else if (!job && !strcmp(argv[i], "--release")) { job="flap"; release_only=1; }
        else if (!job && !strcmp(argv[i], "--flap") && i + 1 < argc) { job = "flap"; flap_mode = number(argv[++i], 0, 2); }
        else if (!strcmp(argv[i], "--engine")) engine_too = 1;
        else return 2;
    }
    if (!host || !job) return 2;
    signal(SIGINT, stop); signal(SIGTERM, stop); signal(SIGPIPE, SIG_IGN);
    job_deadline=bd_mono_ms()+(!strcmp(job,"scan") || !strcmp(job,"clear") ? 55000u : !strcmp(job,"scan-all") ? 120000u : release_only ? 20000u : 12000u);
    snprintf(path, sizeof path, "/var/opt/hmi/data/ID5/MCodes-%s.txt", job);
    { char previous[112];
      snprintf(previous,sizeof previous,"%s.previous",path);
      rename(path,previous);
    }
    trace_file = fopen(path, "w");
    if (trace_file) { fprintf(trace_file,"# saved gateway: %s\n",*host ? host : "missing/invalid"); fflush(trace_file); }
    host = fresh_gateway(argv[0], host, fresh);
    if (trace_file) { fprintf(trace_file,"# selected gateway: %s:%u\n",*host ? host : "unavailable",port); fflush(trace_file); }
    connection_host=host; connection_port=port;
    memset(&cfg,0,sizeof cfg);
    cfg.transport=DIAG_MOST; cfg.kind=DIAG_ONESHOT; cfg.dsi_name="mcodes"; cfg.any_ecu=1;
    /* Issue 87: the forced flap is sent again every 15 s. With no OBD gateway, five connect tries and the tunnel's
       start all happened while holding the lease (about 5 s), and every gauge lost its readings each time. When
       the gauges have already found there is no gateway, the tunnel is opened first and the lease is held only
       for the request itself. Scans keep the old order: over OBD they reach every module. */
    if (!strcmp(job,"flap") && diag_link_hsfz_unreachable()) {
        diag_link_init(&most_link,&cfg);
        most_first=diag_link_up(&most_link);
        if (!most_first) diag_link_close(&most_link);
    }
    /* The gauge workers give the connection up when someone waits for it. */
    for (tries=0; running && (release_only ? bd_mono_ms()<job_deadline : tries<10) && (lock=reserve_gateway())<0 && errno==EADDRINUSE; ++tries) pause_ms(300);
    if (lock < 0) {
        if (trace_file) { fputs("# diagnostic lease unavailable\n",trace_file); fclose(trace_file); }
        if (most_first) diag_link_close(&most_link);
        error_line(N_("Diagnostics busy. Try again.")); puts("DONE"); return 0;
    }
    /* The gateway can take a few seconds to come up after the car wakes
       with nothing in the OBD port (observed on the car; see the ENET
       gateway link notes). The continuous gauge/map workers ride this out
       for free by retrying every tick; a one-shot job like this has no
       later tick to fall back on, so it gets a few short tries of its own
       before giving up. Bounded by job_deadline like every other wait here,
       so scan/clear still keep their own budget for the actual job. */
    fd = most_first ? -1 : connect_gw(host, port);
    for (i = 0; !most_first && fd < 0 && running && i < 4 && bd_mono_ms() < job_deadline; ++i) {
        pause_ms(500);
        fd = connect_gw(host, port);
    }
    if (fd < 0) {
        /* No OBD/ENET gateway: try the head unit's own MOST tunnel instead. The same requests go
           through it (diag_request() switches on use_most); this process already holds the lease,
           so a one-shot link takes none of its own. any_ecu: every module is asked, so the trace
           shows which ones answer over MOST - only the DME is known to. */
        if (trace_file) {
            if (most_first) fputs("# no gateway seen by the gauges: MOST tunnel first\n",trace_file);
            else fprintf(trace_file,"# gateway connection failed (errno %d); trying the MOST tunnel\n",errno);
            fflush(trace_file);
        }
        if (!most_first) diag_link_init(&most_link,&cfg);
        if (!running || bd_mono_ms()>=job_deadline || (!most_first && !diag_link_up(&most_link))) {
            if (trace_file) { fputs("# MOST tunnel unavailable too\n",trace_file); fclose(trace_file); }
            diag_link_close(&most_link);
            error_line(N_("Car not reachable over OBD or MOST. Ignition on?"));
            puts("DONE");
            close(lock);
            return 0;
        }
        use_most=1;
        /* Every request to a silent module costs the tunnel's 2 s minimum, so a 21-module pass alone
           can take ~45 s; scan/clear get 90 s from here instead of 55 s from the start. The app
           itself has no timeout; it only stops the worker when its page closes. */
        job_deadline=bd_mono_ms()+(!strcmp(job,"scan") || !strcmp(job,"clear") ? 90000u : !strcmp(job,"scan-all") ? 150000u :
                                   release_only || !strcmp(job,"battery") ? 20000u : 12000u);
        diag_link_event(&most_link,"MCodes %s job over the MOST tunnel",release_only ? "release" : job);
        /* "N MOST": the app notes "via MOST" on the Fault Codes page; older app builds ignore the line. */
        puts("N MOST");
        fflush(stdout);
        if (trace_file) { fputs("# transport: MOST tunnel (DME confirmed; other modules unverified)\n",trace_file); fflush(trace_file); }
    } else if (trace_file) { fprintf(trace_file,"# connected gateway: %s:%u\n",host,port); fflush(trace_file); }
    if (!strcmp(job, "battery")) battery(&fd);
    else if (!strcmp(job, "flap")) {
        flap(&fd, flap_mode);
        if (engine_too && running) {   /* "Y 1": the engine turns, for a car whose iDrive gives no engine speed */
            static const unsigned char rpm[] = {0x01, 0x0c};
            unsigned char reply[16];
            unsigned nrc;
            if (diag_request(&fd, 0x12, rpm, 2, reply, sizeof reply, 1000, &nrc) == 4)
                printf("Y %d\n", (reply[2] | reply[3]) != 0);
        }
    }
    else if (!strcmp(job, "scan-all")) { if (!scan_all(&fd)) puts("T"); }
    else {
        /* T marks a scan/clear that did not finish. Without it the app could not tell "came back clean" from
           "we gave up partway". */
        if (!engine_job(&fd, !strcmp(job, "clear")))
            puts("T");
    }
    if (!running && !strcmp(job,"flap") && flap_mode) {
        /* diag_running too: stop() cleared it, and the MOST path refuses requests without it. */
        running=1; diag_running=1; stream_failed=1; job_deadline=bd_mono_ms()+5000;
        flap(&fd,0);
    }
    if (truncated_codes) puts("T");
    puts("DONE");
    if (trace_file) fclose(trace_file);
    if (fd >= 0) close(fd);
    if (use_most) diag_link_close(&most_link);
    close(lock);
    return 0;
}
#elif defined(ENGINE_CODES_ONLY)
static void fault_codes(int fd, int clear) {
    /* Fault, pending, confirmed, failed since clear, or warning requested.
     * Bits 0x10 and 0x40 only report incomplete tests. */
    enum { fault_status = 0xaf };
    const unsigned char read_request[]={0x19,0x02,fault_status}, read_reply[]={0x59,0x02};
    const unsigned char clear_request[]={0x14,0xff,0xff,0xff}, clear_reply[]={0x54};
    unsigned char reply[4094];
    unsigned negative;
    unsigned supported_fault_status;
    int n, i, count=0, shown=0;
    if (fd<0) { puts("Diagnostic gateway unavailable"); return; }
    if (clear) {
        n=exchange(fd,0x12,clear_request,4,clear_reply,1,reply,sizeof reply,1800,&negative);
        if (n!=1) {
            if (n==-2) printf("Clear rejected (NRC %02X)\n",negative);
            else puts("Clear result unknown: read codes again");
            return;
        }
    }
    n=exchange(fd,0x12,read_request,3,read_reply,2,reply,sizeof reply,1800,&negative);
    if (n==-2) { printf("Read rejected (NRC %02X)\n",negative); return; }
    if (n<3 || (n-3)%4!=0) { puts(clear ? "Clear acknowledged; recheck unavailable" : "No valid code response"); return; }
    supported_fault_status=reply[2] & fault_status;
    for (i=3;i<n;i+=4)
        if (reply[i+3] & supported_fault_status) ++count;
    printf("Engine: %d %s%s\n",count,
           count==1 ? "code" : "codes",clear ? " after clear" : "");
    for (i=3;i<n && shown<128;i+=4) {
        if (!(reply[i+3] & supported_fault_status)) continue;
        printf("%02X%02X%02X  status %02X\n",reply[i],reply[i+1],reply[i+2],reply[i+3]);
        ++shown;
    }
    if (count>128) puts("More codes returned; first 128 shown");
}

int main(int argc, char **argv) {
    if (argc==2 && !strcmp(argv[1],"--hmi-trace")) return hmi_trace_sink();
    const char *host=0;
    unsigned port=6801;
    int mode=0, lock, gw, i;
    for (i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--host") && i+1<argc && !host) host=argv[++i];
        else if (!strcmp(argv[i],"--port") && i+1<argc) port=number(argv[++i],1,65535);
        else if (!strcmp(argv[i],"--codes") && !mode) mode=1;
        else if (!strcmp(argv[i],"--clear") && !mode) mode=2;
        else break;
    }
    if (i!=argc || !host || !mode) {
        fprintf(stderr,"Usage: %s --host IPv4 [--port 6801] (--codes | --clear)\n",argv[0]);
        return 2;
    }
    signal(SIGINT,stop); signal(SIGTERM,stop); signal(SIGPIPE,SIG_IGN);
    lock=reserve_gateway();
    if (lock<0) {
        puts(errno==EADDRINUSE ? "Diagnostics busy. Wait a moment and try again."
                               : "Could not reserve the diagnostics connection");
        return 0;
    }
    gw=connect_gw(host,port);
    fault_codes(gw,mode==2);
    if (gw>=0) close(gw);
    close(lock);
    return 0;
}
#elif defined(MHDLIVE_ONLY)
/* MHD+ live state, as captured from the MHD app on this car (NBTevo DME 8.6.1,
   MHD marker "MHD2"; MHD_Captures). Reads use UDS 0x23 ReadMemoryByAddress
   (read-only): 0x4004ED48 = active map slot (0..3), 0x4004EDB6 = exhaust mode
   (0 OEM, 1 force open, 2 force closed), 0x4004ED92 = Max Cooling (0 off, 1 on).
   These addresses belong to MHD's code on this flash and could move after an
   MHD update, so out-of-range values are reported as unknown, never guessed.
   Commands use 0x2F and are echoed by the DME: 2F 01 <map-1> switches map,
   2F 02 <mode> sets the exhaust, 2F 03 <0|1> sets Max Cooling. */
/* HSFZ, falling back to MOST (see diag_link.h): used by --status and now
   also by the --map/--exhaust/--cooling writes below. Other MHD apps
   take exactly the same approach - map/flap/cooling all go
   through diag_link_up()/diag_link_request(), no read/write split. 2F writes are untested over MOST, which
   is a real caveat (the car's own field test found the exhaust flap still
   fails over MOST while map/cooling work), not a reason to keep this
   worker off the tunnel entirely. */
static int read_mhd_byte_link(struct diag_link *link, unsigned address, unsigned limit) {
    unsigned char request[]={0x23,0x24,(unsigned char)(address>>24),(unsigned char)(address>>16),
                             (unsigned char)(address>>8),(unsigned char)address,0x00,0x01};
    unsigned char prefix[]={0x63}, reply[16];   /* MOST copies up to 16 bytes (full review S7) */
    unsigned negative;
    int attempt, n;
    for (attempt=0;attempt<2;++attempt) {
        if (!diag_link_up(link)) return -1;
        n=diag_link_request(link,0x12,request,sizeof request,prefix,sizeof prefix,reply,
                            sizeof reply,800,&negative);
        if (n==2 && reply[1]<=limit) return reply[1];
        if (n==-1) diag_link_drop(link);
        if (attempt==0) {
            struct timespec pause={0,200000000L};
            nanosleep(&pause,0);
        }
    }
    return -1;
}

static void print_state_link(struct diag_link *link) {
    int map=read_mhd_byte_link(link,0x4004ED48u,3), exhaust=read_mhd_byte_link(link,0x4004EDB6u,2), cooling;
    /* Issue 28 (G30): where the page found this read stale (MHDLive-untrusted, bit 2) it must not replace the choice. */
    FILE *stale=fopen(ID6_DATA_ROOT "/MHDLive-untrusted","r");
    int c=stale ? fgetc(stale) : '0';
    if (stale) fclose(stale);
    if (exhaust>=0 && !(c>='0' && c<='7' && ((c-'0')&2))) save_state(mhd_exhaust_file,(unsigned)exhaust+1);
    cooling=read_mhd_byte_link(link,0x4004ED92u,1);
    printf("STATE %d %d %d\n",map<0 ? 0 : map+1,exhaust<0 ? 0 : exhaust+1,cooling<0 ? 0 : cooling+1);
}

/* Engine speed from OBD mode 01 PID 0C, or -1 if it cannot be read. */
static int engine_rpm_link(struct diag_link *link) {
    unsigned char req[]={0x01,0x0c}, prefix[]={0x41,0x0c}, reply[8];
    unsigned negative;
    int n=diag_link_request(link,0x12,req,sizeof req,prefix,sizeof prefix,reply,sizeof reply,500,&negative);
    if (n!=4) return -1;
    return ((int)reply[2]*256+reply[3])/4;
}

/* MHDLive V2's top-right readings (2026-12-11), standard OBD mode 01 from the DME, read-only: the value of
   <pid> (01 42: 12 V in millivolts; 01 05 coolant / 01 5C oil: A - 40 degrees C), or -999 if it cannot be read. */
static int obd_reading_link(struct diag_link *link, unsigned char pid) {
    unsigned char req[]={0x01,pid}, prefix[]={0x41,pid}, reply[8];
    unsigned negative;
    int n=diag_link_request(link,0x12,req,sizeof req,prefix,sizeof prefix,reply,sizeof reply,500,&negative);
    if (pid==0x42) return n==4 ? (int)reply[2]*256+reply[3] : -999;
    if (pid==0x5C && n==3 && reply[2]==40 && oil_zero_is_empty(link)==1) return -999;
    return n==3 ? (int)reply[2]-40 : -999;
}

int main(int argc, char **argv) {
    if (argc==2 && !strcmp(argv[1],"--hmi-trace")) return hmi_trace_sink();
    static const char *const exhaust_names[]={N_("Exhaust OEM"),N_("Exhaust Force Open"),N_("Exhaust Force Closed")};
    const char *host=0;
    char fresh[16];
    unsigned port=6801, slot=0, mode=0, cool=0, negative;
    int n, i, status=0, have_mode=0, have_cool=0, rpm;
    unsigned char request[3], prefix[3], reply[16];
    struct diag_link link;
    struct diag_link_cfg cfg;
    for (i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--host") && i+1<argc && !host) host=argv[++i];
        else if (!strcmp(argv[i],"--port") && i+1<argc) port=number(argv[++i],1,65535);
        else if (!strcmp(argv[i],"--map") && i+1<argc && !slot) slot=number(argv[++i],1,4);
        else if (!strcmp(argv[i],"--exhaust") && i+1<argc && !have_mode) { mode=number(argv[++i],0,2); have_mode=1; }
        else if (!strcmp(argv[i],"--cooling") && i+1<argc && !have_cool) { cool=number(argv[++i],0,1); have_cool=1; }
        else if (!strcmp(argv[i],"--status")) status=1;
        else return 2;
    }
    if (!host || (!!slot+have_mode+have_cool+status)!=1) return 2;
    signal(SIGINT,stop); signal(SIGTERM,stop); signal(SIGPIPE,SIG_IGN);
    job_deadline=bd_mono_ms()+15000;
    host=fresh_gateway(argv[0],host,fresh);
    /* HSFZ first, MOST once it's unreachable - diag_link_up() tries both
       within this one call, for a one-shot worker (see diag_link.c). Same
       transport for --status and the writes below: other MHD apps
       does not split them either (see the comment above read_mhd_byte_link).
       This also covers the one-shot startup race (the gateway taking a few
       seconds to come up after the car wakes with nothing in the OBD port)
       for free, since a failed HSFZ attempt here falls straight to MOST
       instead of needing its own retry loop. */
    memset(&cfg,0,sizeof cfg);
    cfg.host=host; cfg.port=port; cfg.transport=DIAG_AUTO; cfg.kind=DIAG_ONESHOT;
    cfg.dsi_name="mhdlive";
    diag_link_init(&link,&cfg);
    if (!diag_link_reserve_oneshot(&link)) {
        printf("STATE 0 0 0\n%s\n",tr("Diagnostics busy. Wait a moment and try again."));
        return 0;
    }
    if (!diag_link_up(&link)) {
        printf("STATE 0 0 0\n%s\n",tr("Diagnostic gateway unavailable"));
        diag_link_close(&link);
        return 0;
    }
    if (status) {
        int volt, coolant;
        print_state_link(&link);
        volt=obd_reading_link(&link,0x42);
        coolant=obd_reading_link(&link,0x05);
        printf("LIVE %d %d %d\n",volt,coolant,obd_reading_link(&link,0x5C));
        puts("");
    } else if (have_mode && mode && state_digit(flap_state_file)) {
        printf("STATE 0 0 0\n%s\n",tr("The codes app is holding the flap"));
    } else if (have_cool && cool==1 && ((rpm=engine_rpm_link(&link))<500)) {
        /* MHD only allows Max Cooling on with the engine running (over 500 rpm). */
        print_state_link(&link);
        puts(tr(rpm<0 ? N_("Max Cooling not turned on: engine speed could not be read.") : N_("Max Cooling not turned on: start the engine first.")));
    } else {
        unsigned old_exhaust=state_digit(mhd_exhaust_file);
        if (have_mode && mode && !save_state(mhd_exhaust_file,mode+1)) {
            printf("STATE 0 0 0\n%s\n",tr("Exhaust unchanged: could not save ownership."));
            diag_link_close(&link); return 0;
        }
        request[0]=0x2f; prefix[0]=0x6f;
        request[1]=prefix[1]=(unsigned char)(slot ? 0x01 : have_mode ? 0x02 : 0x03);
        request[2]=prefix[2]=(unsigned char)(slot ? slot-1 : have_mode ? mode : cool);
        n=diag_link_request(&link,0x12,request,sizeof request,prefix,sizeof prefix,reply,sizeof reply,1600,&negative);
        if (n>=3) { /* let MHD apply it before reading back */
            struct timespec pause={0,300000000L};
            nanosleep(&pause,0);
        }
        if (have_mode && n>=3) save_state(mhd_exhaust_file,mode+1);
        else if (have_mode && n==-2 && old_exhaust<=3) save_state(mhd_exhaust_file,old_exhaust);
        print_state_link(&link);
        if (slot) {
            if (n>=3) { fputs("Confirmed: ",stdout); printf(tr("Map %u"),slot); putchar('\n'); }
            else if (n==-2) { printf(tr("Map %u refused by DME (NRC %02X)"),slot,negative); putchar('\n'); }
            else puts(tr("Map result unknown. Check Current Map in MHD."));
        } else if (have_mode) {
            if (n>=3) printf("Confirmed: %s\n",tr(exhaust_names[mode]));
            else if (n==-2) { printf(tr("%s refused by DME (NRC %02X)"),tr(exhaust_names[mode]),negative); putchar('\n'); }
            else puts(tr("Exhaust result unknown."));
        } else {
            if (n>=3) printf("Confirmed: %s\n",cool ? tr("Max Cooling On") : tr("Max Cooling Off"));
            else if (n==-2) { printf(tr("%s refused by DME (NRC %02X)"),cool ? tr("Max Cooling On") : tr("Max Cooling Off"),negative); putchar('\n'); }
            else puts(tr("Max Cooling result unknown."));
        }
    }
    diag_link_close(&link);
    return 0;
}
#elif defined(MSHIFT_ONLY)
#include "drive_frame.h"

/* 0: the link is lost. 1: answered (value -1 = refused). 2: missed over MOST - no reply, or another app has the link. */
static int read_live_pid(struct diag_link *link, unsigned char pid, int width, int *value) {
    unsigned char req[]={0x01,pid}, prefix[]={0x41,pid}, reply[4];
    unsigned negative;
    int n=diag_link_request(link,0x12,req,sizeof req,prefix,sizeof prefix,reply,sizeof reply,250,&negative);
    *value=-1;
    if (n==width+2) *value=width==1 ? reply[2] : ((unsigned)reply[2]*256+reply[3])/4;
    return n==-1 ? 0 : n==-3 ? 2 : 1;
}

int main(int argc, char **argv) {
    if (argc==2 && !strcmp(argv[1],"--hmi-trace")) return hmi_trace_sink();
    const char *host=0;
    char fresh[16];
    unsigned port=6801, udp_port=DRIVE_PORT, screen_port=0, cycles=0, count=0;
    pid_t parent=getppid();
    struct sockaddr_in dest, screen_dest;
    int sock, i, most_lost=0, speed_only=0, last_kph=-1;
    uint64_t discover_at=0, speed_due=0, rpm_at=0, kph_at=0;
    /* Pacing: engine speed every cycle (35 ms) and road speed only every 65 ms,
       the last value reused in between, so the shift light gets fresher RPM for the same number of speed
       reads. --speed-only (MLaunch): road speed alone every 40 ms, rpm sent as -1. */
    unsigned cycle_ms=35, speed_ms=65;
    struct diag_link link;
    struct diag_link_cfg cfg;
    for (i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--host") && i+1<argc && !host) host=argv[++i];
        else if (!strcmp(argv[i],"--port") && i+1<argc) port=number(argv[++i],1,65535);
        else if (!strcmp(argv[i],"--udp-port") && i+1<argc) udp_port=number(argv[++i],1,65535);
        else if (!strcmp(argv[i],"--cycles") && i+1<argc) cycles=number(argv[++i],1,1000);
        else if (!strcmp(argv[i],"--speed-only")) speed_only=1;
        /* MShift full-screen (2026-11-26): every frame also goes to the full-screen program (src/screen_control.h). */
        else if (!strcmp(argv[i],"--screen-port") && i+1<argc) screen_port=number(argv[++i],1,65535);
        else return 2;
    }
    if (speed_only) { cycle_ms=40; speed_ms=0; }
    if (!host || parent<=1) return 2;
    signal(SIGINT,stop); signal(SIGTERM,stop); signal(SIGPIPE,SIG_IGN);
    /* Once, at start-up, not inside the loop below: it reconnects every
       DIAGNOSTIC_RETRY_MS/_YIELD_MS (a few hundred ms), far too often for a
       1.8 s broadcast each time. */
    host=fresh_gateway(argv[0],host,fresh);
    discover_at=bd_mono_ms()+5000;
    /* session=1: this worker always takes the loopback lease (it always
       shared the gateway with other workers, unlike MBoost's optional
       --session), same as before - diag_link_up() now does that
       reserve/release internally. transport is always auto: HSFZ first,
       MOST once it's unreachable (see MOST.md). */
    memset(&cfg,0,sizeof cfg);
    cfg.host=host; cfg.port=port; cfg.transport=DIAG_AUTO; cfg.kind=DIAG_LOOP;
    cfg.dsi_name="mshift"; cfg.session=1;
    diag_link_init(&link,&cfg);
    sock=socket(AF_INET,SOCK_DGRAM,0);
    if (sock<0) return 1;
    memset(&dest,0,sizeof dest);
    dest.sin_family=AF_INET;
    dest.sin_port=htons((uint16_t)udp_port);
    inet_pton(AF_INET,"127.0.0.1",&dest.sin_addr);
    screen_dest=dest;
    screen_dest.sin_port=htons((uint16_t)screen_port);
    while (running && getppid()==parent && (!cycles || count<cycles)) {
        struct drive_frame f;
        int rpm=-1,kph=-1;
        uint64_t start=bd_mono_ms(), elapsed;
        if (link.fd<0 && !diag_link_on_most(&link) && start>=discover_at) {
            host=fresh_gateway(argv[0],host,fresh);
            discover_at=bd_mono_ms()+5000;
        }
        diag_link_tick(&link);
        if (!diag_link_up(&link)) {
            /* HSFZ dropped after having worked (cable pulled mid-drive): exit so
               the plugin starts a fresh worker, which can fall back to MOST. */
            if (diag_link_lost(&link)) { most_lost=1; break; }
        } else {
            int ok=1, held=0;
            if (!speed_only) {
                ok=read_live_pid(&link,0x0c,2,&rpm);
                if (rpm>=0) rpm_at=bd_mono_ms();
                /* Issue 48: a missed read sends no frame, so MShift keeps its last value for DRIVE_HOLD_MS; after that
                   -1 goes out as before. MLaunch's timer must hear of it at once. */
                else held=ok==2 && rpm_at && bd_mono_ms()-rpm_at<DRIVE_HOLD_MS;
            }
            if (ok && !held && start>=speed_due) {
                ok=read_live_pid(&link,0x0d,1,&kph);
                /* Issue 110: parked with the engine off the DME answers FF; a real 255 has the engine turning. */
                if (ok && kph==255) {
                    int turning=rpm;
                    if (speed_only) ok=read_live_pid(&link,0x0c,2,&turning);
                    if (!turning) kph=0;
                }
                if (kph>=0) kph_at=bd_mono_ms();
                else if (ok==2 && !speed_only && kph_at && bd_mono_ms()-kph_at<DRIVE_HOLD_MS) kph=last_kph;
                if (ok) { last_kph=kph; speed_due=start+speed_ms; }
            } else {
                kph=last_kph;
            }
            if (!ok) {
                diag_link_drop(&link);
                if (diag_link_lost(&link)) { most_lost=1; break; }
            } else if (!held) {
                f.sampled_ms=bd_mono_ms();
                f.rpm=rpm;
                f.kph=kph;
                if (sendto(sock,&f,sizeof f,0,(struct sockaddr *)&dest,sizeof dest)!=(ssize_t)sizeof f) break;
                if (screen_port) sendto(sock,&f,sizeof f,0,(struct sockaddr *)&screen_dest,sizeof screen_dest);   /* best effort */
                if (diag_link_should_yield(&link,f.sampled_ms)) diag_link_drop(&link);
            }
        }
        ++count;
        elapsed=bd_mono_ms()-start;
        if (running) poll(0,0,elapsed<cycle_ms ? (int)(cycle_ms-elapsed) : 5);
    }
    diag_link_close(&link);
    close(sock);
    return most_lost ? 1 : 0;
}
#else
static int trace_reads = 0;

static int boost_n57;   /* ENG_DDE_A_N57: 4841 is decoded at its own scale (issue 78, full review M4) */

static int read_did(struct diag_link *link, unsigned ecu, unsigned did, double *value) {
    unsigned char request[]={0x22,(unsigned char)(did>>8),(unsigned char)did};
    unsigned char prefix[]={0x62,request[1],request[2]};
    unsigned char reply[4094];
    unsigned negative, i;
    /* MOST replies are capped well under HSFZ's 4094: see most/most_proto.h. */
    int n, decoded;
    if (ecu==0x12 && engine_diesel) {   /* plain or through the F303 slot: engine_family.h */
        unsigned raw=0;
        if ((n=engine_read2(link,did,&raw))!=1) return n;
        reply[3]=(unsigned char)(raw>>8); reply[4]=(unsigned char)raw; n=5;
    } else n=diag_link_request(link,ecu,request,3,prefix,3,reply,
                               diag_link_on_most(link) ? 64 : sizeof reply,500,&negative);
    if (n==-2) {
        fprintf(stderr,"ECU %02X DID %04X NRC %02X\n",ecu,did,negative);
        return 0;
    }
    if (n==-3) return -3;   /* this read failed but the link is kept (MOST only) */
    if (n<0) return -1;
    decoded=bd_decode_did(did==0x4841 && boost_n57 ? BD_DID_N57_BOOST : did,reply+3,(size_t)n-3,value);
    if (trace_reads) {
        fprintf(stderr,"RAW mono_ms=%llu ecu=%02X did=%04X payload=",
                (unsigned long long)bd_mono_ms(),ecu,did);
        for (i=3;i<(unsigned)n;++i) fprintf(stderr,"%02X",reply[i]);
        if (decoded) fprintf(stderr," decoded=%.6f\n",*value);
        else fprintf(stderr," unavailable%s\n",did==0x4a49 && n==5 &&
                     reply[3]==255 && reply[4]==255 ?
                     " reason=ambiguous-FFFF" : " reason=invalid-or-out-of-range");
    }
    return decoded;
}

/* The extra MBoost signals (2026-11-23): standard OBD mode 01 PIDs from the DME,
   read only when a gauge or an alert uses them (--signals), each at most every 2 s. Gasoline only: the
   diesel substitutes (01 0F for intake air, 01 0B for boost) are left out on this petrol car. Coolant and rail
   pressure are OBD fallbacks, read only while their BMW DID gives nothing. */
static const struct { unsigned char pid; unsigned slot; } obd_pids[] = {
    {0x33, BD_BARO}, {0x5c, BD_OIL_TEMP}, {0x42, BD_BATTERY},
    {0x0c, BD_RPM}, {0x0d, BD_SPEED}, {0x04, BD_LOAD},
    {0x0b, BD_MAP}, {0x10, BD_MAF}, {0x11, BD_THROTTLE},
    {0x46, BD_AMBIENT}, {0x5e, BD_FUEL_RATE},
    {0x2f, BD_FUEL_LEVEL}, {0x49, BD_ACCELERATOR},
    {0x05, BD_COOLANT}, {0x23, BD_RAIL},
    {0x0e, BD_SPARK_ADVANCE}, {0x43, BD_ABS_LOAD},
    {0x06, BD_STFT_B1}, {0x07, BD_LTFT_B1},
    {0x08, BD_STFT_B2}, {0x09, BD_LTFT_B2},
    {0x44, BD_LAMBDA_TARGET}, {0x3c, BD_CAT_TEMP},
    {0x4c, BD_THROTTLE_TARGET},
    {0, BD_CHARGE_AIR}, {0, BD_OIL_PAN},   /* no PID: BMW's own readings, see the loop (issue 45) */
    {0, BD_DDE_LAMBDA}, {0, BD_EGT}, {0, BD_TORQUE}   /* DDE7/8 only (issue 78) */
};
enum { OBD_PIDS = sizeof obd_pids / sizeof obd_pids[0], OBD_PERIOD_MS = 2000 };

/* Same contract as read_did: 1 decoded, 0 unavailable or refused, -1 link lost, -3 kept (MOST). */
static int read_pid(struct diag_link *link, unsigned char pid, double *value) {
    unsigned char request[]={0x01,pid}, prefix[]={0x41,pid}, reply[16];
    unsigned negative;
    int n=diag_link_request(link,0x12,request,2,prefix,2,reply,sizeof reply,500,&negative);
    if (n==-2) return 0;
    if (n==-3) return -3;
    if (n<0) return -1;
    if (n<2 || !bd_decode_obd(pid,reply+2,(size_t)n-2,value)) return 0;
    if (pid==0x0d && *value==255) {   /* issue 110: FF with the engine off means no speed, not 255 km/h */
        double rpm;
        n=read_pid(link,0x0c,&rpm);
        if (n<0) return n;
        if (n && !rpm) *value=0;
    }
    if (pid==0x5c && !*value) {
        n=oil_zero_is_empty(link);
        return n<0 ? n : !n;
    }
    return 1;
}

/* PID 40 advertises 41..60; some DMEs stay silent on an unsupported PID there (5E fuel rate, 52 ethanol), which
   also holds up the other HSFZ reads. Asked once per worker. *support: the four bytes, all ones until answered. */
static int read_upper_pid(struct diag_link *link, int *check_support, uint32_t *support, unsigned char pid, double *value) {
    if (*check_support) {
        const unsigned char query[]={0x01,0x40}, prefix[]={0x41,0x40};
        unsigned char reply[16];
        unsigned negative;
        int n=diag_link_request(link,0x12,query,sizeof query,prefix,sizeof prefix,reply,sizeof reply,500,&negative);
        if (n==-1) return -1;
        if (n==-3) return -3;
        *check_support=0;
        if (n==6) *support=(uint32_t)reply[2]<<24 | (uint32_t)reply[3]<<16 | (uint32_t)reply[4]<<8 | reply[5];
    }
    return *support>>(0x60-pid) & 1 ? read_pid(link,pid,value) : 0;
}

#ifdef __QNX__
int boost_alert_tone(void);   /* boost_tone.c: the soft alert chime, in its own short-lived process */
#endif

static uint64_t signal_mask(const char *s) {
    char *end; unsigned long long n = strtoull(s, &end, 10);
    if (!*s || *end || !n || n > BD_ALL) { fprintf(stderr, "Invalid number: %s\n", s); exit(2); }
    return n;
}
static int send_frame(int sock, struct sockaddr_in *dest, bd_frame *f, uint64_t *observed) {
    char packet[BD_MAX_PACKET];
    uint64_t now = bd_mono_ms();
    unsigned i;
    int len;
    f->sent_ms=now;
    for (i = 0; i < BD_COUNT; ++i) {
        uint64_t age = now - observed[i];
        f->age_ms[i] = age > 999999 ? 999999 : (unsigned)age;
    }
    len = bd_encode(f, packet, sizeof packet);
    return len > 0 && sendto(sock, packet, (size_t)len, 0,
        (struct sockaddr *)dest, sizeof *dest) == len;
}
int main(int argc, char **argv) {
    if (argc==2 && !strcmp(argv[1],"--hmi-trace")) return hmi_trace_sink();
#ifdef __QNX__
    if (argc==2 && !strcmp(argv[1],"--alert-tone")) return boost_alert_tone();
#endif
    const char *host = 0;
    char fresh[16];
    unsigned port = 6801, udp_port = BD_UDP_PORT, cycles = 0, count = 0, i;
    /* Signals to read (bit = BD_ index): what the gauges and alerts show. Default: the original nine. */
    uint64_t selected = BD_BIT(9) - 1;
    uint64_t did_values = 0;   /* channels whose current value came from a BMW DID (not the OBD fallback) */
    uint64_t obd_due[OBD_PIDS] = {0}, obd_failed_until[OBD_PIDS] = {0};
    int check_fuel_support = 1;
    uint32_t upper_pids=0xffffffffu;
    int demo = 0, sock, no_trans = 0, session = 0, most_lost = 0, car_noted = 0;
    unsigned unread = 0;
    struct diag_link link;
    struct diag_link_cfg cfg;
    pid_t parent = getppid();
    struct sockaddr_in dest;
    bd_frame f;
    uint64_t observed[BD_COUNT] = {0};
    double ambient = 0;
    uint64_t ambient_time = 0;
    int have_ambient = 0;
    const unsigned tick_ms = 150;
    const unsigned minimum_idle_ms = 10;
    /* Each slow signal has its own deadline. Stagger temperature reads
     * after the first scan so they do not delay the fast gauges together. */
    unsigned dids[] = {0x4201,0x4205,0x5889,0x4a49,0x580f,0xda12,0x56d7,0x586f,0x4300};
    /* Diesel (engine_family.h): ambient, boost, lambda, no timing DID (0), charge air, gearbox, rail, oil, coolant. */
    static const unsigned dde_a[] = {0x4cf0,0x4841,0x4af4,0,0x4843,0xda12,0x4748,0x4b5e,0x461b};
    static const unsigned dde_b[] = {0x42af,0x4210,0x436d,0,0x4213,0xda12,0x4412,0xec03,0x4256};
    typedef char diesel_tables_fit[(sizeof dde_a==sizeof dids && sizeof dde_b==sizeof dids) ? 1 : -1];
    int family = ENG_UNKNOWN;
    const unsigned periods[] = {1000,0,0,0,2000,2000,0,0,2000};
    const unsigned first_delay[] = {900,0,0,0,500,1150,0,0,1700};
    /* dids/periods/first_delay are indexed together throughout this loop;
       if a future edit grows one without the other two, this fails to build
       instead of reading past the end of whichever array stayed short
       (the same guard dial_scales.h/shift_assets.h's own consumers use). */
    typedef char dids_arrays_same_length[
        (sizeof periods==sizeof dids && sizeof first_delay==sizeof dids) ? 1 : -1];
    (void)sizeof(dids_arrays_same_length);
    uint64_t due[sizeof dids/sizeof dids[0]] = {0};
    uint64_t failed_until[sizeof dids/sizeof dids[0]] = {0};
    uint64_t discover_at=0;
    uint64_t next_ethanol=0;
    int charge_air_obd=0;   /* 1 once this petrol DME refused 59D4 (issue 79) */
    int scanned=0;
    for (i = 1; i < (unsigned)argc; ++i) {
        if (!strcmp(argv[i], "--demo")) demo = 1;
        else if (!strcmp(argv[i], "--session")) session = 1;
        else if (!strcmp(argv[i], "--signals") && i+1 < (unsigned)argc) selected = signal_mask(argv[++i]);
        else if (!strcmp(argv[i], "--trace")) trace_reads = 1;
        else if (!strcmp(argv[i], "--no-trans")) no_trans = 1;
        else if (!strcmp(argv[i], "--host") && i+1 < (unsigned)argc) host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i+1 < (unsigned)argc) port = number(argv[++i],1,65535);
        else if (!strcmp(argv[i], "--udp-port") && i+1 < (unsigned)argc) udp_port = number(argv[++i],1,65535);
        else if (!strcmp(argv[i], "--cycles") && i+1 < (unsigned)argc) cycles = number(argv[++i],1,1000000);
        else { fprintf(stderr, "Usage: %s (--host IPv4 | --demo) [--port 6801] [--udp-port 42920] [--cycles N] [--no-trans] [--trace] [--session]\n", argv[0]); return 2; }
    }
    if ((!host && !demo) || (host && demo)) { fprintf(stderr, "Choose --host or --demo, never both.\n"); return 2; }
    signal(SIGINT, stop); signal(SIGTERM, stop); signal(SIGPIPE, SIG_IGN);
    if (session && (parent <= 1 || demo)) return 2;
    /* Once, at start-up, not inside the loop below: it reconnects every
       DIAGNOSTIC_RETRY_MS/_YIELD_MS (a few hundred ms), far too often for a
       1.8 s broadcast each time. */
    if (!demo) host = fresh_gateway(argv[0], host, fresh);
    discover_at=bd_mono_ms()+5000;
    /* host now points at gateway_selection.h's own static buffer (see
       fresh_gateway()), so later reassignments of host in the loop below
       update cfg.host's target in place - no need to re-copy it into cfg
       on every rediscovery. transport is always auto: HSFZ first, MOST
       once it's unreachable (diag_link_up()'s own fallback; see MOST.md). */
    memset(&cfg,0,sizeof cfg);
    cfg.host=demo?0:host; cfg.port=port; cfg.transport=DIAG_AUTO; cfg.kind=DIAG_LOOP;
    cfg.dsi_name="mboost"; cfg.session=session;
    /* The gearbox (EGS 0x18, DA12) answered through the MOST tunnel on the owner's F22 (2026-11-18), so the
       transmission gauge also works without OBD. any_ecu lets MOST requests reach it; MBoost only ever asks
       the DME and the EGS. */
    cfg.any_ecu=1;
    cfg.log_answers=1;
    diag_link_init(&link,&cfg);
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { perror("UDP socket"); return 1; }
    memset(&dest,0,sizeof dest); dest.sin_family=AF_INET; dest.sin_port=htons((uint16_t)udp_port);
    inet_pton(AF_INET,"127.0.0.1",&dest.sin_addr); /* local process IPC only */
    memset(&f,0,sizeof f); f.demo=(unsigned)demo;
    fprintf(stderr, "%s: 2016 340i candidate profile; validate against ISTA/logger.\n",
        demo ? "DEMO / NO VEHICLE CONNECTION" : host ? "READ ONLY / HSFZ" : "READ ONLY / MOST");
    while (running && (!cycles || count < cycles) && (!session || getppid() == parent)) {
        uint64_t start = bd_mono_ms();
        f.seq++;
        if (demo) {
            double t = count * (tick_ms / 1000.0);
            f.value[0]=12+8*sin(t); f.value[1]=13.2+.6*sin(t);
            f.value[2]=8+3*sin(t); f.value[3]=44+2*sin(t); f.value[4]=88;
            f.value[BD_RAIL]=95+22*sin(t); f.value[BD_OIL]=2.5+.5*sin(t);
            f.value[BD_COOLANT]=86+3*sin(t);
            f.value[BD_ETHANOL]=38;
            f.value[BD_OIL_TEMP]=98+4*sin(t); f.value[BD_BATTERY]=14.2;
            f.value[BD_RPM]=2800+600*sin(t); f.value[BD_SPEED]=80; f.value[BD_LOAD]=53;
            f.value[BD_MAP]=185; f.value[BD_MAF]=62; f.value[BD_THROTTLE]=45;
            f.value[BD_BARO]=101; f.value[BD_AMBIENT]=23; f.value[BD_FUEL_RATE]=14;
            f.value[BD_FUEL_LEVEL]=69; f.value[BD_ACCELERATOR]=48;
            f.value[BD_SPARK_ADVANCE]=12; f.value[BD_ABS_LOAD]=94;
            f.value[BD_STFT_B1]=2.3; f.value[BD_LTFT_B1]=-1.5;
            f.value[BD_STFT_B2]=1.6; f.value[BD_LTFT_B2]=-0.8;
            f.value[BD_LAMBDA_TARGET]=.95; f.value[BD_CAT_TEMP]=580;
            f.value[BD_THROTTLE_TARGET]=46;
            f.value[BD_CHARGE_AIR]=41; f.value[BD_OIL_PAN]=94;
            f.value[BD_DDE_LAMBDA]=1.8; f.value[BD_EGT]=420; f.value[BD_TORQUE]=310;
            f.valid=BD_ALL;
            for (i=0;i<BD_COUNT;++i) observed[i]=bd_mono_ms();
        } else {
            /* Captured before this tick's own connect/retry attempt, same as
               before: a tick that only just (re)connected still reads
               everything once, ignoring the periods[]/first_delay[] stagger
               below, which only applies once the link has stayed up. */
            int was_up = link.fd>=0 || diag_link_on_most(&link);
            int full_scan = session ? !scanned : !was_up;
            int up;
            if (link.fd<0 && !diag_link_on_most(&link) && start>=discover_at) {
                host=fresh_gateway(argv[0],host,fresh);
                discover_at=bd_mono_ms()+5000;
            }
            diag_link_tick(&link);
            up = diag_link_up(&link);
            /* HSFZ dropped after having worked (cable pulled mid-drive): the DID loop
               below never runs while the link is down, so check here and exit; the
               plugin restarts the worker and the fresh process can choose MOST. */
            if (!up && diag_link_lost(&link)) { most_lost=1; running=0; diag_running=0; }
            int stopped = 0;   /* the DID scan ended early on a lost link: no OBD reads this cycle */
            (void)sizeof(diesel_tables_fit);
            /* Petrol DME or diesel DDE, once (issue 26): no DME read goes out before it is known. A tunnel that never
               answers either check is taken as petrol after 3 cycles, as before this existed. */
            if (up && family == ENG_UNKNOWN) {
                family = engine_family(&link);
                gearbox_dde = family == ENG_DDE_A || family == ENG_DDE_A_N57;
                boost_n57 = family == ENG_DDE_A_N57;
                if (family == ENG_DDE_A || family == ENG_DDE_A_N57) memcpy(dids, dde_a, sizeof dids);
                else if (family == ENG_DDE_B) memcpy(dids, dde_b, sizeof dids);
            }
            for (i=0; up && family != ENG_UNKNOWN && i < sizeof dids / sizeof dids[0] && running; ++i) {
                double v = 0;
                int rc;
                int on_most = diag_link_on_most(&link);
                if (!(selected & BD_BIT(i ? i-1 : BD_BOOST))) continue;   /* ambient only serves boost */
                if (no_trans && dids[i] == 0xda12) continue;
                if ((session || on_most) && start < failed_until[i]) continue;
                if (!full_scan && periods[i] && start < due[i]) continue;
                if (full_scan) due[i]=start+first_delay[i];
                else if (periods[i]) {
                    due[i]+=periods[i];
                    if (due[i]<=start) due[i]=start+periods[i];
                }
                /* Coolant and rail pressure have an OBD fallback (below). While the value shown came from it, a
                   refused or failed DID read keeps it: on MOST each read sends a frame at once, and clearing the
                   bit here showed "--" until the fallback refilled it, every 2 s (owner 2026-12-09, coolant). */
                const uint64_t bit = i ? BD_BIT(i-1) : 0;
                const int has_fallback = i && (i-1 == BD_COOLANT || i-1 == BD_RAIL);
                if (!dids[i]) { f.valid &= ~bit; continue; }   /* no such reading on this engine (diesel timing) */
                if (i != 0 && !(has_fallback && !(did_values & bit))) f.valid &= ~bit;
                rc = dids[i] == 0xda12 ? gearbox_temperature(&link, &v) : read_did(&link, 0x12, dids[i], &v);
                if (dids[i] == 0xda12 && trace_reads && rc >= 0)   /* gearbox: 0 8HP, 1 M DCT, 2 7DCT, 3 old M DCT */
                    fprintf(stderr, "RAW mono_ms=%llu ecu=18 did=DA12 gearbox=%d %s%.6f\n",
                            (unsigned long long)bd_mono_ms(), gearbox_kind, rc ? "decoded=" : "unavailable ", rc ? v : 0.0);
                /* A gearbox that does not answer through the tunnel (another car, another gateway): each
                   miss costs the ~2 s MOST wait, so pause just this read for 30 s and go on with the DME
                   reads after it instead of ending the tick. */
                if (rc == -3 && diag_link_busy(&link)) break;   /* issue 87: another app has the link for a moment; the round ends, nothing is paused */
                if (rc == -3 && on_most && dids[i] == 0xda12) {
                    failed_until[i]=bd_mono_ms()+30000;
                    f.valid &= ~BD_BIT(BD_TRANS);
                    continue;
                }
                /* (2026-11-21): a tunnel read that failed but kept the link skips just this
                   DID for 2 s and the cycle goes on with the next one. Before, the break ended the whole round
                   without a pause, so one DID that kept failing on MOST cost the ~2 s wait every cycle. */
                if (rc == -3) { failed_until[i]=bd_mono_ms()+2000; if (did_values & bit) f.valid &= ~bit; continue; }
                if (rc < 0) {
                    diag_link_drop(&link);
                    if (diag_link_lost(&link)) { most_lost=1; running=0; diag_running=0; }
                    else if (session) failed_until[i]=bd_mono_ms()+2000;
                    else {
                        f.valid=0;
                        have_ambient=0;
                    }
                    stopped = 1;
                    break;
                }
                if (i == 0) {
                    have_ambient=rc != 0;
                    if (have_ambient) { ambient=v; ambient_time=bd_mono_ms(); }
                    continue;
                }
                if (!rc && dids[i] == 0x56d7) { dids[i]=0x58f0; continue; }   /* all but the newest petrol DME: its older number */
                if (!rc) {   /* refused or unavailable: on MOST or in a session, ask again in 2 s, not every cycle */
                    unread |= 1u << i;
                    if (session || on_most) failed_until[i]=bd_mono_ms()+2000;
                    if (did_values & bit) f.valid &= ~bit;
                    continue;
                }
                if (i == 1) {
                    if (!have_ambient || bd_mono_ms()-ambient_time > 1800) continue;
                    v = (v-ambient) * .145037738; /* kPa absolute - measured ambient -> gauge psi */
                }
                if (i == 2) v *= 14.7; /* measured lambda -> gasoline-equivalent AFR */
                did_values |= BD_BIT(i-1);
                f.value[i-1]=v; observed[i-1]=bd_mono_ms(); f.valid |= BD_BIT(i-1);
                /* A tunnel read is slow, and the first round reads everything: each new value goes out at once. */
                if ((full_scan || diag_link_on_most(&link)) && !send_frame(sock,&dest,&f,observed)) { perror("send frame"); running=0; }
            }
            /* One set of apps for every car (2026-12-25): once per run, after the first round, which reads this car
               left empty and which gearbox it has, into the file Get diagnostics collects. The gearbox's index is
               asked only when none of the known temperature reads answered, so cars that work get no new request. */
            if (!car_noted && full_scan && !stopped && up && family != ENG_UNKNOWN && running) {
                static const unsigned char ask[] = {0x22, 0xf1, 0x50}, ok[] = {0x62, 0xf1, 0x50};
                unsigned char r[16];
                char list[64] = "";
                unsigned nrc = 0, k;
                unsigned long gearbox = 0;
                int n = 0;
                car_noted = 1;
                for (k = 0; k < sizeof dids / sizeof dids[0]; ++k)
                    if (unread & 1u << k) snprintf(list + strlen(list), sizeof list - strlen(list), " %04X", dids[k]);
                if (!no_trans && gearbox_kind >= GB_8HP_TU) {
                    n = diag_link_request(&link, 0x18, ask, 3, ok, 3, r, sizeof r, 500, &nrc);
                    if (n >= 6) gearbox = (unsigned long)r[3] << 16 | (unsigned long)r[4] << 8 | r[5];
                    if (n == -1) diag_link_drop(&link);
                }
                diag_link_event(&link, "car: engine family %d, gearbox %06lX (answer %d, read %d), on %s, not read:%s",
                                family, gearbox, n, gearbox_kind, diag_link_on_most(&link) ? "MOST" : "cable", list[0] ? list : " none");
            }
            /* Published MHD+ MG1 monitor layout: the tune's active ethanol
               percentage, distinct from the raw ECA sensor. Its own timer, not
               the dids[] staggering above, since it is a different UDS
               service (2C, not 22). Over MOST too (owner 2026-12-11, GitHub
               issue 19); the tunnel's echo check takes only the 88 for it. */
            if (up && family == ENG_PETROL && (link.fd>=0 || diag_link_on_most(&link)) && (selected & BD_BIT(BD_ETHANOL)) &&
                start>=next_ethanol) {
                const unsigned char query[]={0x2c,0x88,0x01}, prefix[]={0x6c,0x88};
                unsigned char reply[38];
                unsigned negative;
                int n=diag_link_request(&link,0x12,query,sizeof query,prefix,sizeof prefix,reply,sizeof reply,180,&negative);
                const int monitor=n;
                const unsigned monitor_nrc=n==-2 ? negative : 0;
                static int ethanol_noted;
                double ethanol=n==38 ? reply[17] : 101;
                /* Only MHD+ has that monitor; a bootmod3 or stock car (issue 41) may know it as the OBD ethanol %. */
                if (n==-2) {
                    n=read_upper_pid(&link,&check_fuel_support,&upper_pids,0x52,&ethanol);
                    if (n!=1) ethanol=101;
                }
                f.valid &= ~BD_BIT(BD_ETHANOL);
                if (ethanol<=100) {
                    observed[BD_ETHANOL]=bd_mono_ms();
                    f.value[BD_ETHANOL]=ethanol;
                    f.valid |= BD_BIT(BD_ETHANOL);
                    next_ethanol=observed[BD_ETHANOL]+5000;
                } else {
                    next_ethanol=bd_mono_ms()+30000;
                    /* Issues 41/57: once per run, why it stays empty, into the file the diagnostics pull collects. */
                    if (!ethanol_noted && n!=-1 && n!=-3) {
                        ethanol_noted=1;
                        diag_link_event(&link,"ethanol not read: 2C 88 01 %s %d (NRC %02X), OBD 52 %s (PIDs 41-60 %08lX)",
                                        monitor==-2 ? "refused" : "answered", monitor, monitor_nrc,
                                        monitor!=-2 ? "not asked" : n==0 ? "not offered" : "no value",
                                        (unsigned long)upper_pids);
                    }
                    if (n==-1) diag_link_drop(&link);
                }
            }
            /* The OBD channels: each selected one at most every 2 s, staggered after the first scan. */
            for (i=0; up && family != ENG_UNKNOWN && !stopped && running && i < OBD_PIDS; ++i) {
                const unsigned k = obd_pids[i].slot;
                const int fallback = k == BD_COOLANT || k == BD_RAIL;
                double v = 0;
                int rc;
                if (!(selected & BD_BIT(k))) continue;
                if (fallback && (did_values & f.valid & BD_BIT(k)) &&
                    bd_mono_ms()-observed[k] < (k == BD_RAIL ? BD_STALE_MS : BD_TEMP_STALE_MS)) continue;
                if (start < obd_due[i] || start < obd_failed_until[i]) continue;
                if (full_scan && i && !obd_due[i] && !fallback) { obd_due[i]=start+100+i*65; continue; }
                obd_due[i]=start+OBD_PERIOD_MS;
                /* A diesel DDE has no OBD oil temperature (the 530d refused 01 5C): its own DID instead. */
                rc = k == BD_FUEL_RATE ? read_upper_pid(&link,&check_fuel_support,&upper_pids,0x5e,&v)
                   : k == BD_OIL_TEMP && family > ENG_PETROL
                        ? engine_oil_temperature(&link,family,&v)
                        : k == BD_CHARGE_AIR   /* measured before the throttle; a diesel's own number is the same place */
                        ? family == ENG_PETROL && charge_air_obd ? read_pid(&link,0x0f,&v)
                        : read_did(&link,0x12,family == ENG_DDE_B ? 0x4213 : family > ENG_PETROL ? 0x4843 : 0x59d4,&v)
                        : k == BD_OIL_PAN   /* the sensor in the pan; no DDE9 has one in BMW's tables */
                        ? family == ENG_DDE_B ? 0 : read_did(&link,0x12,family > ENG_PETROL ? 0x4b60 : 0x4425,&v)
                        : k == BD_DDE_LAMBDA || k == BD_EGT || k == BD_TORQUE   /* same DIDs in every DDE7/8 SGBD */
                        ? family != ENG_DDE_A && family != ENG_DDE_A_N57 ? 0
                        : read_did(&link,0x12,k == BD_DDE_LAMBDA ? 0x4af4 : k == BD_EGT ? 0x4500 : 0x48a5,&v)
                   : read_pid(&link,obd_pids[i].pid,&v);
                /* Issue 79: an S55 (MEVD17.2.G) refuses 59D4; its OBD intake air (01 0F) is the same place. */
                if (k == BD_CHARGE_AIR && family == ENG_PETROL && !charge_air_obd && rc == 0) {
                    charge_air_obd=1; obd_due[i]=0;
                }
                if (rc == -3 && diag_link_busy(&link)) break;   /* issue 87: another app has the link for a moment; the round ends, nothing is paused */
                if (rc == -3) { obd_failed_until[i]=bd_mono_ms()+2000; continue; }
                if (rc < 0) {
                    diag_link_drop(&link);
                    if (diag_link_lost(&link)) { most_lost=1; running=0; diag_running=0; }
                    else if (session) obd_failed_until[i]=bd_mono_ms()+2000;
                    break;
                }
                if (!rc) { if (!fallback || !(did_values & BD_BIT(k))) f.valid &= ~BD_BIT(k); continue; }
                did_values &= ~BD_BIT(k);
                f.value[k]=v; observed[k]=bd_mono_ms(); f.valid |= BD_BIT(k);
                if ((full_scan || diag_link_on_most(&link)) && !send_frame(sock,&dest,&f,observed)) { perror("send frame"); running=0; }
            }
            if (diag_link_on_most(&link)) scanned=1;
            else if (link.fd>=0) {
                scanned=1;
                (void)diag_link_should_yield(&link,bd_mono_ms());
            }
        }
        if (!send_frame(sock,&dest,&f,observed)) { perror("send frame"); running=0; }
        ++count;
        {
            uint64_t elapsed = bd_mono_ms()-start;
            unsigned interval = session && link.fd<0 && !diag_link_on_most(&link) ? 55 : tick_ms;
            unsigned idle_ms = elapsed < interval ? (unsigned)(interval-elapsed) : 0;
            if (!demo && idle_ms < minimum_idle_ms) idle_ms = minimum_idle_ms;
            if (idle_ms) (void)diag_link_wait(&link, idle_ms);   /* answers alive checks (issue 87) */
        }
    }
    diag_link_close(&link);
    close(sock);
    return most_lost ? 1 : 0;
}
#endif
