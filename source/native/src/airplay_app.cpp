// Airplay (2026-11-27, owner approved STAGE3_CAR_VIDEO_DESIGN_2026-11-27.md and the "page with hint" preview,
// Previews/Airplay_app_2026-11-27/2_plain_page_with_hint.png): the iPhone's screen on the iDrive display.
//
// The iDrive page (state 100) is one plain picture with the hint ("Waiting for your iPhone ..."); this plugin never
// writes to it. While the page is open it runs the AirPlay receiver (airplay-receiver-qnx --app, GPL-3, a separate
// program) and tells it "show" while the picture is allowed, with the same step-aside rules as the full-screen MShift
// and MHDLive: reverse gear, park distance control, another iDrive screen (camera, Check Control, a call, a menu),
// OPTION / focus loss, and the page being left. Each step-aside is a "hide" sent at once from the handler. Leaving
// the page stops the receiver, so "BMW iDrive" disappears from the iPhone's list. If the receiver stops while its
// picture is up, "--restore" puts the screen back. Works parked and driving (owner: off-road testing only, no
// speed gate).
//
// Settings (2026-12-22, owner approved): OPTION > Settings opens state 101, a plain iDrive list as MShift's setting
// pages. The main page stays shown under it and only loses the focus, so the picture hides and the receiver (with a
// playing video's sound) runs on. The buttons only change state; the tick saves kSettingsFile and writes the two
// labels kQuietMs after the last press. The receiver looks at the file once a second (the delay, YouTube only); the
// name is its --name, so a new name starts it again.
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "Airplay"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "hmi_deadline.h"
#include "screen_control.h"
#include "carplay_handover.h"   // phase 1 probe (2026-11-30): read-only, nothing sent to CarPlay
#include "small_file.h"
#include "lang.h"
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x41495250u;     // "AIRP": the app's one timer
const unsigned kTickMs = 100u;          // while the page is open or the receiver runs (it hides after 1 s with no show)
const unsigned kIdleTickMs = 1000u;     // otherwise (trace flood, 2026-11-27); opening the page posts its own tick
const unsigned kShowMs = 100u;          // the picture may come up this long after the page opens or gets the focus back
const unsigned kSettleMs = 1500u;       // after reverse / PDC end
#ifndef AIRPLAY_RECEIVER                // host tests point these at files that exist
#define AIRPLAY_RECEIVER "/var/opt/hmi/data/ID5/Plugins/Airplay/airplay-receiver-qnx"
#define AIRPLAY_DIR "/var/opt/hmi/data/ID5/AirPlayReceiver"
#endif
const char kReceiver[] = AIRPLAY_RECEIVER;
const char kDir[] = AIRPLAY_DIR;        // its log (the installer's "AirPlay receiver: log" pulls it) and state file
// The receiver's control, as src/screen_control.h's scheme (car_receiver/src/airplay_car_test.c).
const unsigned short kControlPort = 42879, kStatusPort = 42880;
const uint32_t kStatusMagic = 0x4D534352u;
enum { kDown = 0, kUp = 1, kFailed = 2 };
const int kReverseGear = 2;
const int kPdcActive = 1;
// Settings: next to the receiver's other files (the receiver reads "delay_ms", car_receiver/src/car_settings.h).
const char kSettingsFile[] = AIRPLAY_DIR "/settings.txt";
const int kDelayStepMs = 20, kDelayMaxMs = 300;   // the picture earlier (+) or later (-) against the sound
// iDrive gives a plugin no text entry, so the name is one of these (the first is the receiver's own default).
const char* const kNames[] = {"BMW iDrive", "BMW", "My BMW", "Car"};
const unsigned kNameCount = sizeof kNames / sizeof kNames[0];
const unsigned kDelayLabel = 53u, kNameLabel = 54u;   // plugin/Airplay.xml
const unsigned kQuietMs = 400u;         // no file or label write this long after a button press (as MShift)
const unsigned kLabelSettleMs = 1500u;  // nor after the settings page opens or gets the focus back

// The settings file: "delay_ms=N" and "name=..." lines. Anything missing or wrong is the default.
void airplay_settings_parse(const char* text, int& delay, unsigned& name) {
    delay = 0;
    name = 0;
    for (const char* p = text; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : p) {
        if (!strncmp(p, "delay_ms=", 9)) {
            char* end;
            const long v = strtol(p + 9, &end, 10);
            if (end != p + 9 && (!*end || *end == '\n' || *end == '\r') && v >= -kDelayMaxMs && v <= kDelayMaxMs &&
                v % kDelayStepMs == 0) delay = static_cast<int>(v);
        } else if (!strncmp(p, "name=", 5)) {
            const size_t n = strcspn(p + 5, "\r\n");
            for (unsigned i = 0; i < kNameCount; ++i)
                if (strlen(kNames[i]) == n && !strncmp(p + 5, kNames[i], n)) name = i;
        }
    }
}
void airplay_delay_text(char* out, size_t size, int delay, int save_errno) {
    const char* sign = delay > 0 ? "+" : "";
    if (save_errno) snprintf(out, size, tr("Sound/picture delay: %s%d ms - not saved: %s"), sign, delay, strerror(save_errno));
    else snprintf(out, size, tr("Sound/picture delay: %s%d ms"), sign, delay);
}
}

class Airplay : public bmw::PluginApp {
    unsigned generation_;
    bool tickRunning_;
    bool visible_, focused_;
    pid_t child_;
    int control_, status_;
    unsigned state_, seq_;
    bool asked_, quitting_, blocked_;
    // PDC (owner 2026-11-27, car run 12:48: after reversing the PDC display had gone but full-screen never came
    // back): PDC switching on takes full-screen down at once, as before, but no longer holds it down for as long
    // as the car reports PDC on. It comes back when our page has the focus again (back from the PDC view) or
    // when PDC ends. Reverse gear still holds it down for as long as the car is in R.
    bool pdc_held_;
    uint64_t at_, retry_at_;
    bool cds_registered_;
    int gear_, pdc_, vc_, vc_shown_;
    char gear_raw_[48], pdc_raw_[48], wait_why_[64];
    // Settings page (state 101)
    int delay_;                 // ms, -300..300 in 20s
    unsigned name_;             // kNames
    unsigned running_name_;     // the name the running receiver was started with
    bool settings_visible_, settings_focused_;
    bool save_pending_;         // a change to save, by the tick (never inside a button handler)
    int save_errno_;            // why the last save failed (0 = it did not), shown in the delay label
    unsigned labels_dirty_;     // bit 0 the delay label, bit 1 the name label: written by the tick only
    uint64_t label_at_;         // no save or label write before this

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        return static_cast<uint64_t>(t.tv_sec)*1000u+static_cast<uint64_t>(t.tv_nsec)/1000000u;
    }
    void postTick(unsigned delay) {
        if (tickRunning_) return;
        tickRunning_=true;
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u,data),delay);
    }
    bool wantsFastTick() const { return visible_ || child_>0 || asked_ || state_==kUp || settings_visible_ || save_pending_; }

    // A UDP datagram on loopback: never blocks, no iDrive write, so it is allowed in every handler.
    void command(const char* text) {
        if (control_<0) return;
        struct sockaddr_in to;
        memset(&to,0,sizeof to);
        to.sin_family=AF_INET;
        to.sin_port=htons(kControlPort);
        to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        sendto(control_,text,strlen(text),0,reinterpret_cast<struct sockaddr*>(&to),sizeof to);
    }
    void hide(const char* why) {
        if (!asked_ && state_!=kUp) return;
        char text[32];
        snprintf(text,sizeof text,"hide %u",++seq_);
        command(text);
        if (asked_) {
            char event[64];
            snprintf(event,sizeof event,"screen_hide why=%s",why);
            trace_event("Airplay",event);
        }
        asked_=false;
        vc_shown_=-1;
    }
    bool allowed(uint64_t now) const {
        return state_!=kFailed && visible_ && focused_ && now>=at_ && gear_!=kReverseGear && !pdc_held_ && !blocked_;
    }
    void waitTrace(uint64_t now) {
        char why[64]="";
        if (visible_ && !allowed(now))
            snprintf(why,sizeof why,"%s%s%s%s%s",gear_==kReverseGear ? "reverse " : "",pdc_held_ ? "pdc " : "",
                     !focused_ ? "no_focus " : "",blocked_ ? "other_screen " : "",state_==kFailed ? "failed " : "");
        if (!strcmp(why,wait_why_)) return;
        snprintf(wait_why_,sizeof wait_why_,"%s",why);
        if (!why[0]) return;
        char event[220];
        snprintf(event,sizeof event,"screen_wait why=%sgear=%d pdc=%d focus=%d blocked=%d state=%u gear_raw='%s' pdc_raw='%s'",
                 why,gear_,pdc_,focused_ ? 1 : 0,blocked_ ? 1 : 0,state_,gear_raw_,pdc_raw_);
        trace_event("Airplay",event);
    }
    void stopReceiver() {
        if (child_>0) {
            command("quit");
            kill(child_,SIGTERM);   // it puts the screen back on SIGTERM too
            quitting_=true;
        }
        asked_=false;
    }
    void reap() {
        if (child_<=0) return;
        reap_worker(child_);
        if (child_>0) return;
        // Stopped while its picture was up (not asked to): put the screen back.
        if (!quitting_ && state_==kUp) {
            trace_event("Airplay","receiver_died_while_up");
            const char* args[]={kReceiver,"--restore",kDir,0};
            trace_launch("Airplay",this,args,-1);
        }
        if (quitting_) { quitting_=false; retry_at_=0; }
        else retry_at_=nowMs()+5000u;   // it stopped by itself: a 5 s pause before the next start (as MShift)
        state_=kDown;
    }
    // No per-tick trace (car pull 2026-11-27 19:28: Airplay's 100 ms ticks wrote 20 lines a second and pushed every
    // other app's events out of the 5-minute trace). The page is a plain picture: no iDrive write happens here.
    void tick() {
        tickRunning_=true;
        const uint64_t now=nowMs();
        if (!cds_registered_) registerCarData();
        for (unsigned i=0;status_>=0 && i<16;++i) {
            struct { uint32_t magic, state, seq; } s;
            ssize_t n=recv(status_,&s,sizeof s,0);
            if (n<=0) break;
            if (n!=sizeof s || s.magic!=kStatusMagic || s.state>kFailed || s.state==state_) continue;
            char event[48];
            snprintf(event,sizeof event,"picture_state=%u seq=%u",s.state,s.seq);
            trace_event("Airplay",event);
            if (s.state==kFailed) asked_=false;
            if (s.state==kUp) cph::mirrored();   // CarPlay fix: the phone mirrored, nudge CarPlay at its next open
            state_=s.state;
        }
        reap();   // after the reports: a receiver that said UP and then stopped gets "--restore"
        // The receiver runs while the page is open (a spawn, not an iDrive write).
        if (visible_ && child_<=0 && now>=retry_at_) {
            mkdir(kDir,0755);
            const char* args[]={kReceiver,"--app",kDir,"--name",kNames[name_],0};
            child_=trace_launch("Airplay",this,args,-1);
            running_name_=name_;
            retry_at_=now+5000u;
        }
        settingsTick(now);
        waitTrace(now);
        if (allowed(now) && child_>0) {
            char text[32];
            if (!asked_) {
                vc_shown_=vc_;
                char event[64];
                snprintf(event,sizeof event,"screen_show vc=%d gear=%d pdc=%d",vc_,gear_,pdc_);
                trace_event("Airplay",event);
            }
            snprintf(text,sizeof text,"show %u",++seq_);
            command(text);
            asked_=true;
        } else if (asked_ || state_==kUp) {
            hide(asked_ ? "not_allowed" : "still_up");
        }
        tickRunning_=false;
        postTick(wantsFastTick() ? kTickMs : kIdleTickMs);
    }

    // Settings: the file and the labels, kQuietMs after the last press; at most one label write a tick.
    void settingsTick(uint64_t now) {
        if (now<label_at_) return;
        if (save_pending_) {
            save_pending_=false;
            char text[96];
            const int n=snprintf(text,sizeof text,"delay_ms=%d\nname=%s\n",delay_,kNames[name_]);
            errno=0;
            const int failed=saveSmallFile(kSettingsFile,reinterpret_cast<const unsigned char*>(text),static_cast<size_t>(n))
                             ? 0 : (errno ? errno : EIO);
            if (failed || save_errno_) labels_dirty_|=1u;   // the reason appears in, or goes from, the delay label
            save_errno_=failed;
            snprintf(text,sizeof text,"settings delay_ms=%d name=%u save_errno=%d",delay_,name_,failed);
            trace_event("Airplay",text);
            // The receiver takes its name when it starts (the iPhone's list shows it): start it again with the new one.
            if (name_!=running_name_ && child_>0 && !quitting_) { hide("name_changed"); stopReceiver(); }
        }
        if (!settings_visible_ || !settings_focused_ || !labels_dirty_) return;
        char text[160];
        if (labels_dirty_&1u) {
            labels_dirty_&=~1u;
            airplay_delay_text(text,sizeof text,delay_,save_errno_);
            trace_update(this,"Airplay",kDelayLabel,bmw::BasicString<char>(text));
        } else {
            labels_dirty_=0;
            snprintf(text,sizeof text,tr("Receiver name: %s"),kNames[name_]);
            trace_update(this,"Airplay",kNameLabel,bmw::BasicString<char>(text));
        }
    }
    // Button handlers: state only (no file or iDrive write inside a handler, as MShift).
    void changed(unsigned labels) {
        save_pending_=true;
        labels_dirty_|=labels;
        label_at_=hmi_defer_until(label_at_,nowMs(),kQuietMs);
    }
    template <int Step> bool stepDelay(const bmw::Parcel&) {
        HmiTraceCall callback_scope("Airplay","stepDelay",this,0);
        const int next=delay_+Step;
        if (next<-kDelayMaxMs || next>kDelayMaxMs) return true;
        delay_=next;
        changed(1u);
        return true;
    }
    bool nextName(const bmw::Parcel&) {
        HmiTraceCall callback_scope("Airplay","nextName",this,0);
        name_=(name_+1u)%kNameCount;
        changed(2u);
        return true;
    }
    bool resetSettings(const bmw::Parcel&) {
        HmiTraceCall callback_scope("Airplay","resetSettings",this,0);
        delay_=0;
        name_=0;
        changed(3u);
        return true;
    }
    bool settingsVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("Airplay","settingsVisibility",this,0);
        bool show;
        if (!event.readBool(show)) return true;
        trace_event("Airplay", show ? "settings_shown" : "settings_hidden");
        settings_visible_=show;
        if (show) {
            hide("settings");
            label_at_=hmi_defer_until(label_at_,nowMs(),kLabelSettleMs);
            ++generation_;          // the idle tick may be a second away
            tickRunning_=false;
            postTick(kTickMs);
        }
        return true;
    }
    bool settingsFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("Airplay","settingsFocus",this,0);
        bool focused;
        if (!event.readBool(focused)) return true;
        trace_event("Airplay", focused ? "settings_focus_in" : "settings_focus_out");
        settings_focused_=focused;
        if (focused) label_at_=hmi_defer_until(label_at_,nowMs(),kLabelSettleMs);
        return true;
    }
    void loadSettings() {
        char text[256]={0};
        const int fd=open(kSettingsFile,O_RDONLY);
        if (fd>=0) {
            const ssize_t n=read(fd,text,sizeof text-1);
            close(fd);
            text[n>0 ? n : 0]=0;
        }
        airplay_settings_parse(text,delay_,name_);
    }
    bool visibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("Airplay","visibility",this,0);
        bool show;
        if (!event.readBool(show) || show==visible_) return true;
        trace_event("Airplay", show ? "page_shown" : "page_hidden");
        visible_=show;
        if (show) {
            at_=hmi_defer_until(at_,nowMs(),kShowMs);
            blocked_=false;
            pdc_held_=false;
            retry_at_=0;
            ++generation_;          // the page-open tick now, not the next idle one
            tickRunning_=false;
            postTick(0u);           // the receiver starts on the first turn, not a poll later (2026-12-21)
        } else {
            hide("page_hidden");
            stopReceiver();
        }
        return true;
    }
    bool focus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("Airplay","focus",this,0);
        bool focused;
        if (!event.readBool(focused)) return true;
        trace_event("Airplay", focused ? "focus_in" : "focus_out");
        focused_=focused;
        if (focused) {
            at_=hmi_defer_until(at_,nowMs(),kShowMs);
            blocked_=false;
            pdc_held_=false;
        } else {
            hide("focus_lost");
        }
        return true;
    }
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
    static int intField(const char* text,const char* key) {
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
        if (visible_ || was_reverse || gear==kReverseGear) trace_event("Airplay",event);   // as dash_ctl.h
        cph::blocked(gear_==kReverseGear || pdc_==kPdcActive);
        if (gear==kReverseGear) hide("reverse");
        else if (was_reverse) at_=hmi_defer_until(at_,nowMs(),kSettleMs);
        return true;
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
        trace_event("Airplay",event);
        cph::blocked(gear_==kReverseGear || pdc_==kPdcActive);
        if (pdc==kPdcActive) { pdc_held_=true; hide("park_distance_control"); }
        else if (was_active) { if (pdc_held_) at_=hmi_defer_until(at_,nowMs(),kSettleMs); pdc_held_=false; }   // only if PDC was still holding it back (no blink)
        return true;
    }
    bool onGraphicalContext(const bmw::BasicString<unsigned short>& value) {
        char text[300],event[220];
        narrow(value,text,sizeof text);
        const int vc=intField(text,"visibleContext");
        cph::context(vc,text);   // CarPlay fix: CarPlay on screen after mirroring -> borrow/give back. Before the
                                 // same-screen filter: a build may report CarPlay's widget only in a repeat.
        if (vc==vc_) return true;
        vc_=vc;
        snprintf(event,sizeof event,"cds hmi.graphicalContext visibleContext=%d text='%.140s'",vc,text);
        trace_event("Airplay",event);
        if (screen_context_other(vc_shown_,vc)) {
            blocked_=true;
            hide("other_idrive_screen");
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
        d.m_exec=&Cds::execImpl<Airplay,&Airplay::onGear>;
        cds_subscribe(this, "Airplay", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<Airplay,&Airplay::onPdc>;
        cds_subscribe(this, "Airplay", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<Airplay,&Airplay::onGraphicalContext>;
        cds_subscribe(this, "Airplay", context, d);
        cds_registered_=true;
        trace_event("Airplay","cds_registered gear pdc graphicalContext");
    }
    void shutdown() {
        ++generation_;
        tickRunning_=false;
        visible_=false;
        hide("shutdown");
        stopReceiver();
        if (control_>=0) { close(control_); control_=-1; }
        if (status_>=0) { close(status_); status_=-1; }
    }

public:
    unsigned pictureState() const { return state_; }   // host tests
    int delayMs() const { return delay_; }
    unsigned nameIndex() const { return name_; }
    int saveError() const { return save_errno_; }
    Airplay(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
            bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),generation_(0),tickRunning_(false),visible_(false),focused_(true),
          child_(-1),control_(-1),status_(-1),state_(kDown),seq_(0),asked_(false),quitting_(false),blocked_(false),pdc_held_(false),
          at_(0),retry_at_(0),cds_registered_(false),gear_(-1),pdc_(-1),vc_(-1),vc_shown_(-1),
          delay_(0),name_(0),running_name_(0),settings_visible_(false),settings_focused_(true),save_pending_(false),
          save_errno_(0),labels_dirty_(3u),label_at_(0) {
        gear_raw_[0]=pdc_raw_[0]=wait_why_[0]=0;
    }
    virtual ~Airplay() {
        cph::stop();
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown(); trace_stop();
    }
    virtual bool onFinalize() {
        cph::stop();
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        shutdown(); trace_stop(); return true;
    }
    virtual bool onInit() {
        trace_start(kReceiver);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        cph::init();   // probe: guard check + iDrive timer, only on the iDrive's own thread
        shutdown();
        control_=socket(AF_INET,SOCK_DGRAM,0);
        if (control_>=0 && (fcntl(control_,F_SETFL,O_NONBLOCK)<0 || fcntl(control_,F_SETFD,FD_CLOEXEC)<0)) {
            close(control_);
            control_=-1;
        }
        status_=socket(AF_INET,SOCK_DGRAM,0);
        if (status_>=0) {
            struct sockaddr_in address;
            memset(&address,0,sizeof address);
            address.sin_family=AF_INET;
            address.sin_port=htons(kStatusPort);
            address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
            if (fcntl(status_,F_SETFL,O_NONBLOCK)<0 || fcntl(status_,F_SETFD,FD_CLOEXEC)<0 ||
                bind(status_,reinterpret_cast<struct sockaddr*>(&address),sizeof address)<0) {
                close(status_);
                status_=-1;
            }
        }
        typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
        Action action;
        action.m_obj=this;
        action.m_exec=&Action::execImpl<Airplay,&Airplay::visibility>;
        addHandler(100u,11u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::focus>;
        addHandler(100u,1u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::settingsVisibility>;
        addHandler(101u,11u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::settingsFocus>;
        addHandler(101u,1u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::stepDelay<kDelayStepMs> >;    // Picture earlier (+20 ms)
        addHandler(80u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::stepDelay<-kDelayStepMs> >;   // Picture later (-20 ms)
        addHandler(81u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::nextName>;
        addHandler(82u,action);
        action.m_exec=&Action::execImpl<Airplay,&Airplay::resetSettings>;
        addHandler(83u,action);
        loadSettings();
        char build[64];
        snprintf(build,sizeof build,"build receiver=%d show_ms=%u",access(kReceiver,X_OK)==0 ? 1 : 0,kShowMs);
        trace_event("Airplay",build);
        postTick(200u);   // the car data subscriptions, from a tick after start-up
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key,const bmw::Parcel& data) {
        if (key!=kTick) return PluginApp::invokeDataUpdate(key,data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation!=generation_) return true;
        tick();
        return true;
    }
};

extern "C" {
PluginAppInfo pluginAppInfo={1,"Airplay","owner-development",1,
                            create_app<Airplay>,destroy_app};
}
