// BMW's own Sport displays page (power and torque dials) shows the Dyno's figures (2026-12-27; proven in the
// emulator on V20153I the same day). Off by default; Tools > iDrive theme > Sport displays switches it on.
//
// How: the page asks one object, CDevCarInstrumentsOfSport, for two full scales (hp, Nm) and two percentages. The object
// gets a copy of its own method table with those four entries replaced: BMW's page then draws our figures with its own
// needles. In memory only: no BMW file is changed, nothing is sent to the car, and the car's own values keep arriving
// underneath, so without a fresh torque and engine speed (5 s, the Dyno's own rule) the four entries simply answer what BMW's do.
//
// A wrong address here is a crash of iDrive, so:
//  - it acts only on a build whose table, type name, four small functions and "tell the listeners" function are exactly
//    one of kSgBuilds (each found and checked in that build's own HmiMain3D); everything is read through /proc/self/as,
//    which gives an error, never a fault;
//  - the object and its page are only touched on iDrive's own thread (tHMI_App), from BMW's CPrcTimer, which is made
//    there in onInit and only when the feature is on: switched on for the first time, it starts with the next iDrive start;
//  - a trial (SgTrial) is written to the flash before the take-over, and again before the page is refreshed for the
//    first time after it opens; two in a row that did not get through switch the feature off. (Open is what its
//    listeners say: on V20153I from iDrive's start on, on screen or not, so there both are tried at the start.)
#ifndef SPORT_GAUGE_H
#define SPORT_GAUGE_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef bool (*SgReader)(uint32_t address, void* out, size_t size);
struct SgBuild { const char* name; uint32_t table, tell; };
// table: the object's method table for this interface; tell: BMW's "tell the listeners of this signal". Everything else
// (field offsets, the class's code) is the same in all of them. iDrive versions share a build: 007_022_002 is also V20153I.
static const SgBuild kSgBuilds[] = {
    {"006_006_006", 0x02e4bd9cu, 0x00274508u}, {"006_025_001", 0x02c49a3cu, 0x002758d8u},
    {"006_027_001", 0x02c5e7ccu, 0x00275ac4u}, {"006_072_002", 0x02dc49acu, 0x00276550u},
    {"007_001_016", 0x02ccc69cu, 0x00276850u}, {"007_005_013", 0x02ccd934u, 0x00276848u},
    {"007_007_008", 0x02ccd9fcu, 0x00276848u}, {"007_022_002", 0x02cd86dcu, 0x00276870u},
    {"007_030_001", 0x02d1cbfcu, 0x00277b54u}, {"007_039_008", 0x02d40874u, 0x00277c9cu},
    {"007_047_001", 0x02d439bcu, 0x00277e0cu}, {"007_049_001", 0x02e8be7cu, 0x00277f94u}};
enum { kSgBuildCount = sizeof kSgBuilds / sizeof kSgBuilds[0], kSgTableWords = 13 };   // offset-to-top, type information, 11 methods
static const uint32_t kSgInterfaceAt = 0x18u, kSgScaleSignal = 0x1cu, kSgPercentSignal = 0x28u;   // in the object

static inline bool sg_table_ok(SgReader read, const SgBuild& b) {
    static const char kType[] = "25CDevCarInstrumentsOfSport";
    static const uint32_t kTell[7] = {0xe92d4830u, 0xe28db00cu, 0xe24dd010u, 0xe1a04000u, 0xe5d03008u, 0xe3530000u, 0x0a000009u};
    uint32_t t[kSgTableWords], w[7], name = 0;
    char type[sizeof kType];
    if (!read(b.table - 8u, t, sizeof t) || t[0] != 0u - kSgInterfaceAt) return false;
    if (!read(t[1] + 4u, &name, 4u) || !read(name, type, sizeof type) || memcmp(type, kType, sizeof type) != 0) return false;
    for (unsigned i = 0; i < 4u; ++i) if (!read(t[2u + 3u + i], w, 4u) || w[0] != 0xe2400018u) return false;   // sub r0, r0, #0x18
    return read(b.tell, w, sizeof w) && memcmp(w, kTell, sizeof w) == 0;
}
static inline const SgBuild* sg_select_build(SgReader read) {
    for (unsigned b = 0; b < kSgBuildCount; ++b) if (sg_table_ok(read, kSgBuilds[b])) return &kSgBuilds[b];
    return 0;
}

// What the Dyno last knew. Written by Drive's own thread, read on iDrive's: whole words only.
struct SgLive { volatile uint32_t nm, rpm, at, topHp, topNm, valid, setHp, setNm; };   // set: chosen in Tools, 0 = automatic
enum { kSgFreshMs = 5000 };
struct SgShown { bool ours; uint32_t v[4]; };   // v: full scale hp, full scale Nm, % hp, % Nm (the table's order)

// The dial's full scale: the car's own, or the next hundred over the Dyno's peak when that is more (a tuned car).
static inline uint32_t sg_scale(uint32_t car, uint32_t top) { return top > car ? (top + 99u) / 100u * 100u : car; }
// The full scales chosen on Tools' Sport displays page, "hp Nm", 0 = automatic (mtools_plugin.cpp kTopFile); no file or
// anything a dial could not show: automatic.
static inline void sg_read_set(const char* path, SgLive* live) {
    unsigned v[2] = {0u, 0u};
    FILE* f = fopen(path, "r");
    if (f) { if (fscanf(f, "%4u %4u", &v[0], &v[1]) != 2) v[0] = v[1] = 0u; fclose(f); }
    live->setHp = v[0] >= 100u && v[0] <= 2000u ? v[0] : 0u;
    live->setNm = v[1] >= 100u && v[1] <= 2000u ? v[1] : 0u;
}
static inline SgShown sg_values(uint32_t carHp, uint32_t carNm, const SgLive& live, uint32_t now) {
    SgShown s;
    const uint32_t nm = live.nm, rpm = live.rpm;
    memset(&s, 0, sizeof s);
    s.ours = live.valid && now - live.at < static_cast<uint32_t>(kSgFreshMs) && carHp && carNm && carHp <= 2000u && carNm <= 2000u;
    if (!s.ours) return s;
    const double hp = nm * static_cast<double>(rpm) / 9549.0 / 0.745699872;   // the Dyno's own sum
    s.v[0] = live.setHp ? live.setHp : sg_scale(carHp, live.topHp);
    s.v[1] = live.setNm ? live.setNm : sg_scale(carNm, live.topNm);
    const double part[2] = {hp * 100.0 / s.v[0], nm * 100.0 / s.v[1]};
    for (unsigned i = 0; i < 2u; ++i) s.v[2u + i] = part[i] >= 100.0 ? 100u : static_cast<uint32_t>(part[i] + 0.5);
    return s;
}

// The setting and its trials, one small file: "1 <failed take-overs> <failed page openings>"; no file = off. Counted
// apart: a good start says nothing about the page. Drive's thread only. The switch is on MTools' Sport displays page:
// Tools writes "1 0 0" or removes the file, and restarts iDrive. Drive never makes the file again once Tools removed it;
// when Drive itself switches off, the file keeps the reason for that page (mtools_plugin.cpp has the same two values).
enum { kSgMaxTries = 2, kSgGoodMs = 20000 };
enum SgOff { kSgNotHere = -1, kSgFailed = -2 };   // not possible on this iDrive version / iDrive had restarted
enum SgStep { kSgTake = 0, kSgPage = 1 };
class SgTrial {
    const char* path_;
    bool on_, armed_, tripped_;
    unsigned tries_[2];    // in the file now
    uint64_t since_[2];    // when the running trial of each began; 0 = none
    bool write(int off = 0) {
        char tmp[160];
        if (access(path_, F_OK) != 0) { on_ = armed_ = false; return false; }   // switched off in Tools
        snprintf(tmp, sizeof tmp, "%s.tmp", path_);
        FILE* f = fopen(tmp, "w");
        if (!f) return false;
        bool ok = (off ? fprintf(f, "%d\n", off) : fprintf(f, "1 %u %u\n", tries_[0], tries_[1])) > 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;   // on the flash: a crash resets the unit
        ok = fclose(f) == 0 && ok && rename(tmp, path_) == 0;
        if (!ok) remove(tmp);
        return ok;
    }
    void good(SgStep step) { if (since_[step]) { since_[step] = 0; tries_[step] = 0; write(); } }
    void clear() { on_ = armed_ = tripped_ = false; tries_[0] = tries_[1] = 0; since_[0] = since_[1] = 0; }
public:
    explicit SgTrial(const char* path) : path_(path) { clear(); }
    bool on() const { return on_; }
    bool armed() const { return armed_; }        // the page may be refreshed
    bool tripped() const { return tripped_; }    // this start found the trial failed and switched it off
    void load() {
        clear();
        FILE* f = fopen(path_, "r");
        if (!f) return;
        const bool ok = fscanf(f, "1 %u %u", &tries_[0], &tries_[1]) == 2;
        fclose(f);
        const unsigned most = kSgMaxTries;
        on_ = ok && tries_[0] < most && tries_[1] < most;
        if (on_ || !ok) return;
        switchOff(kSgFailed);
        tripped_ = true;
    }
    void switchOff(SgOff why) { write(why); clear(); }
    // A trial starts: before the take-over, and before an opened page is refreshed. false: not written, do nothing.
    bool begin(SgStep step, uint64_t now) {
        ++tries_[step];
        if (!write()) { --tries_[step]; return false; }
        since_[step] = now ? now : 1u;
        return true;
    }
    void done() { if (on_) { good(kSgTake); good(kSgPage); } }   // iDrive ends in good order: not a failed start
    // open: BMW's page is on screen. taken: the object has our table.
    void tick(uint64_t now, bool taken, bool open) {
        if (!on_) return;
        const uint64_t enough = kSgGoodMs;
        if (taken && since_[kSgTake] && now - since_[kSgTake] >= enough) good(kSgTake);
        if (open && !armed_) { armed_ = begin(kSgPage, now); return; }
        if (!open) armed_ = false;
        if (since_[kSgPage] && (!open || now - since_[kSgPage] >= enough)) good(kSgPage);
    }
};

#if defined(__QNX__) && !defined(SG_HOST_TEST)
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/types.h>
#include <time.h>

namespace sg {
typedef void (*OnTimer)(void*);
typedef void* (*GetCache)(const char*);
typedef int (*Listeners)(const void*);
typedef uint32_t (*Get)(void*);
typedef void (*Tell)(uint32_t);
enum { kPeriodMs = 100 };
struct State {
    int as_fd;
    const SgBuild* build;
    bool ready, running;                   // everything needed is there / the timer runs
    uint32_t timer[16], target[8];         // room for BMW's CPrcTimer and the target it calls
    GetCache get_cache;
    Listeners listeners;
    volatile uint32_t want, armed;         // Drive -> iDrive's thread: keep it / the page may be refreshed
    volatile uint32_t taken, open;         // iDrive's thread -> Drive
    uint32_t part;                         // the object's interface part (object + 0x18)
    uint32_t table[kSgTableWords];         // our copy of its table
    Get car[4];                            // BMW's four functions
    SgShown shown;                         // iDrive's thread only
    uint32_t told[4], toldOurs, wait;
};
static State state = {-1, 0, false, false, {0}, {0}, 0, 0, 0, 0, 0, 0, 0, {0}, {0}, {false, {0}}, {0}, 0, 0};
static SgLive live;

static bool read_self(uint32_t address, void* out, size_t size) {
    return state.as_fd >= 0 && pread64(state.as_fd, out, size, static_cast<off64_t>(address)) == static_cast<ssize_t>(size);
}
static uint32_t word(uint32_t address) { uint32_t v = 0; return read_self(address, &v, 4u) ? v : 0u; }
static bool on_idrive_thread() {
    char name[32] = "";
    return pthread_getname_np(pthread_self(), name, sizeof name) == EOK && strcmp(name, "tHMI_App") == 0;
}
static uint32_t now_ms() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint32_t>(static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u);
}
static uint32_t ours() { return reinterpret_cast<uint32_t>(state.table + 2); }
static void look(void* self) {
    state.shown = sg_values(state.car[0](self), state.car[1](self), live, now_ms());
    if (!state.armed) state.shown.ours = false;   // our figures only once this opening's trial is written
}
template <unsigned I> static uint32_t answer(void* self) {   // BMW's page asks
    look(self);
    return state.shown.ours ? state.shown.v[I] : state.car[I](self);
}
// The object iDrive holds now, 0 = none. Only what is there already: nothing is created. iDrive's thread.
static uint32_t find() {
    void* cache = state.get_cache("IDevCarInstrumentsOfSport");
    const uint32_t get = cache ? word(word(reinterpret_cast<uint32_t>(cache)) + 8u) : 0u;
    void* entry = get ? reinterpret_cast<void* (*)(void*)>(get)(cache) : 0;
    return entry ? word(reinterpret_cast<uint32_t>(entry) + 8u) : 0u;
}
static void put_back() {
    if (state.taken && word(state.part) == ours()) *reinterpret_cast<volatile uint32_t*>(state.part) = state.build->table;
    __sync_synchronize();
    state.taken = 0;
}
static void take() {
    const uint32_t part = find();
    if (!part || word(part) != state.build->table || !read_self(state.build->table - 8u, state.table, sizeof state.table)) return;
    static const Get kAnswers[4] = {&answer<0>, &answer<1>, &answer<2>, &answer<3>};
    for (unsigned i = 0; i < 4u; ++i) {
        state.car[i] = reinterpret_cast<Get>(state.table[5u + i]);
        state.table[5u + i] = reinterpret_cast<uint32_t>(kAnswers[i]);
    }
    state.part = part;
    __sync_synchronize();
    *reinterpret_cast<volatile uint32_t*>(part) = ours();   // one aligned word: iDrive sees the old table or the new one
    state.taken = 1;
}
static void tell(uint32_t signal) { reinterpret_cast<Tell>(state.build->tell)(state.part - kSgInterfaceAt + signal); }
static void on_timer(void*) {
    if (!on_idrive_thread()) return;
    if (!state.want) {
        if (!state.taken) return;
        const bool refresh = state.open && state.armed;
        put_back();
        if (refresh) { tell(kSgScaleSignal); tell(kSgPercentSignal); }   // BMW's own figures at once
        state.open = 0;
        return;
    }
    if (!state.taken) { if (state.wait++ % 10u == 0) take(); return; }
    if (find() != state.part || word(state.part) != ours()) { state.taken = state.open = 0; return; }   // not ours any more: hands off, look again
    state.open = state.listeners(reinterpret_cast<const void*>(state.part - kSgInterfaceAt + kSgPercentSignal)) > 0;
    if (!state.open || !state.armed) { state.toldOurs = 2; return; }   // the next refresh tells everything
    look(reinterpret_cast<void*>(state.part));
    const SgShown& s = state.shown;
    if (!s.ours && !state.toldOurs) return;   // BMW's own values, which BMW refreshes itself
    const bool first = state.toldOurs == 2u || state.toldOurs != (s.ours ? 1u : 0u);
    const bool scale = first || s.v[0] != state.told[0] || s.v[1] != state.told[1];
    const bool percent = scale || s.v[2] != state.told[2] || s.v[3] != state.told[3];
    memcpy(state.told, s.v, sizeof state.told);
    state.toldOurs = s.ours ? 1u : 0u;
    if (scale) tell(kSgScaleSignal);
    if (percent) tell(kSgPercentSignal);
}
template <typename F> static F symbol(const char* name) { return reinterpret_cast<F>(dlsym(RTLD_DEFAULT, name)); }
typedef void (*Construct)(void*, unsigned);
typedef void* (*Delegate)(void*);
typedef void (*Add)(void* delegate, void* target, void* sender, OnTimer fn, int adjust);   // a member-function pointer is two words
typedef void (*Timing)(void*, int first, int period);
typedef void (*Go)(void*);
// From onInit (iDrive's own thread): what this iDrive is. Looks only; nothing is changed or started.
static bool init() {
    if (state.as_fd < 0) state.as_fd = open("/proc/self/as", O_RDONLY);
    state.build = on_idrive_thread() ? sg_select_build(read_self) : 0;
    if (!state.build) return false;
    state.get_cache = symbol<GetCache>("_ZN9hmiplugin28getInstanceCacheByIdentifierEPKc");
    state.listeners = symbol<Listeners>("_ZNK13CDelegateBase14getActiveCountEv");
    return state.ready = state.get_cache && state.listeners && symbol<Go>("_ZN9CPrcTimer4stopEv");
}
static bool running() { return state.running; }
static const char* build_name() { return state.build ? state.build->name : "unknown"; }
// From onInit too, once the trial is written.
static bool start() {
    const Construct construct = symbol<Construct>("_ZN9CPrcTimerC1Ej");
    const Delegate delegate = symbol<Delegate>("_ZN9CPrcTimer16getTimerDelegateEv");
    const Add add = symbol<Add>("_ZN13CDelegateBase4_addEP15CDelegateTargetPvMS0_FvvE");
    const Timing timing = symbol<Timing>("_ZN9CPrcTimer9setTimingEii");
    const Go go = symbol<Go>("_ZN9CPrcTimer5startEv");
    const uint32_t table = reinterpret_cast<uint32_t>(dlsym(RTLD_DEFAULT, "_ZTV15CDelegateTarget"));
    if (!state.ready || state.running || !construct || !delegate || !add || !timing || !go || !table) return false;
    state.want = 1;
    state.target[0] = table + 8u;
    construct(state.timer, 0);
    add(delegate(state.timer), state.target, state.timer, on_timer, 0);
    timing(state.timer, kPeriodMs, kPeriodMs);
    go(state.timer);
    return state.running = true;
}
static void want(bool on) { state.want = on ? 1u : 0u; }   // any thread: the timer acts on it
static void end() {   // before the library goes: BMW's table back, no callback into code that is gone
    state.want = 0;
    if (!state.running) return;
    state.running = false;
    symbol<Go>("_ZN9CPrcTimer4stopEv")(state.timer);
    const bool here = on_idrive_thread();
    if (!here) usleep(150000);   // a callback under way ends first
    put_back();
    if (!here) usleep(50000);    // and so does an answer
}
}  // namespace sg
#else
namespace sg {   // the PC tests: what iDrive would say is set by the test
struct State { bool ready, running; volatile uint32_t want, armed, taken, open; };
static State state = {false, false, 0, 0, 0, 0};
static SgLive live;
static inline bool init() { return state.ready; }
static inline bool running() { return state.running; }
static inline const char* build_name() { return state.ready ? "test" : "unknown"; }
static inline bool start() { state.want = 1; return state.running = true; }
static inline void want(bool on) { state.want = on ? 1u : 0u; }
static inline void end() { state.want = 0; state.running = false; }
}  // namespace sg
#endif
#endif
