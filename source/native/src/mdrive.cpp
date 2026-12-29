// MDrive: G-force and dyno in one app (issue #27). Trip
// and Health were dropped 2026-12-18: MLaunch and MBoost already show those; Units went with them.
// Engine Health (2026-12-19) is another
// thing: the engine computer's own misfire counts, engine-light km and temperature shares, read on demand by our
// read-only helper (src/mdrive_health_worker.c).
//
// Listens only. The G-force, torque, engine speed and road speed values come from the head unit's own car-data feed
// (cds_subscribe, the feed every app already uses for driving.gear); their JSON shapes, units and
// update rate are UNCONFIRMED until a car test, so "Show car's raw values" shows the text as it came and every value
// is traced (at most once a second per property). A recording adds the engine values from our own copy of MBoost's
// collector, run only while recording.
// Full-screen only, the MHybrid way (tools/make_mdrive.py, tools/tune_app.py):
//   ONE iDrive page (100) with a strip on the left like M Apps (2026-12-18):
//   its buttons switch the view_ (100 G-Force,
//   101 Dyno, 102 Record, 103 Health, 104 Tyres) without a page change; the top-right button's job follows the view.
// Recording (2026-12-26, summary screen): Record's "View recordings" opens view 106 (not on the
// strip), a recording's peaks in Options' grid. They are kept while its rows are written (src/mdrive_core.h md_rec)
// and saved as one line per recording in MDrive-logs/summaries.txt; the summary never reads a recording file.
// Replay (2026-12-26): Recording's second button plays that recording back on the Dyno's picture (view 107,
// not on the strip): its file is read from the tick, one row every 200 ms with one small read at most, from 5 s
// before its best run. The replay has a dyno and a graph of its own: the live Dyno, its graph and the live
// G-force never get a replayed value, and go on taking the live ones meanwhile.
// Tyres (2026-12-21, MTyres merged into MDrive): the head
// unit's own tyre values, read by mtyres-qnx (src/mtyres_worker.c, plain MOST Gets, never a Notification Set) only
// while the Tyres view is shown. Three engine readings stand down each side of the car (2026-12-24: MTyres'
// six slots), from the collector while Tyres is shown. The button opens Options (view 105, not on the strip): twelve
// buttons, each press is that setting's next step.
// Rules (MHybrid's): handlers only note presses or store values; tick() acts and is the only place files are
// written; a value not received for kStaleMs shows "--". Nothing is written to iDrive or the car.
// MTyres (2026-12-25, an individual MTyres app as well as the view in MDrive): src/mtyres.cpp is this
// file with MTYRES_APP set. Then it is the Tyres view and its Options alone, under its own name, folder, ports and
// settings file: no strip, and nothing of G-Force, Dyno, Record or Health is listened for, run or drawn.
#ifdef MTYRES_APP
#define MDRIVE_NAME "MTyres"
#else
#define MDRIVE_NAME "MDrive"
#endif
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP MDRIVE_NAME
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "gauge_core.h"
#include "mdrive_core.h"
#include "tyre_frame.h"
#ifdef MTYRES_APP
#include "dash_models_MTyres.h"
#else
#include "dash_models_MDrive.h"
#endif
#include "dash_ctl.h"
#ifndef MTYRES_APP
#include "sport_gauge.h"
#endif
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace {
const unsigned kTick = 0x4D44524Fu;      // "MDRO"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const uint64_t kWorkerRetryMs = 2000u, kStaleMs = 5000u, kTraceEveryMs = 1000u;
// Dyno: torque and engine speed count as a pair when both came within kPairMs (was kStaleMs: a new speed against
// 5 s old torque). The big numbers change at most every kShowMs so they can be read; the graph adds a column every
// kGraphMs (kCols of them: 12 s). Tyres: colder than kTyreColdC or hotter than kTyreHotC changes the line's colour.
const uint64_t kPairMs = 1000u, kShowMs = 250u, kGraphMs = 200u;
const double kGraphMinHp = 50.0;
// The user's own tyre limits (2026-12-23; these ranges 2026-12-25, for very different cars): lowest, highest,
// step and default. Temperatures in C; pressures in tenths of a bar (below the low one the line under the pressure
// is amber, above the high one red). Cold stays below hot and low below high: stepLimit passes over the rest.
struct Limit { int lo, hi, by, def; };
const Limit kColdLimit = {0, 50, 5, 25}, kHotLimit = {40, 130, 5, 80}, kLowLimit = {10, 40, 1, 18}, kHighLimit = {15, 50, 1, 32};
inline bool limitOk(const Limit& l, int v) { return v >= l.lo && v <= l.hi && (v - l.lo) % l.by == 0; }
// One step of `v`, round again past either end, until it is on the right side of its pair (`under`: v is the lower
// one). It cannot hang: the ranges always leave a value that fits, and the walk passes every value.
inline void stepLimit(int& v, const Limit& l, bool up, bool under, int pair) {
    do {
        v += up ? l.by : -l.by;
        if (v > l.hi) v = l.lo;
        if (v < l.lo) v = l.hi;
    } while (under ? v >= pair : v <= pair);
}
// The six side readings (MTyres' slots; numbers in src/boost_signals.def's order): left 1-3, right 1-3.
const unsigned kDefaultSlots[kSlots] = {BD_IAT, BD_OIL, BD_RAIL, BD_OIL_TEMP, BD_COOLANT, BD_TRANS};
// Each app its own ports and settings file, so both can be installed: our collector's frames, the tyre reader's
// frames, the screen program (src/screen_control.h).
#ifdef MTYRES_APP
const unsigned kSidePort = 42932u, kTyrePort = MTYRES_FRAME_PORT, kHomeView = 104u;
enum { kScreenControl = MTYRES_SCREEN_CONTROL_PORT, kScreenStatus = MTYRES_SCREEN_STATUS_PORT, kScreenSurface = MTYRES_SCREEN_SURFACE };
#define MDRIVE_UNITS_FILE "/MTyres-units"   // the first MTyres' own file (two values) loads too
#else
const unsigned kSidePort = 42935u, kTyrePort = TYRE_FRAME_PORT, kHomeView = 100u;
enum { kScreenControl = MDRIVE_SCREEN_CONTROL_PORT, kScreenStatus = MDRIVE_SCREEN_STATUS_PORT, kScreenSurface = MDRIVE_SCREEN_SURFACE };
#define MDRIVE_UNITS_FILE "/MDrive-tyre-units"
#endif
#ifndef MDRIVE_DIR
#define MDRIVE_DIR "/var/opt/hmi/data/ID5/Plugins/" MDRIVE_NAME "/"
#endif
#ifndef MDRIVE_DATA_DIR
#define MDRIVE_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const DashConfig kDash = {MDRIVE_NAME, MDRIVE_DIR "dash-screen-qnx", MDRIVE_DIR MDRIVE_NAME "_screen.pak",
                          kScreenControl, kScreenStatus, kScreenSurface};
const char kCollector[] = MDRIVE_DIR "mboost-collector-qnx";
const char kHealthWorker[] = MDRIVE_DIR "mdrive-health-qnx";
const char kTyreWorker[] = MDRIVE_DIR "mtyres-qnx";
// "<fahrenheit 0/1> <psi 0/1> <cold C> <hot C> <low bar x 10> <high bar x 10> <six readings>\n"; an older file ends sooner
const char kTyreUnitsFile[] = MDRIVE_DATA_DIR MDRIVE_UNITS_FILE;
const uint64_t kHealthLimitMs = 60000u;   // 20 reads over MOST take seconds; a minute means the helper is stuck
const unsigned kTextSize = 384u;   // 3x DashCtl's limit: a translated text is cut there, between letters (as src/mservice.cpp)
// The Dyno's small line: three sentences side by side. When they do not all fit (Greek, Bulgarian) the last one is
// left out whole, and a cut is never inside a letter (review 2026-12-23).
void detailLine(char* out, size_t size, const char* a, const char* b, const char* c) {
    char line[400];
    snprintf(line, sizeof line, "%s   %s   %s", a, b, c);
    if (strlen(line) >= size) snprintf(line, sizeof line, "%s   %s", a, b);
    lang_copy(out, size, line);
}
// Recording (#46): the collector's wider set while on.
const unsigned kRecordSignals[] = {BD_BOOST, BD_RPM, BD_SPEED, BD_IAT, BD_COOLANT, BD_OIL_TEMP, BD_THROTTLE, BD_TIMING,
                                   BD_AFR, BD_BATTERY};
const unsigned kRecordSignalCount = sizeof kRecordSignals / sizeof *kRecordSignals;
const unsigned kRecordMask = (1u << BD_BATTERY) | (1u << BD_BOOST) | (1u << BD_OIL_TEMP) | (1u << BD_COOLANT) | (1u << BD_RPM) | (1u << BD_SPEED) | (1u << BD_IAT) | (1u << BD_THROTTLE) |
                             (1u << BD_TIMING) | (1u << BD_AFR);
const char kSportFile[] = MDRIVE_DATA_DIR "/MDrive-sport", kSportTopFile[] = MDRIVE_DATA_DIR "/MDrive-sport-top";
const char kLogDir[] = MDRIVE_DATA_DIR "/MDrive-logs";
const uint64_t kRowMs = 200u;
const long kLogMaxBytes = 2L * 1024 * 1024;   // about 1.5 h at 5 rows a second; 5 files = 10 MB of flash at most
const unsigned kLogsKept = 5u;
#ifndef MTYRES_APP
// A recording's summary (2026-12-26, summary screen): its peaks, one short line per kept
// recording (src/mdrive_core.h md_rec_line), under 1 KB in all. Written (.tmp first) from the tick only: when a
// recording starts or stops and once a minute while it runs; never from shutdown(). No recording is read for it.
const char kSummaryFile[] = MDRIVE_DATA_DIR "/MDrive-logs/summaries.txt";
const uint64_t kSummaryEveryMs = 60000u;
// Replay: a row every kRowMs, as it was recorded. After a slow tick kReplayRows rows at most are shown in one tick
// (the replay is later by the rest: no catching up), and a tick reads once at most, as much as MDrive::rpBuf_ holds.
const unsigned kReplayRows = 3u;
#endif
// raAction ids and text models (tools/make_mdrive.py)
enum { kStrip0 = 41u, kDefaults = 47u, kButton = 50u, kTyreTemp = 52u, kRaw = 53u, kTyreCold = 54u, kTyreHot = 55u, kPressIds = 69u };   // 56-67: kOpt0, Options' buttons; 68: kOptDir
enum { kTStatus = 60u, kTButton = 61u, kTRaw = 62u, kTGLat = 64u, kTGLon = 65u, kTGPeak0 = 66u, kTKw = 71u,
       kTNm = 72u, kTRpm = 73u, kTPeakKw = 74u, kTPeakNm = 75u, kTRuns = 76u, kTRecState = 77u, kTRecFiles = 78u };
// The car-data values MDrive listens to (UNCONFIRMED keys: the raw view shows the real text).
enum { kAccel, kTorque, kRpm, kSpeed, kCdsCount };   // road speed only goes into recordings
const char* const kCdsName[kCdsCount] = {"driving.acceleration", "engine.torque", "engine.RPMSpeed", "driving.speedActual"};
const char* const kCdsKey[kCdsCount] = {"lateral", "torque", "RPMSpeed", "speedActual"};
// What can be a reading. Without one iDrive sends 65535.00 for each G-force and -1 for the torque (emulator, 2026-12-16).
const double kCdsMin[kCdsCount] = {-50, -1000, 0, 0}, kCdsMax[kCdsCount] = {50, 2000, 10000, 400};
// -1 Nm is a real value on the car (idle, 2026-12-19): only out-of-range numbers (65535) mean "no value".
inline bool cdsReading(unsigned i, double v) { return v >= kCdsMin[i] && v <= kCdsMax[i]; }
template <unsigned K> struct Place {};

class MDrive : public bmw::PluginApp {
    int sideSocket_;
    pid_t sideChild_;
    unsigned generation_;
    WorkerBackoff sideBackoff_;
    uint64_t sideRetryAt_;
    bd_frame side_;
    uint64_t sideSent_;
    uint64_t sideMask_;          // the readings the running collector was asked for
    bool sideRestart_;           // stopped on purpose (other readings wanted): start again at once, no back-off

    char cdsRaw_[kCdsCount][160];
    uint64_t cdsAt_[kCdsCount], cdsTracedAt_[kCdsCount];
    double cdsValue_[kCdsCount];

    md_gforce g_;
    md_dyno dyno_;
    double shown_[4];            // the numbers on screen: G sideways, G forward, torque, engine speed
    uint64_t shownAt_;
    int trail_[kGhosts];         // the dot's grid places before this one, newest first (-1 none)
    int trailNow_;
    float graph_[kCols];         // hp, oldest first
    float nmEase_, rpNmEase_;    // the torque that goes with the newest column (live, replay): it eases down as the line does
    // A value that falls comes down a quarter a column instead of dropping off a cliff, and ends at nothing.
    static float ease(float now, float before) { const float e = before * 0.75f; return now > e ? now : e < 1.0f ? 0 : e; }
    uint64_t graphAt_;
    bool raw_;
    FILE* log_;
    CarUse use_;                // a recording and the tyre reader stop in a parked car
    char logName_[32], logNote_[128];
    long logBytes_;
    long recBytes_[kRecSlots];
    int recNumber_[kRecSlots];
    uint64_t logStart_, logNextRow_;
#ifndef MTYRES_APP
    md_rec rec_;                      // the peaks of the recording that runs (or ran last)
    md_rec_peaks sums_[kLogsKept];    // the summaries file's lines
    unsigned sumCount_;
    bool sumLoaded_;
    uint64_t sumSavedAt_;
    unsigned shownRec_;               // Recording (view 106) shows this one: 0 the newest
    // Replay (view 107)
    int rp_;                          // the recording file being replayed, -1 none
    int rpNumber_;                    // drive-<number>.csv
    char rpBuf_[512];                 // what is read of it and not shown yet: the longest row is under 200 bytes
    size_t rpUsed_;
    bool rpSkip_;                     // up to the next line end is not a row (where the seek landed, a line too long)
    uint64_t rpNext_;                 // when the next row is due
    md_dyno rpDyno_;                  // its own peaks and runs
    float rpGraph_[kCols];            // its own graph: hp, oldest first
    bool rpPair_;                     // the shown row has torque and engine speed
    double rpNm_, rpRpm_, rpSeconds_; // the shown row: torque as the Dyno shows it (0 standing still or on overrun)
    const char* rpNote_;              // why Replay did not start, for Recording's one line; 0 none
#endif

    int tyreSocket_;
    pid_t tyreChild_;
    WorkerBackoff tyreBackoff_;
    uint64_t tyreRetryAt_;
    tyre_frame tyre_;
    uint64_t tyreAt_;            // when the last tyre frame came, 0 none
#ifndef MTYRES_APP
    SgTrial sport_;             // Sport displays with the Dyno's figures: the setting and its trial
    unsigned sportTaken_;
    uint64_t sportRead_;        // when the full scales chosen in Tools were last read
#endif
    bool fahrenheit_, psi_, unitsDirty_;
    bool unitsChosen_;          // Options were saved once: bar / psi is the user's, no longer the car's (issue 84)
    bool carPsi_;               // the car is set to psi, so its tyre pressures come in tenths of a psi (tyre_frame.h)
    int tyreCold_, tyreHot_;    // C, within kColdLimit / kHotLimit
    int tyreLow_, tyreHigh_;    // tenths of a bar, within kLowLimit / kHighLimit
    bool optDown_;              // Options' "Change: down": its buttons step backwards; up again at every visit, not saved
    unsigned slots_[kSlots];        // the side readings

    pid_t healthChild_;
    int healthPipe_;
    char healthOut_[1024];
    size_t healthUsed_;
    uint64_t healthStart_;
    md_health health_;
    bool healthRead_;   // a read finished (health_ holds it)
    char healthNote_[128], healthTime_[8];

    unsigned presses_[kPressIds];
    unsigned firstPress_;

    bool tickRunning_;
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, lastPage_, view_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_, pageKnob_[kFsPages];
    char text_[kLastText - kFirstText + 1][kTextSize];

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<uint64_t>(t.tv_sec) * 1000u + static_cast<uint64_t>(t.tv_nsec) / 1000000u;
    }
    __attribute__((format(printf, 2, 3))) void trace(const char* fmt, ...) {
        char event[240];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(event, sizeof event, fmt, ap);
        va_end(ap);
        trace_event(MDRIVE_NAME, event);
    }
    __attribute__((format(printf, 3, 4))) void put(unsigned model, const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text_[model - kFirstText], kTextSize, fmt, ap);
        va_end(ap);
    }

    // ---- car data: store only (the tick reads it) ----
    template <unsigned I> bool onCds(const bmw::BasicString<unsigned short>& value) {
        char t[160];
        dash_narrow(value, t, sizeof t);
        cdsValue(I, t, nowMs());
        return true;
    }
    void cdsValue(unsigned i, const char* text, uint64_t now) {
        snprintf(cdsRaw_[i], sizeof cdsRaw_[i], "%s", text);
        // closed and not recording: no write to the car's storage at every value (as src/dash_ctl.h, 2026-12-21)
        if ((visibleMask_ || log_) && (now - cdsTracedAt_[i] >= kTraceEveryMs || !cdsTracedAt_[i])) {
            cdsTracedAt_[i] = now ? now : 1u;
            trace("cds %s='%.150s'", kCdsName[i], text);
        }
        double v;
        if (!cds_number(text, kCdsKey[i], &v)) return;
        double lon = 0;
        if (i == kAccel) cds_number(text, "longitudinal", &lon);
        if (!cdsReading(i, v) || !cdsReading(kAccel, i == kAccel ? lon : 0)) { cdsAt_[i] = 0; return; }
        cdsValue_[i] = v;
        cdsAt_[i] = now ? now : 1u;
        if (i == kAccel && cdsAt_[kSpeed] && cdsValue_[kSpeed] < 0.5) md_g_stopped(&g_, v, lon);   // its resting offset
        if (i == kAccel) md_g_sample(&g_, v, lon);
        else if ((i == kTorque || i == kRpm) && within(kTorque, now, kPairMs) && within(kRpm, now, kPairMs) && !standing(now))
            md_dyno_sample(&dyno_, static_cast<int>(cdsValue_[kRpm] + 0.5), cdsValue_[kTorque], fresh(kSpeed, now) ? cdsValue_[kSpeed] : 0);
#ifndef MTYRES_APP
        sportLive();   // the Dyno has taken this value too
#endif
    }
#ifndef MTYRES_APP
    // BMW's Sport displays page shows the Dyno's figures (2026-12-27; src/sport_gauge.h): what it may show now.
    void sportLive() {
        const uint64_t older = cdsAt_[kTorque] < cdsAt_[kRpm] ? cdsAt_[kTorque] : cdsAt_[kRpm];
        sg::live.nm = cdsValue_[kTorque] > 0 && !standing(nowMs()) ? static_cast<uint32_t>(cdsValue_[kTorque] + 0.5) : 0u;
        sg::live.rpm = cdsValue_[kRpm] > 0 ? static_cast<uint32_t>(cdsValue_[kRpm] + 0.5) : 0u;
        sg::live.topHp = static_cast<uint32_t>(md_kw_to_hp(dyno_.peak_kw) + 0.5);
        sg::live.topNm = static_cast<uint32_t>(dyno_.peak_torque + 0.5);
        sg::live.at = static_cast<uint32_t>(older);
        sg::live.valid = older ? 1u : 0u;
    }
    // From the tick: the trial, and whether BMW's page may be refreshed.
    bool sportOn() const { return sport_.on() && sg::running(); }
    void sportTick(uint64_t now) {
        if (!sportOn()) return;
        if (sportTaken_ != sg::state.taken) { sportTaken_ = sg::state.taken; trace("sport taken %u", sportTaken_); }
        const bool shown = sport_.armed();
        sport_.tick(now, sg::state.taken != 0, sg::state.open != 0);
        // Tools may have changed them. Not only as the page opens: BMW's page counts as open from iDrive's start on,
        // on screen or not, so there is no later opening (emulator V20153I 2026-12-28).
        if (sport_.armed() && (!shown || now - sportRead_ >= 1000u)) { sportRead_ = now; sg_read_set(kSportTopFile, &sg::live); }
        sg::state.armed = sport_.armed() ? 1u : 0u;
        if (!sport_.on()) sg::want(false);   // switched off in Tools
    }
    void sportStart() {
        sport_.load();
        const bool ready = sg::init();
        if (sport_.on() && !ready) sport_.switchOff(kSgNotHere);
        const bool started = sport_.on() && sport_.begin(kSgTake, nowMs()) && sg::start();
        trace("sport build=%s on=%u started=%u tripped=%u", sg::build_name(), sport_.on() ? 1u : 0u, started ? 1u : 0u, sport_.tripped() ? 1u : 0u);
    }
#endif
    bool within(unsigned i, uint64_t now, uint64_t ms) const { return cdsAt_[i] && now - cdsAt_[i] < ms; }
    bool fresh(unsigned i, uint64_t now) const { return within(i, now, kStaleMs); }
    // Standing still (Park, a red light): the engine's few Nm at idle are not power at the wheels, so the Dyno shows 0.
    bool standing(uint64_t now) const { return fresh(kSpeed, now) && cdsValue_[kSpeed] < 0.5; }

    // ---- the collector (while recording, and for the side readings while Tyres is shown) ----
    bool sideWanted() const { return log_ != 0 || tyresWanted(); }
    uint64_t sideMaskWanted() const {
        uint64_t m = log_ ? kRecordMask : 0u;
        for (unsigned s = 0; s < kSlots && tyresWanted(); ++s) m |= BD_BIT(slots_[s]);
        return m;
    }
    void reap() {
        const bool was = sideChild_ > 0;
        reap_worker(sideChild_);
        if (!was || sideChild_ > 0) return;
        const uint64_t next = sideBackoff_.ended(nowMs(), kWorkerRetryMs, sideWanted() && !sideRestart_);
        if (next > sideRetryAt_) sideRetryAt_ = next;
        if (sideRestart_) { sideRestart_ = false; sideBackoff_.reset(); sideRetryAt_ = 0; }
    }
    void stopCollector() {
        reap();
        if (sideChild_ > 0) { kill(sideChild_, SIGTERM); trace("collector_stop pid=%d", sideChild_); }
    }
    void runCollector(uint64_t now) {
        if (!sideWanted()) { stopCollector(); return; }
        // Other readings wanted (Tyres shown or left, a recording started or ended): one stop, then a fresh start.
        // Not while Options is up: each press there may change a reading, the collector follows once on Back.
        if (sideChild_ > 0 && view_ != kOptionsView && sideMask_ != sideMaskWanted() && !sideRestart_) {
            stopCollector();
            sideRestart_ = true;
        }
        if (sideChild_ > 0 || now < sideRetryAt_) return;
        char host[16], mask[24], port[8];
        if (installed_gateway(kCollector, host)) {   // as MBoost: no saved gateway -> empty host -> MOST
            sideMask_ = sideMaskWanted();
            snprintf(mask, sizeof mask, "%llu", static_cast<unsigned long long>(sideMask_));
            snprintf(port, sizeof port, "%u", kSidePort);
            const char* args[] = {kCollector, "--host", host, "--session", "--udp-port", port, "--signals", mask, 0};
            sideChild_ = trace_launch(MDRIVE_NAME, this, args, -1);
            if (sideChild_ > 0) { sideBackoff_.launched(now); trace("collector_start pid=%d", sideChild_); }
        }
        sideRetryAt_ = now + sideBackoff_.pause(kWorkerRetryMs);
    }
    // ---- the tyre reader (Tyres view only; src/mtyres.cpp's before the merge) ----
    // Not in a parked car: the reader asks the car again and again (src/car_use.h).
    // Options is Tyres' own: the reader keeps running under it, so Back shows the values at once.
    bool tyresWanted() const { return (view_ == 104u || view_ == kOptionsView) && (visibleMask_ & 1u) && use_.inUse(nowMs()); }
    void reapTyres() {
        const bool was = tyreChild_ > 0;
        reap_worker(tyreChild_);
        if (!was || tyreChild_ > 0) return;
        const uint64_t next = tyreBackoff_.ended(nowMs(), kWorkerRetryMs, tyresWanted());
        if (next > tyreRetryAt_) tyreRetryAt_ = next;
    }
    void stopTyres() {
        reapTyres();
        if (tyreChild_ > 0) { kill(tyreChild_, SIGTERM); trace("tyres_stop pid=%d", tyreChild_); }
    }
    void runTyres(uint64_t now) {
        if (!tyresWanted()) { stopTyres(); return; }
        if (tyreChild_ > 0 || now < tyreRetryAt_) return;
        char port[8];
        snprintf(port, sizeof port, "%u", kTyrePort);
        const char* args[] = {kTyreWorker, "--udp-port", port, 0};
        tyreChild_ = trace_launch(MDRIVE_NAME, this, args, -1);
        if (tyreChild_ > 0) { tyreBackoff_.launched(now); trace("tyres_start pid=%d", tyreChild_); }
        tyreRetryAt_ = now + tyreBackoff_.pause(kWorkerRetryMs);
    }
    void readTyres(uint64_t now) {
        for (unsigned i = 0; i < 16u && tyreSocket_ >= 0; ++i) {   // keep only the newest
            tyre_frame next;
            const ssize_t n = recv(tyreSocket_, &next, sizeof next, 0);
            if (n <= 0) break;
            if (n == static_cast<ssize_t>(sizeof next) && next.magic == TYRE_FRAME_MAGIC) {
                if (!tyresFresh(now)) memset(&tyre_, 0, sizeof tyre_);   // "keep the last value" never reaches back past a gap
                tyre_keep_last(&next, &tyre_);
                tyre_ = next;
                tyreAt_ = now ? now : 1u;
            }
        }
    }
    bool tyresFresh(uint64_t now) const { return tyreAt_ && now - tyreAt_ < TYRE_NO_FRAME_MS; }
    // A corner is red when iDrive would show that wheel low (src/tyre_frame.h).
    // The pressures' unit is drawn beside each number (the car's raw words have none).
    unsigned tyreUnitImage() const { return raw_ ? kFsBlank : psi_ ? kTyreUnitPsi : kTyreUnitBar; }
    unsigned cornerImage(unsigned w, uint64_t now) const {
        return view_ == 104u && tyresFresh(now) && tyre_.have_status == 1 && tyre_wheel_low(tyre_.status, w) ? kCornerRed : kFsBlank;
    }
    // Everything Options sets, as new; true when that changed something.
    bool defaultUnits() {
        bool changed = fahrenheit_ || psi_ != carPsi_ || tyreCold_ != kColdLimit.def || tyreHot_ != kHotLimit.def ||
                       tyreLow_ != kLowLimit.def || tyreHigh_ != kHighLimit.def;
        fahrenheit_ = false;
        psi_ = carPsi_;   // as the car is set
        tyreCold_ = kColdLimit.def;
        tyreHot_ = kHotLimit.def;
        tyreLow_ = kLowLimit.def;
        tyreHigh_ = kHighLimit.def;
        for (unsigned s = 0; s < kSlots; ++s) {
            if (slots_[s] != kDefaultSlots[s]) changed = true;
            slots_[s] = kDefaultSlots[s];
        }
        return changed;
    }
    void loadUnits() {
        defaultUnits();
        char line[96] = "";
        FILE* f = fopen(kTyreUnitsFile, "r");
        if (!f) return;
        if (fgets(line, sizeof line, f) && (line[0] == '0' || line[0] == '1') && line[1] == ' ' && (line[2] == '0' || line[2] == '1')) {
            fahrenheit_ = line[0] == '1';
            psi_ = line[2] == '1';
            unitsChosen_ = true;
            int cold = 0, hot = 0, low = 0, high = 0;   // an older file ends sooner: the defaults stay for the rest
            unsigned slot[kSlots];
            const int n = sscanf(line + 3, "%d %d %d %d %u %u %u %u %u %u", &cold, &hot, &low, &high, &slot[0], &slot[1],
                                 &slot[2], &slot[3], &slot[4], &slot[5]);
            // A pair is taken only whole and in order (every older version's values are within today's ranges).
            if (n >= 2 && limitOk(kColdLimit, cold) && limitOk(kHotLimit, hot) && cold < hot) { tyreCold_ = cold; tyreHot_ = hot; }
            if (n >= 4 && limitOk(kLowLimit, low) && limitOk(kHighLimit, high) && low < high) { tyreLow_ = low; tyreHigh_ = high; }
            bool known = n == 10;   // six readings the collector knows, or the defaults
            for (unsigned s = 0; s < kSlots && known; ++s) known = slot[s] < BD_COUNT;
            for (unsigned s = 0; s < kSlots && known; ++s) slots_[s] = slot[s];
        }
        fclose(f);
    }
    void saveUnits() {   // from the tick only; written to a .tmp first so a power cut never leaves half a file
        if (!unitsDirty_) return;
        unitsChosen_ = true;
        unitsDirty_ = false;   // one attempt: a write that fails is not tried again at every tick
        char tmp[160];
        snprintf(tmp, sizeof tmp, "%s.tmp", kTyreUnitsFile);
        FILE* f = fopen(tmp, "w");
        if (!f) { trace("units_not_saved"); return; }
        const bool ok = fprintf(f, "%d %d %d %d %d %d %u %u %u %u %u %u\n", fahrenheit_ ? 1 : 0, psi_ ? 1 : 0, tyreCold_,
                                tyreHot_, tyreLow_, tyreHigh_, slots_[0], slots_[1],
                                slots_[2], slots_[3], slots_[4], slots_[5]) > 0;
        if (fclose(f) != 0 || !ok || rename(tmp, kTyreUnitsFile) != 0) { remove(tmp); trace("units_not_saved"); }
    }
    // A wheel whose pressure and temperature words are both 0 has no sensor value: 0.0 bar at -40 C is not a reading.
    bool tyreEmpty(unsigned w) const {
        return !raw_ && tyre_.have_press == 1 && tyre_.have_temp == 1 && !tyre_.press[w] && !tyre_.temp[w];
    }
    bool tyreTempOk(unsigned w, uint64_t now) const {
        return tyresFresh(now) && tyre_.have_temp == 1 && tyre_word_ok(tyre_.temp[w], 0) && !tyreEmpty(w);
    }
    // The line under a tyre's values: grey without a temperature, then cold, good, hot.
    unsigned tyreBandImage(unsigned w, uint64_t now) const {
        if (!tyreTempOk(w, now)) return kTyreBand0;
        const double c = tyre_.temp[w] - kTyreTempOffsetC;
        return kTyreBand0 + (c < tyreCold_ ? 1u : c > tyreHot_ ? 3u : 2u);
    }
    // The line under a tyre's pressure: nothing without a pressure, then good, low (amber), high (red).
    unsigned tyrePressImage(unsigned w, uint64_t now) const {
        if (!tyresFresh(now) || tyre_.have_press != 1 || !tyre_word_ok(tyre_.press[w], 1) || tyreEmpty(w)) return kFsBlank;
        const double tenths = tyre_press_bar(tyre_.press[w], carPsi_) * 10.0;
        return kTyrePressBand0 + (tenths < tyreLow_ ? 1u : tenths > tyreHigh_ ? 2u : 0u);
    }
    // A limit as the user reads it: "25\xb0C" / "77\xb0F", "1.8 bar" / "26 psi".
    void tempLimit(char* out, size_t room, int c) const {
        snprintf(out, room, "%d%s", fahrenheit_ ? c * 9 / 5 + 32 : c, fahrenheit_ ? "\xb0" "F" : "\xb0" "C");
    }
    void pressLimit(char* out, size_t room, int tenths) const {
        if (psi_) snprintf(out, room, "%.0f psi", tenths / 10.0 * 14.5037738);
        else snprintf(out, room, "%.1f bar", tenths / 10.0);
    }
    // One side reading (src/mtyres.cpp's before the merge): its value and unit in the chosen units, "--" when the
    // car does not give it.
    void sideText(unsigned signal, char* value, size_t room, const char*& unit) const {
        const unsigned selection = bd_is_pressure(signal) ? (psi_ ? 0u : 1u) : (fahrenheit_ ? 0u : 1u);
        unit = bd_unit_selected(signal, selection);
        double v;
        if (!sideFresh(signal, v)) { snprintf(value, room, "--"); return; }
        v = bd_display_selected(signal, v, selection);
        const bool tenths = !strcmp(unit, "bar") || !strcmp(unit, "V") || !unit[0];
        snprintf(value, room, tenths && v < 100 && v > -100 ? "%.1f" : "%.0f", v);
    }
    // Options: each button's value now (its name is drawn on it, tools/make_mdrive.py OPTION_NAMES).
    void optionTexts() {
        char a[24];
        put(kTButton, "%s", N_("Back"));
        put(kTOptDir, "%s", optDown_ ? N_("Change: down") : N_("Change: up"));
        put(kTOpt0, "%s", fahrenheit_ ? "\xb0" "F" : "\xb0" "C");
        put(kTOpt0 + 1u, "%s", psi_ ? "psi" : "bar");
        tempLimit(a, sizeof a, tyreCold_); put(kTOpt0 + 2u, "%s", a);
        tempLimit(a, sizeof a, tyreHot_); put(kTOpt0 + 3u, "%s", a);
        pressLimit(a, sizeof a, tyreLow_); put(kTOpt0 + 4u, "%s", a);
        pressLimit(a, sizeof a, tyreHigh_); put(kTOpt0 + 5u, "%s", a);
        for (unsigned s = 0; s < kSlots; ++s) put(kTOpt0 + 6u + s, "%s", bd_name(slots_[s]));
    }
    void tyreTexts() {
        const uint64_t now = nowMs();
        put(kTButton, "%s", N_("Options"));
        if (!raw_) {
            const int cold = tyreCold_, hot = tyreHot_;
            const char* unit = fahrenheit_ ? "\xb0" "F" : "\xb0" "C";
            char a[24], b[24], temps[160], presses[160];
            snprintf(temps, sizeof temps, tr("Cold below %d%s, hot above %d%s"), fahrenheit_ ? cold * 9 / 5 + 32 : cold, unit, fahrenheit_ ? hot * 9 / 5 + 32 : hot, unit);
            pressLimit(a, sizeof a, tyreLow_);
            pressLimit(b, sizeof b, tyreHigh_);
            snprintf(presses, sizeof presses, tr("Low below %s, high above %s"), a, b);
            put(kTRaw, "%s   %s", temps, presses);
        }
        for (unsigned s = 0; s < kSlots; ++s) {   // also on a car without tyre sensors
            char value[32];
            const char* unit;
            sideText(slots_[s], value, sizeof value, unit);
            put(kTSideName0 + s, "%s", bd_name(slots_[s]));
            put(kTSideValue0 + s, "%s", value);
            put(kTSideUnit0 + s, "%s", unit);
        }
        const bool f = tyresFresh(now);
        for (unsigned w = 0; w < 4u; ++w) {
            if (f && tyreEmpty(w)) { put(kTPress0 + w, "%s", "--"); put(kTTemp0 + w, "%s", "--"); continue; }
            if (!f || tyre_.have_press != 1 || !tyre_word_ok(tyre_.press[w], 1)) put(kTPress0 + w, "%s", "--");
            else if (raw_) put(kTPress0 + w, "%u", tyre_.press[w]);
            else if (psi_) put(kTPress0 + w, "%.0f", tyre_press_bar(tyre_.press[w], carPsi_) * 14.5037738);
            else put(kTPress0 + w, "%.1f", tyre_press_bar(tyre_.press[w], carPsi_));
            if (!f || tyre_.have_temp != 1 || !tyre_word_ok(tyre_.temp[w], 0)) put(kTTemp0 + w, "%s", "--");
            else if (raw_) put(kTTemp0 + w, "%u", tyre_.temp[w]);
            else {
                const double c = tyre_.temp[w] - kTyreTempOffsetC;
                put(kTTemp0 + w, "%.0f%s", fahrenheit_ ? c * 9.0 / 5.0 + 32.0 : c, fahrenheit_ ? "\xb0" "F" : "\xb0" "C");
            }
        }
        if (!f) put(kTStatus, "%s", N_("Waiting for the car"));
        else if (raw_ && (tyre_.have_press == 1 || tyre_.have_temp == 1)) put(kTStatus, "%s", N_("Raw tyre numbers from the car"));
    }

    // ---- Engine Health: one read-only helper at a time, its lines collected through a pipe (as src/mdpf.cpp) ----
    bool healthBusy() const { return healthPipe_ >= 0 || healthChild_ > 0; }
    void stopHealth() {
        reap_worker(healthChild_);
        if (healthChild_ > 0) { kill(healthChild_, SIGTERM); trace("health_stop pid=%d", healthChild_); }
        healthChild_ = -1;
        if (healthPipe_ >= 0) { close(healthPipe_); healthPipe_ = -1; }
    }
    void startHealth(uint64_t now) {
        reap_worker(healthChild_);
        if (healthBusy()) return;
        char host[16];
        if (!installed_gateway(kHealthWorker, host)) host[0] = 0;   // no saved gateway -> MOST
        const char* args[] = {kHealthWorker, "--host", host, 0};
        int channel[2];
        if (pipe(channel) < 0) return;
        if (fcntl(channel[0], F_SETFL, O_NONBLOCK) >= 0 && fcntl(channel[0], F_SETFD, FD_CLOEXEC) >= 0 &&
            fcntl(channel[1], F_SETFD, FD_CLOEXEC) >= 0)
            healthChild_ = trace_launch(MDRIVE_NAME, this, args, channel[1]);
        close(channel[1]);
        md_health_clear(&health_);
        healthRead_ = false;
        healthNote_[0] = 0;
        if (healthChild_ < 0) { close(channel[0]); snprintf(healthNote_, sizeof healthNote_, N_("Could not start. Run the installer again.")); return; }
        healthPipe_ = channel[0];
        healthUsed_ = 0;
        healthStart_ = now;
        trace("health_start pid=%d", healthChild_);
    }
    void readHealth(uint64_t now) {
        reap_worker(healthChild_);
        if (healthPipe_ < 0) return;
        for (;;) {
            const ssize_t n = healthUsed_ < sizeof healthOut_ - 1 ? read(healthPipe_, healthOut_ + healthUsed_, sizeof healthOut_ - 1 - healthUsed_) : 0;
            if (n > 0) { healthUsed_ += static_cast<size_t>(n); continue; }
            if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                if (now - healthStart_ < kHealthLimitMs) return;
                stopHealth();
                snprintf(healthNote_, sizeof healthNote_, N_("No answer from the engine"));
                trace("health_timeout");
                return;
            }
            break;   // the helper ended (or the buffer is full: it never writes that much)
        }
        close(healthPipe_);
        healthPipe_ = -1;
        healthOut_[healthUsed_] = 0;
        for (char* line = healthOut_; *line;) {
            char* end = line + strcspn(line, "\n");
            const bool last = !*end;
            *end = 0;
            md_health_line(&health_, line);
            if (!strncmp(line, "ERROR ", 6))
                snprintf(healthNote_, sizeof healthNote_, "%s", strstr(line, "diagnostics") ? line + 6 : N_("No answer from the engine"));
            if (last) break;
            line = end + 1;
        }
        md_health_finish(&health_);
        if (!health_.ok && !healthNote_[0]) snprintf(healthNote_, sizeof healthNote_, N_("No answer from the engine"));
        const time_t wall = time(0);
        struct tm local;
        if (!localtime_r(&wall, &local) || !strftime(healthTime_, sizeof healthTime_, "%H:%M", &local)) healthTime_[0] = 0;
        healthRead_ = true;
        trace("health_done ok=%d any=%d", health_.ok, health_.any);
    }
    // Band n of the Health page (coolant 0-4, oil 5-8, gearbox 9-13): its group and index; false when not shown.
    bool healthBand(unsigned n, unsigned& g, unsigned& i) const {
        for (g = 0; g < MD_GROUPS; n -= md_band_count[g++])
            if (n < md_band_count[g]) { i = n; return healthRead_ && health_.group_ok[g]; }
        return false;
    }
    unsigned healthBarImage(unsigned n) const {
        unsigned g, i;
        if (!healthBand(n, g, i)) return kFsBlank;
        const double pct = health_.band[g][i];
        unsigned step = static_cast<unsigned>(pct * kHealthBarSteps / 100.0 + 0.5);
        if (step > kHealthBarSteps) step = kHealthBarSteps;
        const bool bad = pct > 0 && md_health_bad_band(g, i);
        if (bad && !step) step = 1;   // any time there is a warning: always visible
        return (bad ? kHealthBarBad0 : kHealthBar0) + step;
    }
    // Up to 6 cylinders: the wide boxes; a V8 / V12: the narrow row of 12 (tools/make_mdrive.py).
    bool misNarrow() const { return health_.cylinders > kMisWide; }
    unsigned misImage(unsigned c) const {
        if (!healthRead_ || c >= MD_CYL || health_.misfire[c] < 0) return kFsBlank;
        if (misNarrow()) return (health_.misfire[c] > 0 ? kMisNBadImage0 : kMisNImage0) + c;   // each carries its number
        return (health_.misfire[c] > 0 ? kMisBadImage0 : kMisImage0) + c;
    }
    void healthTexts() {
        put(kTButton, N_("Read again"));
        if (healthPipe_ >= 0) { put(kTStatus, N_("Reading the engine...")); return; }
        if (healthNote_[0]) { put(kTStatus, "%s", healthNote_); return; }
        if (!healthRead_) return;
        if (!health_.any) { put(kTStatus, N_("Not available on this engine")); return; }
        put(kTStatus, tr("Read %s.  Since the last engine software update."), healthTime_);
        if (health_.mil_km >= 0) put(kTMil, tr("Engine light on for %.0f km"), health_.mil_km);
        for (unsigned c = 0; c < MD_CYL; ++c)
            if (health_.misfire[c] < 0) continue;
            else if (misNarrow()) put(kTMisN0 + c, "%d", health_.misfire[c]);
            else if (c < kMisWide) put(kTMis0 + c, "%d", health_.misfire[c]);
        for (unsigned n = 0; n < kHealthBands; ++n) {
            unsigned g, i;
            if (healthBand(n, g, i)) put(kTBand0 + n, "%.1f %%", health_.band[g][i]);
        }
    }

    bool sideFresh(unsigned signal, double& v) const {
        const uint64_t now = bd_mono_ms();
        if (!sideSent_ || now < sideSent_ || !bd_is_fresh(&side_, signal, now - sideSent_)) return false;
        v = side_.value[signal];
        return true;
    }
    void readFrames() {
        char data[BD_MAX_PACKET];
        for (unsigned i = 0; i < 16u && sideSocket_ >= 0; ++i) {
            const ssize_t k = recv(sideSocket_, data, sizeof data, 0);
            if (k <= 0) break;
            bd_frame next;
            if (bd_parse(data, static_cast<size_t>(k), &next) && next.sent_ms && next.sent_ms <= bd_mono_ms() &&
                next.sent_ms >= sideSent_) {
                side_ = next;
                sideSent_ = next.sent_ms;
            }
        }
    }
    static int bindLoopback(unsigned port) {
        const int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0) return -1;
        struct sockaddr_in address;
        memset(&address, 0, sizeof address);
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<unsigned short>(port));
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (fcntl(s, F_SETFL, O_NONBLOCK) < 0 || fcntl(s, F_SETFD, FD_CLOEXEC) < 0 ||
            bind(s, reinterpret_cast<struct sockaddr*>(&address), sizeof address) < 0) {
            close(s);
            return -1;
        }
        return s;
    }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope(MDRIVE_NAME, "press", this, Id);
        if (presses_[Id] < 1000u) ++presses_[Id];
        if (!firstPress_) firstPress_ = Id;
        use_.used(nowMs());
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        if (kFsPlacePage[K] != lastPage_) return true;
        knob_ = K;
        use_.used(nowMs());
        pageKnob_[kFsPlacePageIndex[K]] = K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope(MDRIVE_NAME, "pageVisibility", this, Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s", Page, visible ? "shown" : "hidden");
        if (visible) { visibleMask_ |= 1u << (Page - 100u); use_.used(nowMs()); }
        else visibleMask_ &= ~(1u << (Page - 100u));
        ensureTick(visible ? 0u : kTickMs);
        dashPages(nowMs(), visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope(MDRIVE_NAME, "pageFocus", this, Page);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_ |= 1u << (Page - 100u); else focusMask_ &= ~(1u << (Page - 100u));
        if (focused) {
            use_.used(nowMs());
            lastPage_ = Page;
            dash_.pageSwitched();
            knob_ = pageKnob_[Page - 100u];
        }
        ensureTick();
        dashPages(nowMs(), focused);
        return true;
    }

    // ---- recording (files written only from the tick) ----
    static int logNumber(const char* name) {
        unsigned n;
        char end;
        return sscanf(name, "drive-%u.cs%c", &n, &end) == 2 && end == 'v' ? static_cast<int>(n) : -1;
    }
    // Deletes the oldest recordings so `keep` remain; returns the highest number found.
    static int pruneLogs(unsigned keep) {
        int numbers[64], count = 0, highest = 0;
        DIR* dir = opendir(kLogDir);
        if (!dir) return 0;
        for (struct dirent* e = readdir(dir); e; e = readdir(dir)) {
            const int n = logNumber(e->d_name);
            if (n < 0 || count == 64) continue;
            numbers[count++] = n;
            if (n > highest) highest = n;
        }
        closedir(dir);
        while (static_cast<unsigned>(count) > keep) {   // remove the smallest number
            int lo = 0;
            for (int i = 1; i < count; ++i) if (numbers[i] < numbers[lo]) lo = i;
            char path[160];
            snprintf(path, sizeof path, "%s/drive-%d.csv", kLogDir, numbers[lo]);
            remove(path);
            numbers[lo] = numbers[--count];
        }
        return highest;
    }
    // Record's five boxes: the kept recordings' sizes, oldest first (-1: none). Read when Record is shown and when a
    // recording starts or stops, not on every draw.
    void scanLogs() {
        int numbers[64], count = 0;
        for (unsigned s = 0; s < kRecSlots; ++s) recBytes_[s] = -1;
        DIR* dir = opendir(kLogDir);
        if (!dir) return;
        for (struct dirent* e = readdir(dir); e; e = readdir(dir)) {
            const int n = logNumber(e->d_name);
            if (n >= 0 && count < 64) numbers[count++] = n;
        }
        closedir(dir);
        for (int i = 1; i < count; ++i)
            for (int j = i; j > 0 && numbers[j - 1] > numbers[j]; --j) { const int t = numbers[j]; numbers[j] = numbers[j - 1]; numbers[j - 1] = t; }
        const int first = count > static_cast<int>(kRecSlots) ? count - static_cast<int>(kRecSlots) : 0;
        for (int i = first; i < count; ++i) {
            char path[160];
            struct stat st;
            snprintf(path, sizeof path, "%s/drive-%d.csv", kLogDir, numbers[i]);
            recNumber_[i - first] = numbers[i];
            recBytes_[i - first] = stat(path, &st) == 0 ? static_cast<long>(st.st_size) : 0;
        }
    }
    void startLog(uint64_t now) {
        mkdir(kLogDir, 0755);
        const int next = pruneLogs(kLogsKept - 1u) + 1;
#ifndef MTYRES_APP
        struct stat replayed;
        char replayPath[160];
        snprintf(replayPath, sizeof replayPath, "%s/drive-%d.csv", kLogDir, rpNumber_);
        if (rp_ >= 0 && stat(replayPath, &replayed) != 0) stopReplay();   // the recording being replayed was the oldest: gone
#endif
        snprintf(logName_, sizeof logName_, "drive-%d.csv", next);
        char path[160];
        snprintf(path, sizeof path, "%s/%s", kLogDir, logName_);
        log_ = fopen(path, "w");
        if (!log_) { snprintf(logNote_, sizeof logNote_, N_("Could not start a recording")); trace("record_open_failed"); return; }
        logBytes_ = fprintf(log_, "seconds,g_sideways,g_forward,torque_nm,rpm_car,speed_car_kmh");
        for (unsigned i = 0; i < kRecordSignalCount; ++i) {
            char name[48];
            const char* unit = bd_unit_selected(kRecordSignals[i], 1u);
            snprintf(name, sizeof name, "%s%s%s", bd_name(kRecordSignals[i]), unit[0] ? "_" : "",
                     !strcmp(unit, "%") ? "pct" : unit);
            char* out = name;   // plain ASCII column names: no spaces, commas, dots, slashes or degree signs
            for (const char* c = name; *c; ++c) {
                const unsigned char u = static_cast<unsigned char>(*c);
                if (u >= 0x80) continue;
                *out++ = *c == ' ' || *c == ',' || *c == '.' || *c == '/' ? '_' : *c;
            }
            *out = 0;
            logBytes_ += fprintf(log_, ",%s", name);
        }
        logBytes_ += fprintf(log_, "\n");
        logStart_ = logNextRow_ = now;
        use_.used(now);
        logNote_[0] = 0;
        trace("record_start %s", logName_);
        scanLogs();
#ifndef MTYRES_APP
        md_rec_start(&rec_, next);
        saveSummaries(now);
#endif
    }
    void stopLog(const char* why) {
        if (!log_) return;
        fclose(log_);
        log_ = 0;
        snprintf(logNote_, sizeof logNote_, "%s %s", logName_, tr(why));
        trace("record_stop %s %s", logName_, why);
        scanLogs();
#ifndef MTYRES_APP
        // Not from shutdown() (it clears tickRunning_ first; every other caller is the tick): iDrive is closing the
        // app then, no file is written, and the copy of the last minute stands.
        if (tickRunning_) saveSummaries(nowMs());
#endif
    }
#ifndef MTYRES_APP
    // ---- a recording's summary (2026-12-26, summary screen): view 106 "Recording" ----
    unsigned recCount() const {   // the kept recordings (scanLogs: oldest first)
        unsigned n = 0;
        while (n < kRecSlots && recBytes_[n] >= 0) ++n;
        return n;
    }
    // The file, once, from the tick. Anything in it that is not exactly ours: damaged, and nothing of it is used.
    void loadSummaries() {
        if (sumLoaded_) return;
        sumLoaded_ = true;
        char text[1024];
        FILE* f = fopen(kSummaryFile, "r");
        if (!f) return;
        const size_t n = fread(text, 1, sizeof text, f);
        fclose(f);
        if (n == sizeof text) { trace("summaries_damaged"); return; }   // ours never gets that long
        text[n] = 0;
        const int count = strlen(text) == n ? md_rec_load(text, sums_, kLogsKept) : -1;
        if (count < 0) { trace("summaries_damaged"); return; }
        sumCount_ = static_cast<unsigned>(count);
    }
    // The file again, with the running recording's peaks as they are now and without the lines of recordings that
    // are gone (scanLogs has just run where one came or went: a new one removes the oldest). From the tick only;
    // written to a .tmp first so a power cut never leaves half a file; one attempt, as saveUnits.
    void saveSummaries(uint64_t now) {
        loadSummaries();
        sumSavedAt_ = now;
        unsigned kept = 0;
        for (unsigned i = 0; i < sumCount_; ++i) {
            bool there = false;
            for (unsigned s = 0; s < recCount(); ++s) there = there || recNumber_[s] == sums_[i].number;
            if (there && sums_[i].number != rec_.p.number) sums_[kept++] = sums_[i];
        }
        sumCount_ = kept;
        if (rec_.p.number > 0 && sumCount_ < kLogsKept) sums_[sumCount_++] = rec_.p;
        char text[kLogsKept * MD_REC_LINE], tmp[160];
        unsigned n = 0;
        for (unsigned i = 0; i < sumCount_; ++i) n += static_cast<unsigned>(md_rec_line(&sums_[i], text + n, sizeof text - n));
        snprintf(tmp, sizeof tmp, "%s.tmp", kSummaryFile);
        FILE* f = fopen(tmp, "w");
        if (!f) { trace("summaries_not_saved"); return; }
        const bool ok = fwrite(text, 1, n, f) == n;
        if (fclose(f) != 0 || !ok || rename(tmp, kSummaryFile) != 0) { remove(tmp); trace("summaries_not_saved"); }
    }
    // The row just written, for the peaks: the same values, power only from a torque and engine speed pair (kPairMs,
    // as the Dyno). Road and engine speed are iDrive's, or the collector's when iDrive gives none. `at`: where the
    // row starts in the file, for Replay's start (src/mdrive_core.h).
    void summaryRow(uint64_t now, long at) {
        md_rec_in in;
        in.offset = at;
        double v;
        const bool g = fresh(kAccel, now), pair = within(kTorque, now, kPairMs) && within(kRpm, now, kPairMs);
        in.seconds = (now - logStart_) / 1000.0;
        in.g_lat = g ? g_.lat : MD_NONE;
        in.g_lon = g ? g_.lon : MD_NONE;
        in.nm = pair ? cdsValue_[kTorque] : MD_NONE;
        in.rpm = fresh(kRpm, now) ? cdsValue_[kRpm] : sideFresh(BD_RPM, v) ? bd_display_selected(BD_RPM, v, 1u) : MD_NONE;
        in.speed = fresh(kSpeed, now) ? cdsValue_[kSpeed] : sideFresh(BD_SPEED, v) ? bd_display_selected(BD_SPEED, v, 1u) : MD_NONE;
        in.boost = sideFresh(BD_BOOST, v) ? bd_display_selected(BD_BOOST, v, 1u) : MD_NONE;
        in.oil = sideFresh(BD_OIL_TEMP, v) ? bd_display_selected(BD_OIL_TEMP, v, 1u) : MD_NONE;
        md_rec_row(&rec_, &in);
        if (now - sumSavedAt_ >= kSummaryEveryMs) saveSummaries(now);   // a power cut loses a minute of it at most
    }
    // A recording's peaks: from memory while it runs, else its line; 0 when it has none (made before this).
    const md_rec_peaks* summaryOf(int number) const {
        if (log_ && number == rec_.p.number) return &rec_.p;
        for (unsigned i = 0; i < sumCount_; ++i) if (sums_[i].number == number) return &sums_[i];
        return 0;
    }
    // One value as the box shows it, in the Dyno's units; "--" when the recording never had it.
    static void summaryValue(char* out, size_t room, unsigned i, double v) {
        char n[24];
        if (!md_has(v)) snprintf(out, room, "--");
        else if (i == MD_REC_LENGTH) snprintf(out, room, "%u:%02u", static_cast<unsigned>(v) / 60u, static_cast<unsigned>(v) % 60u);
        else if (i == MD_REC_SPEED) snprintf(out, room, "%.0f km/h", v);
        else if (i == MD_REC_KW) snprintf(out, room, "%.0f hp", md_kw_to_hp(v));
        else if (i == MD_REC_NM) snprintf(out, room, "%.0f Nm", v);
        else if (i == MD_REC_RPM) { thousands(n, sizeof n, v); snprintf(out, room, "%s rpm", n); }
        else if (i == MD_REC_BOOST) snprintf(out, room, "%.1f bar", v);
        else if (i == MD_REC_OIL) snprintf(out, room, "%.0f\xb0" "C", v);
        else snprintf(out, room, "%.2f g", v);
    }
    // Options' twelve texts: which recording on the button, then its eleven values (their names are drawn,
    // tools/make_mdrive.py SUMMARY_NAMES, in md_rec_peaks' order).
    void summaryTexts() {
        put(kTButton, "%s", N_("Back"));
        const unsigned count = recCount();
        const md_rec_peaks* p = 0;
        if (count) {
            const unsigned i = shownRec_ < count ? shownRec_ : 0u;
            const int number = recNumber_[count - 1u - i];
            put(kTOpt0, "drive-%d   %u / %u", number, i + 1u, count);
            p = summaryOf(number);
            if (!p) put(kTRaw, "%s", N_("No summary for this recording"));
        } else put(kTOpt0, "--   0 / 0");
        for (unsigned i = 0; i < MD_REC_VALUES; ++i) {
            char value[32];
            summaryValue(value, sizeof value, i, p ? p->v[i] : MD_NONE);
            put(kTOpt0 + 1u + i, "%s", value);
        }
        if (rpNote_) put(kTRaw, "%s", rpNote_);
    }
    // ---- Replay (2026-12-26): view 107, the shown recording played back on the Dyno's picture ----
    // Its file is opened in startReplay and read in runReplay, both from the tick only. Nothing of it goes to
    // dyno_, graph_ or g_, and nothing live comes in here.
    void stopReplay() {
        if (rp_ >= 0) { close(rp_); rp_ = -1; trace("replay_stop drive-%d", rpNumber_); }
        if (view_ == kReplayView) { view_ = kSummaryView; trace("view %u", view_); }
    }
    void startReplay(uint64_t now) {
        const unsigned count = recCount();
        rpNote_ = N_("Could not open this recording");
        if (!count) return;
        rpNumber_ = recNumber_[count - 1u - (shownRec_ < count ? shownRec_ : 0u)];
        if (log_ && rpNumber_ == rec_.p.number) fflush(log_);   // the one being written: its rows so far, then it ends
        char path[160];
        snprintf(path, sizeof path, "%s/drive-%d.csv", kLogDir, rpNumber_);
        // From the line end before the row its summary names (the best run's peak less 5 s), or from the names'
        // line: runReplay passes over what is left of that line, so a start that is not a row's start does no harm.
        const md_rec_peaks* p = summaryOf(rpNumber_);
        long at = p && p->offset > 0 ? p->offset - 1 : 0;
        struct stat st;
        rp_ = open(path, O_RDONLY | O_NONBLOCK);
        if (rp_ >= 0 && fstat(rp_, &st) == 0 && st.st_size <= at) at = 0;   // shorter than its summary says (a power cut)
        if (rp_ >= 0 && (fcntl(rp_, F_SETFD, FD_CLOEXEC) < 0 || lseek(rp_, at, SEEK_SET) < 0)) { close(rp_); rp_ = -1; }
        if (rp_ < 0) { trace("replay_open_failed drive-%d", rpNumber_); return; }
        rpNote_ = 0;
        md_dyno_reset(&rpDyno_);
        memset(rpGraph_, 0, sizeof rpGraph_);
        rpNmEase_ = 0;
        rpUsed_ = 0;
        rpSkip_ = true;
        rpPair_ = false;
        rpNm_ = rpRpm_ = rpSeconds_ = 0;
        rpNext_ = now;
        view_ = kReplayView;
        trace("replay_start drive-%d at=%ld", rpNumber_, at);
        trace("view %u", view_);
    }
    // One row, by the live Dyno's rules (cdsValue, fillTexts, followPower) on the row's own torque, engine speed and
    // road speed. An empty cell is a value that did not come: no sample, "--". Standing still or on overrun: 0.
    void replayRow(const md_rec_in& in) {
        const bool still = md_has(in.speed) && in.speed < 0.5;
        rpPair_ = md_has(in.nm) && md_has(in.rpm);
        rpSeconds_ = in.seconds;
        rpRpm_ = rpPair_ ? in.rpm : 0;
        rpNm_ = rpPair_ && in.nm > 0 && !still ? in.nm : 0;
        if (rpPair_ && !still) md_dyno_sample(&rpDyno_, static_cast<int>(in.rpm + 0.5), in.nm, md_has(in.speed) ? in.speed : 0);
        memmove(rpGraph_, rpGraph_ + 1, (kCols - 1u) * sizeof *rpGraph_);
        const float hp = static_cast<float>(md_kw_to_hp(md_power_kw(rpNm_, static_cast<int>(rpRpm_ + 0.5))));
        rpGraph_[kCols - 1u] = ease(hp, rpGraph_[kCols - 2u]);
        rpNmEase_ = ease(static_cast<float>(rpNm_), rpNmEase_);
    }
    // From the tick: the rows that are due, kReplayRows at most, with one read of sizeof rpBuf_ at most. A line that
    // is not a whole row of ours is left out; at the file's end (a half-written last row is never shown) the replay
    // stops. Another view, or the app left: it stops too.
    void runReplay(uint64_t now) {
        if (rp_ < 0) return;
        if (view_ != kReplayView || !visibleMask_) { stopReplay(); return; }
        if (now < rpNext_) return;
        unsigned rows = 1u + static_cast<unsigned>((now - rpNext_) / kRowMs);
        if (rows > kReplayRows) rows = kReplayRows;
        rpNext_ = now + kRowMs;
        bool haveRead = false;
        while (rows) {
            char* end = static_cast<char*>(memchr(rpBuf_, '\n', rpUsed_));
            if (!end) {
                if (haveRead) return;
                haveRead = true;
                if (rpUsed_ == sizeof rpBuf_) { rpUsed_ = 0; rpSkip_ = true; }   // longer than any row: not ours
                const ssize_t n = read(rp_, rpBuf_ + rpUsed_, sizeof rpBuf_ - rpUsed_);
                if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
                if (n <= 0) { stopReplay(); return; }
                rpUsed_ += static_cast<size_t>(n);
                continue;
            }
            *end = 0;
            md_rec_in in;
            if (rpSkip_) rpSkip_ = false;   // not a row's time either
            else {
                if (md_replay_row(rpBuf_, &in)) replayRow(in);
                --rows;
            }
            const size_t used = static_cast<size_t>(end + 1 - rpBuf_);
            memmove(rpBuf_, end + 1, rpUsed_ - used);
            rpUsed_ -= used;
        }
    }
    // columnStep and columnImage, of the replay's own graph and peak.
    unsigned replayColumnStep(unsigned k) const {
        double top = md_kw_to_hp(rpDyno_.peak_kw);
        for (unsigned i = 0; i < kCols; ++i) if (rpGraph_[i] > top) top = rpGraph_[i];
        if (top < kGraphMinHp) top = kGraphMinHp;
        const unsigned step = static_cast<unsigned>(rpGraph_[k] / top * kColSteps + 0.5);
        return step || rpGraph_[k] <= 0 ? step : 1u;
    }
    unsigned replayColumnImage(unsigned k) const { return kCol0 + replayColumnStep(k ? k - 1u : 0u) * (kColSteps + 1u) + replayColumnStep(k); }
    // The Dyno's texts (fillTexts) from the replay's own values; under the name: which recording, and how far in.
    void replayTexts() {
        char n[24], detail[3][96] = {"", "", ""};
        put(kTButton, "%s", N_("Stop"));
        put(kTStatus, "drive-%d.csv  %u:%02u", rpNumber_, static_cast<unsigned>(rpSeconds_) / 60u, static_cast<unsigned>(rpSeconds_) % 60u);
        if (rpPair_) {
            put(kTKw, "%.0f", static_cast<double>(rpGraph_[kCols - 1u]));   // the newest column: the row's power, or the line easing down
            put(kTNm, "%.0f", rpNm_ > rpNmEase_ ? rpNm_ : rpNmEase_);
            thousands(n, sizeof n, rpRpm_);
            put(kTRpm, "%s", n);
        } else { put(kTKw, "--"); put(kTNm, "--"); put(kTRpm, "--"); }
        if (rpDyno_.peak_kw > 0) {
            put(kTPeakKw, "%.0f", md_kw_to_hp(rpDyno_.peak_kw));
            put(kTPeakNm, "%.0f", rpDyno_.peak_torque);
            thousands(n, sizeof n, rpDyno_.peak_kw_rpm);
            snprintf(detail[0], sizeof detail[0], tr("Peak %.0f hp (%.0f kW) at %s rpm"), md_kw_to_hp(rpDyno_.peak_kw), rpDyno_.peak_kw, n);
            thousands(n, sizeof n, rpDyno_.peak_torque_rpm);
            snprintf(detail[1], sizeof detail[1], tr("Peak %.0f Nm at %s rpm"), rpDyno_.peak_torque, n);
        } else { put(kTPeakKw, "--"); put(kTPeakNm, "--"); }
        if (rpDyno_.runs) {
            put(kTRuns, "%.0f", md_kw_to_hp(rpDyno_.last.peak_kw));
            snprintf(detail[2], sizeof detail[2], tr("Last run %.0f hp, best run %.0f hp"), md_kw_to_hp(rpDyno_.last.peak_kw), md_kw_to_hp(rpDyno_.best.peak_kw));
        } else put(kTRuns, "--");
        detailLine(text_[kTRaw - kFirstText], kTextSize, detail[0], detail[1], detail[2]);
    }
#endif
    // The engine turns or the car moves, by iDrive's values or the collector's.
    bool driving(uint64_t now) const {
        double v;
        return (fresh(kRpm, now) && cdsValue_[kRpm] >= 400) || (fresh(kSpeed, now) && cdsValue_[kSpeed] >= 0.5) ||
               (sideFresh(BD_RPM, v) && v > 0) || (sideFresh(BD_SPEED, v) && v > 0);
    }
    void writeRow(uint64_t now) {
        if (!log_ || now < logNextRow_) return;
        if (driving(now)) use_.used(now);
        if (!use_.inUse(now)) { stopLog(N_("saved")); return; }   // forgotten in a parked car (src/car_use.h)
        logNextRow_ = now + kRowMs;
        char row[512];
        int n = snprintf(row, sizeof row, "%.1f", (now - logStart_) / 1000.0);
        const unsigned cds[5] = {kAccel, kAccel, kTorque, kRpm, kSpeed};
        for (unsigned i = 0; i < 5u; ++i) {
            const double v = i == 0 ? g_.lat : i == 1 ? g_.lon : cdsValue_[cds[i]];
            n += fresh(cds[i], now) ? snprintf(row + n, sizeof row - n, ",%.2f", v) : snprintf(row + n, sizeof row - n, ",");
        }
        for (unsigned i = 0; i < kRecordSignalCount; ++i) {
            double v;
            if (sideFresh(kRecordSignals[i], v))
                n += snprintf(row + n, sizeof row - n, ",%.2f", bd_display_selected(kRecordSignals[i], v, 1u));
            else n += snprintf(row + n, sizeof row - n, ",");
        }
        n += snprintf(row + n, sizeof row - n, "\n");
        if (fputs(row, log_) < 0) { stopLog(N_("stopped: could not write")); return; }
        logBytes_ += n;
#ifndef MTYRES_APP
        summaryRow(now, logBytes_ - n);
#endif
        if (logBytes_ >= kLogMaxBytes) stopLog(N_("full (2 MB) - stopped"));
    }

    // ---- tick: acts on the presses ----
    void applyPresses() {
        const unsigned id = firstPress_;
        firstPress_ = 0;
        memset(presses_, 0, sizeof presses_);
        if (!id) return;
#ifndef MTYRES_APP
        const bool grid = (id >= kOpt0 && id < kOpt0 + kOptCount) || id == kOptDir;   // one of Options' places
        rpNote_ = 0;
#endif
        if (id >= kStrip0 && id < kStrip0 + kStripPlaces) {
            if (!(focusMask_ & 1u)) return;   // OPTION open over the page
            const unsigned was = view_;
            view_ = 100u + (id - kStrip0);
            if (view_ == 102u) scanLogs();
            trace("view %u", view_);
            if (view_ == 103u && was != 103u) startHealth(nowMs());
            if (view_ == 104u && was != 104u && was != kOptionsView) { tyreBackoff_.reset(); tyreRetryAt_ = 0; sideBackoff_.reset(); sideRetryAt_ = 0; }   // the side readings at once too
#ifndef MTYRES_APP
        } else if (view_ == kReplayView && (id == kButton || grid)) {   // Replay's Stop: the ring is on it for every place after it
            if (!(focusMask_ & 1u)) return;
            stopReplay();
        } else if (view_ == kSummaryView && grid && id != kOpt0) {   // Recording's Replay, and every place after it
            if (!(focusMask_ & 1u)) return;
            startReplay(nowMs());
        } else if (id == kButton && view_ == kSummaryView) {   // Recording's Back
            if (!(focusMask_ & 1u)) return;
            view_ = 102u;
            scanLogs();
            trace("view %u", view_);
        } else if (recView() && ((id >= kOpt0 && id < kOpt0 + kOptCount) || id == kOptDir)) {
            // Record's "View recordings" (every Options place is that one button there: the knob's ring is drawn
            // on it for all of them, ringPlace); Recording's first place: the next older one, round again after the oldest.
            if (!(focusMask_ & 1u)) return;
            shownRec_ = view_ == kSummaryView && recCount() ? (shownRec_ + 1u) % recCount() : 0u;
            if (view_ == 102u) {
                scanLogs();
                loadSummaries();
                view_ = kSummaryView;
                trace("view %u", view_);
            }
#endif
        } else if (id == kButton && view_ == 103u) {   // Health's Read again
            if (!(focusMask_ & 1u)) return;
            startHealth(nowMs());
        } else if (id == kButton && (view_ == 104u || view_ == kOptionsView)) {   // Tyres: Options; there: Back (2026-12-24)
            if (!(focusMask_ & 1u)) return;
            view_ = view_ == 104u ? kOptionsView : 104u;
            optDown_ = false;
            trace("view %u", view_);
        } else if (id == kOptDir) {   // Options' "Change: up / down" (2026-12-25): which way its twelve buttons step
            if (view_ != kOptionsView || !(focusMask_ & 1u)) return;
            optDown_ = !optDown_;
        } else if (id >= kOpt0 && id < kOpt0 + kOptCount) {   // an Options button: its setting's next step, round again after the last
            // Its iDrive button is on the page under every view (nothing is ever written to iDrive): only Options has it.
            if (view_ != kOptionsView || !(focusMask_ & 1u)) return;
            const unsigned n = id - kOpt0;
            if (n == 0u) fahrenheit_ = !fahrenheit_;
            else if (n == 1u) psi_ = !psi_;
            else if (n == 2u) stepLimit(tyreCold_, kColdLimit, !optDown_, true, tyreHot_);
            else if (n == 3u) stepLimit(tyreHot_, kHotLimit, !optDown_, false, tyreCold_);
            else if (n == 4u) stepLimit(tyreLow_, kLowLimit, !optDown_, true, tyreHigh_);
            else if (n == 5u) stepLimit(tyreHigh_, kHighLimit, !optDown_, false, tyreLow_);
            else slots_[n - 6u] = (slots_[n - 6u] + (optDown_ ? BD_COUNT - 1u : 1u)) % BD_COUNT;
            unitsDirty_ = true;
        } else if (id == kTyreTemp) {
            fahrenheit_ = !fahrenheit_;
            unitsDirty_ = true;
        } else if (id == kButton && view_ != 102u) {
            if (!(focusMask_ & 1u)) return;
            if (view_ == 100u) { md_g_reset(&g_); clearTrail(); }
            else md_dyno_reset(&dyno_);
            trace("reset view=%u", view_);
        } else if (id == kTyreCold || id == kTyreHot) {   // OPTION: the next step, round again after the last
            if (id == kTyreCold) stepLimit(tyreCold_, kColdLimit, true, true, tyreHot_);
            else stepLimit(tyreHot_, kHotLimit, true, false, tyreCold_);
            unitsDirty_ = true;
        } else if (id == kRaw) {
            raw_ = !raw_;
        } else if (id == kButton) {   // Record's Start / Stop
            if (!(focusMask_ & 1u)) return;
            if (log_) { stopLog(N_("saved")); return; }
            startLog(nowMs());
            sideBackoff_.reset();   // a fresh recording gets its collector at once
            sideRetryAt_ = 0;
        } else if (id == kDefaults) {
            raw_ = false;
            md_g_reset(&g_);
            clearTrail();
            md_dyno_reset(&dyno_);
            if (defaultUnits()) unitsDirty_ = true;
        }
    }

    // ---- the screen ----
    static int nearest(double v) { return static_cast<int>(v < 0 ? v - 0.5 : v + 0.5); }
    static void thousands(char* out, size_t room, double v) {
        const long n = static_cast<long>(v + 0.5);
        if (n >= 1000) snprintf(out, room, "%ld,%03ld", n / 1000, n % 1000);
        else snprintf(out, room, "%ld", n);
    }
    static double cents(double v) { return nearest(v * 100.0) / 100.0 + 0.0; }   // -0.004 prints "0.00", not "-0.00"
    // hold: the screen's own call, where the big numbers change at most every kShowMs.
    void fillTexts(unsigned page, bool hold = false) {
        const uint64_t now = nowMs();
        memset(text_, 0, sizeof text_);
        if (!hold || !shownAt_ || now - shownAt_ >= kShowMs) {
            shown_[0] = g_.lat; shown_[1] = g_.lon; shown_[2] = cdsValue_[kTorque]; shown_[3] = cdsValue_[kRpm];
            if (hold) shownAt_ = now ? now : 1u;
        }
        if (page == 103u) { healthTexts(); return; }
        if (page == 104u) { tyreTexts(); return; }
        if (page == kOptionsView) { optionTexts(); return; }
#ifndef MTYRES_APP
        if (page == kSummaryView) { summaryTexts(); return; }
        if (page == kReplayView) { replayTexts(); return; }
#endif
        if (page == 102u) {
            put(kTButton, "%s", log_ ? N_("Stop recording") : N_("Start recording"));
#ifndef MTYRES_APP
            put(kTOpt0, "%s", N_("View recordings"));
#endif
            for (unsigned s = 0; s < kRecSlots; ++s) {
                const bool live = log_ && recNumber_[s] == logNumber(logName_);   // the one being written keeps growing
                if (recBytes_[s] < 0) put(kTRecSlot0 + s, N_("empty"));
                else put(kTRecSlot0 + s, "%.1f MB", (live ? logBytes_ : recBytes_[s]) / 1048576.0);
            }
            if (log_) {
                const unsigned s = static_cast<unsigned>((now - logStart_) / 1000u);
                put(kTRecState, tr("Recording  %u:%02u"), s / 60u, s % 60u);
                put(kTRecFiles, tr("%s, %.1f MB.  Saved recordings come with Get diagnostics."), logName_, logBytes_ / 1048576.0);
            } else {
                put(kTRecState, N_("Not recording"));
                if (logNote_[0]) put(kTRecFiles, "%s", logNote_);
            }
            return;
        }
        if (page != 100u && page != 101u) return;
        put(kTButton, "%s", page == 100u ? N_("Reset peaks") : N_("Reset"));
        if (page == 100u) {
            const bool f = fresh(kAccel, now);
            if (f) { put(kTGLat, "%.2f", cents(shown_[0])); put(kTGLon, "%.2f", cents(shown_[1])); }
            else { put(kTGLat, "--"); put(kTGLon, "--"); }
            const double peaks[5] = {g_.peak_left, g_.peak_right, g_.peak_accel, g_.peak_brake, g_.peak_total};
            for (unsigned i = 0; i < 5u; ++i) put(kTGPeak0 + i, "%.2f", peaks[i]);
            put(kTStatus, "%s", f ? N_("G-force from the car - not confirmed yet") : N_("Waiting for the car"));
            if (raw_) put(kTRaw, "%s: %s", kCdsName[kAccel], cdsRaw_[kAccel][0] ? cdsRaw_[kAccel] : tr("(nothing yet)"));
        } else if (page == 101u) {
            const bool f = fresh(kTorque, now) && fresh(kRpm, now);
            char n[24];
            if (f) {
                const double nm = shown_[2] > 0 && !standing(now) ? shown_[2] : 0;   // overrun / idle: 0, not minus
                // falling, the two numbers come down with the graph's line (2026-12-27)
                const double hp = md_kw_to_hp(md_power_kw(nm, static_cast<int>(shown_[3] + 0.5)));
                put(kTKw, "%.0f", hp > graph_[kCols - 1u] ? hp : graph_[kCols - 1u]);
                put(kTNm, "%.0f", nm > nmEase_ ? nm : nmEase_);
                thousands(n, sizeof n, shown_[3]);
                put(kTRpm, "%s", n);
            } else { put(kTKw, "--"); put(kTNm, "--"); put(kTRpm, "--"); }
            // The peaks and the last run as big numbers in their own boxes (2026-12-23); where each peak was,
            // the kW and the best run on the small line along the bottom.
            char detail[3][96] = {"", "", ""};
            if (dyno_.peak_kw > 0) {
                put(kTPeakKw, "%.0f", md_kw_to_hp(dyno_.peak_kw));
                put(kTPeakNm, "%.0f", dyno_.peak_torque);
                thousands(n, sizeof n, dyno_.peak_kw_rpm);
                snprintf(detail[0], sizeof detail[0], tr("Peak %.0f hp (%.0f kW) at %s rpm"), md_kw_to_hp(dyno_.peak_kw), dyno_.peak_kw, n);
                thousands(n, sizeof n, dyno_.peak_torque_rpm);
                snprintf(detail[1], sizeof detail[1], tr("Peak %.0f Nm at %s rpm"), dyno_.peak_torque, n);
            } else { put(kTPeakKw, "--"); put(kTPeakNm, "--"); }
            if (dyno_.runs) {
                put(kTRuns, "%.0f", md_kw_to_hp(dyno_.last.peak_kw));
                snprintf(detail[2], sizeof detail[2], tr("Last run %.0f hp, best run %.0f hp"), md_kw_to_hp(dyno_.last.peak_kw), md_kw_to_hp(dyno_.best.peak_kw));
            } else put(kTRuns, "--");
            if (!raw_) detailLine(text_[kTRaw - kFirstText], kTextSize, detail[0], detail[1], detail[2]);
            put(kTStatus, "%s", f ? N_("Estimate from the car's torque value") : N_("Waiting for the car"));
            if (raw_) put(kTRaw, "%s: %s   %s: %s", kCdsName[kTorque], cdsRaw_[kTorque], kCdsName[kRpm], cdsRaw_[kRpm]);
        }
    }
    // The dot's place on the grid (row * kDotSteps + column), kept inside the ring: a reading past kDotMaxG sits on
    // the ring in its own direction, not in a corner of the square around it.
    int dotCell() const {
        const int half = static_cast<int>(kDotSteps / 2u);
        double lat = g_.lat, lon = g_.lon;
        const double total = sqrt(lat * lat + lon * lon);
        if (total > kDotMaxG) { lat *= kDotMaxG / total; lon *= kDotMaxG / total; }
        const double step = kDotMaxG / half;
        return (half + nearest(lon / step)) * static_cast<int>(kDotSteps) + half + nearest(lat / step);   // accelerating = down, braking = up (2026-12-18)
    }
    unsigned dotImage(uint64_t now) const { return fresh(kAccel, now) ? kDot0 + static_cast<unsigned>(dotCell()) : kFsBlank; }
    // The trail: the places the dot left, newest first. Followed from the tick while the screen is up.
    void clearTrail() {
        for (unsigned k = 0; k < kGhosts; ++k) trail_[k] = -1;
        trailNow_ = -1;
    }
    void followDot(uint64_t now) {
        if (!fresh(kAccel, now)) { clearTrail(); return; }
        const int cell = dotCell();
        if (cell == trailNow_) return;
        if (trailNow_ >= 0) {
            for (unsigned k = kGhosts - 1u; k > 0; --k) trail_[k] = trail_[k - 1u];
            trail_[0] = trailNow_;
        }
        trailNow_ = cell;
    }
    unsigned ghostImage(unsigned k) const { return view_ == 100u && trail_[k] >= 0 ? kGhost0 + static_cast<unsigned>(trail_[k]) : kFsBlank; }
    // A mark on each half-axis at that side's peak (left, right, accel, brake), in the dot's own steps.
    unsigned markImage(unsigned side) const {
        const double peak[4] = {g_.peak_left, g_.peak_right, g_.peak_accel, g_.peak_brake};
        const int half = static_cast<int>(kDotSteps / 2u);
        int n = nearest(peak[side] / (kDotMaxG / half));
        if (n > half) n = half;
        return view_ == 100u && n > 0 ? kMark0 + side * static_cast<unsigned>(half) + static_cast<unsigned>(n - 1) : kFsBlank;
    }
    // The power graph: one column every kGraphMs, the newest on the right. Without a reading or on overrun the
    // power is 0, but the line eases down (a quarter less each column) instead of falling off a cliff (2026-12-23).
    void followPower(uint64_t now) {
        if (graphAt_ && now - graphAt_ < kGraphMs) return;
        if (!graphAt_ || now - graphAt_ > 5u * kGraphMs) { memset(graph_, 0, sizeof graph_); nmEase_ = 0; }   // the screen was away
        graphAt_ = now ? now : 1u;
        memmove(graph_, graph_ + 1, (kCols - 1u) * sizeof *graph_);
        const bool f = fresh(kTorque, now) && fresh(kRpm, now) && cdsValue_[kTorque] > 0 && !standing(now);
        const float hp = f ? static_cast<float>(md_kw_to_hp(md_power_kw(cdsValue_[kTorque], static_cast<int>(cdsValue_[kRpm] + 0.5)))) : 0;
        graph_[kCols - 1u] = ease(hp, graph_[kCols - 2u]);
        nmEase_ = ease(f ? static_cast<float>(cdsValue_[kTorque]) : 0, nmEase_);
    }
    // Full height = the highest power seen (the peak, or what is on the graph), never less than kGraphMinHp.
    unsigned columnStep(unsigned k) const {
        double top = md_kw_to_hp(dyno_.peak_kw);
        for (unsigned i = 0; i < kCols; ++i) if (graph_[i] > top) top = graph_[i];
        if (top < kGraphMinHp) top = kGraphMinHp;
        const unsigned step = static_cast<unsigned>(graph_[k] / top * kColSteps + 0.5);
        return step || graph_[k] <= 0 ? step : 1u;   // after a big peak, gentle driving stays on the graph instead of vanishing
    }
    // A column's picture slopes from the height before it to its own, so the graph is one smooth outline.
    unsigned columnImage(unsigned k) const { return kCol0 + columnStep(k ? k - 1u : 0u) * (kColSteps + 1u) + columnStep(k); }
    // The strip's button for the shown view is lit (places 0-4 are the strip, tools/make_mdrive.py); Options keeps
    // Tyres lit. Options' own buttons (places kOptPlace0 on) are drawn on Options only, and so is the knob's ring on them.
#ifndef MTYRES_APP
    // Record and Recording (view 106, 2026-12-26) use Options' first place as a button of their own ("View
    // recordings" / which recording) with their own pictures, and Recording its second place too (Replay). The knob
    // can go on to Options' other places, which are not drawn there: its ring then stays on the last button that
    // is drawn, and a press there is that button's (applyPresses). On Replay (view 107) that is the top-right
    // button, Stop.
    bool recView() const { return view_ == 102u || view_ == kSummaryView; }
    unsigned recPlaces() const { return view_ == 102u ? kOptPlace0 + 1u : view_ == kSummaryView ? kOptPlace0 + 2u : kOptPlace0; }
    bool placeShown(unsigned k) const { return view_ == kOptionsView || k < recPlaces(); }
    unsigned ringPlace() const { return (recView() || view_ == kReplayView) && knob_ >= recPlaces() ? recPlaces() - 1u : knob_; }
#else
    bool placeShown(unsigned k) const { return k < kOptPlace0 || view_ == kOptionsView; }   // the last place is "Change: up / down"
#endif
    // The car's compiler (GCC 4.4, -Werror) rejects "k < kStripPlaces" where an app has no strip (MTyres: 0).
    static bool below(unsigned a, unsigned b) { return a < b; }
    unsigned tileImage(unsigned k) const {
        if (!placeShown(k)) return kFsBlank;
#ifndef MTYRES_APP
        if (k >= kOptPlace0 && recView()) return kRecTile0 + (k - kOptPlace0) + (view_ == kSummaryView ? 1u : 0u);
        if (view_ == kSummaryView || view_ == kReplayView) return k == 2u ? kFsOnImage0 + k : kFsTileImage0 + k;   // Record stays lit
#endif
        return below(k, kStripPlaces) && k == (view_ == kOptionsView ? 104u : view_) - 100u ? kFsOnImage0 + k : kFsTileImage0 + k;
    }
    unsigned dotImageShown() const { return view_ == 100u ? dotImage(nowMs()) : kFsBlank; }
    void dashValues() {
        dash_.image(kFsBgModel0, kFsBgImage0);
        dash_.image(kViewModel, kView0 + view_ - 100u);
#ifndef MTYRES_APP   // MTyres' screen file has none of these
        dash_.image(kDotModel, dotImageShown());
        for (unsigned k = 0; k < kGhosts; ++k) dash_.image(kGhostModel0 + k, ghostImage(k));
        for (unsigned side = 0; side < 4u; ++side) dash_.image(kMarkModel0 + side, markImage(side));
        for (unsigned k = 0; k < kCols; ++k)
            dash_.image(kColModel0 + k, view_ == 101u ? columnImage(k) : view_ == kReplayView ? replayColumnImage(k) : kFsBlank);
        for (unsigned n = 0; n < kHealthBands; ++n) dash_.image(kHealthBarModel0 + n, view_ == 103u ? healthBarImage(n) : kFsBlank);
        for (unsigned c = 0; c < kMisWide; ++c) dash_.image(kMisModel0 + c, view_ == 103u && !misNarrow() ? misImage(c) : kFsBlank);
        for (unsigned c = 0; c < MD_CYL; ++c) dash_.image(kMisNModel0 + c, view_ == 103u && misNarrow() ? misImage(c) : kFsBlank);
#endif
        for (unsigned w = 0; w < 4u; ++w) dash_.image(kCornerModel0 + w, cornerImage(w, nowMs()));
        dash_.image(kTyreUnitModel, view_ == 104u ? tyreUnitImage() : kFsBlank);   // all four tyres' unit: one picture
        for (unsigned w = 0; w < 4u; ++w) dash_.image(kTyreBandModel0 + w, view_ == 104u ? tyreBandImage(w, nowMs()) : kFsBlank);
        for (unsigned w = 0; w < 4u; ++w) dash_.image(kTyrePressBandModel0 + w, view_ == 104u ? tyrePressImage(w, nowMs()) : kFsBlank);
        for (unsigned k = 0; k < kFsPlaces; ++k) {
            dash_.image(kFsTileModel0 + k, tileImage(k));
#ifndef MTYRES_APP
            dash_.image(kFsRingModel0 + k, k == ringPlace() && placeShown(k) ? kFsRingImage[k] : kFsBlank);
#else
            dash_.image(kFsRingModel0 + k, k == knob_ && placeShown(k) ? kFsRingImage[k] : kFsBlank);
#endif
        }
        fillTexts(view_, true);
        for (unsigned i = 0; i < kTextModelCount; ++i) dash_.text(kTextModels[i], text_[kTextModels[i] - kFirstText]);
    }
    void dashPages(uint64_t now, bool focusIn = false) {
        if (!dash_.available()) return;
        if (visibleMask_) {
            noPageSince_ = 0;
            if (!dashVisible_) { dash_.pageShown(); dashVisible_ = true; }
        } else if (dashVisible_) {
            if (!noPageSince_) noPageSince_ = now;
            if (now - noPageSince_ >= kPageGoneMs) { dash_.pageHidden(); dashVisible_ = false; noPageSince_ = 0; }
        }
        if (visibleMask_ & focusMask_) {
            noFocusSince_ = 0;
            if (focusIn) dash_.focusBack();
            dashFocused_ = true;
        } else if (dashFocused_ && visibleMask_) {
            if (!noFocusSince_) noFocusSince_ = now;
            if (now - noFocusSince_ >= kFocusGoneMs) { dash_.focus(false); dashFocused_ = false; noFocusSince_ = 0; }
        }
    }
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value, t, sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); dash_.onContext(t); return true; }
    // iDrive's own unit choices: {"units":{...,"airPressure":3,...}}. Only the tyre pressure's unit is used.
    void carUnits(const char* t) {
        const char* p = strstr(t, "\"airPressure\":");
        const bool psi = p && atoi(p + 14) == 3;
        if (psi != carPsi_) trace("car_pressure_unit %s", psi ? "psi" : "other");
        carPsi_ = psi;
        if (!unitsChosen_ && !unitsDirty_) psi_ = psi;   // until Options are saved the page shows the car's unit
    }
    bool onUnits(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value, t, sizeof t); carUnits(t); return true; }
    typedef bmw::Delegate<bool, const bmw::BasicString<unsigned short>&> Cds;
    template <unsigned I> void listen(Cds& d) {
        bmw::BasicString<char> name(kCdsName[I]);
        d.m_exec = &Cds::execImpl<MDrive, &MDrive::onCds<I> >;
        cds_subscribe(this, MDRIVE_NAME, name, d);
    }
    void registerCarData() {
        Cds d;
        d.m_obj = this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec = &Cds::execImpl<MDrive, &MDrive::onGear>;
        cds_subscribe(this, MDRIVE_NAME, gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec = &Cds::execImpl<MDrive, &MDrive::onPdc>;
        cds_subscribe(this, MDRIVE_NAME, pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec = &Cds::execImpl<MDrive, &MDrive::onContext>;
        cds_subscribe(this, MDRIVE_NAME, context, d);
        bmw::BasicString<char> units("vehicle.units");
        d.m_exec = &Cds::execImpl<MDrive, &MDrive::onUnits>;
        cds_subscribe(this, MDRIVE_NAME, units, d);
#ifndef MTYRES_APP
        listen<kAccel>(d);
        listen<kTorque>(d);
#endif
        listen<kRpm>(d);     // MTyres too: an engine that runs or a car that moves is in use (driving())
        listen<kSpeed>(d);
        cdsRegistered_ = true;
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope(MDRIVE_NAME,"preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event(MDRIVE_NAME,shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (dash_.available()) ensureTick(kDashTickMs);
        return true;
    }
    // A recording keeps the tick fast with the screen away: then nothing is built (64 texts and 150 pictures ten
    // times a second for nobody, 2026-12-23).
#ifndef MTYRES_APP
    bool builds() const { return dashVisible_ || visibleMask_ || !(log_ || sportOn()); }
#else
    bool builds() const { return dashVisible_ || visibleMask_ || !log_; }
#endif
    void ensureTick(unsigned delay = kTickMs) {
        if (tickRunning_) return;
        tickRunning_ = true;
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u, data), delay);
    }
    void tick() {
        HmiTraceCall scope(MDRIVE_NAME, "tick", this, generation_, !dash_.available());
        tickRunning_ = true;
        reap();
        reapTyres();
        const uint64_t now = nowMs();
        applyPresses();
#ifndef MTYRES_APP
        runReplay(now);
        // The app left with Recording up: it comes back on Record, never on a page whose Back the knob may not reach.
        if (!visibleMask_ && view_ == kSummaryView) { view_ = 102u; trace("view %u", view_); }
#endif
        saveUnits();
        if (driving(now)) use_.used(now);
        runTyres(now);
        readTyres(now);
        readHealth(now);
        runCollector(now);
        readFrames();
        writeRow(now);
#ifndef MTYRES_APP
        sportTick(now);
        const bool sport = sportOn();
#else
        const bool sport = false;
#endif
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
#ifndef MTYRES_APP
        if (visibleMask_) { followDot(now); followPower(now); }
#endif
        if (dash_.available()) { if (builds()) dashValues(); dash_.tick(); }
        tickRunning_ = false;
        if (dashVisible_ || dash_.wantsFastTick() || log_) ensureTick(kDashTickMs);
        else if (sideChild_ > 0 || tyreChild_ > 0 || healthBusy() || visibleMask_ || firstPress_ || unitsDirty_ || sport ||
                 (!cdsRegistered_ && dash_.available()))   // without the screen program nothing ever subscribes
            ensureTick();
    }
    void shutdown() {
        ++generation_;
        tickRunning_ = false;
        visibleMask_ = 0;
        stopLog(N_("saved"));
#ifndef MTYRES_APP
        stopReplay();
        sg::end();
        sport_.done();
#endif
        stopCollector();
        sideChild_ = -1;
        stopHealth();
        stopTyres();
        tyreChild_ = -1;
        if (sideSocket_ >= 0) { close(sideSocket_); sideSocket_ = -1; }
        if (tyreSocket_ >= 0) { close(tyreSocket_); tyreSocket_ = -1; }
        dash_.shutdown();
    }

    typedef bmw::Delegate<bool, const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec = &Action::execImpl<MDrive, &MDrive::onKnob<K> >;
        addHandler(kFsSelect0 + K, action);
        addKnobs(action, Place<K + 1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec = &Action::execImpl<MDrive, &MDrive::onPress<Id> >;
        addHandler(Id, action);
    }
    template <unsigned N> void addOptions(Action& action, Place<N>) {
        addPress<kOpt0 + N>(action);
        addOptions(action, Place<N + 1u>());
    }
    void addOptions(Action&, Place<kOptCount>) {}

public:
    MDrive(bmw::IDispatcher& d, bmw::BasicString<char> name, unsigned maj, unsigned min,
           bmw::RHMIInterfaceVersion version, const bmw::Bundle& cfg, const bmw::Bundle& res)
        : PluginApp(d, name, maj, min, version, cfg, res), sideSocket_(-1), sideChild_(-1), generation_(0),
          sideRetryAt_(0), sideSent_(0), sideMask_(0), sideRestart_(false), shownAt_(0), nmEase_(0), rpNmEase_(0), graphAt_(0), raw_(false), log_(0), logBytes_(0), logStart_(0), logNextRow_(0), tyreSocket_(-1), tyreChild_(-1), tyreRetryAt_(0), tyreAt_(0),
#ifndef MTYRES_APP
          sport_(kSportFile), sportTaken_(0), sportRead_(0),
#endif
          fahrenheit_(false), psi_(false), unitsDirty_(false), unitsChosen_(false), carPsi_(false), tyreCold_(kColdLimit.def), tyreHot_(kHotLimit.def),
          tyreLow_(kLowLimit.def), tyreHigh_(kHighLimit.def), optDown_(false),
          healthChild_(-1), healthPipe_(-1), healthUsed_(0), healthStart_(0), healthRead_(false), firstPress_(0),
          tickRunning_(false), cdsRegistered_(false), dashVisible_(false), dashFocused_(true), visibleMask_(0),
          focusMask_(0), lastPage_(0), view_(kHomeView), noPageSince_(0), noFocusSince_(0), knob_(0) {
        memset(&side_, 0, sizeof side_);
        memset(&tyre_, 0, sizeof tyre_);
        for (unsigned s = 0; s < kSlots; ++s) slots_[s] = kDefaultSlots[s];
        memset(cdsRaw_, 0, sizeof cdsRaw_);
        memset(cdsAt_, 0, sizeof cdsAt_);
        memset(cdsTracedAt_, 0, sizeof cdsTracedAt_);
        memset(cdsValue_, 0, sizeof cdsValue_);
        memset(presses_, 0, sizeof presses_);
        memset(text_, 0, sizeof text_);
        logName_[0] = logNote_[0] = 0;
        for (unsigned r = 0; r < kRecSlots; ++r) { recBytes_[r] = -1; recNumber_[r] = 0; }
        memset(&g_, 0, sizeof g_);
        md_dyno_reset(&dyno_);
        memset(shown_, 0, sizeof shown_);
        memset(graph_, 0, sizeof graph_);
        clearTrail();
        md_health_clear(&health_);
        healthNote_[0] = healthTime_[0] = 0;
        for (unsigned i = 0; i < kFsPages; ++i) pageKnob_[i] = kFsFirstPlace[i];
#ifndef MTYRES_APP
        shownRec_ = sumCount_ = 0;
        rp_ = -1;
        rpNumber_ = 0;
        rpUsed_ = 0;
        rpSkip_ = rpPair_ = false;
        rpNext_ = 0;
        rpNm_ = rpRpm_ = rpSeconds_ = 0;
        rpNote_ = 0;
        md_dyno_reset(&rpDyno_);
        memset(rpGraph_, 0, sizeof rpGraph_);
        rpNmEase_ = 0;
        sumLoaded_ = false;
        sumSavedAt_ = 0;
        md_rec_start(&rec_, 0);
#endif
    }
    virtual ~MDrive() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown();
        trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown();
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kCollector);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        sideSocket_ = bindLoopback(kSidePort);
        tyreSocket_ = bindLoopback(kTyrePort);
        loadUnits();
#ifndef MTYRES_APP
        sportStart();
#endif
        Action action;
        action.m_obj = this;
        addPress<kDefaults>(action);
        addPress<kButton>(action);
        addPress<kRaw>(action);
#ifndef MTYRES_APP   // MTyres has no strip, and its OPTION menu leaves the units and limits to Options
        addPress<kStrip0>(action);
        addPress<kStrip0 + 1u>(action);
        addPress<kStrip0 + 2u>(action);
        addPress<kStrip0 + 3u>(action);
        addPress<kStrip0 + 4u>(action);
        addPress<kTyreTemp>(action);
        addPress<kTyreCold>(action);
        addPress<kTyreHot>(action);
#endif
        addOptions(action, Place<0u>());
        addPress<kOptDir>(action);
#define MDRIVE_PAGE(id) \
        action.m_exec = &Action::execImpl<MDrive, &MDrive::pageVisibility<id> >; addHandler(id, 11u, action); \
        action.m_exec = &Action::execImpl<MDrive, &MDrive::pageFocus<id> >; addHandler(id, 1u, action);
        MDRIVE_PAGE(100u)   // the one page (the strip switches views)
#undef MDRIVE_PAGE
        action.m_exec=&Action::execImpl<MDrive,&MDrive::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action, Place<0u>());
        const bool fullscreen = dash_.init(this, kDash);
        trace_event(MDRIVE_NAME, fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
        ensureTick();
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel& data) {
        if (key != kTick) return PluginApp::invokeDataUpdate(key, data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation != generation_) return true;
        tick();
        return true;
    }
};
}

extern "C" {
PluginAppInfo pluginAppInfo = {1, MDRIVE_NAME, "owner-development", 1, create_app<MDrive>, destroy_app};
}
