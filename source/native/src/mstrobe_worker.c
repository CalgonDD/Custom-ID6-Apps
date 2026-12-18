/* mstrobe-qnx: plays one exterior light pattern through the lighting module (FEM, 0x40) and reports
 * progress to the MStrobe plugin on stdout, one byte per event:
 *   0..15  lamps lit now (bit 0 fog, 1 high beam, 2 position, 3 reverse)
 *   'S'    pattern started
 *   result 'D' done, 'K' done but a lamp was unsupported, 'L' no selected lamp supported,
 *          'P' not in Park, 'M' moving, 'T'/'V' Park/speed not confirmed, 'E' no extended session,
 *          'U' no supported lighting module, 'X' not available on this car's module yet (FRM3 per-side),
 *          'B' diagnostics busy, 'G' gateway unreachable,
 *          'N' a pulse was not confirmed
 *
 * Usage: mstrobe-qnx --host IPv4 [--port 6801] [--track] PATTERN   (PATTERN 0 Front, 1 Rear, 2 Both, 3 Insane,
 *        4 Wig-wag, 5 Side chase, 6 Police - the last three per side, see side_patterns[])
 *        mstrobe-qnx --host IPv4 [--port 6801] --stopped    one DME speed read: 'Z' stopped, 'M' moving,
 *                                                        'V' unreadable (or 'B'/'G'), nothing else
 *        mstrobe-qnx --most --identify   the same read-only report forced through the MOST UDS tunnel (no OBD),
 *                                        any module allowed: is the FEM reachable without OBD at all?
 *        mstrobe-qnx --host IPv4 [--port 6801] --identify   read-only text report of the lighting module's
 *                                                        identity, for adding this car as a profile
 *
 * Track mode (--track, owner's request, for track use): the Park and zero-speed gates are skipped, so a
 * pattern also plays while moving; the reversing lights are never pulsed in it (they would tell drivers
 * behind that the car is reversing). The plugin only passes --track after the user turned Track mode on
 * while --stopped confirmed the car was stationary, and it is off again every time the app starts.
 *
 * Transport (2026-11-18): patterns, the high beam test and --stopped use diag_link's AUTO transport - HSFZ
 * through OBD when it is there, otherwise the MOST UDS tunnel with any ECU allowed. The owner's car proved
 * the FEM answers through the tunnel (F150 and D542 reads), and DME commands work over MOST (MHDLive), so
 * MStrobe no longer needs OBD. A run over MOST reports 'O' first ("via MOST" on screen). --identify
 * stays HSFZ (it is the OBD report); --most --identify stays MOST.
 * Earlier note, kept for history - Transport: HSFZ only, on purpose. Every lamp pulse is an IO-control write (2E D5 42) to the FEM, and the
 * MOST UDS tunnel has only ever been seen answering for the DME (whether the FEM answers there is untested). As a one-shot write job
 * it gets a bounded connect retry instead (CONNECT_ATTEMPTS, CONNECT_RETRY_MS apart): a gateway that is a
 * moment late does not fail the request outright, and a gateway that is gone gives 'G' within ~5 s.
 *
 * Safety: nothing is changed unless a supported lighting module answers (detect(): family A, B or D below).
 * The Park and zero-speed checks exist only in
 * builds with MSTROBE_GATES=1 (a test build); the installer's build has none (owner, 2026-11-18 and 2026-12-01).
 * --identify and --stopped only read (UDS 22 / OBD 01): no session change, no write; --identify skips the VIN
 * on purpose. The default session is requested on every way out, even after a
 * timed-out extended-session request, and on SIGTERM (the plugin's Stop button and page exit). */
#define _POSIX_C_SOURCE 200809L
#include "diag_link.h"
#include "most_vehicle.h"
#include "gauge_core.h"

#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include "hmi_trace_sink.h"
#include "mstrobe_roles.h"
#include "mstrobe_patterns.h"

/* Host tests: every wait divided by this (build/mstrobe-fast, build/mstrobe-most); request bytes are unchanged. */
#ifndef MSTROBE_TIME_DIV
#define MSTROBE_TIME_DIV 1
#endif

enum { FOG = 1, HIGH = 2, POSITION = 4, REVERSE = 8, QUICK = 16,
       PULSE_MS = 160, PERIOD_MS = 500, QUICK_MS = 250,
       CONNECT_ATTEMPTS = 4, CONNECT_RETRY_MS = 500, REQUEST_TIMEOUT_MS = 250 };
/* D542 lamp functions, in the order of the pattern bits: fog, high beam, position, reverse. */
static const unsigned char lamp_functions[] = {0x08, 0x05, 0x01, 0x0f};   /* FEM and BDC */
static const unsigned char frm_functions[] = {0x04, 0x03, 0x02, 0x0e};    /* FRM3: its own codes */

/* MSTROBE_GATES 1: the Park + zero-speed gate before the run and before every step (the original design,
 * and --track to skip it while keeping the reversing lights off). 0 (the current default, owner's
 * request 2026-11-18 for a track test): no Park or speed check at all, every lamp allowed, and no Track
 * mode. The FEM identity check, the extended/default session handling and SIGTERM stay in both.
 * Restore the gates with MSTROBE_GATES=1 in native/build.sh's environment. */
#ifndef MSTROBE_GATES
#define MSTROBE_GATES 0
#endif

#ifndef ID6_DATA_ROOT
#define ID6_DATA_ROOT "/var/opt/hmi/data/ID5"
#endif

/* Multi-car (owner 2026-12-09: "I want the MStrobe app to be like the MCodes app where its compatible with multiple
 * cars"; ids and codes from the owner's lighting pack, LIGHTING_CONTROL_IDS.md 2026-12-09, read from BMW's
 * description files). Which lighting module this car has is found by reads only, before anything is switched:
 *   'A' FEM 0x40 (front) + REM 0x72 (rear): F2x, F3x, F8x. Car-proven on the owner's F22.
 *   'B' BDC 0x40, front and rear in one module (F15/F16, F4x, F85/F86, MINI, and early G-series G11/G12, G3x,
 *       G01/G02): the FEM's commands, and the rear lamps through the same module with 2F 45 01 03. Not car-tested.
 *   'D' FRM3 0x72 (F10/F11/F07, F06/F12/F13, F25/F26): its own D542 codes, timed in 100 ms steps. Its per-side
 *       outputs are 2F 01 (frm_set(), xenon_set()); the rear and high beam tests answer 'X'. Not car-tested.
 *   'G' BDC_G05 type 0x40 (the last ID6 cars: early G20, G29 Z4, Supra): B's lamps through 2F E3 B5 and 22 E3 B9
 *       (owner's document, 2026-12-15). Not car-tested.
 * 0x40 answers 22 F150 and 22 D542: 'G' if it also answers 22 E3B9, 'A' if 0x72 also answers the lamp status 22 4500, else 'B'.
 * Without 22 D542, 22 E3B9 alone also makes it 'G' (its patterns 0-3, which need D542, then find no lamp). 0x40 silent and
 * 0x72 answers 22 D530: 'D'. Nothing else: 'U'. Found again on every run (never taken from the file); the
 * answer is written to MStrobe-light-family for Pull diagnostics.
 * The "never dipped beam" rule of 2026-12-09 is gone (owner, 2026-12-15). Only LED headlights that cannot light their
 * high beam alone (led_module()) and FRM3 cars with xenons (xenon_set()) use it, both slowly. */
enum { FAM_FEM = 'A', FAM_BDC = 'B', FAM_FRM = 'D', FAM_G05 = 'G' };
static int family;
static int one_body(void) { return family == FAM_BDC || family == FAM_G05; }   /* front and rear lamps in 0x40 */
static const char family_file[] = ID6_DATA_ROOT "/MStrobe-light-family";

static unsigned lamp_ecu(void) { return family == FAM_FRM ? 0x72u : 0x40u; }

static const char *family_name(int f) {
    return f == FAM_FEM ? "A FEM 0x40 + REM 0x72 (car-proven on the owner's F22)"
         : f == FAM_BDC ? "B BDC 0x40, front and rear in one module (not car-tested)"
         : f == FAM_G05 ? "G BDC_G05 type 0x40, front and rear in one module (not car-tested)"
         : f == FAM_FRM ? "D FRM3 0x72 (not car-tested)"
         : "none (no supported lighting module answered)";
}

/* One pulse per selected lamp in a step. Each is independently timed by the FEM. */
static const unsigned char patterns[][22] = {
    {FOG, HIGH, 0, FOG, HIGH, 0},
    {POSITION, REVERSE, 0, POSITION, REVERSE, 0},
    {FOG | POSITION, HIGH | REVERSE, 0, FOG | REVERSE, HIGH | POSITION, 0},
    {FOG, REVERSE, HIGH | POSITION, 0, FOG | REVERSE,
     HIGH | QUICK, HIGH | QUICK, POSITION, FOG | POSITION, HIGH | REVERSE, 0,
     REVERSE, FOG, POSITION | REVERSE, HIGH | QUICK, HIGH | QUICK,
     FOG | POSITION, REVERSE, 0, HIGH | POSITION, FOG | REVERSE, 0}
};
static const unsigned lengths[] = {6, 6, 6, sizeof patterns[0]};
static volatile sig_atomic_t cancelled;
static int track;   /* Track mode: no Park/speed gate, no reversing lights */

static void stop(int sig) {
    (void)sig;
    cancelled = 1;
}

static int emit(unsigned char value) {
    return write(STDOUT_FILENO, &value, 1) == 1;
}

static int request(struct diag_link *link, unsigned ecu, const unsigned char *req, unsigned length,
                   const unsigned char *prefix, unsigned prefix_length, unsigned char *reply) {
    unsigned negative;
    return diag_link_request(link, ecu, req, length, prefix, prefix_length, reply, 64,
                             REQUEST_TIMEOUT_MS, &negative);
}

static void wait_until(uint64_t deadline) {
    uint64_t now;
    while (!cancelled && (now = bd_mono_ms()) < deadline) poll(0, 0, (int)(deadline - now));
}

/* Bounded retry for a one-shot job: up to CONNECT_ATTEMPTS connects, CONNECT_RETRY_MS apart, each
 * bounded by diag_hsfz_connect's own 1 s timeout. Stops at once on SIGTERM. */
static int connect_with_retry(struct diag_link *link) {
    unsigned attempt;
    for (attempt = 0; attempt < CONNECT_ATTEMPTS && !cancelled; ++attempt) {
        if (attempt) wait_until(bd_mono_ms() + CONNECT_RETRY_MS);
        if (cancelled) break;
        if (diag_link_up(link)) return 1;
    }
    return 0;
}

/* The length of a positive answer to the 3-byte read req at ecu, or <= 0. */
static int answers(struct diag_link *link, unsigned ecu, unsigned did) {
    const unsigned char req[] = {0x22, (unsigned char)(did >> 8), (unsigned char)did};
    const unsigned char ok[] = {0x62, req[1], req[2]};
    unsigned char reply[255];
    unsigned negative = 0;
    return diag_link_request(link, ecu, req, sizeof req, ok, sizeof ok, reply, sizeof reply, REQUEST_TIMEOUT_MS,
                             &negative);
}

static void remember_family(int f) {
    char tmp[sizeof family_file + 8];
    FILE *out;
    snprintf(tmp, sizeof tmp, "%s.tmp", family_file);
    out = fopen(tmp, "w");
    if (!out) return;
    fprintf(out, "%s\n", family_name(f));
    if (fclose(out) != 0 || rename(tmp, family_file) != 0) remove(tmp);
}

/* Which lighting family answers (FAM_*), or 0. Reads only. */
static int detect(struct diag_link *link) {
    int found = 0;
    const int body = answers(link, 0x40, 0xF150) >= 3;
    if (body && answers(link, 0x40, 0xD542) > 3)
        found = answers(link, 0x72, 0x4500) > 3 ? FAM_FEM : answers(link, 0x40, 0xE3B9) > 3 ? FAM_G05 : FAM_BDC;
    else if (body && !cancelled && answers(link, 0x40, 0xE3B9) > 3)
        found = FAM_G05;
    else if (!cancelled && answers(link, 0x72, 0xD530) > 3)
        found = FAM_FRM;
    family = found;
    remember_family(found);
    diag_link_event(link, "mstrobe lighting family: %s", family_name(found));
    return found;
}

/* An explicit stop reason if either signal cannot confirm Park and zero speed. */
static unsigned char parking_status(struct diag_link *link) {
    const unsigned char gear[] = {0x22, 0xda, 0x2e}, gear_ok[] = {0x62, 0xda, 0x2e};
    const unsigned char speed[] = {0x01, 0x0d}, speed_ok[] = {0x41, 0x0d};
    unsigned char reply[64];
    if (request(link, 0x18, gear, sizeof gear, gear_ok, sizeof gear_ok, reply) != 5) return 'T';
    if (reply[3] != 0 || reply[4] != 6) return 'P';
    if (request(link, 0x12, speed, sizeof speed, speed_ok, sizeof speed_ok, reply) != 3) return 'V';
    return reply[2] == 0 ? 0 : 'M';
}

enum PulseResult { PULSE_FAILED, PULSE_ACCEPTED, PULSE_UNSUPPORTED };

/* One timed D542 pulse of lamp_functions index (the module switches it off itself). FEM/BDC time in 10 ms steps,
 * FRM3 in 100 ms steps (rounded to the nearest). */
static enum PulseResult pulse(struct diag_link *link, unsigned index) {
    const unsigned lamp = (family == FAM_FRM ? frm_functions : lamp_functions)[index];
    const unsigned char time = (unsigned char)(family == FAM_FRM ? (PULSE_MS + 50) / 100 : PULSE_MS / 10);
    const unsigned char req[] = {0x2e, 0xd5, 0x42, 0, (unsigned char)lamp, 0, time};
    const unsigned char positive[] = {0x6e, 0xd5, 0x42};
    unsigned char reply[64];
    unsigned negative;
    int n;
    if (cancelled) return PULSE_FAILED;
    n = diag_link_request(link, lamp_ecu(), req, sizeof req, positive, sizeof positive,
                          reply, sizeof reply, REQUEST_TIMEOUT_MS, &negative);
    if (n == sizeof positive) return PULSE_ACCEPTED;
    if (n == -2 && negative == 0x31) return PULSE_UNSUPPORTED;
    return PULSE_FAILED;
}

static unsigned char show(struct diag_link *link, unsigned pattern) {
    unsigned unavailable = 0, i, index;
    int accepted = 0;
    if (cancelled || !emit('S')) return 0;
    for (i = 0; i < lengths[pattern] && !cancelled; ++i) {
        unsigned beat = patterns[pattern][i];
        unsigned mask = (beat & ~(unsigned)QUICK) & ~unavailable & (track ? ~(unsigned)REVERSE : ~0u);
        unsigned active = 0;
        uint64_t step = bd_mono_ms();
        unsigned char blocked = (MSTROBE_GATES && !track) ? parking_status(link) : 0;
        if (blocked) return blocked;
        for (index = 0; index < sizeof lamp_functions; ++index) {
            unsigned lamp = 1u << index;
            enum PulseResult result;
            if (!(mask & lamp)) continue;
            result = pulse(link, index);
            if (result == PULSE_FAILED) return 'N';
            if (result == PULSE_UNSUPPORTED) {
                unavailable |= lamp;
                continue;
            }
            active |= lamp;
            accepted = 1;
        }
        if (cancelled || !emit((unsigned char)active)) return 0;
        wait_until(bd_mono_ms() + PULSE_MS);
        if (cancelled || !emit(0)) return 0;
        wait_until(step + ((beat & QUICK) ? QUICK_MS : PERIOD_MS));
    }
    return accepted ? (unavailable ? 'K' : 'D') : 'L';
}

/* STATUS_LEUCHTENAUSGANG_DIGITAL (22 45 00, fem_20.prg): byte N is output id N (TAB_AUSGANG_LEUCHTEN) -
 * 0 off, 1 on, 0xFF none or faulty. Bytes 0 and 15 are FF (no id 0x00 / 0x0F). Proven on the owner's car
 * (2026-11-18): the byte that goes to 1 is always the element just switched, and element 0x10 lit the left
 * mirror indicator (FRA_Z_L). An earlier build labelled the bytes in the job's RESULT order, one off. */
static const char *const output_names[] = {
    "ID00", "AL_L", "AL_R", "TFL_L", "TFL_R", "SML_L", "SML_R", "FL_L", "FL_R", "POL_L", "POL_R", "NSW_L",
    "NSW_R", "FRA_V_L", "FRA_V_R", "ID0F", "FRA_Z_L", "FRA_Z_R", "BIX_L", "BIX_R", "ID14", "ID15", "ID16",
    "ID17", "ID18", "ID19", "ID1A", "ID1B", "ID1C", "ID1D", "ID1E", "ID1F", "ID20", "ID21"
};
enum { OUTPUT_COUNT = sizeof output_names / sizeof output_names[0] };

/* The output states (count returned, 0 if the read failed). */
static unsigned read_outputs(struct diag_link *link, unsigned char *states) {
    const int g05 = family == FAM_G05;
    const unsigned char req[] = {0x22, g05 ? 0xe3 : 0x45, g05 ? 0xb9 : 0x00}, ok[] = {0x62, req[1], req[2]};
    unsigned char reply[128];
    unsigned negative = 0, n;
    int got = diag_link_request(link, 0x40, req, sizeof req, ok, sizeof ok, reply, sizeof reply, 1000, &negative);
    if (got <= 3) return 0;
    n = (unsigned)got - 3;
    if (n > OUTPUT_COUNT) n = OUTPUT_COUNT;
    memcpy(states, reply + 3, n);
    return n;
}

/* "NAME=1 NAME=0 NAME=FF ..." for the report and the event log. */
static void describe_outputs(const unsigned char *states, unsigned n, char *out, size_t size) {
    unsigned i;
    size_t used = 0;
    out[0] = 0;
    for (i = 0; i < n && used + 24 < size; ++i)
        used += (size_t)snprintf(out + used, size - used, "%s%s=%s%X", i ? " " : "", output_names[i],
                                 states[i] == 0xFF ? "F" : "", states[i] == 0xFF ? 0xFu : states[i]);
}

static void print_outputs(struct diag_link *link, const char *prefix) {
    unsigned char states[OUTPUT_COUNT];
    char text[700];
    unsigned n = read_outputs(link, states);
    if (!n) { printf("%sOUTPUTS NONE  # 22 4500 lamp output states: no answer\n", prefix); fflush(stdout); return; }
    describe_outputs(states, n, text, sizeof text);
    printf("%sOUTPUTS %s  # 22 4500: 0 off, 1 on, FF not fitted or faulty\n", prefix, text);
    fflush(stdout);
}


/* --scan, read-only (owner's request 2026-11-18): which diagnostic addresses answer on this car? The rear
 * module (REM, rem_20.prg: per-side rear outputs, brake light L 0x18 / R 0x19, rear fog, reverse, rear
 * indicators...) did not answer at 0x41-0x47, 0x4C or 0x4D, and its address is compiled into the SGBD. This
 * asks every address 0x01-0x7F for 22 F150; each one that answers (even with a refusal) is also asked for
 * 22 4500, and the module whose 4500 shows rear outputs (ids 0x14-0x23) is the REM. Reads only (22). */
enum { SCAN_FIRST = 0x01, SCAN_LAST = 0x7F, SCAN_TIMEOUT_MS = 200 };
static void scan_modules(struct diag_link *link) {
    char silent[3 * (SCAN_LAST - SCAN_FIRST + 1) + 1];
    size_t used = 0;
    unsigned ecu, j, found = 0;
    silent[0] = 0;
    printf("SCAN 22 F150 at %02X-%02X, %u ms each (reads only)\n", SCAN_FIRST, SCAN_LAST, SCAN_TIMEOUT_MS);
    fflush(stdout);
    for (ecu = SCAN_FIRST; ecu <= SCAN_LAST && !cancelled; ++ecu) {
        const unsigned char ident[] = {0x22, 0xf1, 0x50}, ident_ok[] = {0x62, 0xf1, 0x50};
        const unsigned char outs[] = {0x22, 0x45, 0x00}, outs_ok[] = {0x62, 0x45, 0x00};
        unsigned char reply[128];
        unsigned negative = 0;
        uint64_t asked = bd_mono_ms();
        int n = diag_link_request(link, ecu, ident, sizeof ident, ident_ok, sizeof ident_ok,
                                  reply, sizeof reply, SCAN_TIMEOUT_MS, &negative);
        if (n == -3 || n == -1) {
            /* A silent address costs the whole timeout; a failure well before it means the connection itself
             * broke, and every later address would look silent too. */
            if (!cancelled && bd_mono_ms() - asked < SCAN_TIMEOUT_MS / 2) {
                printf("SCAN stopped at %02X: gateway connection lost\n", ecu);
                break;
            }
            used += (size_t)snprintf(silent + used, sizeof silent - used, " %02X", ecu);
            continue;
        }
        ++found;
        printf("SCAN %02X F150 ", ecu);
        if (n > 0) { printf("OK "); for (j = 0; j < (unsigned)n; ++j) printf("%02X", reply[j]); }
        else printf("NRC %02X", negative);
        n = diag_link_request(link, ecu, outs, sizeof outs, outs_ok, sizeof outs_ok,
                              reply, sizeof reply, SCAN_TIMEOUT_MS, &negative);
        printf("  4500 ");
        if (n > 3) for (j = 3; j < (unsigned)n; ++j) printf("%02X", reply[j]);
        else if (n == -2) printf("NRC %02X", negative);
        else printf("NONE");
        printf("\n");
        fflush(stdout);
    }
    printf("SCAN silent:%s\n", silent);
    printf("SCAN done: %u answered%s  # 4500 lamp bytes: byte N = output id N, rear outputs 0x14-0x23\n", found,
           cancelled ? " (stopped early)" : "");
    fflush(stdout);
}

/* --identify: what this car's lighting module (and gearbox) report, as text. Reads only. */
static void identify(struct diag_link *link) {
    static const struct { unsigned ecu, did; const char *what; } reads[] = {
        {0x40, 0xF150, "FEM/BDC software version: an answer here is family A or B"},
        {0x40, 0xF101, "FEM software list (SVK)"},
        {0x40, 0xF187, "FEM spare part number"},
        {0x40, 0xF189, "FEM software version number"},
        {0x40, 0xF191, "FEM hardware number"},
        {0x40, 0xF18A, "FEM supplier"},
        {0x40, 0xF197, "FEM system name"},
        {0x40, 0xD542, "FEM lamp test function: the pulses write this"},
        {0x18, 0xDA2E, "gearbox position: no answer = manual gearbox or no EGS"},
    };
    unsigned i, j;
    for (i = 0; i < sizeof reads / sizeof reads[0] && !cancelled; ++i) {
        const unsigned char req[] = {0x22, (unsigned char)(reads[i].did >> 8), (unsigned char)reads[i].did};
        const unsigned char ok[] = {0x62, req[1], req[2]};
        unsigned char reply[255];
        unsigned negative = 0;
        int n = diag_link_request(link, reads[i].ecu, req, sizeof req, ok, sizeof ok, reply, sizeof reply,
                                  1000, &negative);
        printf("ID %02X %04X ", reads[i].ecu, reads[i].did);
        if (n > 0) {
            printf("OK ");
            for (j = 0; j < (unsigned)n; ++j) printf("%02X", reply[j]);
        } else if (n == -2) printf("NRC %02X", negative);
        else printf("NONE");
        printf("  # %s\n", reads[i].what);
        fflush(stdout);
    }
    print_outputs(link, "ID ");
    printf("ID family %s\n", family_name(detect(link)));
}

/* --most --identify (owner's request, 2026-11-18): can the lighting module be reached without OBD? Only
 * the DME has ever been seen answering through the MOST tunnel. The DME read is the control: if it
 * answers, the tunnel works, so a silent FEM really is out of reach over MOST. Reads only (22). */
static void most_identify(struct diag_link *link) {
    static const struct { unsigned ecu, did; const char *what; } reads[] = {
        {0x12, 0xF150, "DME software version: the control - if this answers, the MOST tunnel works"},
        {0x12, 0xF101, "DME software list (SVK)"},
        {0x40, 0xF150, "FEM software version over MOST: an answer means MStrobe could run without OBD"},
        {0x40, 0xD542, "FEM lamp test function over MOST"},
        {0x18, 0xDA12, "EGS gearbox oil temperature over MOST: an answer means MBoost's transmission gauge could work without OBD"},
    };
    unsigned i, j;
    for (i = 0; i < sizeof reads / sizeof reads[0] && !cancelled; ++i) {
        const unsigned char req[] = {0x22, (unsigned char)(reads[i].did >> 8), (unsigned char)reads[i].did};
        const unsigned char ok[] = {0x62, req[1], req[2]};
        unsigned char reply[255];
        unsigned negative = 0;
        int n = diag_link_request(link, reads[i].ecu, req, sizeof req, ok, sizeof ok, reply, sizeof reply,
                                  2000, &negative);
        printf("MOST ID %02X %04X ", reads[i].ecu, reads[i].did);
        if (n > 0) {
            printf("OK ");
            for (j = 0; j < (unsigned)n; ++j) printf("%02X", reply[j]);
        } else if (n == -2) printf("NRC %02X", negative);
        else if (n == -1) printf("LINK LOST");
        else printf("NONE (no answer through the tunnel)");
        printf("  # %s\n", reads[i].what);
        fflush(stdout);
        if (n == -1) break;
    }
    if (!cancelled) print_outputs(link, "MOST ID ");
}

/* --stopped: one DME speed read for the plugin's Track mode switch. */
/* --high-beam-test (owner's request, 2026-11-18): the left and right high beam one at a time, through
 * BMW's development job 0x4501 _STEUERN_LEUCHTENAUSGANG_DIGITAL (fem_20.prg; docs/FEM_LAMP_CODES.md):
 * an IO control (service 2F, per fem_20.prg's own service column - the first build sent 2E and the FEM
 * answered NRC 0x31 on the car, 2026-11-18): 2F 45 01 03 <output> <0 off | 1 on> (03 = short-term
 * adjustment, as MCodes' exhaust flap 2F 60 FD 03 does), elements in hb_steps[] (0-based), and
 * 2F 45 01 00 (return control to the FEM) when done. Unlike D542 this is NOT timed by the FEM - an output
 * stays on until switched off - so every 'on' is followed by its 'off' whatever happens (failure,
 * SIGTERM), both are switched off again at the end, and control is always handed back. A refusal ends the
 * test at once and is reported as '!' + the NRC byte, nothing else is tried.
 * Bytes: 'H' started; per step '#' + step index, then the lamp states (2 = lit); then 'D' or '!' NRC or 'N'. */
/* Steps of the test. The ELEMENT is the TAB_AUSGANG_LEUCHTEN id (car-proven 2026-11-18: 0x10 / 0x11 lit the
 * left / right mirror indicators, FRA_Z_L / FRA_Z_R). High beam 07/08 switched in the FEM's own status but
 * no light came on; next candidates are the bi-xenon flaps (BIX 12/13) and the front indicators (FRA_V 0D/0E). */
static const struct { unsigned char element; const char *name; } hb_steps[] = {
    {0x07, "FL_L"}, {0x08, "FL_R"}, {0x12, "BIX_L"}, {0x13, "BIX_R"}, {0x0D, "FRA_V_L"}, {0x0E, "FRA_V_R"}
};
enum { HB_STEPS = sizeof hb_steps / sizeof hb_steps[0], HB_ON_MS = 1000, HB_GAP_MS = 800, HB_ROUNDS = 2 };

/* One 0x4501 IO control: 0 accepted, the NRC (>0) if refused, -1 no valid answer. Never skipped on cancel:
 * an 'off' must always go out. The positive reply echoes the control bytes (6F 45 01 03 ...), so any reply
 * starting 6F 45 01 counts. */
/* The screen's lamp layers (owner's 17-layer car picture, 2026-11-19): 'Y' + 2 bytes (low, high) = which of the 16
 * layers are lit now; layer N is bit N-1. 1/2 high beam L/R, 3/4 front indicator L/R, 5/6 mirror indicator L/R,
 * 7 fog, 8 angel eyes, 9/10 brake L/R, 11/12 rear indicator L/R, 13/14 reverse L/R, 15 tail, 16 reverse both.
 * A plain 0 byte still means "all off". Rear outputs are given with 0x80 set (REAR_BIT below). */
static unsigned layer_bit(unsigned code) {
    switch (code) {
    case 0x07: case 0x12: return 1u << 0;            /* FL_L / BIX_L: high beam left */
    case 0x08: case 0x13: return 1u << 1;            /* FL_R / BIX_R */
    case 0x0D: return 1u << 2;                       /* front indicator left */
    case 0x0E: return 1u << 3;
    case 0x10: return 1u << 4;                       /* mirror indicator left */
    case 0x11: return 1u << 5;
    case 0x80 | 0x18: return 1u << 8;                /* brake left */
    case 0x80 | 0x19: return 1u << 9;
    case 0x80 | 0x20: return 1u << 10;               /* rear indicator left */
    case 0x80 | 0x21: return 1u << 11;
    case 0x80 | 0x1E: return 1u << 12;               /* reverse left */
    case 0x80 | 0x1F: return 1u << 13;
    default: return 0;
    }
}

static void emit_layers(unsigned bits) {
    (void)emit('Y');
    (void)emit((unsigned char)(bits & 0xff));
    (void)emit((unsigned char)(bits >> 8));
}

static int io_control(struct diag_link *link, const unsigned char *req, unsigned length) {
    const unsigned char positive[] = {0x6f, 0x45, 0x01};
    unsigned char reply[64];
    unsigned negative = 0;
    int n = diag_link_request(link, 0x40, req, length, positive, sizeof positive, reply, sizeof reply,
                              REQUEST_TIMEOUT_MS, &negative);
    if (n >= (int)sizeof positive) return 0;
    if (n == -2) return negative ? (int)negative : -1;
    return -1;
}

/* Family G: the module takes one of three request forms, found by the first one it accepts. 0, the NRC, or -1. */
static unsigned g05_form;   /* 0 not known yet */
static int g05_set(struct diag_link *link, unsigned output, unsigned on) {
    const unsigned char o = (unsigned char)output, v = (unsigned char)(on ? 1 : 0), ok[] = {0x6f, 0xe3, 0xb5};
    const unsigned char req[3][7] = {{0x2f, 0xe3, 0xb5, 0x03, o, v}, {0x2f, 0xe3, 0xb5, 0x03, o, v, 0xff},
                                     {0x2f, 0xe3, 0xb5, o, v}};
    static const unsigned char length[3] = {6, 7, 5};
    unsigned char reply[64];
    unsigned i, not_fitted = 0, first = 0;
    for (i = g05_form ? g05_form - 1 : 0; i < 3; ++i) {
        unsigned negative = 0;
        int n = diag_link_request(link, 0x40, req[i], length[i], ok, sizeof ok, reply, sizeof reply,
                                  REQUEST_TIMEOUT_MS, &negative);
        if (n >= (int)sizeof ok) { g05_form = i + 1; return 0; }
        if (n != -2 || !negative) return -1;
        if (negative == 0x31 || negative == 0x12) not_fitted = 0x31;
        if (!first) first = negative;
        if (g05_form) break;
    }
    return (int)(not_fitted ? not_fitted : first);
}
static void g05_release(struct diag_link *link) {
    static const unsigned char back[] = {0x2f, 0xe3, 0xb5, 0x00, 0xfe}, ok[] = {0x6f, 0xe3, 0xb5};
    unsigned char reply[64];
    (void)request(link, 0x40, back, sizeof back, ok, sizeof ok, reply);   /* form 3 refuses it: 10 01 hands back */
}

static int output_set(struct diag_link *link, unsigned output, unsigned on) {
    const unsigned char req[] = {0x2f, 0x45, 0x01, 0x03, (unsigned char)output, (unsigned char)(on ? 1 : 0)};
    if (family == FAM_G05) return g05_set(link, output, on);
    return io_control(link, req, sizeof req);
}

/* Both sides off, then control handed back to the FEM (2F 45 01 00), whatever came before. */
static void outputs_off(struct diag_link *link) {
    static const unsigned char give_back[] = {0x2f, 0x45, 0x01, 0x00};
    unsigned i;
    for (i = 0; i < HB_STEPS; ++i) (void)output_set(link, hb_steps[i].element, 0);
    (void)io_control(link, give_back, sizeof give_back);
}

static int d542_timed(struct diag_link *link, unsigned fn, unsigned ms);
/* A BDC (family B, issue 20: G11/750Li) accepts the per-side outputs above but lights nothing; its timed D542 high
 * beam function (0x05, as the FRONT pattern) does, both sides at once. Step 6 = "both sides". The module ends each
 * pulse itself, so nothing is left on if the test stops. */
static unsigned char bdc_high_beam_test(struct diag_link *link) {
    unsigned round;
    (void)emit('#');
    (void)emit(6);
    for (round = 0; round < HB_ROUNDS && !cancelled; ++round) {
        const int rc = d542_timed(link, 0x05, HB_ON_MS);
        if (rc != 0) {
            diag_link_event(link, "mstrobe high beam test (BDC): 2E D542 05 -> %s %02X", rc > 0 ? "NRC" : "no answer",
                            rc > 0 ? (unsigned)rc : 0u);
            if (rc > 0) { (void)emit('!'); (void)emit((unsigned char)rc); return 0; }
            return 'N';
        }
        emit_layers(layer_bit(0x07) | layer_bit(0x08));
        wait_until(bd_mono_ms() + HB_ON_MS);
        (void)emit(0);
        wait_until(bd_mono_ms() + HB_GAP_MS);
    }
    diag_link_event(link, "mstrobe high beam test (BDC): %s", cancelled ? "stopped" : "completed");
    return cancelled ? 0 : 'D';
}

static unsigned char high_beam_test(struct diag_link *link) {
    unsigned round, i;
    if (cancelled || !emit('H')) return 0;
    if (one_body()) return bdc_high_beam_test(link);
    for (round = 0; round < HB_ROUNDS && !cancelled; ++round) {
        for (i = 0; i < HB_STEPS && !cancelled; ++i) {
            int rc;
            (void)emit('#');                      /* the next byte names the step (0..HB_STEPS-1) */
            (void)emit((unsigned char)i);
            rc = output_set(link, hb_steps[i].element, 1);
            if (rc != 0) {
                outputs_off(link);
                diag_link_event(link, "mstrobe high beam test: 2F 45 01 03 %02X 01 (%s) -> %s %02X", hb_steps[i].element,
                                hb_steps[i].name, rc > 0 ? "NRC" : "no answer", rc > 0 ? (unsigned)rc : 0u);
                if (rc > 0) { (void)emit('!'); (void)emit((unsigned char)rc); return 0; }
                return 'N';
            }
            emit_layers(layer_bit(hb_steps[i].element));
            if (round == 0) {   /* what the FEM says it switched (first round only: keep the log short) */
                unsigned char states[OUTPUT_COUNT];
                char hex[2 * OUTPUT_COUNT + 1];
                unsigned got = read_outputs(link, states), k;
                if (got) {
                    for (k = 0; k < got; ++k) snprintf(hex + 2 * k, 3, "%02X", states[k]);
                    diag_link_event(link, "mstrobe hb %02X %s on: 4500=%s", hb_steps[i].element, hb_steps[i].name, hex);
                } else {
                    diag_link_event(link, "mstrobe hb %02X %s on: 22 4500 no answer", hb_steps[i].element, hb_steps[i].name);
                }
            }
            wait_until(bd_mono_ms() + HB_ON_MS);
            rc = output_set(link, hb_steps[i].element, 0);   /* always, even after SIGTERM */
            (void)emit(0);
            if (rc != 0) { outputs_off(link); return 'N'; }
            wait_until(bd_mono_ms() + HB_GAP_MS);
        }
    }
    outputs_off(link);   /* belt and braces, and control handed back */
    diag_link_event(link, "mstrobe high beam test: %s", cancelled ? "stopped" : "completed");
    return cancelled ? 0 : 'D';
}

/* Left/right patterns (owner's request, 2026-11-18), built on the per-side outputs the owner confirmed on
 * his F22 with the six-step test: high beam = bi-xenon flap BIX_L 0x12 / BIX_R 0x13, front indicators
 * FRA_V_L 0x0D / FRA_V_R 0x0E, mirror indicators FRA_Z_L 0x10 / FRA_Z_R 0x11 - all through 0x4501
 * (2F 45 01 03 <id> <0|1>). Same rules as the high beam test: the FEM does not time these, so every "on"
 * is followed by its "off" whatever happens, every output is switched off again at the end, and control is
 * handed back (2F 45 01 00). Patterns 4, 5, 6 on the command line. */
enum { O_HB_L = 0x12, O_HB_R = 0x13, O_IND_FL = 0x0D, O_IND_FR = 0x0E, O_MIR_L = 0x10, O_MIR_R = 0x11 };
static const unsigned char side_outputs[] = {O_HB_L, O_HB_R, O_IND_FL, O_IND_FR, O_MIR_L, O_MIR_R};
/* Rear outputs: the rear module (REM, 0x72), car-confirmed 2026-11-18 with 2E 45 01 <id> <0|1> (it refuses the
 * FEM's 2F, NRC 31). A pattern marks them with REAR_BIT; the id itself is rem_20's table id. */
enum { REAR_BIT = 0x80, REM_ADDR = 0x72,
       O_BL_L = REAR_BIT | 0x18, O_BL_R = REAR_BIT | 0x19, O_IND_RL = REAR_BIT | 0x20, O_IND_RR = REAR_BIT | 0x21,
       O_REV_L = REAR_BIT | 0x1E, O_REV_R = REAR_BIT | 0x1F,
       O_XENON_L = ROLE_FRM | 0x04, O_XENON_R = ROLE_FRM | 0x05 };   /* FRM3 dipped beam (xenon_set()) */
static const unsigned char rear_outputs[] = {O_BL_L, O_BL_R, O_IND_RL, O_IND_RR, O_REV_L, O_REV_R};
static int rear_set(struct diag_link *link, unsigned service, unsigned output, unsigned on);
static int fitted(unsigned code);
static int high_beam_swapped;   /* an LED car: high beam on FL 07/08 instead of the bi-xenon flaps */
/* A rear output goes to the REM (family A, 2E) or, on a BDC, through the one module like the front ones.
 * A BDC high beam (GitHub issue 20, G11 2026-12-11): its flaps read as present, yet its LED lights only answer the
 * FL outputs, so the flap and FL go on and off together; either accepting counts. */
/* Every output switched on in this run, in the order first used: switched off and handed back at the end. */
static unsigned short used_out[64];
static unsigned used_n;
static void note_used(unsigned code) {
    unsigned i;
    for (i = 0; i < used_n; ++i) if (used_out[i] == code) return;
    if (used_n < sizeof used_out / sizeof used_out[0]) used_out[used_n++] = (unsigned short)code;
}
static unsigned step_on_ms;   /* the step being lit: a timed D542 function lasts this long */
static int frm_set(struct diag_link *link, unsigned id, unsigned on);
static int d542_timed(struct diag_link *link, unsigned fn, unsigned ms);
static int led_set(struct diag_link *link, unsigned code, unsigned on);
static int xenon_set(struct diag_link *link, unsigned id, unsigned on);
static int frm_xenon;   /* an FRM3 car with xenons: 1 found, 2 its shutter is open, 0 no (or it refused) */
static int side_set(struct diag_link *link, unsigned code, unsigned on) {
    int rc;
    if (code & ROLE_LED) return led_set(link, code, on);
    if (frm_xenon && (code == O_XENON_L || code == O_XENON_R)) return xenon_set(link, code & 0xFFu, on);
    if (code & ROLE_FRM) return frm_set(link, code & 0xFFu, on);
    if (code & ROLE_D542) return on ? d542_timed(link, code & 0xFFu, step_on_ms) : 0;   /* the module ends it */
    if (family == FAM_BDC && (code == 0x12 || code == 0x13) && fitted(code == 0x12 ? 0x07u : 0x08u)) {
        int flap = output_set(link, code, on), led = output_set(link, code == 0x12 ? 0x07u : 0x08u, on);
        high_beam_swapped = 1;   /* side_off_all switches FL off too */
        if (on && flap == 0) note_used(code);
        if (on && led == 0) note_used(code == 0x12 ? 0x07u : 0x08u);
        return flap == 0 || led == 0 ? 0 : flap;
    }
    if (!(code & REAR_BIT)) rc = output_set(link, code, on);
    else rc = one_body() ? output_set(link, code & ~(unsigned)REAR_BIT, on)
                                : rear_set(link, 0x2e, code & ~(unsigned)REAR_BIT, on);
    if (on && rc == 0) note_used(code);
    return rc;
}

/* FRM3 (family D): 2F 01 <id> 03 64 on, 2F 01 <id> 03 00 off; 0 accepted, an NRC, or -1. */
static int frm_set(struct diag_link *link, unsigned id, unsigned on) {
    const unsigned char req[] = {0x2f, 0x01, (unsigned char)id, 0x03, (unsigned char)(on ? 0x64 : 0)};
    const unsigned char positive[] = {0x6f, 0x01};
    unsigned char reply[64];
    unsigned negative = 0;
    int n;
    n = diag_link_request(link, 0x72, req, sizeof req, positive, sizeof positive, reply, sizeof reply,
                          REQUEST_TIMEOUT_MS, &negative);
    if (n >= (int)sizeof positive) { if (on) note_used(ROLE_FRM | id); return 0; }
    return n == -2 && negative ? (int)negative : -1;
}

/* A timed D542 function (cornering, 09/0A) for ms, in the module's 10 ms steps. */
static int d542_timed(struct diag_link *link, unsigned fn, unsigned ms) {
    const unsigned char req[] = {0x2e, 0xd5, 0x42, 0, (unsigned char)fn, 0, (unsigned char)(ms / 10 > 255 ? 255 : ms / 10)};
    const unsigned char positive[] = {0x6e, 0xd5, 0x42};
    unsigned char reply[64];
    unsigned negative = 0;
    int n;
    n = diag_link_request(link, lamp_ecu(), req, sizeof req, positive, sizeof positive, reply, sizeof reply,
                          REQUEST_TIMEOUT_MS, &negative);
    if (n >= (int)sizeof positive) return 0;
    return n == -2 && negative ? (int)negative : -1;
}

/* Which lamps this car has (22 4500: FF = not fitted or faulty), read once before a side pattern. Front (and BDC
 * rear): byte N = output id N (car-proven on the FEM; assumed on the BDC). Family A rear: the REM's 16 bytes, ids
 * 0x14-0x23 (car-proven). A lamp is only skipped when its byte reads FF; no answer means "try it" (as before). */
static unsigned char front_states[OUTPUT_COUNT], rear_states[16];
static unsigned front_count, rear_count;

static void read_fitted(struct diag_link *link, int rear) {
    const unsigned char req[] = {0x22, 0x45, 0x00}, ok[] = {0x62, 0x45, 0x00};
    unsigned char reply[64];
    unsigned negative = 0;
    int n;
    front_count = family == FAM_FRM ? 0 : read_outputs(link, front_states);   /* the FRM3 has no 22 4500 here */
    rear_count = 0;
    high_beam_swapped = 0;
    frm_xenon = 0;
    if (family == FAM_FRM) {
        /* 22 D57E: which headlight levelling is coded (none, manual, automatic, dynamic). The FRM3 has no "xenon fitted"
         * answer; xenons must have automatic or dynamic levelling, halogens have manual. LED headlights have it too, but
         * own_code() asks their modules first. */
        const unsigned char lev[] = {0x22, 0xd5, 0x7e}, lev_ok[] = {0x62, 0xd5, 0x7e};
        n = request(link, 0x72, lev, sizeof lev, lev_ok, sizeof lev_ok, reply);
        frm_xenon = n >= 7 && (reply[5] == 1 || reply[6] == 1);
        diag_link_event(link, "mstrobe FRM3 levelling: %s", n < 7 ? "not read, lamps as halogen"
                        : frm_xenon ? "automatic, high beam as xenon (1 s steps)" : "manual or none, lamps as halogen");
    }
    if (!rear || family != FAM_FEM) return;
    n = diag_link_request(link, 0x72, req, sizeof req, ok, sizeof ok, reply, sizeof reply, 1000, &negative);
    if (n > 3) {
        rear_count = (unsigned)n - 3 > sizeof rear_states ? (unsigned)sizeof rear_states : (unsigned)n - 3;
        memcpy(rear_states, reply + 3, rear_count);
    }
}

/* Outputs refused with NRC 31/12 this run: not fitted (spec: a refused optional lamp falls back). */
static unsigned char refused_out[0x800 / 8];
static int is_refused(unsigned code) { return code < 0x800 && (refused_out[code >> 3] >> (code & 7)) & 1; }
static void mark_refused(unsigned code) { if (code < 0x800) refused_out[code >> 3] |= (unsigned char)(1u << (code & 7)); }

static int fitted(unsigned code) {
    unsigned id = code & ~(unsigned)REAR_BIT;
    if (is_refused(code)) return 0;
    if (code & (ROLE_FRM | ROLE_D542 | ROLE_LED)) return 1;
    /* BDC: the G11's 22 4500 order differs from 0x10 up, so try those - except the high-beam flaps 12/13, whose byte
     * the issue 20 LED handling reads */
    if (family == FAM_BDC && id >= 0x10 && id != 0x12 && id != 0x13) return 1;
    if ((code & REAR_BIT) && family == FAM_FEM)
        return !(id >= 0x14 && id - 0x14 < rear_count && rear_states[id - 0x14] == 0xFF);
    return !(id < front_count && front_states[id] == 0xFF);
}

/* The output to switch for a pattern's lamp on this car, or 0 to skip it. High beam: the bi-xenon flap (as on the
 * owner's F22), or FL_L/FL_R where the car has no flap (LED headlights). */
static unsigned usable(unsigned code) {
    if (!code) return 0;
    if ((code == O_HB_L || code == O_HB_R) && !fitted(code)) {
        unsigned led = code == O_HB_L ? 0x07u : 0x08u;
        if (!fitted(led)) return 0;
        high_beam_swapped = 1;
        return led;
    }
    return fitted(code) ? code : 0;
}
/* LED modules: found by one read each, the first time a role needs one (so a car with every lamp of a pattern never
 * sees a request to 0x41-0x44); 10 03 before its first switch, 10 01 at the end. */
static struct diag_link *led_link;
static unsigned char led_state[4], led_ext[4];   /* led_state: 0 not asked, 1 there, 2 not there */
/* FLM02 types that can be flashed fast (22 F150, owner's document 2026-12-15). The others can log faults (0F26C0/D0,
 * 0F26C8/D8, or a type not known), so each on and each off of theirs lasts at least LED_SLOW_MS (led_pace()). */
enum { LED_SLOW_MS = 500, XENON_SLOW_MS = 1000 };   /* a hot xenon bulb restarts badly, and each start wears it */
static unsigned char led_slow[6] = {0, 0, 0, 0, 1, 1};   /* 4 / 5: the FRM3's xenon bulbs, by output id (xenon_set()) */
static uint64_t led_on_at[6], led_off_at[6];   /* a slow module's last switch on / off */
static uint64_t led_waited;                    /* ms led_pace() waited; side_overlay moves its timeline by it */
static int flm_fast(unsigned m) {
    static const unsigned short types[] = {0x1B20, 0x1B30, 0x1E28, 0x1E38, 0x2200, 0x2210};
    const unsigned char req[] = {0x22, 0xf1, 0x50}, ok[] = {0x62, 0xf1, 0x50};
    unsigned char reply[64];
    unsigned i, type, fast = 0;
    if (request(led_link, 0x41 + m, req, sizeof req, ok, sizeof ok, reply) < 6) {
        diag_link_event(led_link, "mstrobe LED headlight %02X: FLM02, type not read, flashed slowly", 0x41 + m);
        return 0;
    }
    type = (unsigned)reply[4] << 8 | reply[5];
    for (i = 0; i < sizeof types / sizeof types[0]; ++i) fast |= reply[3] == 0x0F && type == types[i];
    diag_link_event(led_link, "mstrobe LED headlight %02X: FLM02 type %02X%04X, %s", 0x41 + m, reply[3], type,
                    fast ? "used" : "flashed slowly (500 ms steps)");
    return (int)fast;
}
/* Older LED headlights at the same addresses (BMW's own fle / fle02 / flm01 / lhm2 files, 2026-12-15; not
 * car-tested). FLE / FLE02 / FLM01: 22 D63A lists what each LED channel is, numbered differently per type (told apart
 * by the channel count); 31 01 30 00 + {10 mA, %} per channel drives them all, 31 02 30 00 gives them back. LHM2 has
 * no such list: 2E 60 60 + 7 brightnesses (250 = full) + 7 currents (FF = coded), so the whole headlight flashes and
 * its off is what it showed before. led_cmd: the "on", led_back: the "off". Laser channels are never driven. */
enum { LED_CMD_MAX = 4 + 2 * 12 };
static unsigned char led_cmd[4][LED_CMD_MAX], led_back[4][LED_CMD_MAX], led_cmd_n[4], led_back_n[4];   /* n 0: FLM02 / TMS */
static int led_module(unsigned m) {
    static const struct { unsigned char reply, channels, high; } types[] = {{22, 7, 3}, {27, 10, 4}, {29, 12, 5}};
    static const unsigned char list[] = {0x22, 0xd6, 0x3a}, list_ok[] = {0x62, 0xd6, 0x3a};
    static const unsigned char lhm[] = {0x22, 0x60, 0x60}, lhm_ok[] = {0x62, 0x60, 0x60};
    unsigned char reply[64], *on = led_cmd[m], *off = led_back[m];
    unsigned i, t, pass, lit = 0;
    int n = request(led_link, 0x41 + m, list, 3, list_ok, 3, reply);
    for (t = 0; t < sizeof types / sizeof types[0]; ++t) {
        if (n != types[t].reply) continue;
        memcpy(on, "\x31\x01\x30\x00", 4);
        memcpy(off, "\x31\x02\x30\x00", 4);
        /* high beam 1-3; a headlight with none of its own: the dipped beam, which is everything numbered below it */
        for (pass = 0; pass < 2 && !lit; ++pass)
            for (i = 0; i < types[t].channels; ++i) {
                const unsigned what = reply[3 + i], high = types[t].high;
                if (pass ? !what || what >= high : what < high || what > high + 2u) continue;
                on[4 + 2 * i] = 0x32;
                on[5 + 2 * i] = 0x64;
                ++lit;
            }
        diag_link_event(led_link, "mstrobe LED headlight %02X: %u channels, %u lit (%s), flashed slowly", 0x41 + m,
                        types[t].channels, lit, pass == 1 ? "high beam" : "dipped beam");
        if (!lit) return 0;
        led_cmd_n[m] = (unsigned char)(4 + 2 * types[t].channels);
        led_back_n[m] = 4;
        return 1;
    }
    if (n >= 0 || request(led_link, 0x41 + m, lhm, 3, lhm_ok, 3, reply) != 17) return 0;
    memcpy(on, "\x2e\x60\x60", 3);
    memcpy(off, on, 3);
    for (i = 3; i < 10; ++i) { on[i] = 250; off[i] = reply[i] > 250 ? 250 : reply[i]; }
    memset(on + 10, 0xff, 7);
    memset(off + 10, 0xff, 7);
    led_cmd_n[m] = led_back_n[m] = 17;
    diag_link_event(led_link, "mstrobe LED headlight %02X: LHM2, whole headlight, flashed slowly", 0x41 + m);
    return 1;
}
static int led_there(unsigned m) {
    static const unsigned char flm[] = {0x22, 0xd7, 0xa7}, flm_ok[] = {0x62, 0xd7, 0xa7};
    static const unsigned char tms[] = {0x22, 0xdf, 0x0b}, tms_ok[] = {0x62, 0xdf, 0x0b};
    unsigned char reply[64];
    if (!led_state[m] && led_link) {
        unsigned negative = 0;
        int n = diag_link_request(led_link, 0x41 + m, m >= LED_FLM_L ? flm : tms, 3, m >= LED_FLM_L ? flm_ok : tms_ok, 3,
                                  reply, sizeof reply, REQUEST_TIMEOUT_MS, &negative);
        led_state[m] = n >= 3 ? 1 : 2;
        if (n >= 3 && m >= LED_FLM_L) led_slow[m] = (unsigned char)!flm_fast(m);
        if (n == -2 && m >= LED_FLM_L && led_module(m)) led_state[m] = led_slow[m] = 1;   /* it answers: an older type */
    }
    return led_state[m] == 1;
}
/* Before a slow module is switched: LED_SLOW_MS since its last change the other way. Stop does not wait. */
static void led_pace(unsigned m, unsigned on) {
    const uint64_t from = bd_mono_ms(), last = on ? led_off_at[m] : led_on_at[m];
    if (!led_slow[m] || !last) return;
    wait_until(last + (m >= 4 ? XENON_SLOW_MS : LED_SLOW_MS) / MSTROBE_TIME_DIV);
    led_waited += bd_mono_ms() - from;
}
static unsigned led_code(unsigned role) {
    unsigned i;
    for (i = 0; i < sizeof role_led / sizeof role_led[0]; ++i) {
        unsigned code = ROLE_LED | (unsigned)role_led[i].module << 8 | role_led[i].fn;
        if (role_led[i].role == role && !is_refused(code) && led_there(role_led[i].module) &&
            (!led_cmd_n[role_led[i].module] || role_led[i].fn == 0x0F)) return code;   /* older types: high beam only */
    }
    return 0;
}
static int led_set(struct diag_link *link, unsigned code, unsigned on) {
    const unsigned m = (code >> 8) & 3u, fn = code & 0xFFu;
    /* the last byte is seconds: the module ends it itself if our off never comes (a slow one's on can pass 1 s) */
    const unsigned char flm[] = {0x2e, 0xd6, 0xdc, 0x00, (unsigned char)fn, (unsigned char)(on ? 1 + led_slow[m] : 0)};
    const unsigned char tms[] = {0x2e, 0xdf, 0x0b, (unsigned char)fn, (unsigned char)(on ? 1 : 0)};
    const unsigned char flm_ok[] = {0x6e, 0xd6, 0xdc}, tms_ok[] = {0x6e, 0xdf, 0x0b};
    const unsigned char ext[] = {0x10, 0x03}, ext_ok[] = {0x50, 0x03};
    unsigned char reply[64];
    unsigned negative = 0;
    int n;
    if (!led_ext[m]) {
        if (!on) return 0;
        if (request(link, 0x41 + m, ext, sizeof ext, ext_ok, sizeof ext_ok, reply) < 2) {
            led_state[m] = 2;
            return 0x31;   /* no session: as not fitted, so the role moves on */
        }
        led_ext[m] = 1;
    }
    led_pace(m, on);
    if (on && cancelled) return -1;   /* stopped during the wait */
    if (led_cmd_n[m]) {
        const unsigned char *cmd = on ? led_cmd[m] : led_back[m];
        const unsigned size = on ? led_cmd_n[m] : led_back_n[m], echo = cmd[0] == 0x31 ? 4 : 3;
        unsigned char ok[4];
        memcpy(ok, cmd, 4);
        ok[0] |= 0x40;
        if (on) note_used(code);   /* also when no answer comes: the off is sent anyway */
        n = diag_link_request(link, 0x41 + m, cmd, size, ok, echo, reply, sizeof reply, REQUEST_TIMEOUT_MS, &negative);
        if (n >= 3) { if (on) led_on_at[m] = bd_mono_ms(); else led_off_at[m] = bd_mono_ms(); }
        return n >= 3 ? 0 : n == -1 ? -1 : 0x31;   /* whatever it refuses with, the role's next choice is used */
    }
    n = diag_link_request(link, 0x41 + m, m >= LED_FLM_L ? flm : tms, m >= LED_FLM_L ? sizeof flm : sizeof tms,
                          m >= LED_FLM_L ? flm_ok : tms_ok, 3, reply, sizeof reply, REQUEST_TIMEOUT_MS, &negative);
    if (n >= 3) {
        if (on) { note_used(code); led_on_at[m] = bd_mono_ms(); } else led_off_at[m] = bd_mono_ms();
        return 0;
    }
    return n == -2 && negative ? (int)negative : -1;
}
/* FRM3 with xenons (owner's document, 2026-12-15; not car-tested): one shutter (0D) serves both sides, so it opens once
 * and stays open while the bulbs, 04 left / 05 right, flash one at a time. The other bulb goes off first, or with the
 * lights on both sides would show high beam. side_off_all() releases all three. A refusal: the lamp outputs, as before. */
static int xenon_set(struct diag_link *link, unsigned id, unsigned on) {
    const unsigned other = id ^ 1u;
    int rc = 0;
    if (frm_xenon == 1) {
        if (!on) return 0;
        rc = frm_set(link, 0x0D, 1);
        if (rc <= 0) {
            note_used(ROLE_FRM | 0x0D);   /* also when no answer came */
            note_used(ROLE_FRM | id);
            note_used(ROLE_FRM | other);
        }
        if (rc == 0) {
            frm_xenon = 2;
            rc = frm_set(link, other, 0);
            led_off_at[other] = bd_mono_ms();
        }
    }
    if (rc == 0) {
        led_pace(id, on);
        if (on && cancelled) return -1;   /* stopped during the wait */
        rc = frm_set(link, id, on);
        if (on) led_on_at[id] = bd_mono_ms(); else led_off_at[id] = bd_mono_ms();
    }
    if (rc > 0) { frm_xenon = 0; return 0x31; }   /* whatever it refuses with, the role's next choice is used */
    return rc;
}
static void led_close(struct diag_link *link) {
    const unsigned char normal[] = {0x10, 0x01}, normal_ok[] = {0x50, 0x01};
    unsigned char reply[64];
    unsigned m, i;
    for (i = 0; i < used_n; ++i)   /* Stop can land in an on-time: every LED output used goes off first */
        if (used_out[i] & ROLE_LED) (void)led_set(link, used_out[i], 0);
    for (m = 0; m < 4; ++m)
        if (led_ext[m]) { (void)request(link, 0x41 + m, normal, sizeof normal, normal_ok, sizeof normal_ok, reply); led_ext[m] = 0; }
}

/* A role's own output. High beam on LED headlights: the headlight module's, each side by itself, first - the body
 * module's per-side outputs can be accepted and light nothing (issue 20, 750Li). On a FEM only without a bi-xenon flap. */
static unsigned own_code(unsigned role) {
    unsigned c;
    if ((role == R_HB_L || role == R_HB_R) && (family != FAM_FEM || !fitted(O_HB_L)) && (c = led_code(role)) != 0) return c;
    if (frm_xenon && (role == R_HB_L || role == R_HB_R)) return role == R_HB_L ? O_XENON_L : O_XENON_R;
    return usable(role_output(family, role));
}

/* The role this car uses for a pattern's role: its own output, else an LED module, else its fallbacks in order (one
 * level), else 0. */
static unsigned role_code(unsigned role) {
    const unsigned char *fb;
    unsigned c = own_code(role);
    if (c) return c;
    if ((c = led_code(role)) != 0) return c;
    for (fb = role_fallbacks(role); *fb != ROLE_NONE; ++fb)
        if ((c = usable(role_output(family, *fb))) != 0) return c;
    return 0;
}

static int role_is_rear(unsigned role) { return (role_output(FAM_FEM, role) & REAR_BIT) != 0; }

enum { STEP_MAX = 16 };
/* A step's outputs on this car, in role order, each once. Third brake light without its own: both brake lights. */
static unsigned step_codes(uint64_t on, unsigned *codes, unsigned char *roles) {
    unsigned r, n = 0, k;
    for (r = 0; r < R_COUNT && n < STEP_MAX; ++r) {
        unsigned c, extra[2], ne = 0;
        if (!(on & RB(r))) continue;
        if ((c = own_code(r)) != 0) extra[ne++] = c;
        else if (r == R_CHMSL) {
            if ((c = usable(role_output(family, R_BRAKE_L))) != 0) extra[ne++] = c;
            if ((c = usable(role_output(family, R_BRAKE_R))) != 0) extra[ne++] = c;
        } else if ((c = role_code(r)) != 0) extra[ne++] = c;
        while (ne--) {
            for (k = 0; k < n && codes[k] != extra[ne]; ++k) {}
            if (k == n && n < STEP_MAX) { codes[n] = extra[ne]; roles[n++] = (unsigned char)r; }
        }
    }
    return n;
}

/* Tester present (3E 00) at most every 2 s through a pattern, to keep the extended sessions: the FRM3's, and with LED
 * headlight modules in use theirs and the body module's (a pattern may not talk to one of them for seconds). */
static uint64_t tp_due;
static void keep_session(struct diag_link *link) {
    const unsigned char tp[] = {0x3e, 0x00}, tp_ok[] = {0x7e, 0x00};
    unsigned char reply[64];
    unsigned m, leds = 0;
    for (m = 0; m < 4; ++m) leds |= led_ext[m];
    if ((family != FAM_FRM && !leds) || bd_mono_ms() < tp_due) return;
    (void)request(link, lamp_ecu(), tp, sizeof tp, tp_ok, sizeof tp_ok, reply);
    for (m = 0; m < 4; ++m) if (led_ext[m]) (void)request(link, 0x41 + m, tp, sizeof tp, tp_ok, sizeof tp_ok, reply);
    tp_due = bd_mono_ms() + 2000;
}

static const struct role_step wigwag[] = {{RB(R_HB_L), 250, 80}, {RB(R_HB_R), 250, 80}};
static const struct role_step chase[] = {{RB(R_IND_FL) | RB(R_MIR_L), 400, 150}, {RB(R_IND_FR) | RB(R_MIR_R), 400, 150}};
static const struct role_step police[] = {{RB(R_HB_L) | RB(R_IND_FR), 150, 60}, {RB(R_HB_R) | RB(R_IND_FL), 150, 60}};
/* UK Covert X: the owner's own pattern (2026-11-18), from docs/MSTROBE_CUSTOM_PATTERNS.md's template. */
static const struct role_step covert[] = {
    {RB(R_HB_L), 120, 50}, {RB(R_HB_L), 120, 50}, {RB(R_IND_FL) | RB(R_MIR_R), 120, 60},
    {RB(R_HB_R), 120, 50}, {RB(R_HB_R), 120, 50}, {RB(R_IND_FR) | RB(R_MIR_L), 120, 60}};
static const struct role_step rear_wigwag[] = {{RB(R_BRAKE_L), 250, 80}, {RB(R_BRAKE_R), 250, 80}};
/* Rear chase: Side chase's timing on the rear indicators (only used inside Custom, under the front Side chase). */
static const struct role_step rear_chase[] = {{RB(R_IND_RL), 400, 150}, {RB(R_IND_RR), 400, 150}};
struct side_pattern { const struct role_step *steps; unsigned count, repeats; };
static const struct side_pattern side_patterns[] = {
    {wigwag, 2, 8},   /* 4: Wig-wag - left and right high beam alternating */
    {chase, 2, 6},    /* 5: Side chase - the left side's indicators, then the right side's */
    {police, 2, 10},  /* 6: Police - high beam on one side with the other side's front indicator */
    {covert, 6, 10},  /* 7: UK Covert X - double high beam flash, then front indicator + opposite mirror */
    {rear_wigwag, 2, 8}   /* 8: Rear wig-wag - left and right brake light alternating (rear module) */
};
/* '9' Custom (owner, 2026-11-19): Wig-wag and Side chase together, front and rear at the same time - the brake
 * lights follow the high beams, the rear indicators follow the front ones. No output is in two of these. */
static const struct side_pattern custom_parts[] = {{wigwag, 2, 8}, {chase, 2, 6}, {rear_wigwag, 2, 8}, {rear_chase, 2, 6}};
enum { CUSTOM = 5 };

/* Everything this run switched on goes off and control is handed back, the family's way:
 *  A/B: today's offs (every side output, FL when swapped, a BDC's rear outputs), then any other output used; a BDC
 *       also gets 2F 45 01 00 <id> 00 per output used (the G11's form; a module that does not use it refuses it as
 *       a wrong length), then 2F 45 01 00; family A's REM rear outputs go off after it (2E has no hand back).
 *  D:   2F 01 <id> 00 for each FRM3 output used (each step already switched its own off, except the xenon shutter). */
static void side_off_all(struct diag_link *link, int rear) {
    static const unsigned char give_back[] = {0x2f, 0x45, 0x01, 0x00};
    unsigned i, k;
    if (family == FAM_FRM) {
        for (i = 0; i < used_n; ++i) {
            const unsigned char back[] = {0x2f, 0x01, (unsigned char)(used_out[i] & 0xFFu), 0x00};
            const unsigned char ok[] = {0x6f, 0x01};
            unsigned char reply[64];
            if (used_out[i] == (ROLE_FRM | 0x0D)) (void)frm_set(link, 0x0D, 0);   /* the xenon shutter stayed open until now */
            if ((used_out[i] & (ROLE_FRM | ROLE_LED)) == ROLE_FRM) (void)request(link, 0x72, back, sizeof back, ok, sizeof ok, reply);
        }
        led_close(link);
        return;
    }
    if (family == FAM_G05) {   /* every output used off, then all handed back at once */
        for (i = 0; i < used_n; ++i)
            if (!(used_out[i] & (ROLE_D542 | ROLE_LED))) (void)side_set(link, used_out[i], 0);
        g05_release(link);
        led_close(link);
        return;
    }
    for (i = 0; i < sizeof side_outputs; ++i) (void)output_set(link, side_outputs[i], 0);
    if (high_beam_swapped) { (void)output_set(link, 0x07, 0); (void)output_set(link, 0x08, 0); }
    /* BDC: the rear lamps are in the same module, so off before control is handed back */
    for (i = 0; rear && family == FAM_BDC && i < sizeof rear_outputs; ++i) (void)side_set(link, rear_outputs[i], 0);
    for (i = 0; i < used_n; ++i) {   /* outputs the patterns above don't use (the new roles) */
        unsigned c = used_out[i];
        int listed = c == 0x07 || c == 0x08 || (c & (ROLE_D542 | ROLE_LED)) || (c & REAR_BIT && family == FAM_FEM);
        for (k = 0; k < sizeof side_outputs; ++k) listed |= c == side_outputs[k];
        for (k = 0; rear && k < sizeof rear_outputs; ++k) listed |= c == rear_outputs[k];
        if (!listed) (void)side_set(link, c, 0);
    }
    for (i = 0; family == FAM_BDC && i < used_n; ++i) {
        const unsigned char back[] = {0x2f, 0x45, 0x01, 0x00, (unsigned char)(used_out[i] & 0x7Fu), 0x00};
        if (!(used_out[i] & (ROLE_D542 | ROLE_LED))) (void)io_control(link, back, sizeof back);
    }
    (void)io_control(link, give_back, sizeof give_back);
    for (i = 0; rear && family == FAM_FEM && i < sizeof rear_outputs; ++i) (void)side_set(link, rear_outputs[i], 0);
    for (i = 0; family == FAM_FEM && i < used_n; ++i) {   /* REM outputs beyond the six above */
        unsigned c = used_out[i];
        int listed = !(c & REAR_BIT) || (c & ROLE_LED);
        for (k = 0; k < sizeof rear_outputs; ++k) listed |= c == rear_outputs[k];
        if (!listed) (void)side_set(link, c, 0);
    }
    led_close(link);
}

static int pattern_uses_rear(const struct side_pattern *pat) {
    unsigned i, r;
    for (i = 0; i < pat->count; ++i)
        for (r = 0; r < R_COUNT; ++r)
            if ((pat->steps[i].on & RB(r)) && role_is_rear(r)) return 1;
    return 0;
}

static int uses_rear(unsigned which) {
    unsigned i;
    if (which != CUSTOM) return pattern_uses_rear(&side_patterns[which]);
    for (i = 0; i < sizeof custom_parts / sizeof custom_parts[0]; ++i)
        if (pattern_uses_rear(&custom_parts[i])) return 1;
    return 0;
}

/* Any role of the pattern still has an output on this car. */
static int pattern_usable(const struct side_pattern *pat) {
    unsigned i;
    unsigned codes[STEP_MAX];
    unsigned char roles[STEP_MAX];
    for (i = 0; i < pat->count; ++i) if (step_codes(pat->steps[i].on, codes, roles)) return 1;
    return 0;
}

/* NRC 31/12 on a lamp: not fitted, use the role's next choice. Not on family A's REM: there a 31 means its 2E service
 * is refused as a whole, which ends the pattern as before (car-proven F22 behaviour, golden logs). */
static int optional_refusal(int rc, unsigned code) {
    return (rc == 0x31 || rc == 0x12) && !(family == FAM_FEM && (code & REAR_BIT));
}

/* A lamp on. One late or lost answer asks again instead of ending the whole pattern (issue 59: Police, 750Li). */
static int lamp_on(struct diag_link *link, unsigned code) {
    const int rc = side_set(link, code, 1);
    return rc == -1 && !cancelled ? side_set(link, code, 1) : rc;
}

static unsigned char role_show(struct diag_link *link, const struct role_step *steps, unsigned count, unsigned repeats,
                               int rear, unsigned number) {
    const struct side_pattern pat = {steps, count, repeats};
    unsigned r, i, k, any = 0;
    if (cancelled || !emit('S')) return 0;
    if (!pattern_usable(&pat)) return 'L';   /* nothing on this car for any step */
    for (r = 0; r < repeats && !cancelled; ++r) {
        if (!pattern_usable(&pat)) break;   /* nothing left to light: do not play the pattern dark */
        for (i = 0; i < count && !cancelled; ++i) {
            const struct role_step *st = &steps[i];
            unsigned codes[STEP_MAX], n, lit = 0;
            unsigned char roles[STEP_MAX];
            int failed = 0;
            n = step_codes(st->on, codes, roles);
            if (!n) {   /* a step with no lamp on this car is skipped; a pattern left with none ends */
                if (!pattern_usable(&pat)) break;
                continue;
            }
            step_on_ms = st->on_ms;
            for (k = 0; k < n;) {
                int rc = lamp_on(link, codes[k]);
                if (rc == 0) { ++lit; ++any; ++k; continue; }
                if (optional_refusal(rc, codes[k])) {   /* not fitted: the role's next choice, or none */
                    unsigned again, j;
                    mark_refused(codes[k]);
                    again = role_code(roles[k]);
                    for (j = 0; j < n && codes[j] != again; ++j) {}
                    if (again && j == n) { codes[k] = again; continue; }
                    for (j = k; j + 1 < n; ++j) { codes[j] = codes[j + 1]; roles[j] = roles[j + 1]; }
                    --n;
                    continue;
                }
                failed = rc;
                break;
            }
            if (lit) {
                unsigned bits = 0;
                for (k = 0; k < lit; ++k) bits |= role_layer(roles[k]);
                emit_layers(bits);
            }
            if (!failed) { keep_session(link); wait_until(bd_mono_ms() + st->on_ms / MSTROBE_TIME_DIV); }
            for (k = 0; k < n; ++k) (void)side_set(link, codes[k], 0);   /* always, even after SIGTERM */
            (void)emit(0);
            if (failed) {
                side_off_all(link, rear);
                if (cancelled) return 0;
                diag_link_event(link, "mstrobe side pattern %u: lamp on -> %s %02X", number,
                                failed > 0 ? "NRC" : "no answer", failed > 0 ? (unsigned)failed : 0u);
                if (failed > 0) { (void)emit('!'); (void)emit((unsigned char)failed); return 0; }
                return 'N';
            }
            wait_until(bd_mono_ms() + st->gap_ms / MSTROBE_TIME_DIV);
        }
        if (i < count && !cancelled) break;   /* stopped early: nothing left to light */
    }
    side_off_all(link, rear);   /* belt and braces, and control handed back */
    return cancelled ? 0 : any ? 'D' : 'L';
}

/* Several side patterns at the same time, each on its own timing (owner's "Custom", 2026-11-19: Wig-wag and Side
 * chase merged, front and rear). Every on/off of all of them is laid on one timeline (ms from the start) and run in
 * time order against the start time, so request delays do not add up. They must not share an output. Same rules as
 * role_show: every on gets its off, a refusal or a stop switches everything off; NRC 31/12 moves that role on. */
struct overlay_event { unsigned t; unsigned short code; unsigned char role, on; };
enum { OVERLAY_MAX = 256 };

static unsigned overlay_events(const struct side_pattern *pat, struct overlay_event *ev, unsigned n) {
    unsigned r, i, k, t = 0;
    for (r = 0; r < pat->repeats; ++r)
        for (i = 0; i < pat->count; ++i) {
            const struct role_step *st = &pat->steps[i];
            for (k = 0; k < R_COUNT && n + 2 <= OVERLAY_MAX; ++k) {
                if (!(st->on & RB(k))) continue;
                ev[n].t = t; ev[n].role = (unsigned char)k; ev[n].on = 1; ++n;
                ev[n].t = t + st->on_ms; ev[n].role = (unsigned char)k; ev[n].on = 0; ++n;
            }
            t += st->on_ms + st->gap_ms;
        }
    return n;
}

static unsigned char side_overlay(struct diag_link *link, const struct side_pattern *parts, unsigned count, int rear) {
    static struct overlay_event ev[OVERLAY_MAX];
    unsigned n = 0, i, j, bits = 0;
    uint64_t start;
    for (i = 0; i < count; ++i) n = overlay_events(&parts[i], ev, n);
    for (i = j = 0; i < n; ++i) {   /* only the lamps this car has */
        unsigned code = role_code(ev[i].role);
        if (!code) continue;
        ev[j] = ev[i];
        ev[j++].code = (unsigned short)code;
    }
    n = j;
    if (!n) { if (cancelled || !emit('S')) return 0; return 'L'; }
    for (i = 1; i < n; ++i) {   /* by time, offs before ons at the same moment */
        struct overlay_event e = ev[i];
        for (j = i; j > 0 && (ev[j - 1].t > e.t || (ev[j - 1].t == e.t && ev[j - 1].on > e.on)); --j) ev[j] = ev[j - 1];
        ev[j] = e;
    }
    if (cancelled || !emit('S')) return 0;
    led_waited = 0;
    start = bd_mono_ms();
    for (i = 0; i < n && !cancelled;) {
        unsigned t = ev[i].t;
        keep_session(link);
        wait_until(start + t / MSTROBE_TIME_DIV);
        if (cancelled) break;
        for (; i < n && ev[i].t == t; ++i) {
            int rc;
            if (!ev[i].code) continue;   /* a role with nothing left */
            step_on_ms = 0;
            if (ev[i].on && (ev[i].code & ROLE_D542))   /* timed: as long as this event's off is away */
                for (j = i + 1; j < n; ++j)
                    if (!ev[j].on && ev[j].role == ev[i].role) { step_on_ms = ev[j].t - t; break; }
            rc = ev[i].on ? lamp_on(link, ev[i].code) : side_set(link, ev[i].code, 0);
            start += led_waited;   /* a slow headlight held everything up: the rest keeps its spacing */
            led_waited = 0;
            if (rc != 0 && ev[i].on && optional_refusal(rc, ev[i].code)) {   /* that role's next choice from here on */
                unsigned old = ev[i].code, again;
                mark_refused(old);
                again = role_code(ev[i].role);
                for (j = i; j < n; ++j) if (ev[j].code == old && ev[j].role == ev[i].role) ev[j].code = (unsigned short)again;
                --i;   /* this event again, with the new output (or skipped) */
                continue;
            }
            if (rc != 0 && ev[i].on) {
                side_off_all(link, rear);
                (void)emit(0);
                if (cancelled) return 0;
                diag_link_event(link, "mstrobe custom: lamp %03X on -> %s %02X", ev[i].code,
                                rc > 0 ? "NRC" : "no answer", rc > 0 ? (unsigned)rc : 0u);
                if (rc > 0) { (void)emit('!'); (void)emit((unsigned char)rc); return 0; }
                return 'N';
            }
            if (ev[i].on) bits |= role_layer(ev[i].role); else bits &= ~role_layer(ev[i].role);
        }
        if (bits) emit_layers(bits); else (void)emit(0);
    }
    side_off_all(link, rear);   /* whatever was still on (a stop), and control handed back */
    (void)emit(0);
    return cancelled ? 0 : 'D';
}

/* A pattern with rear lamps also puts the REM in its extended session first (as the rear test does) and back in
 * its default session at the end. Front-only patterns never talk to the REM. */
static unsigned char side_show(struct diag_link *link, unsigned which) {
    const unsigned char extended[] = {0x10, 0x03}, extended_ok[] = {0x50, 0x03};
    const unsigned char normal[] = {0x10, 0x01}, normal_ok[] = {0x50, 0x01};
    unsigned char reply[64], result;
    int rear;
    if ((which >= sizeof side_patterns / sizeof side_patterns[0] && which != CUSTOM) || cancelled) return 0;
    rear = uses_rear(which);
    read_fitted(link, rear);
    used_n = 0;
    led_link = link;
    tp_due = bd_mono_ms() + 2000;
    /* Family A: the rear lamps are in the REM, which needs its own session. A BDC has them in the one module. */
    if (rear && family == FAM_FEM &&
        request(link, REM_ADDR, extended, sizeof extended, extended_ok, sizeof extended_ok, reply) < 2)
        return 'E';
    result = which == CUSTOM ? side_overlay(link, custom_parts, sizeof custom_parts / sizeof custom_parts[0], rear)
                             : role_show(link, side_patterns[which].steps, side_patterns[which].count,
                                         side_patterns[which].repeats, rear, which + 4);
    if (rear && family == FAM_FEM) (void)request(link, REM_ADDR, normal, sizeof normal, normal_ok, sizeof normal_ok, reply);
    return result;
}

/* Patterns 10-39 (src/mstrobe_patterns.h), played once through role_show. Morse Badge reads the installer's car
 * choice (MStrobe-badge, one line); random ones are seeded from MSTROBE_SEED (host tests) or the time and pid. */
static char badge_file[256] = "";   /* next to this program (main); started without a path: no file, so "M" */
static unsigned char new_show(struct diag_link *link, unsigned id) {
    static struct role_step steps[PATTERN_MAX_STEPS];
    const unsigned char extended[] = {0x10, 0x03}, extended_ok[] = {0x50, 0x03};
    const unsigned char normal[] = {0x10, 0x01}, normal_ok[] = {0x50, 0x01};
    unsigned char reply[64], result;
    char line[32] = "", badge[7];
    const char *seed = getenv("MSTROBE_SEED");
    uint32_t rng = seed ? (uint32_t)strtoul(seed, 0, 10) : (uint32_t)time(0) ^ ((uint32_t)getpid() << 16);
    unsigned n = 0, i, r;
    int rear = 0;
    FILE *f = fopen(badge_file, "r");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    badge_clean(line, badge);
    while (n < PATTERN_MAX_STEPS && pattern_step(id, n, &rng, badge, &steps[n])) ++n;
    for (i = 0; i < n; ++i)
        for (r = 0; r < R_COUNT; ++r) if ((steps[i].on & RB(r)) && role_is_rear(r)) rear = 1;
    if (cancelled) return 0;
    read_fitted(link, rear);
    used_n = 0;
    led_link = link;
    tp_due = bd_mono_ms() + 2000;
    if (rear && family == FAM_FEM &&
        request(link, REM_ADDR, extended, sizeof extended, extended_ok, sizeof extended_ok, reply) < 2)
        return 'E';
    diag_link_event(link, "mstrobe pattern %u %s (family %c%s)", id, pattern_name(id), family,
                    family == FAM_FEM ? "" : ", not car-tested");
    result = role_show(link, steps, n, 1, rear, id);
    if (rear && family == FAM_FEM) (void)request(link, REM_ADDR, normal, sizeof normal, normal_ok, sizeof normal_ok, reply);
    return result;
}

/* --rear-test (owner's request 2026-11-18: rear brake light left / right). The module scan (pull 22:14) found
 * the rear module (REM) at 0x72: 22 F150 = 0F16C0 (the FEM is 0F16B0) and 22 4500 = 16 bytes, which fit rem_20.prg's
 * STATUS_LEUCHTENAUSGANG_DIGITAL result order exactly (tail 1 L/R on, plate light on, everything else off, with the
 * lights on). Each step switches one rear output on, reads 22 4500 back, and switches it off again.
 * Service: rem_20's comment says 2E 45 01 <id> <0|1>. The FEM's comment said 2E too, but the FEM refused 2E (NRC 31)
 * and accepted 2F 45 01 03 <id> <0|1>. So 2F is tried first; if the REM refuses it, 2E once; whichever the REM
 * accepts is used for the rest of the run. Every "on" is followed by its "off", every output is switched off at
 * the end, control is handed back (2F 45 01 00, after 2F only), and the REM is returned to its default session. */
enum { REM_ECU = 0x72, REAR_ON_MS = 1000, REAR_GAP_MS = 800, REAR_ROUNDS = 2 };
/* Where the rear lamps are: the REM (family A) or the BDC itself (family B). */
static unsigned rear_ecu(void) { return one_body() ? 0x40u : (unsigned)REM_ECU; }
static const struct { unsigned char element; const char *name; } rear_steps[] = {
    {0x18, "BL_L"}, {0x19, "BL_R"}, {0x20, "FRA_H_L"}, {0x21, "FRA_H_R"}, {0x1E, "RFS_L"}, {0x1F, "RFS_R"}
};
enum { REAR_STEPS = sizeof rear_steps / sizeof rear_steps[0] };

/* 0 accepted, an NRC, or -1 no answer. */
static int rear_set(struct diag_link *link, unsigned service, unsigned output, unsigned on) {
    const unsigned char io[] = {0x2f, 0x45, 0x01, 0x03, (unsigned char)output, (unsigned char)(on ? 1 : 0)};
    const unsigned char wr[] = {0x2e, 0x45, 0x01, (unsigned char)output, (unsigned char)(on ? 1 : 0)};
    const unsigned char io_ok[] = {0x6f, 0x45, 0x01}, wr_ok[] = {0x6e, 0x45, 0x01};
    unsigned char reply[64];
    unsigned negative = 0;
    int n;
    if (family == FAM_G05) return output_set(link, output, on);
    n = service == 0x2f
        ? diag_link_request(link, rear_ecu(), io, sizeof io, io_ok, sizeof io_ok, reply, sizeof reply, REQUEST_TIMEOUT_MS, &negative)
        : diag_link_request(link, rear_ecu(), wr, sizeof wr, wr_ok, sizeof wr_ok, reply, sizeof reply, REQUEST_TIMEOUT_MS, &negative);
    if (n >= 3) return 0;
    if (n == -2) return negative ? (int)negative : -1;
    return -1;
}

static void rear_off(struct diag_link *link, unsigned service) {
    static const unsigned char give_back[] = {0x2f, 0x45, 0x01, 0x00}, ok[] = {0x6f, 0x45, 0x01};
    unsigned char reply[64];
    unsigned negative, i;
    if (!service) return;   /* nothing was accepted, so nothing is on */
    for (i = 0; i < REAR_STEPS; ++i) (void)rear_set(link, service, rear_steps[i].element, 0);
    if (family == FAM_G05) { g05_release(link); return; }
    if (service == 0x2f)
        (void)diag_link_request(link, rear_ecu(), give_back, sizeof give_back, ok, sizeof ok, reply, sizeof reply,
                                REQUEST_TIMEOUT_MS, &negative);
}

static void rear_log_states(struct diag_link *link, unsigned i) {
    const int g05 = family == FAM_G05;
    const unsigned char req[] = {0x22, g05 ? 0xe3 : 0x45, g05 ? 0xb9 : 0x00}, ok[] = {0x62, req[1], req[2]};
    unsigned char reply[64];
    char hex[2 * sizeof reply + 1];
    unsigned negative = 0, k;
    int n = diag_link_request(link, rear_ecu(), req, sizeof req, ok, sizeof ok, reply, sizeof reply, 1000, &negative);
    hex[0] = 0;
    for (k = 3; n > 3 && k < (unsigned)n; ++k) snprintf(hex + 2 * (k - 3), 3, "%02X", reply[k]);
    diag_link_event(link, "mstrobe rear %02X %s on: 4500=%s", rear_steps[i].element, rear_steps[i].name,
                    n > 3 ? hex : "no answer");
}

static unsigned char rear_test(struct diag_link *link) {
    const unsigned char ident[] = {0x22, 0xf1, 0x50}, ident_ok[] = {0x62, 0xf1, 0x50};
    const unsigned char extended[] = {0x10, 0x03}, extended_ok[] = {0x50, 0x03};
    const unsigned char normal[] = {0x10, 0x01}, normal_ok[] = {0x50, 0x01};
    unsigned char reply[64], result = 0;
    unsigned service = 0, round, i;
    if (request(link, rear_ecu(), ident, sizeof ident, ident_ok, sizeof ident_ok, reply) < 3) return 'U';
    if (request(link, rear_ecu(), extended, sizeof extended, extended_ok, sizeof extended_ok, reply) < 2) return 'E';
    if (cancelled || !emit('R')) goto done;
    for (round = 0; round < REAR_ROUNDS && !cancelled && !result; ++round) {
        for (i = 0; i < REAR_STEPS && !cancelled; ++i) {
            int rc;
            (void)emit('#');
            (void)emit((unsigned char)i);
            if (service) rc = rear_set(link, service, rear_steps[i].element, 1);
            else {
                int first = rear_set(link, 0x2f, rear_steps[i].element, 1);
                rc = first;
                if (first == 0) service = 0x2f;
                else if (first > 0) {   /* refused: the other service once */
                    rc = rear_set(link, 0x2e, rear_steps[i].element, 1);
                    if (rc == 0) service = 0x2e;
                    diag_link_event(link, "mstrobe rear test: 2F 45 01 03 %02X 01 -> NRC %02X; 2E 45 01 %02X 01 -> %s %02X",
                                    rear_steps[i].element, (unsigned)first, rear_steps[i].element,
                                    rc == 0 ? "OK" : rc > 0 ? "NRC" : "no answer", rc > 0 ? (unsigned)rc : 0u);
                }
                if (service) diag_link_event(link, "mstrobe rear test: the REM accepts service %02X", service);
            }
            if (rc != 0) {
                /* No answer to the very first 2F may still have switched it: switch off with 2F too. */
                rear_off(link, service ? service : rc < 0 ? 0x2fu : 0u);
                diag_link_event(link, "mstrobe rear test: %02X %s on -> %s %02X", rear_steps[i].element,
                                rear_steps[i].name, rc > 0 ? "NRC" : "no answer", rc > 0 ? (unsigned)rc : 0u);
                if (rc > 0) { (void)emit('!'); (void)emit((unsigned char)rc); }
                else result = 'N';
                service = 0;
                goto done;
            }
            emit_layers(layer_bit(0x80u | rear_steps[i].element));
            if (round == 0) rear_log_states(link, i);
            wait_until(bd_mono_ms() + REAR_ON_MS);
            rc = rear_set(link, service, rear_steps[i].element, 0);   /* always, even after SIGTERM */
            (void)emit(0);
            if (rc != 0) { result = 'N'; break; }
            wait_until(bd_mono_ms() + REAR_GAP_MS);
        }
    }
    rear_off(link, service);
    service = 0;
    diag_link_event(link, "mstrobe rear test: %s", cancelled ? "stopped" : result ? "failed" : "completed");
    if (!result && !cancelled) result = 'D';
done:
    rear_off(link, service);
    (void)request(link, rear_ecu(), normal, sizeof normal, normal_ok, sizeof normal_ok, reply);
    return cancelled ? 0 : result;
}

static unsigned char standstill(struct diag_link *link) {
    const unsigned char speed[] = {0x01, 0x0d}, speed_ok[] = {0x41, 0x0d};
    unsigned char reply[64];
    if (request(link, 0x12, speed, sizeof speed, speed_ok, sizeof speed_ok, reply) != 3) return 'V';
    return reply[2] == 0 ? 'Z' : 'M';
}

/* --vehicle-probe: engine speed the normal way (OBD PID 0C over HSFZ), next to 05.00.CD0. -1 when unread. */
static int probe_rpm(void *u) {
    const unsigned char rpm[] = {0x01, 0x0c}, rpm_ok[] = {0x41, 0x0c};
    unsigned char reply[64];
    if (cancelled) return -1;
    if (request((struct diag_link *)u, 0x12, rpm, sizeof rpm, rpm_ok, sizeof rpm_ok, reply) != 4) return -1;
    return (reply[2] * 256 + reply[3]) / 4;
}

int main(int argc, char **argv) {
    const char *host = 0, *pattern = 0;
    int identify_only = 0, stopped_only = 0, high_beam = 0, over_most = 0, scan_only = 0, rear = 0;
    int vehicle = 0, subscribe = 0;
    unsigned port = 6801;
    int i;
    unsigned char result;
    {
        const char *slash = strrchr(argv[0], '/');
        if (slash) snprintf(badge_file, sizeof badge_file, "%.*s/MStrobe-badge", (int)(slash - argv[0]), argv[0]);
    }
    struct diag_link_cfg config;
    struct diag_link link;
    struct sigaction action;

    if (argc == 2 && !strcmp(argv[1], "--hmi-trace")) return hmi_trace_sink();   /* shared trace writer */
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--host") && i + 1 < argc) host = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--identify")) identify_only = 1;
        else if (!strcmp(argv[i], "--scan")) scan_only = 1;
        else if (!strcmp(argv[i], "--vehicle-probe")) vehicle = 1;
        else if (!strcmp(argv[i], "--subscribe")) subscribe = 1;
        else if (!strcmp(argv[i], "--high-beam-test")) high_beam = 1;
        else if (!strcmp(argv[i], "--rear-test")) rear = 1;
        else if (!strcmp(argv[i], "--most")) over_most = 1;
        else if (!strcmp(argv[i], "--stopped")) stopped_only = 1;
        else if (!strcmp(argv[i], "--track")) track = 1;
        else if (!pattern) pattern = argv[i];
        else return 2;
    }
    if (subscribe && !vehicle) return 2;
    if (vehicle && (identify_only + scan_only + stopped_only + high_beam + rear + over_most + (pattern != 0) + track))
        return 2;
    if (vehicle) {
        /* Vehicle data on MOST (most_vehicle.c). The OBD comparison uses plain HSFZ only, so the probe's DSI
           client is the only one in this process. Without a gateway the probe still runs, without OBD. */
        int obd = 0;
        memset(&config, 0, sizeof config);
        config.host = host;
        config.port = port;
        config.transport = DIAG_HSFZ;
        config.kind = DIAG_ONESHOT;
        config.dsi_name = "mstrobe";
        diag_link_signals();
        memset(&action, 0, sizeof action);
        action.sa_handler = stop;
        sigemptyset(&action.sa_mask);
        sigaction(SIGTERM, &action, 0);
        sigaction(SIGINT, &action, 0);
        if (host && port && port <= 65535) {
            diag_link_init(&link, &config);
            obd = diag_link_reserve_oneshot(&link) && connect_with_retry(&link);
        }
        printf("PROBE OBD engine speed for comparison: %s\n", obd ? "available (HSFZ)" : "not available");
        vehicle_probe(15, subscribe, obd ? probe_rpm : 0, &link, &cancelled);   /* 2 x 15 s: inside the pull's 45 s */
        if (host && port && port <= 65535) diag_link_close(&link);
        return 0;
    }
    if (over_most && (!identify_only || host)) return 2;
    if (scan_only && (over_most || identify_only + stopped_only + high_beam + rear + (pattern != 0) || track)) return 2;
    if (scan_only) identify_only = 1;   /* the same read-only HSFZ link as --identify */   /* --most: read-only identify, no gateway */
    if ((!host && !over_most) || !port || port > 65535 ||
        identify_only + stopped_only + high_beam + rear + (pattern != 0) != 1 ||
        (track && !pattern)) return 2;
    /* 0-9, or 10-39 as two digits (no leading zero) */
    if (pattern && !((strlen(pattern) == 1 && pattern[0] >= '0' && pattern[0] <= '9') ||
                     (strlen(pattern) == 2 && pattern[0] >= '1' && pattern[0] <= '3' && pattern[1] >= '0' && pattern[1] <= '9')))
        return 2;

    memset(&config, 0, sizeof config);
    config.host = host;
    config.port = port;
    config.transport = over_most ? DIAG_MOST : identify_only ? DIAG_HSFZ : DIAG_AUTO;
    config.any_ecu = over_most || !identify_only;   /* the FEM (and EGS) are not the DME */
    config.kind = DIAG_ONESHOT;
    config.dsi_name = "mstrobe";
    diag_link_signals();
    memset(&action, 0, sizeof action);
    action.sa_handler = stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, 0);
    sigaction(SIGINT, &action, 0);
    diag_link_init(&link, &config);
    if (!diag_link_reserve_oneshot(&link)) result = 'B';
    else if (!connect_with_retry(&link)) {
        result = cancelled ? 0 : 'G';
        if (over_most && result) {
            printf("MOST tunnel could not be opened (see MOST-events.txt for why)\n");
            result = 0;
        }
    }
    else if (cancelled) result = 0;
    else if (!identify_only && diag_link_on_most(&link) && !emit('O')) result = 0;   /* 'O': via MOST */
    else if (identify_only) {
        if (scan_only) scan_modules(&link); else if (over_most) most_identify(&link); else identify(&link);
        diag_link_close(&link);
        return 0;
    }
    else if (stopped_only) result = standstill(&link);
    else if (!detect(&link)) result = 'U';
    else if (family == FAM_FRM && (high_beam || rear)) result = 'X';   /* the FEM / REM tests only */
    else if (MSTROBE_GATES && !track && (result = parking_status(&link)) != 0) {
        /* Neither the diagnostic session nor the lamps have been changed. */
    } else if (cancelled) {
        result = 0;
    } else if (rear) {
        result = rear_test(&link);   /* the REM only: the FEM's session is not touched */
    } else {
        unsigned char reply[64];
        const unsigned char extended[] = {0x10, 0x03}, extended_ok[] = {0x50, 0x03};
        const unsigned char normal[] = {0x10, 0x01}, normal_ok[] = {0x50, 0x01};
        int session = request(&link, lamp_ecu(), extended, sizeof extended, extended_ok, sizeof extended_ok, reply);
        result = session < 2 ? 'E' : high_beam ? high_beam_test(&link)
               : pattern[1] ? new_show(&link, (unsigned)atoi(pattern))
               : pattern[0] >= '4' ? side_show(&link, (unsigned)(pattern[0] - '4'))
               : show(&link, (unsigned)(pattern[0] - '0'));
        /* Even a timed-out session request may have reached the FEM. */
        (void)request(&link, lamp_ecu(), normal, sizeof normal, normal_ok, sizeof normal_ok, reply);
    }
    if (result && !cancelled) (void)emit(result);
    /* GitHub #20: without this a pattern that played and one that found no lamp left the same log. D played,
       L no usable lamp, E/N refused/no answer, U module not found, X not on this car, B busy, G no gateway. */
    if (stopped_only) {} else if (result) diag_link_event(&link, "mstrobe ended: %c", result);
    else diag_link_event(&link, "mstrobe ended: %s", cancelled ? "stopped" : "refused (see above)");
    diag_link_close(&link);
    return 0;
}
