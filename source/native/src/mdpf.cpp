// MDPF: the diesel particulate filter (2026-12-16). Every request to the car
// is made by mdpf-qnx (src/mdpf_worker.c), which makes all the safety checks itself: this plugin only says "do X" and
// reads its result lines.
//
// Full-screen only, the MGFlasher way (tools/make_mdpf.py, tools/tune_app.py). Nothing is written to iDrive.
//   100 the filter and Start regeneration   101 New filter fitted
// Rules:
//   - Opening the app only reads. While page 100 stays open the values are read again every kRereadMs, and a value is
//     never shown from an earlier visit.
//   - Start regeneration needs a second press within kArmMs; the new-filter reset needs its first button, then the
//     second one within kConfirmMs. Nothing is ever sent by itself or twice.
//   - Cancel takes back the app's own request and only before the regeneration starts (the worker keeps what it needs for
//     that, so it still works after a restart).
//   - "Done" is only said when the distance since the last regeneration became smaller between two reads.
//   - Handlers only note presses; tick() acts on them, one worker at a time. A command is never killed.
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MDPF"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "dash_models_MDPF.h"
#include "dash_ctl.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x4D445054u;      // "MDPT"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const unsigned kSettleMs = 1500u, kArmMs = 6000u, kConfirmMs = 15000u, kRereadMs = 10000u, kKeepResultMs = 20000u;
const long kUnknown = -1000000L;
#ifndef MDPF_DASH_PROGRAM
#define MDPF_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MDPF/dash-screen-qnx"
#define MDPF_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MDPF/MDPF_screen.pak"
#endif
#ifndef MDPF_WORKER
#define MDPF_WORKER "/var/opt/hmi/data/ID5/Plugins/MDPF/mdpf-qnx"
#endif
#ifndef MDPF_DATA_DIR
#define MDPF_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const DashConfig kDash = {"MDPF", MDPF_DASH_PROGRAM, MDPF_DASH_PACK, MDPF_SCREEN_CONTROL_PORT,
                          MDPF_SCREEN_STATUS_PORT, MDPF_SCREEN_SURFACE};
const char kWorker[] = MDPF_WORKER;
const unsigned kTextSize = 384u;   // 3x DashCtl's limit: a translated text is cut there, between letters (as src/mservice.cpp)
// raAction ids, places and text models (tools/make_mdpf.py)
enum { kStart = 20u, kRead = 21u, kConfirm = 22u, kReset = 23u, kCancel = 24u };
enum { kPlaceStart = 0u, kPlaceCancel = 1u, kPlaceConfirm = 4u, kPlaceReset = 5u };
enum { kTState = 60u, kTSoot, kTAsh, kTTemp, kTDist, kTMiles, kTMsg, kTCar, kTAnswer };
enum Job { kNone, kStatus, kStartJob, kCancelJob, kFilterJob };
enum Value { kVSoot, kVAsh, kVTemp, kVDist, kVFuel, kVRun, kVDue, kVLock, kVEngine, kVCancel, kValues };   // the worker's "V" lines
const char* const kValueName[kValues] = {"soot","ash","temp","dist","fuel","run","due","lock","engine","cancel"};
template <unsigned K> struct Place {};

class MDPF : public bmw::PluginApp {
    pid_t child_;
    CarUse use_;
    int pipe_;
    unsigned generation_;
    char out_[1024];
    size_t used_;
    Job job_;

    long v_[kValues];            // the last read (kUnknown: not known now)
    bool supported_;             // the last read found an engine computer the worker knows
    char dde_[8];                // its type, as the worker names it ("" not read)
    char family_;                // '7' or '8'
    bool asked_, done_;          // a regeneration was accepted and not seen finished; one was seen finishing
    long lastDist_;              // the last known distance since a regeneration, m (kept between visits)
    bool lastRun_;
    uint64_t runSince_, idleAt_;  // when it was first seen running, and last seen not running (0: never)
    bool runWhole_;               // it was seen to start, so runSince_ is its start (a read or two late)
    uint64_t armedUntil_;        // a second press on Start regeneration sends until then (0: not armed)
    uint64_t confirmUntil_;      // "Reset the filter values" works until then (0: button 1 not pressed)
    bool statusWanted_;
    uint64_t statusAt_, barUntil_;
    char bar_[kTextSize];        // the last result or problem (empty: none)
    bool hint_;                  // bar_ is about a next press on this page: it goes when the page is left

    unsigned firstPress_;

    unsigned page_;
    bool tickRunning_;
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, lastPage_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_, pageKnob_[2];
    char text_[kLastText-kFirstText+1][kTextSize];

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        return static_cast<uint64_t>(t.tv_sec)*1000u+static_cast<uint64_t>(t.tv_nsec)/1000000u;
    }
    __attribute__((format(printf,2,3))) void trace(const char* fmt, ...) {
        char event[200];
        va_list ap;
        va_start(ap,fmt);
        vsnprintf(event,sizeof event,fmt,ap);
        va_end(ap);
        trace_event("MDPF",event);
    }
    __attribute__((format(printf,3,4))) void put(unsigned model, const char* fmt, ...) {
        va_list ap;
        va_start(ap,fmt);
        vsnprintf(text_[model-kFirstText],kTextSize,fmt,ap);
        va_end(ap);
    }
    __attribute__((format(printf,2,3))) void say(const char* fmt, ...) {
        va_list ap;
        va_start(ap,fmt);
        vsnprintf(bar_,sizeof bar_,fmt,ap);
        hint_=false;
        va_end(ap);
    }

    void result(const char* text) { say("%s",text); barUntil_=nowMs()+kKeepResultMs; }
    void hint(const char* text, uint64_t until) { say("%s",text); barUntil_=until; hint_=true; }

    void forget() { for (unsigned i=0;i<kValues;++i) v_[i]=kUnknown; }

    // ---- the worker ----
    void reap() { reap_worker(child_); }
    bool busy() { reap(); return pipe_>=0 || child_>0; }
    void leaveWorker() {
        ++generation_;
        tickRunning_=false;
        if (pipe_>=0) { close(pipe_); pipe_=-1; }
        reap();
        if (child_>0 && job_==kStatus) kill(child_,SIGTERM);   // a command is never stopped
        child_=-1;
        job_=kNone;
    }
    bool startWorker(Job job, const char* option) {
        if (busy()) return false;
        char host[16];
        if (!installed_gateway(kWorker,host)) host[0]=0;
        const char* args[]={kWorker,"--host",host,option,0};
        int channel[2];
        if (pipe(channel)<0) return false;
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("MDPF",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); trace("worker_start_failed %s",option); result(tr("Could not start the MDPF worker. Run the installer again.")); return false; }
        pipe_=channel[0];
        used_=0;
        job_=job;
        trace("worker_start %s pid=%d",option,child_);
        ensureTick();
        return true;
    }
    void readPipe() {
        if (pipe_<0) return;
        for (unsigned chunk=0;chunk<8;++chunk) {
            const ssize_t n=used_<sizeof out_-1 ? read(pipe_,out_+used_,sizeof out_-1-used_) : 0;
            if (n>0) { used_+=static_cast<size_t>(n); continue; }
            if (n==0 || (errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK)) {
                close(pipe_);
                pipe_=-1;
                out_[used_]=0;
                const Job ended=job_;
                job_=kNone;
                finish(ended);
            }
            return;
        }
    }
    // The worker's result lines (src/mdpf_worker.c): I and V lines, then the result line.
    void finish(Job job) {
        char* last=out_;
        forget();                                      // whatever happened, only what the car just said is shown
        for (char* line=out_;*line;) {
            char* end=line+strcspn(line,"\n");
            const bool more=*end!=0;
            *end=0;
            if (!strncmp(line,"I dde ",6)) snprintf(dde_,sizeof dde_,"%.7s",line+6);
            else if (!strncmp(line,"I family ",9)) family_=line[9];
            else if (!strncmp(line,"V ",2)) {
                for (unsigned i=0;i<kValues;++i) {
                    const size_t n=strlen(kValueName[i]);
                    if (!strncmp(line+2,kValueName[i],n) && line[2+n]==' ' && strcmp(line+3+n,"-")) v_[i]=strtol(line+3+n,0,10);
                }
            }
            else if (line[0]) last=line;
            if (!more) break;
            line=end+1;
        }
        last[strcspn(last,"\r")]=0;
        trace("worker_result job=%d %s",job,last);
        const uint64_t now=nowMs();
        if (v_[kVEngine]==1) use_.used(now);
        if (job==kStatus) {
            supported_=!strcmp(last,"OK");
            if (supported_) {
                follow();
                statusWanted_=true;                    // read again while the page stays open
                statusAt_=now+kRereadMs;
                if (now>=barUntil_) bar_[0]=0;
                return;
            }
        } else {
            statusWanted_=true;                        // after any command, show what the car says now
            statusAt_=now+kSettleMs;
            if (!strcmp(last,"OK start")) {
                asked_=true; done_=false;
                result(v_[kVCancel]==1 ? tr("The car accepted it. Now drive. Pressed by mistake? Cancel works until it starts.")
                                       : tr("The car accepted it. Now drive. This one can't be cancelled here: its old values were not readable."));
                return;
            }
            if (!strcmp(last,"OK cancel")) { asked_=false; result(tr("Cancelled. The car no longer has a regeneration as due.")); return; }
            if (!strcmp(last,"OK filter")) {
                asked_=done_=false;
                lastDist_=kUnknown;                    // the reset may restart the distance: that is no regeneration
                result(tr("The car accepted the new filter. The old values are saved on the car."));
                return;
            }
        }
        if (!strncmp(last,"ERROR no reply",14)) result(tr("No reply from the car. Try again with the ignition on."));
        else if (!strncmp(last,"WARN ",5)) result(last+5);
        else if (!strncmp(last,"REFUSED ",8)) result(last+8);
        else if (!strncmp(last,"ERROR ",6)) result(last+6);
        else result(job!=kStatus ? tr("No answer from the worker. Read again before another try.")
                                 : tr("No answer from the MDPF worker"));
    }
    // One good read further: a regeneration has finished when the distance since the last one starts again.
    void follow() {
        const long dist=v_[kVDist];
        const uint64_t now=nowMs();
        // another one: not running before, or one finished while the app was closed
        if (v_[kVRun]==1 && (!lastRun_ || !runSince_ || (dist!=kUnknown && lastDist_!=kUnknown && dist<lastDist_))) {
            runSince_=now;
            runWhole_=idleAt_ && now-idleAt_<2u*kRereadMs+kRereadMs/2u;
        }
        if (v_[kVRun]==0) { runSince_=0; idleAt_=now; }
        if (v_[kVRun]==1 && !lastRun_) done_=false;
        if (v_[kVCancel]==1) asked_=true;              // ours, also after a restart
        if (v_[kVRun]!=kUnknown) lastRun_=v_[kVRun]==1;
        if (dist==kUnknown) return;
        if (lastDist_!=kUnknown && dist<lastDist_) { done_=true; asked_=false; trace("regeneration_done %ld m, was %ld m",dist,lastDist_); }
        lastDist_=dist;
    }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MDPF","press",this,Id);
        if (!firstPress_) firstPress_=Id;
        use_.used(nowMs());
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        if (kFsPlacePage[K]!=lastPage_) return true;
        knob_=K;
        use_.used(nowMs());
        pageKnob_[kFsPlacePageIndex[K]]=K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MDPF","pageVisibility",this,Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s",Page,visible ? "shown" : "hidden");
        if (visible) { visibleMask_|=1u<<(Page-100u); page_=Page; use_.used(nowMs()); }
        else { visibleMask_&=~(1u<<(Page-100u)); if (page_==Page) page_=0; }
        armedUntil_=confirmUntil_=0;
        if (hint_) { bar_[0]=0; hint_=false; }
        if (Page==100u) {                              // never a value from an earlier visit
            forget();
            statusWanted_=visible;
            statusAt_=nowMs()+kSettleMs;
        }
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(),visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MDPF","pageFocus",this,Page);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_|=1u<<(Page-100u); else focusMask_&=~(1u<<(Page-100u));
        if (focused) {
            use_.used(nowMs());
            lastPage_=Page;
            dash_.pageSwitched();
            knob_=pageKnob_[Page-100u];
        }
        ensureTick();
        dashPages(nowMs(),focused);
        return true;
    }

    // ---- tick: acts on the presses ----
    // Why Start regeneration is off ("": it is on). The worker checks all of it again.
    const char* whyNot() const {
        if (!supported_ || v_[kVRun]==kUnknown) return tr("The car's values are not known. Push Read again with the ignition on.");
        if (v_[kVRun]==1) return tr("It is already regenerating. Keep driving.");
        if (v_[kVLock]==1) return tr("The car has put a lock on regeneration. Read the fault codes first.");
        if (v_[kVEngine]!=1) return tr("Start the engine first.");
        if (v_[kVDue]==1) return tr("A regeneration is already due. Keep driving, the car starts it itself.");
        if (v_[kVFuel]!=kUnknown && v_[kVFuel]<100) return tr("Not enough fuel: it needs at least 10 litres.");
        if (v_[kVFuel]==kUnknown || v_[kVDue]==kUnknown || v_[kVLock]==kUnknown) return tr("Not every value it needs could be read. Please send Diagnostics.");
        return "";
    }
    void applyPresses(uint64_t now) {
        const unsigned id=firstPress_;
        firstPress_=0;
        const bool armed=armedUntil_ && now<armedUntil_;
        if (armedUntil_ && !armed) { armedUntil_=0; if (!id) bar_[0]=0; }
        if (confirmUntil_ && now>=confirmUntil_) { confirmUntil_=0; if (!id) bar_[0]=0; }
        if (!id) return;
        if (id!=kStart) armedUntil_=0;
        const bool confirmed=confirmUntil_!=0;
        confirmUntil_=0;
        if (busy()) { result(tr("Busy - try again in a moment")); trace("press=%u ignored busy",id); return; }
        if (id==kRead) { statusWanted_=false; barUntil_=0; startWorker(kStatus,"--status"); return; }
        if (id==kConfirm) {
            if (!supported_) { hint(tr("The car is not known. Go back and push Read again with the ignition on."),now+kKeepResultMs); return; }
            confirmUntil_=now+kConfirmMs;
            hint(tr("Press button 2 within 15 seconds."),confirmUntil_);
            return;
        }
        if (id==kCancel) {
            if (v_[kVCancel]==1) { bar_[0]=0; startWorker(kCancelJob,"--cancel"); return; }
            result(v_[kVRun]==1 ? tr("It is running: it can only be cancelled before it starts. To stop it, park and switch off.")
                                : tr("Nothing to cancel: only a request made here, and only before it starts."));
            return;
        }
        if (id==kReset) {
            if (!confirmed) { hint(tr("Press button 1 first."),now+kKeepResultMs); return; }
            if (startWorker(kFilterJob,"--filter")) say("%s",tr("Asking the car. The old values are saved before anything changes."));
            return;
        }
        if (*whyNot()) { armedUntil_=0; result(whyNot()); return; }
        if (!armed) {
            armedUntil_=now+kArmMs;
            hint(tr("Press Start regeneration again within 6 seconds to ask the car."),armedUntil_);
            return;
        }
        if (now+kArmMs<armedUntil_+500u) return;   // within 500 ms of arming: a bounce, not the confirmation
        armedUntil_=0;
        bar_[0]=0;
        startWorker(kStartJob,"--start");
    }
    void startJobs(uint64_t now) {
        if (busy() || armedUntil_ || confirmUntil_ || !statusWanted_ || now<statusAt_ || !(visibleMask_&1u)) return;
        if (!use_.inUse(now)) { use_.listen(this,"MDPF"); return; }   // parked: read again with the next sign of use
        statusWanted_=false;
        startWorker(kStatus,"--status");
    }

    // ---- the screen ----
    const char* stateText() const {
        if (job_==kStartJob) return tr("Asking the car...");
        if (job_==kCancelJob) return tr("Cancelling...");
        if (v_[kVRun]==kUnknown) return job_==kStatus || statusWanted_ ? tr("Reading...") : tr("Not known");
        if (v_[kVRun]==1) return tr("Regenerating, keep driving");
        if (v_[kVLock]==1) return tr("Locked by the car");
        if (asked_ || v_[kVDue]==1) return tr("Due: keep driving, the car starts it");
        return done_ ? tr("Done") : tr("Not regenerating");
    }
    void putGrams(unsigned model, long tenths) {
        if (tenths==kUnknown) put(model,"--"); else put(model,"%ld.%ld g",tenths/10,tenths%10);
    }
    void fillTexts(unsigned page) {
        memset(text_,0,sizeof text_);
        if (page==101u) { if (bar_[0]) put(kTAnswer,"%s",bar_); return; }
        put(kTMsg,"%s",bar_[0] ? bar_ : supported_ && v_[kVRun]!=kUnknown && v_[kVRun]!=1 ? whyNot() : "");
        // how long it has been running; ">": it was running already when the app first looked
        if (v_[kVRun]==1 && runSince_ && !strcmp(stateText(),tr("Regenerating, keep driving"))) {
            const unsigned long s=static_cast<unsigned long>((nowMs()-runSince_)/1000u);
            put(kTState,"%s   %s%lu:%02lu",stateText(),runWhole_ ? "" : ">",s/60u,s%60u);
        } else put(kTState,"%s",stateText());
        putGrams(kTSoot,v_[kVSoot]);
        putGrams(kTAsh,v_[kVAsh]);
        if (v_[kVTemp]==kUnknown) put(kTTemp,"--"); else put(kTTemp,"%ld \xb0" "C",v_[kVTemp]);
        if (v_[kVDist]==kUnknown) put(kTDist,"--");
        else {
            put(kTDist,"%ld km",v_[kVDist]/1000);
            put(kTMiles,tr("%ld miles"),static_cast<long>(v_[kVDist]/1609.344));
        }
        if (dde_[0] && dde_[0]!='-') {
            if (supported_) put(kTCar,tr("Engine computer %s (DDE %c)"),dde_,family_); else put(kTCar,tr("Engine computer %s"),dde_);
        }
    }
    bool live(unsigned k) const { return k==kPlaceStart ? !*whyNot() : k==kPlaceCancel ? v_[kVCancel]==1 : k==kPlaceReset ? confirmUntil_!=0 : true; }
    bool lit(unsigned k) const { return k==kPlaceConfirm && confirmUntil_!=0; }
    unsigned tilePicture(unsigned k) const {
        if (kFsGreyable[k] && !live(k)) return kFsGreyImage0+k;
        return kFsLit[k] && lit(k) ? kFsOnImage0+k : kFsTileImage0+k;
    }
    void dashValues() {
        const unsigned page=lastPage_;
        for (unsigned i=0;i<kFsPages;++i) dash_.image(kFsBgModel0+i,kFsPage[i]==page ? kFsBgImage0+i : kFsBlank);
        for (unsigned k=0;k<kFsPlaces;++k) {
            const bool here=kFsPlacePage[k]==page;
            dash_.image(kFsTileModel0+k,here ? tilePicture(k) : kFsBlank);
            dash_.image(kFsRingModel0+k,here && k==knob_ ? kFsRingImage[k] : kFsBlank);
        }
        fillTexts(page);
        for (unsigned i=0;i<kTextModelCount;++i) dash_.text(kTextModels[i],text_[kTextModels[i]-kFirstText]);
    }
    void dashPages(uint64_t now,bool focusIn=false) {
        if (!dash_.available()) return;
        if (visibleMask_) {
            noPageSince_=0;
            if (!dashVisible_) { dash_.pageShown(); dashVisible_=true; }
        } else if (dashVisible_) {
            if (!noPageSince_) noPageSince_=now;
            if (now-noPageSince_>=kPageGoneMs) { dash_.pageHidden(); dashVisible_=false; noPageSince_=0; }
        }
        if (visibleMask_ & focusMask_) {
            noFocusSince_=0;
            if (focusIn) dash_.focusBack();
            dashFocused_=true;
        } else if (dashFocused_ && visibleMask_) {
            if (!noFocusSince_) noFocusSince_=now;
            if (now-noFocusSince_>=kFocusGoneMs) { dash_.focus(false); dashFocused_=false; noFocusSince_=0; }
        }
    }
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value,t,sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value,t,sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value,t,sizeof t); dash_.onContext(t); return true; }
    void registerCarData() {
        typedef bmw::Delegate<bool,const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj=this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec=&Cds::execImpl<MDPF,&MDPF::onGear>;
        cds_subscribe(this, "MDPF", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MDPF,&MDPF::onPdc>;
        cds_subscribe(this, "MDPF", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MDPF,&MDPF::onContext>;
        cds_subscribe(this, "MDPF", context, d);
        cdsRegistered_=true;
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MDPF","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MDPF",shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (dash_.available()) ensureTick(kDashTickMs);
        return true;
    }
    void ensureTick(unsigned delay=kTickMs) {
        if (tickRunning_) return;
        tickRunning_=true;
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u,data),delay);
    }
    void tick() {
        HmiTraceCall scope("MDPF","tick",this,generation_,!dash_.available());
        tickRunning_=true;
        readPipe();
        reap();
        const uint64_t now=nowMs();
        applyPresses(now);
        startJobs(now);
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
        if (dash_.available()) { dashValues(); dash_.tick(); }
        tickRunning_=false;
        if (dashVisible_ || dash_.wantsFastTick()) ensureTick(kDashTickMs);
        else if (busy() || statusWanted_ || firstPress_ || armedUntil_ || confirmUntil_) ensureTick();
    }

    typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec=&Action::execImpl<MDPF,&MDPF::onKnob<K> >;
        addHandler(kFsSelect0+K,action);
        addKnobs(action,Place<K+1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec=&Action::execImpl<MDPF,&MDPF::onPress<Id> >;
        addHandler(Id,action);
    }
    template <unsigned First, unsigned Count> void addPresses(Action& action, Place<Count>) {
        addPress<First>(action);
        addPresses<First+1u>(action,Place<Count-1u>());
    }
    template <unsigned First> void addPresses(Action&, Place<0u>) {}

public:
    MDPF(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
            bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),job_(kNone),
          supported_(false),family_('?'),asked_(false),done_(false),lastDist_(kUnknown),lastRun_(false),runSince_(0),idleAt_(0),runWhole_(false),
          armedUntil_(0),confirmUntil_(0),statusWanted_(false),statusAt_(0),
          barUntil_(0),hint_(false),firstPress_(0),page_(0),tickRunning_(false),cdsRegistered_(false),
          dashVisible_(false),dashFocused_(true),visibleMask_(0),focusMask_(0),lastPage_(0),noPageSince_(0),
          noFocusSince_(0),knob_(0) {
        out_[0]=0; bar_[0]=0; dde_[0]=0;
        forget();
        memset(text_,0,sizeof text_);
        for (unsigned i=0;i<2u;++i) pageKnob_[i]=kFsFirstPlace[i];
    }
    virtual ~MDPF() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        dash_.shutdown();
        leaveWorker(); trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        page_=0;
        dash_.shutdown();
        leaveWorker();
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        leaveWorker();
        Action action;
        action.m_obj=this;
        addPresses<kStart>(action,Place<5u>());        // 20-24
#define MDPF_PAGE(id) \
        action.m_exec=&Action::execImpl<MDPF,&MDPF::pageVisibility<id> >; addHandler(id,11u,action); \
        action.m_exec=&Action::execImpl<MDPF,&MDPF::pageFocus<id> >; addHandler(id,1u,action);
        MDPF_PAGE(100u) MDPF_PAGE(101u)
#undef MDPF_PAGE
        action.m_exec=&Action::execImpl<MDPF,&MDPF::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action,Place<0u>());
        const bool fullscreen=dash_.init(this,kDash);
        trace_event("MDPF",fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
        ensureTick();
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
}

extern "C" {
PluginAppInfo pluginAppInfo={1,"MDPF","owner-development",1,create_app<MDPF>,destroy_app};
}
