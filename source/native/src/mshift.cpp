#ifndef HMI_RESCUE_APP   // freeze rescue trace tag (host tests may have set it already)
#define HMI_RESCUE_APP "MShift"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "drive_frame.h"
#include "gauge_core.h"
#include "screen_control.h"
#include "shift_assets.h"
#include "shift_range.h"
#include "debug_trace.h"
#include "lang.h"
#include "cds_subscribe.h"
#include "hmi_deadline.h"
#include "worker_backoff.h"
#include "small_file.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
const unsigned kShiftPoll=0x53484654u;
// The tachometer in two halves so the image file stays small enough for the head unit (2026-11-23): model 54 shows
// ticks 1-16 (55800 + lit), model 59 ticks 17-32 (55833 + lit). Same pictures at or above the target.
const unsigned kTachLow=55800u, kTachHigh=55833u, kTachHalf=16u;
#ifndef MSHIFT_WORKER   // M Apps (src/mapps.cpp) points this into its own folder
#define MSHIFT_WORKER "/var/opt/hmi/data/ID5/Plugins/MShift/mshift-qnx"
#endif
const char kShiftWorker[]=MSHIFT_WORKER;
// Full-screen (2026-11-26): the program and its picture pack.
// Without both the app is the iDrive page it always was.
#ifndef MSHIFT_SCREEN_PROGRAM   // host tests point these at files that exist
#define MSHIFT_SCREEN_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MShift/mshift-screen-qnx"
#define MSHIFT_SCREEN_PACK "/var/opt/hmi/data/ID5/Plugins/MShift/MShift_screen.pak"
#endif
const char kScreenProgram[]=MSHIFT_SCREEN_PROGRAM;
const char kScreenPack[]=MSHIFT_SCREEN_PACK;
// Parked (GitHub battery issue: a page left on screen in a locked car, iDrive never says "hidden"): this long
// without a sign of use, the worker and its requests to the car stop (carInUse, as MCodes' kFlapGraceMs).
const uint64_t kIdleGraceMs=600000u;
const uint64_t kWorkerRetryMs=1000u;  // pause between launches; doubles while workers die young
// Freeze root cause:
// updateModel() blocks until the HMI thread accepts it, and while this app's
// handler is blocked BMW's Loopers busy-spin and starve that thread. So: no
// model updates in the show/hide event or while hidden, a settle delay after
// the page appears, and a small budget of updates per tick (most important first).
//
// Freeze test builds.
// The 03:38 freeze was the page-open first draw: ten image writes in ~1 s, before any live data.
//   MSHIFT_WRITE_MODE 0  normal timing
//                     1  MShift never calls updateModel (worker, ticks and buttons still run)
//                     2  at most 1 write per second, 5 s settle, no writes in the first 5 min after boot
//   MSHIFT_LEAN_DRAW  1  (default) start from the layout's own model defaults, so a page with no live
//                        data writes nothing, and 1 write per tick for kRampMs after every settle
//                     0  the old first draw (every model re-sent), for an exact old-behaviour baseline
#ifndef MSHIFT_WRITE_MODE
#define MSHIFT_WRITE_MODE 0
#endif
#ifndef MSHIFT_LEAN_DRAW
#define MSHIFT_LEAN_DRAW 1
#endif
// HMI_FAST_DRAW (default on with the rescue in mode 0, 2026-11-20 after two car runs): a 100 ms tick
// (up to 30 updates a second; the worker sends a frame about every 70 ms) and a 1 s lean ramp instead of 5 s.
// Car result: 74 of 338 writes stuck (22 %, as at 250 ms), every one freed by the rescue. HMI_FAST_DRAW=0 = 250 ms.
#ifndef HMI_FAST_DRAW
#if defined(HMI_RESCUE) && MSHIFT_WRITE_MODE==0
#define HMI_FAST_DRAW 1
#else
#define HMI_FAST_DRAW 0
#endif
#endif
#if HMI_FAST_DRAW && (!defined(HMI_RESCUE) || MSHIFT_WRITE_MODE!=0)
#error HMI_FAST_DRAW needs HMI_RESCUE and MSHIFT_WRITE_MODE 0
#endif
#if MSHIFT_WRITE_MODE<0 || MSHIFT_WRITE_MODE>2
#error MSHIFT_WRITE_MODE must be 0, 1 or 2
#endif
#if MSHIFT_WRITE_MODE==2
const unsigned kVisiblePollMs=1000u;
const unsigned kSettleMs=5000u;
const unsigned kMaxUpdatesPerTick=1u;   // with the 1 s tick: at most 1 update a second
const uint64_t kBootQuietMs=300000u;    // CLOCK_MONOTONIC counts from boot; the HMI starts seconds after
#else
const unsigned kVisiblePollMs=HMI_FAST_DRAW ? 100u : 250u;
// Hovering an app in the iDrive list shows a live preview, which also counts
// as "visible" while the HMI is at its busiest: wait before doing anything.
const unsigned kSettleMs=1500u;
const unsigned kMaxUpdatesPerTick=3u;  // at most 12 updates a second (fast build: 30)
#endif
const unsigned kRampMs=HMI_FAST_DRAW ? 1000u : 5000u;   // lean draw: 1 write per tick this long after the page settles
// MSHIFT_PLAIN_PAGE 1 (default; 2026-11-26: the backup gauge is not
// needed in apps moved to full screen): the iDrive page is one plain picture (tools/plain_page.py: the full-screen background + header)
// and MShift never draws it - the gauge exists only full-screen. 0 = the old live page (host tests of the draw modes).
#ifndef MSHIFT_PLAIN_PAGE
#define MSHIFT_PLAIN_PAGE 1
#endif
// Full-screen comes up this long after the page opens or gets the focus back (iDrive's page slide-in), instead of
// after the 1.5 s write settle (car 2026-11-26: ~2 s of the old page first). The program is started at page open,
// so it loads its pictures meanwhile. Showing the layer is no iDrive write; the settle still holds for those.
const unsigned kWarmMs=150u, kLingerMs=1000u;   // the list preview (see preview_)
const unsigned kScreenShowMs=100u;   // 2026-12-13, was 300 (it needs to be almost instant)
// The page-open handler only sets state, so the first visible tick is whatever hidden tick comes next: 1 s would
// delay full-screen by up to 1 s. With full-screen installed the hidden tick runs every 200 ms (it only reaps).
const unsigned kHiddenScreenPollMs=200u;   // hidden while the full-screen program still runs / is up
// Trace flood (car pull 2026-11-27 14:30: 5 apps ticking every 200 ms while hidden filled the trace in ~80 s): hidden
// ticks only while full-screen still has something to do; opening the page posts a tick itself.
const unsigned kHiddenPollMs=1000u;  // hidden: only reaps the worker
const unsigned kQuietMs=400u;          // no writes this long after a button press
// The chosen shift-light RPM and speed unit survive restarts and reinstalls; Uninstall removes them.
// 2026-11-26: the target is saved as RPM (5,500-7,000 in 100s); the old file held an index into
// {5800, 6000, 6250, 6500, 6700} and is read once if the new one is missing.
const char kRedlineFile[]="/var/opt/hmi/data/ID5/MShift-display-redline";
const char kTargetFile[]="/var/opt/hmi/data/ID5/MShift-shift-rpm";
const char kOldTargetFile[]="/var/opt/hmi/data/ID5/MShift-shift-light";
const char kUnitFile[]="/var/opt/hmi/data/ID5/MShift-speed-unit";
// Which speed is shown (2026-12-22, a G12 whose dial read 81 while MShift showed 76): 0 = the car's real speed
// (the engine computer's, as always), 1 = the speed the instrument cluster shows (iDrive's car data).
const char kSpeedSourceFile[]="/var/opt/hmi/data/ID5/MShift-speed-source";
const unsigned kOldTargets[]={5800u,6000u,6250u,6500u,6700u};

bool readNumber(const char* path,unsigned& value) {
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    char text[12]={0};
    ssize_t n=read(fd,text,sizeof text-1);
    close(fd);
    if (n<=0) return false;
    char* end=0;
    value=static_cast<unsigned>(strtoul(text,&end,10));
    return end!=text;
}
unsigned indexForRpm(unsigned rpm) {
    if (rpm<shift_target_min()) rpm=shift_target_min();
    unsigned index=(rpm-shift_target_min()+kShiftTargetStep/2u)/kShiftTargetStep;
    const unsigned count=shift_target_count(kShiftTargetCount);
    return index<count ? index : count-1u;
}
unsigned loadTarget(unsigned fallback) {
    unsigned value;
    // A shift point saved under another rev range (the installer's choice) is outside this one: the default then.
    if (readNumber(kTargetFile,value) && value>=shift_target_min() &&
        value<=shift_target_min()+(shift_target_count(kShiftTargetCount)-1u)*kShiftTargetStep) return indexForRpm(value);
    if (shift_top==8000u && readNumber(kOldTargetFile,value) && value<sizeof kOldTargets/sizeof kOldTargets[0])
        return indexForRpm(kOldTargets[value]);
    return fallback;
}
unsigned loadUnit() {
    unsigned value;
    return readNumber(kUnitFile,value) && value==SPEED_KMH ? SPEED_KMH : SPEED_MPH;
}
// Called from the tick only (never a button handler), temp file + rename, no fsync (small_file.h).
bool saveNumber(const char* path,unsigned value) {
    char text[12];
    int n=snprintf(text,sizeof text,"%u\n",value);
    return n>0 && saveSmallFile(path,reinterpret_cast<const unsigned char*>(text),static_cast<size_t>(n));
}
unsigned targetRpm(unsigned index) { return shift_target_min()+index*kShiftTargetStep; }
// The live speed scale in the left wing, model 58: 55951 + ticks lit (0-45 over 0-160 mph or 0-260 km/h).
const unsigned kSpeedScaleBase=55951u, kSpeedTicks=45u;
const int kShiftHysteresisRpm=100;   // the SHIFT flag clears only below target - 100
// Full-screen steps aside for these (car data, as NBT-AAD reads them: driving.gear 2 = R, sensors.PDCStatus 1 =
// park distance control / park assist on). Unconfirmed on an F22 - every value is in the trace for the car test.
const int kReverseGear=2;
const int kPdcActive=1;
}

class MShift : public bmw::PluginApp {
    int socket_;
    pid_t child_;
    unsigned generation_;
    bool visible_;
    unsigned target_;
    unsigned unit_;          // SPEED_MPH / SPEED_KMH
    uint64_t retry_at_;
    bool rpm_listening_;
    uint64_t in_use_at_;     // the last sign of use: the engine turning, the car moving, a press, our page opened (carInUse)
    WorkerBackoff backoff_;  // worker launches slow down while each one dies young
    drive_frame frame_;
    unsigned bar_, barHigh_, lights_;
    int rpm_,kph_;
    bool shift_;
    bool shiftOn_;           // the SHIFT state with hysteresis (shift_ is what the screen shows)
    unsigned redline_;
    bool redline_pending_;
    bool save_pending_;      // a new target to save, written by the tick after the quiet time
    bool unit_save_pending_;
    unsigned status_;        // status strip image shown (model 69)
    unsigned status_number_; // its number (model 74)
    unsigned legend_;        // MPH / KM/H legend shown (model 73)
    unsigned speed_scale_;   // speed scale image shown (model 58)
    // Last image sent per digit model (60..63 RPM, 70..72 speed), so a value
    // change only re-sends the digits that actually changed.
    unsigned digit_images_[16];
    uint64_t settle_until_;  // no model updates before this (page just appeared)
    bool target_dirty_;      // target marker images still to be sent
    bool focused_;           // false while the OPTION panel (or anything else) has the focus
#ifdef MAPPS_SUB
    uint64_t focus_in_at_;   // M Apps: when the page last got the focus (a page that is only made visible - the knob
                             // resting on its strip button - must not take the full-screen window)
#endif
    bool settings_visible_;  // the shift light setting page (state 101) is on screen
    bool settings_focused_;  // same, for focus - it had no handler at all
    bool label_dirty_;       // its label still to be written (by the tick only)
    bool units_visible_;     // the speed units page (state 102)
    bool units_focused_;
    bool units_label_dirty_;
    uint64_t label_at_;      // not before this
    // The start-up draw used to be one unbudgeted call with budget 64 (every
    // bar/lights/shift-flag/digit/target image that differs from its sentinel
    // "never sent" state - up to 12 writes); now spread across this many
    // ticks at the normal kMaxUpdatesPerTick budget instead. 0 = none pending.
    unsigned initial_draw_ticks_left_;
    unsigned digit_turn_;
    // ---- full-screen (src/screen_control.h) ----
    bool screen_available_;  // program and pack installed
    pid_t screen_child_;
    int screen_socket_;      // sends show/hide/quit
    unsigned screen_state_;  // last state the program reported (SCREEN_DOWN / UP / FAILED)
    unsigned screen_seq_;
    bool screen_asked_;      // the last command sent was "show"
    uint64_t screen_retry_at_;
    // The app's preview in the iDrive list (state 106, 2026-12-15): the program starts hidden kWarmMs after the knob
    // rests on the app and ends kLingerMs after it moves on without opening it; keep_at_: the next "keep" (any
    // message holds off the program's 5 s idle exit).
    bool preview_;
    uint64_t warm_at_,linger_until_,keep_at_;
    bool cds_registered_;
    bool polling_;           // a poll is posted (none while idle(): wake() posts the next)
    int gear_, pdc_, vc_;    // car data (-1 = no value yet)
    bool dial_;              // show the dial's speed (kSpeedSourceFile)
    int dial_raw_;           // driving.speedDisplayed as the car sends it, -1 = none yet
    int dial_unit_;          // the unit dial_raw_ is in, learned from the real speed: -1 = not known yet
    unsigned dial_logged_;   // its first values go to the trace
    bool log_first_dial_;    // also while the page is closed (the first values tell its unit on a new car)
    char gear_raw_[48], pdc_raw_[48];   // the car's last raw values, for screen_wait
    char wait_why_[64];      // the reasons last traced by screenWaitTrace (empty = none)
    int vc_shown_;           // iDrive's visible context when the layer went up (-1 = not shown)
    bool screen_blocked_;    // another iDrive screen came up over us: no full-screen until our page is focused again
    // PDC (2026-11-27, car run 12:48: after reversing the PDC display had gone but full-screen never came
    // back): PDC switching on takes full-screen down at once, as before, but no longer holds it down for as long
    // as the car reports PDC on. It comes back when our page has the focus again (back from the PDC view) or
    // when PDC ends. Reverse gear still holds it down for as long as the car is in R.
    bool pdc_held_;
    bool screen_quitting_;   // we told the program to quit: its exit is not a crash
    uint64_t screen_at_;     // no "show" before this (page open / focus back + kScreenShowMs, step-aside + kSettleMs)

    // Every updateModel() of MShift goes through here: mode 1 stops them all in one place. The rescue
    // watcher (HMI_RESCUE builds) times each one inside trace_update().
    template <class Value> void put(unsigned model,const Value& value) {
        if (MSHIFT_WRITE_MODE==1) return;
        trace_update(this,"MShift",model,value);
    }
    void label(unsigned id,const char* value) { put(id,bmw::BasicString<char>(value)); }
    // What each image model shows before any write: the layout's own defaults (tools/make_mshift_art.py),
    // which are also the "no data" picture: bar 0, no lights, shift flag off, " -- " RPM, "-- " speed, default
    // target, MPH. Lean draw starts from these, so only real differences get written.
    // The old draw started from "never sent" and re-sent all of them on every page open.
    void assumeScreenState() {
#if MSHIFT_LEAN_DRAW
        bar_=kTachLow;
        barHigh_=kTachHigh;
        lights_=0;
        shift_=false;
        memset(digit_images_,0xff,sizeof digit_images_);
        for (unsigned i=0;i<4;++i) digit_images_[i]=kDigitBase+(i==1 || i==2 ? 10u : 11u);   // 60..63
        for (unsigned i=0;i<3;++i) digit_images_[10u+i]=kDigitHalf+(i<2 ? 10u : 11u);       // 70..72 "--" centred
        target_dirty_=target_!=kDefaultTarget;
        status_=kStatusNoData;
        status_number_=kStatusNumberNone;
        legend_=kLegendMph;
        speed_scale_=kSpeedScaleBase;
#else
        bar_=0;
        barHigh_=0;
        lights_=static_cast<unsigned>(-1);
        shift_=false;
        memset(digit_images_,0xff,sizeof digit_images_);
        target_dirty_=true;
        status_=0;
        status_number_=0;
        legend_=0;
        speed_scale_=0;
#endif
    }
    bool carInUse(uint64_t now) const { return now-in_use_at_<kIdleGraceMs; }
    // State only: safe in every handler. After a stop the worker starts at once, as when the page opens.
    void used() {
        const uint64_t now=bd_mono_ms();
        if (!carInUse(now)) { retry_at_=0; backoff_.reset(); }
        in_use_at_=now;
    }
    // iDrive's own engine speed, {"RPMSpeed":780} (as MCodes' onRpm; not on every car): it only ever resumes.
    // Listened to from the first stop on, not before (every extra listener is a call into iDrive); tick only.
    void listenRpm() {
        typedef bmw::Delegate<bool,const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj=this;
        d.m_exec=&Cds::execImpl<MShift,&MShift::onRpm>;
        bmw::BasicString<char> name("engine.RPMSpeed");
        cds_subscribe(this, "MShift", name, d);
        rpm_listening_=true;
    }
    bool onRpm(const bmw::BasicString<unsigned short>& value) {
        char text[160];
        narrow(value,text,sizeof text);
        const char* p=strstr(text,"\"RPMSpeed\"");
        p=p ? strchr(p,':') : 0;
        const int rpm=p ? atoi(p+1) : 0;
        if (rpm>=400 && rpm<=10000) used();
        return true;
    }
    // A worker that died on its own while the page still wanted it (not one stopped
    // because the page was hidden) slows down the next launch.
    void reap() {
        const bool was_running=child_>0;
        reap_worker(child_);
        if (was_running && child_<=0) {
            const uint64_t next=backoff_.ended(bd_mono_ms(),kWorkerRetryMs,visible_);
            if (next>retry_at_) retry_at_=next;
        }
        // The full-screen program reports DOWN before every clean exit. Gone while its last report said UP:
        // it died with the layer possibly still on top, so take it off.
        if (screen_child_>0) {
#ifdef MAPPS_SUB
            mapps_screen_reap(screen_child_);
#else
            reap_worker(screen_child_);
#endif
            if (screen_child_<=0) {
                // A stop we asked for (page hidden) is no crash: the program restores the render order itself on
                // SIGTERM, and the next page open starts it at once (car 2026-11-26: fast reopens waited out the
                // 5 s crash pause and launched a needless --restore every time).
                if (screen_quitting_) {
                    screen_quitting_=false;
                    screen_retry_at_=0;
                } else {
                    // Stopped by itself: the 5 s crash pause counts from now (it counted from the start, so a
                    // program warmed up by the list preview could be restarted at once after a crash).
                    screen_retry_at_=bd_mono_ms()+5000u;
                    if (screen_state_==SCREEN_UP) {
                        trace_event("MShift","screen_died_while_up");
                        const char* args[]={kScreenProgram,"--restore",0};
                        trace_launch("MShift",this,args,-1);
                    }
                }
                if (screen_state_!=SCREEN_FAILED) screen_state_=SCREEN_DOWN;
            }
        }
    }
    void stopChild() {
        reap();
        if (child_>0) kill(child_,SIGTERM);
#ifdef MAPPS_SUB   // M Apps v2: the window is shared - never ended by one app (the plugin ends it, src/mapps.cpp)
        screen_child_=-1;
#else
        if (screen_child_>0) {
            screenCommand("quit");
            kill(screen_child_,SIGTERM);   // it takes the layer off on SIGTERM too
            screen_quitting_=true;
        }
#endif
    }
    void shutdown() {
        visible_=false;
        settings_visible_=false;
        units_visible_=false;
        ++generation_;
        stopChild();
        if (socket_>=0) { close(socket_); socket_=-1; }
        if (screen_socket_>=0) { close(screen_socket_); screen_socket_=-1; }
    }
    // Every page closed and nothing a poll would do: the worker and the full-screen program gone, nothing to save.
    bool idle() const {
        return !visible_ && !settings_visible_ && !units_visible_ && child_<=0 && !save_pending_ && !redline_pending_ && !unit_save_pending_ &&
               (!screen_available_ || (cds_registered_ && !preview_ && !linger_until_ && screen_child_<=0 &&
                                       !screen_asked_ && screen_state_!=SCREEN_UP));
    }
    void wake() { if (!polling_) postPoll(); }   // a message only: allowed in every handler
    void postPoll(bool at_once=false) {   // at_once: the page just opened, its first turn is not a poll later (2026-12-21)
        polling_=true;
        bmw::Parcel data;
        data.writeUInt32(kShiftPoll);
        data.writeUInt32(generation_);
        // 40 ms flooded HmiMain3D with model updates and froze the head unit.
        post(bmw::Message(0x40000003u,data),at_once ? 0u : visible_ || settings_visible_ || units_visible_ ? kVisiblePollMs :
                                            preview_ || screen_child_>0 || screen_asked_ || screen_state_==SCREEN_UP ? kHiddenScreenPollMs : kHiddenPollMs);
    }
    // ---- full-screen control ----
    // A UDP datagram on loopback: never blocks, no updateModel, so it is allowed in every handler - the hide has
    // to be immediate when reverse, park distance control or another screen comes.
    void screenCommand(const char* text) {
        if (screen_socket_<0) return;
        struct sockaddr_in to;
        memset(&to,0,sizeof to);
        to.sin_family=AF_INET;
        to.sin_port=htons(SCREEN_CONTROL_PORT);
        to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        sendto(screen_socket_,text,strlen(text),0,reinterpret_cast<struct sockaddr*>(&to),sizeof to);
    }
    void screenHide(const char* why) {
        if (!screen_asked_ && screen_state_!=SCREEN_UP) return;
        char text[32];
#ifdef MAPPS_SUB   // M Apps v2: right after a strip button press the page's own hides are "soft" (the window stays)
        const bool soft=mapps_screen_soft(why);
        snprintf(text,sizeof text,"hide %u%s",++screen_seq_,soft ? " soft" : "");
        if (soft) screen_state_=SCREEN_DOWN;   // the window is the next app's now
#else
        snprintf(text,sizeof text,"hide %u",++screen_seq_);
#endif
        screenCommand(text);
        // Page writes (and the next show) wait a settle from the moment the layer is told to go: iDrive is busy
        // with whatever made us step aside. Set once here, never re-extended while waiting for the DOWN report.
        if (screen_asked_) {
            settle_until_=hmi_defer_until(settle_until_,bd_mono_ms(),kSettleMs);
            char event[64];   // traced once per step-aside, not for every repeat while waiting for DOWN
            snprintf(event,sizeof event,"screen_hide why=%s",why);
            trace_event("MShift",event);
        }
        screen_asked_=false;
        vc_shown_=-1;
    }
    bool screenAllowed(uint64_t now) const {
        return screen_available_ && screen_state_!=SCREEN_FAILED && visible_ && focused_ && !settings_visible_ &&
               !units_visible_ && now>=screen_at_ && gear_!=kReverseGear && !pdc_held_ && !screen_blocked_;
    }
    // The layer may be up (or coming up): the iDrive page underneath gets no writes then.
    bool screenOwnsPage() const { return screen_asked_ || screen_state_==SCREEN_UP; }
    static void narrow(const bmw::BasicString<unsigned short>& value,char* text,size_t size) {
        size_t n=0;
        const unsigned short* p=value.raw();
        while (p && p[n] && n<size-1) { text[n]=p[n]<0x80 ? static_cast<char>(p[n]) : '?'; ++n; }
        text[n]=0;
    }
    static int firstNumber(const char* text) {
        for (const char* p=text;*p;++p)
            if (*p>='0' && *p<='9') return atoi(p);
        return -1;
    }
    static int intField(const char* text,const char* key) {   // "key": <int>
        char pattern[40];
        snprintf(pattern,sizeof pattern,"\"%s\"",key);
        const char* p=strstr(text,pattern);
        if (!p) return -1;
        p+=strlen(pattern);
        while (*p==' ' || *p==':') ++p;
        return (*p=='-' || (*p>='0' && *p<='9')) ? atoi(p) : -1;
    }
    bool onGear(const bmw::BasicString<unsigned short>& value) {
        char text[160],event[200];
        narrow(value,text,sizeof text);
        const int gear=firstNumber(text);
        if (gear==gear_) return true;
        const bool was_reverse=gear_==kReverseGear;
        gear_=gear;
        snprintf(gear_raw_,sizeof gear_raw_,"%.40s",text);
        snprintf(event,sizeof event,"cds driving.gear='%.120s' gear=%d",text,gear);
        if (visible_ || was_reverse || gear==kReverseGear) trace_event("MShift",event);   // as dash_ctl.h
        if (gear==kReverseGear) screenHide("reverse");
        else if (was_reverse) holdScreen();   // out of R: the camera view is still closing
        return true;
    }
    // The dial's speed, from iDrive's car data. The head unit's own files name it (driving.speedDisplayed, in every
    // ID6 version on file) but not its unit, and it only arrives when it changes. So: the unit is learned from the
    // real speed (a dial reads up to about 15% high, in km/h or mph), and a value that does not fit the real speed
    // (old, or another unit) is not shown. shortcut: unit learned above 30 km/h only, the real speed until then.
    bool onSpeedDisplayed(const bmw::BasicString<unsigned short>& value) {
        char text[160],event[200];
        narrow(value,text,sizeof text);
        dial_raw_=firstNumber(text);
        if (dial_logged_<8u && (visible_ || log_first_dial_)) {
            ++dial_logged_;
            snprintf(event,sizeof event,"cds driving.speedDisplayed='%.100s' value=%d real_kph=%d",text,dial_raw_,frame_.kph);
            trace_event("MShift",event);
        }
        return true;
    }
    int shownKph(int kph) {   // the speed to show, in km/h
        if (!dial_ || kph<0 || dial_raw_<0 || dial_raw_>400) return kph;   // above 400: the car's "no value" (65535)
        if (kph>=30) {
            const int ratio=dial_raw_*100/kph;
            const int unit=ratio>=97 && ratio<=118 ? static_cast<int>(SPEED_KMH) : ratio>=60 && ratio<=74 ? static_cast<int>(SPEED_MPH) : -1;
            if (unit>=0 && unit!=dial_unit_) {
                dial_unit_=unit;
                trace_event("MShift",unit==static_cast<int>(SPEED_KMH) ? "dial_speed unit=kmh" : "dial_speed unit=mph");
            }
        }
        if (dial_unit_<0) return kph;
        const int dial=dial_unit_==static_cast<int>(SPEED_KMH) ? dial_raw_ : (dial_raw_*1609344+500000)/1000000;
        return dial*10>=kph*9 && dial*10<=kph*12+30 ? dial : kph;   // 0.9x to 1.2x + 3 of the real speed
    }
    bool onPdc(const bmw::BasicString<unsigned short>& value) {
        char text[160],event[200];
        narrow(value,text,sizeof text);
        const int pdc=firstNumber(text);
        if (pdc==pdc_) return true;
        const bool was_active=pdc_==kPdcActive;
        pdc_=pdc;
        snprintf(pdc_raw_,sizeof pdc_raw_,"%.40s",text);
        snprintf(event,sizeof event,"cds sensors.PDCStatus='%.120s' pdc=%d",text,pdc);
        trace_event("MShift",event);
        if (pdc==kPdcActive) { pdc_held_=true; screenHide("park_distance_control"); }
        else if (was_active) { if (pdc_held_) holdScreen(); pdc_held_=false; }    // parking view still closing,// only if PDC was still holding it back (no blink)
        return true;
    }
    // Reverse and park distance control: our page keeps the focus, so nothing else holds full-screen back once they
    // END - wait the settle from that moment, while the camera / parking view goes. Every other step-aside (another
    // screen, BACK, MENU, OPTION, settings, page hidden) needs our page to be opened or focused again, which already
    // waits kScreenShowMs.
    void holdScreen() {
        screen_at_=hmi_defer_until(screen_at_,bd_mono_ms(),kSettleMs);
    }
    // Any change of iDrive's visible screen while the layer is up means iDrive put something over our page
    // (camera views, Check Control, a call, a menu): step aside and stay aside until our page has the focus again.
    bool onGraphicalContext(const bmw::BasicString<unsigned short>& value) {
        char text[300],event[220];
        narrow(value,text,sizeof text);
        const int vc=intField(text,"visibleContext");
        if (vc==vc_) return true;
        vc_=vc;
        snprintf(event,sizeof event,"cds hmi.graphicalContext visibleContext=%d text='%.140s'",vc,text);
        trace_event("MShift",event);
        if (screen_context_other(vc_shown_,vc)) {
            screen_blocked_=true;
            screenHide("other_idrive_screen");
        } else if (vc_shown_>=0) {
            vc_shown_=vc;
        }
        return true;
    }
    void registerCarData() {
        typedef bmw::Delegate<bool,const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj=this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec=&Cds::execImpl<MShift,&MShift::onGear>;
        cds_subscribe(this, "MShift", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MShift,&MShift::onPdc>;
        cds_subscribe(this, "MShift", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MShift,&MShift::onGraphicalContext>;
        cds_subscribe(this, "MShift", context, d);
        bmw::BasicString<char> dial("driving.speedDisplayed");
        d.m_exec=&Cds::execImpl<MShift,&MShift::onSpeedDisplayed>;
        cds_subscribe(this, "MShift", dial, d);
        cds_registered_=true;
        trace_event("MShift","cds_registered gear pdc graphicalContext speedDisplayed");
    }
    // Runs every tick: start the program while the page is open, keep saying "show" while it is allowed.
    void screenTick(uint64_t now) {
        if (!screen_available_ || screen_socket_<0) return;
        // Started as soon as the page is open (a spawn, not an iDrive write), so it is ready by the first "show".
#ifndef MAPPS_SUB
        if (!visible_ && !preview_ && linger_until_ && now>=linger_until_) {   // moved on without opening it
            linger_until_=0;
            if (screen_child_>0) {
                screenCommand("quit");
                kill(screen_child_,SIGTERM);
                screen_quitting_=true;
            }
        }
#endif
        if ((visible_ || (preview_ && now>=warm_at_)) && screen_child_<=0 && screen_state_!=SCREEN_FAILED &&
            now>=screen_retry_at_) {
#ifdef MAPPS_SUB
            // M Apps v2: one window program for all five apps, started once by the plugin (src/mapps.cpp); it reads
            // MApps_MShift_screen.pak from Plugins/MApps/ itself.
            screen_child_=mapps_screen_launch(this);
#else
            const char* args[]={kScreenProgram,0};
            screen_child_=trace_launch("MShift",this,args,-1);
#endif
            screen_retry_at_=now+5000u;
        }
        screenWaitTrace(now);
        if (screenAllowed(now) && screen_child_>0) {
            char text[56];
            if (!screen_asked_) {
                vc_shown_=vc_;
                char event[64];
                snprintf(event,sizeof event,"screen_show vc=%d gear=%d pdc=%d",vc_,gear_,pdc_);
                trace_event("MShift",event);
            }
            // gear: the readout. Then the strip button with the knob ring (M Apps only, else -1) and the speed to
            // show in km/h when it is the dial's (-1: the worker's real speed), src/mshift_screen.c.
            const int real=frame_.sampled_ms && now-frame_.sampled_ms<DRIVE_HOLD_MS ? frame_.kph : -1;
            const int shown=shownKph(real);
#ifdef MAPPS_RING_MODEL0
            const int ring=mapps_ring();
#else
            const int ring=-1;
#endif
            const int length=snprintf(text,sizeof text,"show %u %u %u %d %d %d",target_,unit_,++screen_seq_,gear_,ring,shown!=real ? shown : -1);
            if (shift_extended && shift_top==8000u && length>0 && static_cast<size_t>(length)<sizeof text)
                snprintf(text+length,sizeof text-static_cast<size_t>(length)," %u",redline_);
            screenCommand(text);
            screen_asked_=true;
        } else if (screen_asked_ || screen_state_==SCREEN_UP) {
            screenHide(screen_asked_ ? "not_allowed" : "still_up");   // repeated until the program reports DOWN
        } else if ((preview_ || linger_until_) && screen_child_>0 && !screen_quitting_ && now>=keep_at_) {
            screenCommand("keep");
            keep_at_=now+1000u;
        }
    }
    // As MHDLive (car run 2026-11-27 12:48): every time the reason full-screen is held back changes while the page
    // is open, one line says which rules hold it and the car's raw gear / PDC values.
    void screenWaitTrace(uint64_t now) {
        char why[64]="";
        if (screen_available_ && visible_ && !screenAllowed(now))
            snprintf(why,sizeof why,"%s%s%s%s%s%s",gear_==kReverseGear ? "reverse " : "",pdc_held_ ? "pdc " : "",
                     !focused_ ? "no_focus " : "",screen_blocked_ ? "other_screen " : "",
                     settings_visible_ || units_visible_ ? "settings " : "",screen_state_==SCREEN_FAILED ? "failed " : "");
        if (!strcmp(why,wait_why_)) return;
        snprintf(wait_why_,sizeof wait_why_,"%s",why);
        if (!why[0]) return;   // only the 0.3 s show delay (or nothing) left: screen_show says the rest
        char event[220];
        snprintf(event,sizeof event,"screen_wait why=%sgear=%d pdc=%d focus=%d blocked=%d state=%u gear_raw='%s' pdc_raw='%s'",
                 why,gear_,pdc_,focused_ ? 1 : 0,screen_blocked_ ? 1 : 0,screen_state_,gear_raw_,pdc_raw_);
        trace_event("MShift",event);
    }
    // Sends changed digit images while budget lasts; returns false if it ran out. Centred (2026-12-09: the
    // digits sat off-centre): an odd number of free slots puts the digits in the half-slot-shifted set (kDigitHalf,
    // white: an odd count of RPM digits is never at the shift point).
    bool digits(unsigned model, unsigned width, const char* text, unsigned base, unsigned& budget) {
        unsigned length=static_cast<unsigned>(strlen(text));
        unsigned offset=length>=width ? 0 : (width-length)/2;
        if (length<width && (width-length)%2u) base=kDigitHalf;
        for (unsigned i=0;i<width;++i) {
            char c=i>=offset && i-offset<length ? text[i-offset] : ' ';
            unsigned image=base+(c==' ' ? 11u : c=='-' ? 10u : c-'0');
            unsigned& sent=digit_images_[model+i-60u];
            if (sent==image) continue;
            if (!budget) return false;
            put(model+i,bmw::ImageID(image));
            sent=image;
            --budget;
        }
        return true;
    }
    // Sends at most `budget` changed models, most important first; whatever is
    // left over is caught up on the next tick (every item compares against
    // what was last sent).
    void draw(uint64_t now, unsigned budget) {
        bool live=visible_ && frame_.sampled_ms && frame_.sampled_ms<=now &&
                  now-frame_.sampled_ms<DRIVE_HOLD_MS;
        int rpm=live ? frame_.rpm : -1;
        int kph=shownKph(live ? frame_.kph : -1);
        int target=static_cast<int>(targetRpm(target_));
        // Hysteresis: on at the target, off only below target - kShiftHysteresisRpm (no flicker on the line).
        shiftOn_=rpm>=0 && (rpm>=target || (shiftOn_ && rpm>=target-kShiftHysteresisRpm));
        bool shift=shiftOn_;
        if (shift!=shift_ && budget) {
            put(57u,bmw::ImageID(shift ? kShiftOn : kShiftOff));
            shift_=shift;
            --budget;
        }
        if (target_dirty_ && budget>=2) {
            put(56u,bmw::ImageID(shift_target_picture(target_,kTargetBase,56000u)));
            put(68u,bmw::ImageID(shift_target_picture(target_,kMarkBase,56010u)));
            target_dirty_=false;
            budget-=2;
        }
        const unsigned bars=shift_bars(rpm);
        const unsigned low=kTachLow+(bars<kTachHalf ? bars : kTachHalf);
        const unsigned high=kTachHigh+(bars>kTachHalf ? bars-kTachHalf : 0u);
        if (low!=bar_ && budget) {
            put(54u,bmw::ImageID(low));
            bar_=low;
            --budget;
        }
        if (high!=barHigh_ && budget) {
            put(59u,bmw::ImageID(high));
            barHigh_=high;
            --budget;
        }
        const unsigned lights=shift_lights(rpm,target,shift);
        if (lights!=lights_ && budget) {
            put(55u,bmw::ImageID(kLightBase+lights));
            lights_=lights;
            --budget;
        }
        char text[48];
        // Whole hundreds: fewer digit images change per tick.
        int displayed_rpm=rpm<0 ? -1 : (rpm+50)/100*100;
        if (displayed_rpm<0) strcpy(text,"--");
        else snprintf(text,sizeof text,"%d",displayed_rpm>9999 ? 9999 : displayed_rpm);
        char rpm_text[48];
        strcpy(rpm_text,text);
        const int speed=kph<0 ? -1 : unit_==SPEED_KMH ? kph : (kph*621371+500000)/1000000;
        if (speed<0) strcpy(text,"--");
        else snprintf(text,sizeof text,"%d",speed);
        // Alternate which number gets the remaining writes, so changing RPM
        // cannot permanently starve speed under the shared three-write cap.
        if ((digit_turn_++)&1u) {
            digits(70u,3u,text,kDigitBase,budget);   // centred over the speed legend in the left wing
            digits(60u,4u,rpm_text,shift ? kDigitWarn : kDigitBase,budget);
        } else {
            digits(60u,4u,rpm_text,shift ? kDigitWarn : kDigitBase,budget);
            digits(70u,3u,text,kDigitBase,budget);   // centred over the speed legend in the left wing
        }
        // Then the speed scale: ticks lit for the speed (0-160 mph / 0-260 km/h), only when the count changes; a
        // reading must be three quarters of a tick past the one shown before it moves, so a speed on a tick
        // boundary cannot flicker.
        {
            const unsigned top=unit_==SPEED_KMH ? 260u : 160u;
            unsigned lit=0;
            if (speed>0) {
                const unsigned exact4=static_cast<unsigned>(speed)*kSpeedTicks*4u/top;   // quarter ticks
                const unsigned shown=speed_scale_>=kSpeedScaleBase ? speed_scale_-kSpeedScaleBase : 0u;
                const unsigned shown4=shown*4u;
                lit=(exact4+2u)/4u;
                if (exact4+3u>shown4 && exact4<shown4+3u) lit=shown;   // within 3/4 of a tick of what is shown
                if (lit>kSpeedTicks) lit=kSpeedTicks;
            }
            const unsigned image=kSpeedScaleBase+lit;
            if (image!=speed_scale_ && budget) {
                put(58u,bmw::ImageID(image));
                speed_scale_=image;
                --budget;
            }
        }
        // The speed legend follows the unit setting (MPH is the layout default).
        const unsigned legend=unit_==SPEED_KMH ? kLegendKmh : kLegendMph;
        if (legend!=legend_ && budget) {
            put(73u,bmw::ImageID(legend));
            legend_=legend;
            --budget;
        }
        // Lowest priority: the status strip changes only with the target or when data comes and goes.
        const unsigned status=live ? kStatusTarget : kStatusNoData;
        if (status!=status_ && budget) {
            put(69u,bmw::ImageID(status));
            status_=status;
            --budget;
        }
        const unsigned number=live ? kStatusNumberBase+target_ : kStatusNumberNone;
        if (number!=status_number_ && budget) {
            put(74u,bmw::ImageID(number));
            status_number_=number;
            --budget;
        }
    }
    // The app's preview in the iDrive list (state 106): see preview_.
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","preview",this,0);
        bool shown;
        if (!PAGE_BOOL(event, shown)) return true;
        trace_event("MShift", shown ? "preview_shown" : "preview_hidden");
        preview_=shown;
        if (shown) { warm_at_=bd_mono_ms()+kWarmMs; linger_until_=0; }
        else linger_until_=bd_mono_ms()+kLingerMs;
        if (!visible_ && screen_available_) { ++generation_; postPoll(); }
        return true;
    }
    bool visibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","visibility",this,0);
        bool show;
        if (!PAGE_BOOL(event, show) || show==visible_) return true;
        trace_event("MShift", show ? "main_shown" : "main_hidden");
        visible_=show;
        frame_.sampled_ms=0;
        // Only state changes here: the HMI is mid-transition, so no updateModel.
        if (show) {
            used();
            retry_at_=0; backoff_.reset(); settle_until_=hmi_defer_until(settle_until_,bd_mono_ms(),kSettleMs);
            ++generation_; postPoll(true);   // the page-open tick now, not the next (slow) hidden one
            linger_until_=0;
            screen_at_=hmi_defer_until(screen_at_,bd_mono_ms(),kScreenShowMs);
            screen_blocked_=false;
            pdc_held_=false;
#ifdef MAPPS_SUB   // M Apps: visible is not enough - only the focus (or a strip press) gives MShift the window
            if (bd_mono_ms()-focus_in_at_>kMAppsFocusPairMs) focused_=false;
#endif
        } else {
            screenHide("page_hidden");
            stopChild();
        }
        return true;
    }
    // Button handler: state only (no updateModel in button handlers: the 10:54
    // freeze). The settings label is written by the next tick once iDrive has
    // finished with the press; the marker images are on the main page (hidden
    // while settings are open) and follow on its next tick.
    template <unsigned Index> bool setTarget(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MShift","setTarget",this,0);
        if (Index>=shift_target_count(kShiftTargetCount)) return false;
        char event[24];
        snprintf(event,sizeof event,"target_button=%u",Index);
        trace_event("MShift", event);
        used();
        if (target_!=Index) { save_pending_=true; wake(); }   // saved by the tick after kQuietMs, not here
        target_=Index;
        label_dirty_=true;
        label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kQuietMs);
        target_dirty_=true;
        return true;
    }
    template <unsigned Rpm> bool setRedline(const bmw::Parcel&) {
        if (!shift_extended || shift_top!=8000u) return false;
        used();
        if (redline_!=Rpm) { redline_pending_=true; wake(); }
        redline_=Rpm;
        label_dirty_=true;
        label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kQuietMs);
        return true;
    }
    template <unsigned Unit> bool setUnit(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MShift","setUnit",this,0);
        trace_event("MShift", Unit==SPEED_KMH ? "unit_button=kmh" : "unit_button=mph");
        used();
        if (unit_!=Unit) { unit_save_pending_=true; wake(); }
        unit_=Unit;
        units_label_dirty_=true;
        label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kQuietMs);
        return true;
    }
    template <unsigned Dial> bool setDial(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MShift","setDial",this,0);
        trace_event("MShift", Dial ? "speed_button=dial" : "speed_button=real");
        used();
        if (dial_!=(Dial!=0u)) { unit_save_pending_=true; wake(); }
        dial_=Dial!=0u;
        units_label_dirty_=true;
        label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kQuietMs);
        return true;
    }
    // Focus (handler type 1): the main page stays "visible" but loses focus
    // when the OPTION panel opens over it; no writes until kSettleMs after it
    // comes back (the 13:12 freeze was a gauge write right then). State only.
    bool focus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","focus",this,0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MShift", focused ? "main_focus_in" : "main_focus_out");
        focused_=focused;
        if (focused) {
            used();
#ifdef MAPPS_SUB   // M Apps: the page really has the knob - the one window draws MShift from now on
            focus_in_at_=bd_mono_ms();
            if (visible_) mapps_screen_active(SCREEN_CONTROL_PORT);
#endif
            settle_until_=hmi_defer_until(settle_until_,bd_mono_ms(),kSettleMs);
            screen_at_=hmi_defer_until(screen_at_,bd_mono_ms(),kScreenShowMs);
            screen_blocked_=false;   // our page has the focus again: full-screen comes back kScreenShowMs later
            pdc_held_=false;
        } else {
            screenHide("focus_lost");
        }
        return true;
    }
    bool settingsVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","settingsVisibility",this,0);
        bool show;
        if (!PAGE_BOOL(event, show)) return true;
        trace_event("MShift", show ? "settings_shown" : "settings_hidden");
        settings_visible_=show;
        if (show) { used(); screenHide("settings"); label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kSettleMs); wake(); }  // state only
        return true;
    }
    // Focus (handler type 1): the settings page stays "visible" but loses
    // focus while OPTION is open over it, same as the main page - it had no
    // such handler at all, so targetLabel() could fire right into that busy
    // moment. State only, as above.
    bool settingsFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","settingsFocus",this,0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MShift", focused ? "settings_focus_in" : "settings_focus_out");
        settings_focused_=focused;
        if (focused) label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kSettleMs);
        return true;
    }
    bool unitsVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","unitsVisibility",this,0);
        bool show;
        if (!PAGE_BOOL(event, show)) return true;
        trace_event("MShift", show ? "units_shown" : "units_hidden");
        units_visible_=show;
        if (show) { used(); screenHide("settings"); label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kSettleMs); wake(); }
        return true;
    }
    bool unitsFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MShift","unitsFocus",this,0);
        bool focused;
        if (!PAGE_BOOL(event, focused)) return true;
        trace_event("MShift", focused ? "units_focus_in" : "units_focus_out");
        units_focused_=focused;
        if (focused) label_at_=hmi_defer_until(label_at_,bd_mono_ms(),kSettleMs);
        return true;
    }
    void targetLabel() {
        char text[192], redline[88];
        snprintf(text,sizeof text,tr("Shift light at %u RPM"),targetRpm(target_));
        if (shift_extended && shift_top==8000u) {
            snprintf(redline,sizeof redline,tr("Display redline at %u RPM"),redline_);
            const size_t length=strlen(text);
            snprintf(text+length,sizeof text-length," / %s",redline);
        }
        label_dirty_=false;
        label(53u,text);
    }
    void unitsLabel() {
        units_label_dirty_=false;
        label(75u,unit_==SPEED_KMH ? (dial_ ? N_("Speed in km/h, like the dial") : N_("Speed in km/h, real speed"))
                                   : (dial_ ? N_("Speed in mph, like the dial") : N_("Speed in mph, real speed")));
    }

public:
    bool shiftShown() const { return shift_; }   // host tests
    unsigned screenState() const { return screen_state_; }
    MShift(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
              bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),socket_(-1),child_(-1),generation_(0),
          visible_(false),target_(kDefaultTarget),unit_(SPEED_MPH),retry_at_(0),rpm_listening_(false),in_use_at_(0),bar_(0),barHigh_(0),lights_(0),
          rpm_(-2),kph_(-2),shift_(false),shiftOn_(false),redline_(SHIFT_REDLINE_MAX),redline_pending_(false),save_pending_(false),unit_save_pending_(false),
          status_(kStatusNoData),status_number_(kStatusNumberNone),legend_(kLegendMph),speed_scale_(kSpeedScaleBase),
          settle_until_(0),target_dirty_(true),
          focused_(true),
#ifdef MAPPS_SUB
          focus_in_at_(0),
#endif
          settings_visible_(false),settings_focused_(true),label_dirty_(true),
          units_visible_(false),units_focused_(true),units_label_dirty_(true),
          label_at_(0),initial_draw_ticks_left_(0),digit_turn_(0),
          screen_available_(false),screen_child_(-1),screen_socket_(-1),screen_state_(SCREEN_DOWN),screen_seq_(0),
          screen_asked_(false),screen_retry_at_(0),preview_(false),warm_at_(0),linger_until_(0),keep_at_(0),
          cds_registered_(false),polling_(false),gear_(-1),pdc_(-1),vc_(-1),vc_shown_(-1),
          screen_blocked_(false),pdc_held_(false),screen_quitting_(false),screen_at_(0) {
        gear_raw_[0]=pdc_raw_[0]=wait_why_[0]=0;
        dial_=false; dial_raw_=-1; dial_unit_=-1; dial_logged_=0u; log_first_dial_=true;
        memset(&frame_,0,sizeof frame_);
        memset(digit_images_,0xff,sizeof digit_images_);
    }
    // The rescue watcher is stopped (joined) first: the HMI may unload this .so right after.
    virtual ~MShift() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown(); trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown(); trace_stop(); return true;
    }
    virtual bool onInit() {
        trace_start(kShiftWorker);
        shutdown();
        memset(&frame_,0,sizeof frame_);
        rpm_=kph_=-2;
        socket_=socket(AF_INET,SOCK_DGRAM,0);
        if (socket_>=0) {
            struct sockaddr_in address;
            memset(&address,0,sizeof address);
            address.sin_family=AF_INET;
            address.sin_port=htons(DRIVE_PORT);
            address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
            if (fcntl(socket_,F_SETFL,O_NONBLOCK)<0 || fcntl(socket_,F_SETFD,FD_CLOEXEC)<0 ||
                bind(socket_,reinterpret_cast<struct sockaddr*>(&address),sizeof address)<0) {
                close(socket_);
                socket_=-1;
            }
        }
        screen_available_=access(kScreenProgram,X_OK)==0 && access(kScreenPack,R_OK)==0;
        if (screen_available_) {
            screen_socket_=socket(AF_INET,SOCK_DGRAM,0);
            if (screen_socket_>=0 && (fcntl(screen_socket_,F_SETFL,O_NONBLOCK)<0 ||
                                      fcntl(screen_socket_,F_SETFD,FD_CLOEXEC)<0)) {
                close(screen_socket_);
                screen_socket_=-1;
            }
        }
        typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
        Action action;
        action.m_obj=this;
        action.m_exec=&Action::execImpl<MShift,&MShift::visibility>;
        addHandler(100u,11u,action);
#ifndef MAPPS_SUB   // M Apps has its own list entry and preview
        action.m_exec=&Action::execImpl<MShift,&MShift::previewVisibility>;
        addHandler(106u,11u,action);
#endif
        action.m_exec=&Action::execImpl<MShift,&MShift::focus>;
        addHandler(100u,1u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::settingsVisibility>;
        addHandler(101u,11u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::settingsFocus>;
        addHandler(101u,1u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::unitsVisibility>;
        addHandler(102u,11u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::unitsFocus>;
        addHandler(102u,1u,action);
        // Shift light 5,500-7,000 RPM: actions 80-95 (tools/make_mshift_art.py settings()).
#define MSHIFT_TARGET(i) action.m_exec=&Action::execImpl<MShift,&MShift::setTarget<i> >; addHandler(80u+i,action)
        MSHIFT_TARGET(0); MSHIFT_TARGET(1); MSHIFT_TARGET(2); MSHIFT_TARGET(3);
        MSHIFT_TARGET(4); MSHIFT_TARGET(5); MSHIFT_TARGET(6); MSHIFT_TARGET(7);
        MSHIFT_TARGET(8); MSHIFT_TARGET(9); MSHIFT_TARGET(10); MSHIFT_TARGET(11);
        MSHIFT_TARGET(12); MSHIFT_TARGET(13); MSHIFT_TARGET(14); MSHIFT_TARGET(15);
#undef MSHIFT_TARGET
#define MSHIFT_EXTRA(i) action.m_exec=&Action::execImpl<MShift,&MShift::setTarget<16u+i> >; addHandler(120u+i,action)
        MSHIFT_EXTRA(0); MSHIFT_EXTRA(1); MSHIFT_EXTRA(2); MSHIFT_EXTRA(3); MSHIFT_EXTRA(4);
        MSHIFT_EXTRA(5); MSHIFT_EXTRA(6); MSHIFT_EXTRA(7); MSHIFT_EXTRA(8); MSHIFT_EXTRA(9);
#undef MSHIFT_EXTRA
#define MSHIFT_REDLINE(i) action.m_exec=&Action::execImpl<MShift,&MShift::setRedline<SHIFT_REDLINE_MIN+SHIFT_REDLINE_STEP*i> >; addHandler(130u+i,action)
        MSHIFT_REDLINE(0); MSHIFT_REDLINE(1); MSHIFT_REDLINE(2); MSHIFT_REDLINE(3);
        MSHIFT_REDLINE(4); MSHIFT_REDLINE(5); MSHIFT_REDLINE(6); MSHIFT_REDLINE(7);
        MSHIFT_REDLINE(8); MSHIFT_REDLINE(9); MSHIFT_REDLINE(10);
#undef MSHIFT_REDLINE
        action.m_exec=&Action::execImpl<MShift,&MShift::setUnit<SPEED_MPH> >;
        addHandler(96u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::setUnit<SPEED_KMH> >;
        addHandler(97u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::setDial<0u> >;   // real speed / like the dial
        addHandler(98u,action);
        action.m_exec=&Action::execImpl<MShift,&MShift::setDial<1u> >;
        addHandler(99u,action);
        shift_range_load(kScreenPack);   // the rev range the installer chose, before anything uses a shift point
        target_=loadTarget(kDefaultTarget);
        redline_=SHIFT_REDLINE_MAX;
        { unsigned v; if (readNumber(kRedlineFile,v) && shift_redline_valid(v)) redline_=v; }
        unit_=loadUnit();
        { unsigned v; dial_=readNumber(kSpeedSourceFile,v) && v==1u; }
        label_dirty_=true;  // written when the setting page is first shown
        units_label_dirty_=true;
        assumeScreenState();  // after the target is known: lean draw only re-sends a non-default one
        // draw() (below) is model writes, same freeze risk as any other
        // updateModel() call - done from the first tick, not here: onInit()
        // runs while the whole plugin subsystem may still be loading,
        // exactly the kind of HMI-busy moment the freeze rules exist to
        // avoid. Spread across enough ticks to cover bar + lights + shift
        // flag + 7 digits + target x2 + status x2 + legend + speed scale (16)
        // at the normal kMaxUpdatesPerTick budget, same as any other write,
        // not one unbounded burst.
        initial_draw_ticks_left_=(16u+kMaxUpdatesPerTick-1u)/kMaxUpdatesPerTick;
        // Which test build is running, in every trace a pull collects.
#ifdef HMI_RESCUE
        const int rescue_on=1;
#else
        const int rescue_on=0;
#endif
        char build[96];
        snprintf(build,sizeof build,"build write_mode=%d lean_draw=%d rescue=%d fullscreen=%d plain_page=%d show_ms=%u",
                 MSHIFT_WRITE_MODE,MSHIFT_LEAN_DRAW,rescue_on,screen_available_ ? 1 : 0,MSHIFT_PLAIN_PAGE,kScreenShowMs);
        trace_event("MShift",build);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        postPoll();
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key,const bmw::Parcel& data) {
        if (key!=kShiftPoll) return PluginApp::invokeDataUpdate(key,data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation!=generation_) return true;
        HmiTraceCall scope("MShift","tick",this,generation_,!screen_available_);
        uint64_t now=bd_mono_ms();
        // Car data subscriptions from the first tick, not onInit() (as NBT-AAD's iDrive app registers them from
        // a task posted after start-up): only needed for full-screen.
        if (!cds_registered_ && screen_available_) registerCarData();
        // One gated call per tick, never two: if the page is already settled
        // and visible this same tick, the normal draw() below already covers
        // it - calling draw() here too, as this used to, doubled the budget
        // (up to 6 writes in one tick instead of 3) on exactly the tick the
        // page happened to become visible while the start-up draw was still
        // in progress.
        const bool settled=visible_ && focused_ && now>=settle_until_;
        if (settled && initial_draw_ticks_left_) --initial_draw_ticks_left_;
        if (socket_<0) return true;
        reap();
        // Full-screen: the worker feeds the program, so it starts with the page, not after the write settle.
        if (visible_ && (screen_available_ || now>=settle_until_) && child_<=0 && now>=retry_at_ && carInUse(now)) {
            char host[16];
            if (installed_gateway(kShiftWorker,host)) {
                char port[8];
                snprintf(port,sizeof port,"%u",static_cast<unsigned>(SCREEN_FRAME_PORT));
                const char* args[]={kShiftWorker,"--host",host,screen_available_ ? "--screen-port" : 0,port,0};
                child_=trace_launch("MShift",this,args,-1);
                if (child_>0) backoff_.launched(now);
            }
            retry_at_=now+backoff_.pause(kWorkerRetryMs);
        }
        // Drain everything queued (the worker sends every >=70 ms): 8 per tick fell behind mode 2's 1 s
        // tick, leaving only stale frames - i.e. "no data" on screen. The full-screen program's 12-byte
        // status reports arrive on the same socket.
        for (unsigned i=0;i<64;++i) {
            union { drive_frame frame; screen_status status; } next;
            ssize_t n=recv(socket_,&next,sizeof next,0);
            if (n<=0) break;
            if (n==sizeof next.frame && visible_ && next.frame.sampled_ms>=frame_.sampled_ms &&
                next.frame.sampled_ms<=now && next.frame.rpm>=-1 && next.frame.rpm<=16383 &&
                next.frame.kph>=-1 && next.frame.kph<=255) frame_=next.frame;
            else if (n==sizeof next.status && next.status.magic==SCREEN_STATUS_MAGIC && next.status.state<=SCREEN_FAILED &&
                     next.status.state!=screen_state_) {
                char event[48];
                snprintf(event,sizeof event,"screen_state=%u seq=%u",next.status.state,next.status.seq);
                trace_event("MShift",event);
                if (next.status.state==SCREEN_FAILED) screen_asked_=false;
                screen_state_=next.status.state;
            }
        }
        if (frame_.sampled_ms && now-frame_.sampled_ms<DRIVE_HOLD_MS && (frame_.rpm>0 || frame_.kph>0)) in_use_at_=now;
        if (visible_ && !carInUse(now)) {   // parked: no more requests (the screen program stays)
            if (!rpm_listening_) listenRpm();
            if (child_>0) kill(child_,SIGTERM);
        }
        screenTick(now);
        if (save_pending_ && now>=label_at_) {   // the button only marked it; files are written here
            if (!saveNumber(kTargetFile,targetRpm(target_))) trace_event("MShift","target_not_saved");
            save_pending_=false;
        }
        if (redline_pending_ && now>=label_at_) {
            if (!saveNumber(kRedlineFile,redline_)) trace_event("MShift","redline_not_saved");
            redline_pending_=false;
        }
        if (unit_save_pending_ && now>=label_at_) {
            if (!saveNumber(kUnitFile,unit_)) trace_event("MShift","unit_not_saved");
            if (!saveNumber(kSpeedSourceFile,dial_ ? 1u : 0u)) trace_event("MShift","speed_source_not_saved");
            unit_save_pending_=false;
        }
        unsigned budget=kMaxUpdatesPerTick;
#if MSHIFT_WRITE_MODE==2
        if (now<kBootQuietMs) budget=0;                                   // HMI still starting up
#endif
        // Lean draw: one write per tick while the page has only just settled (page open, focus back),
        // the moment the 03:38 freeze hit, instead of the full per-tick budget.
        if (MSHIFT_LEAN_DRAW && budget>1u && now<settle_until_+kRampMs) budget=1u;
        if (budget && settings_visible_ && settings_focused_ && label_dirty_ && now>=label_at_) {
            targetLabel(); --budget;
        }
        if (budget && units_visible_ && units_focused_ && units_label_dirty_ && now>=label_at_) {
            unitsLabel(); --budget;
        }
        // Full-screen up (or asked for): the iDrive page underneath is not written at all.
        // Plain page (default): never drawn, whatever the full-screen program does.
        if (!MSHIFT_PLAIN_PAGE && settled && budget && !screenOwnsPage()) draw(now,budget);
        if (idle()) polling_=false;   // closed, nothing waiting: the next poll comes with the next page or press
        else postPoll();  // only after this tick's writes
        return true;
    }
};

#ifndef MAPPS_SUB   // M Apps builds this app inside its own plugin (src/mapps.cpp)
extern "C" {
PluginAppInfo pluginAppInfo={1,"MShift","owner-development",1,
                            create_app<MShift>,destroy_app};
}
#endif
