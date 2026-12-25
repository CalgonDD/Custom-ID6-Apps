// MxDrive: rear-wheel drive on request, for one F-series xDrive combination (issue #32, design
// docs/superpowers/specs/2026-12-15-mxdrive-design.md). Every request to the car is made by mxdrive-qnx
// (src/mxdrive_worker.c), which makes all the safety checks itself: this plugin only says "do X" and reads its result lines.
//
// Full-screen only, the MGFlasher way (tools/make_mxdrive.py, tools/tune_app.py). Nothing is written to iDrive.
//   100 the drive mode and the two buttons   101 the warning
// Rules:
//   - Opening the app only reads. While page 100 stays open on a supported car the mode is read again every kRereadMs,
//     and a mode is never shown from an earlier visit.
//   - Rear-wheel drive needs the accepted warning and a second press within kArmMs; nothing is ever sent by itself.
//   - Handlers only note presses; tick() acts on them, one worker at a time. A change is never killed.
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MxDrive"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "dash_models_MxDrive.h"
#include "dash_ctl.h"
#include "lang.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x4D584454u;      // "MXDT"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const unsigned kSettleMs = 1500u, kArmMs = 6000u, kRereadMs = 15000u, kKeepResultMs = 12000u;
#ifndef MXD_DASH_PROGRAM
#define MXD_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MxDrive/dash-screen-qnx"
#define MXD_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MxDrive/MxDrive_screen.pak"
#endif
#ifndef MXD_WORKER
#define MXD_WORKER "/var/opt/hmi/data/ID5/Plugins/MxDrive/mxdrive-qnx"
#endif
#ifndef MXD_DATA_DIR
#define MXD_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const DashConfig kDash = {"MxDrive", MXD_DASH_PROGRAM, MXD_DASH_PACK, MXDRIVE_SCREEN_CONTROL_PORT,
                          MXDRIVE_SCREEN_STATUS_PORT, MXDRIVE_SCREEN_SURFACE};
const char kWorker[] = MXD_WORKER;
const char kAcceptedFile[] = MXD_DATA_DIR "/MxDrive-accepted";   // kAcceptedLine or "declined\n"
const char kAcceptedLine[] = "RWD RISK ACCEPTED\n";             // src/mxdrive_worker.c accepts only this
const unsigned kTextSize = 384u;   // 3x DashCtl's limit: a translated text is cut there, between letters (as src/mservice.cpp)
// raAction ids, places and text models (tools/make_mxdrive.py)
enum { kRear = 20u, kXdrive = 21u, kRead = 22u, kAccept = 23u, kDecline = 24u, kPressIds = 25u };
enum { kPlaceRear = 0u, kPlaceXdrive = 1u };
enum { kTMode = 60u, kTCar = 61u, kTReady = 62u, kTMsg = 63u, kTAnswer = 64u };
enum Job { kNone, kStatus, kWrite };
const char kReadFirst[] = N_("Read the warning first: push Warning..., then I understand.");
template <unsigned K> struct Place {};

class MxDrive : public bmw::PluginApp {
    pid_t child_;
    CarUse use_;
    int pipe_;
    unsigned generation_;
    char out_[1024];
    size_t used_;
    Job job_;

    bool accepted_;
    int mode_;                   // 1 xDrive, 0 rear-wheel drive, -1 not known now
    int ready_;                  // Park, engine running, standing still at the last read; -1 not read
    bool supported_;             // the last read found the known pair of modules
    char dsc_[8], lmv_[8];       // the module types, as the worker names them ("" not read)
    uint64_t armedUntil_;        // a second press on Rear-wheel drive sends until then (0: not armed)
    bool statusWanted_;
    uint64_t statusAt_, barUntil_;
    char bar_[kTextSize];        // the last result or problem (empty: none)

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
        trace_event("MxDrive",event);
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
        va_end(ap);
    }

    void result(const char* text) { say("%s",text); barUntil_=nowMs()+kKeepResultMs; }

    // ---- the accepted warning ----
    static bool readLine(const char* path, char* line, size_t room) {
        FILE* f=fopen(path,"r");
        if (!f) return false;
        const bool ok=fgets(line,static_cast<int>(room),f)!=0;
        fclose(f);
        return ok;
    }
    static bool writeLine(const char* path, const char* line) {
        char tmp[256];
        snprintf(tmp,sizeof tmp,"%s.tmp",path);
        FILE* f=fopen(tmp,"w");
        if (!f) return false;
        const bool ok=fputs(line,f)>=0;
        if (fclose(f)!=0 || !ok) { remove(tmp); return false; }
        return rename(tmp,path)==0;
    }
    void loadAccepted() {
        char line[32]="";
        accepted_=readLine(kAcceptedFile,line,sizeof line) && !strcmp(line,kAcceptedLine);
    }

    // ---- the worker ----
    void reap() { reap_worker(child_); }
    bool busy() { reap(); return pipe_>=0 || child_>0; }
    void leaveWorker() {
        ++generation_;
        tickRunning_=false;
        if (pipe_>=0) { close(pipe_); pipe_=-1; }
        reap();
        if (child_>0 && job_==kStatus) kill(child_,SIGTERM);   // a change is never stopped
        child_=-1;
        job_=kNone;
    }
    bool startWorker(Job job, const char* option) {
        if (busy()) return false;
        char host[16];
        if (!installed_gateway(kWorker,host)) host[0]=0;
        const char* args[]={kWorker,"--host",host,"--accepted",kAcceptedFile,option,0};
        int channel[2];
        if (pipe(channel)<0) return false;
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("MxDrive",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); trace("worker_start_failed %s",option); result(tr("Could not start the MxDrive worker. Run the installer again.")); return false; }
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
    // The worker's result lines (src/mxdrive_worker.c): I and V lines, then the result line.
    void finish(Job job) {
        char* last=out_;
        int mode=-1, ready=-1;
        bool engine=false;
        for (char* line=out_;*line;) {
            char* end=line+strcspn(line,"\n");
            const bool more=*end!=0;
            *end=0;
            if (!strncmp(line,"I dsc ",6)) snprintf(dsc_,sizeof dsc_,"%.7s",line+6);
            else if (!strncmp(line,"I lmv ",6)) snprintf(lmv_,sizeof lmv_,"%.7s",line+6);
            else if (!strncmp(line,"V mode ",7)) mode=line[7]=='1' ? 1 : line[7]=='0' ? 0 : -1;
            else if (!strncmp(line,"V engine ",9)) engine=line[9]=='1';
            else if (!strncmp(line,"V ready ",8)) ready=line[8]=='1';
            else if (line[0]) last=line;
            if (!more) break;
            line=end+1;
        }
        last[strcspn(last,"\r")]=0;
        trace("worker_result job=%d %s",job,last);
        const uint64_t now=nowMs();
        if (engine) use_.used(now);
        // Whatever happened, the mode shown is only what the transfer case just said.
        mode_=mode;
        ready_=ready;
        if (job==kStatus) {
            supported_=!strcmp(last,"OK");
            if (supported_) {
                statusWanted_=true;                    // read again while the page stays open
                statusAt_=now+kRereadMs;
                if (now>=barUntil_) bar_[0]=0;
                return;
            }
        } else {
            statusWanted_=true;                        // after any change, show what the car says now
            statusAt_=now+kSettleMs;
            if (!strcmp(last,"OK rear")) { mode_=0; result(tr("Rear-wheel drive is on. Switch the ignition off and on for xDrive.")); return; }
            if (!strcmp(last,"OK xdrive")) { mode_=1; result(tr("xDrive is on.")); return; }
        }
        if (!strncmp(last,"ERROR no reply",14)) result(tr("No reply from the car. Try again with the ignition on."));
        else if (!strncmp(last,"WARN ",5)) result(last+5);
        else if (!strncmp(last,"REFUSED ",8)) result(last+8);
        else if (!strncmp(last,"ERROR ",6)) result(last+6);
        else result(tr(job==kWrite ? N_("No answer from the worker. Switch the ignition off and on to be sure.")
                                   : N_("No answer from the MxDrive worker")));
    }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MxDrive","press",this,Id);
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
        HmiTraceCall callback_scope("MxDrive","pageVisibility",this,Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s",Page,visible ? "shown" : "hidden");
        if (visible) { visibleMask_|=1u<<(Page-100u); page_=Page; use_.used(nowMs()); }
        else { visibleMask_&=~(1u<<(Page-100u)); if (page_==Page) page_=0; }
        if (Page==100u) {                              // never a mode from an earlier visit
            if (armedUntil_) bar_[0]=0;   // "press again": leaving cancels it
            armedUntil_=0;
            if (job_!=kWrite) { mode_=-1; ready_=-1; }
            statusWanted_=visible;
            statusAt_=nowMs()+kSettleMs;
        }
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(),visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MxDrive","pageFocus",this,Page);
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
    void answer(bool yes) {
        if (!writeLine(kAcceptedFile,yes ? kAcceptedLine : "declined\n")) { result("Could not save the answer"); return; }
        loadAccepted();
        if (accepted_ && !strcmp(bar_,tr(kReadFirst))) bar_[0]=0;
        trace("accepted=%d",accepted_);
    }
    void applyPresses(uint64_t now) {
        const unsigned id=firstPress_;
        firstPress_=0;
        const bool armed=armedUntil_ && now<armedUntil_;
        if (armedUntil_ && !armed) { armedUntil_=0; if (!id) bar_[0]=0; }
        if (!id) return;
        if (id==kAccept || id==kDecline) { answer(id==kAccept); return; }
        if (id!=kRear) armedUntil_=0;
        if (id==kRear && !accepted_) { result(tr(kReadFirst)); return; }
        if (busy()) { result(tr("Busy - try again in a moment")); trace("press=%u ignored busy",id); return; }
        if (id==kRead) { statusWanted_=false; barUntil_=0; startWorker(kStatus,"--status"); return; }
        if (!live(id==kRear ? kPlaceRear : kPlaceXdrive)) { result(tr("Not possible now: the car's drive mode is not known. Push Read again.")); return; }
        if (id==kXdrive) { startWorker(kWrite,"--xdrive"); return; }
        if (!armed) {
            armedUntil_=now+kArmMs;
            say("%s",tr("Press Rear-wheel drive again within 6 seconds to switch."));
            barUntil_=armedUntil_;
            return;
        }
        if (now+kArmMs<armedUntil_+500u) return;   // within 500 ms of arming: a bounce, not the confirmation
        armedUntil_=0;
        startWorker(kWrite,"--rear");
    }
    void startJobs(uint64_t now) {
        if (busy() || armedUntil_ || !statusWanted_ || now<statusAt_ || !(visibleMask_&1u)) return;
        if (!use_.inUse(now)) { use_.listen(this,"MxDrive"); return; }   // parked: read again with the next sign of use
        statusWanted_=false;
        startWorker(kStatus,"--status");
    }

    // ---- the screen ----
    void fillTexts(unsigned page) {
        memset(text_,0,sizeof text_);
        if (page==101u) {
            put(kTAnswer,"%s",tr(accepted_ ? N_("Accepted. Go back to use the buttons.") :
                                            N_("Not accepted yet - the rear-wheel drive button stays off.")));
            return;
        }
        if (bar_[0]) put(kTMsg,"%s",bar_);
        put(kTMode,"%s",tr(job_==kWrite ? N_("Switching...") : mode_==1 ? N_("xDrive") : mode_==0 ? N_("Rear-wheel drive") :
                          job_==kStatus || statusWanted_ ? N_("Reading...") : N_("Not known")));
        if (dsc_[0]) put(kTCar,tr("Brake module %s, transfer case %s"),dsc_,lmv_[0]=='-' || !lmv_[0] ? tr("not found") : lmv_);
        if (supported_ && ready_>=0) put(kTReady,"%s",tr(ready_ ? N_("Ready to switch") : N_("Needs Park, engine running")));
    }
    bool live(unsigned k) const {
        if (k==kPlaceRear) return accepted_ && supported_ && mode_>=0;
        if (k==kPlaceXdrive) return supported_ && mode_>=0;
        return true;
    }
    bool lit(unsigned k) const { return supported_ && ((k==kPlaceRear && mode_==0) || (k==kPlaceXdrive && mode_==1)); }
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
        d.m_exec=&Cds::execImpl<MxDrive,&MxDrive::onGear>;
        cds_subscribe(this, "MxDrive", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MxDrive,&MxDrive::onPdc>;
        cds_subscribe(this, "MxDrive", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MxDrive,&MxDrive::onContext>;
        cds_subscribe(this, "MxDrive", context, d);
        cdsRegistered_=true;
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MxDrive","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MxDrive",shown ? "preview_shown" : "preview_hidden");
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
        HmiTraceCall scope("MxDrive","tick",this,generation_,!dash_.available());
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
        else if (busy() || statusWanted_ || firstPress_) ensureTick();
    }

    typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec=&Action::execImpl<MxDrive,&MxDrive::onKnob<K> >;
        addHandler(kFsSelect0+K,action);
        addKnobs(action,Place<K+1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec=&Action::execImpl<MxDrive,&MxDrive::onPress<Id> >;
        addHandler(Id,action);
    }
    template <unsigned First, unsigned Count> void addPresses(Action& action, Place<Count>) {
        addPress<First>(action);
        addPresses<First+1u>(action,Place<Count-1u>());
    }
    template <unsigned First> void addPresses(Action&, Place<0u>) {}

public:
    MxDrive(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
            bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),job_(kNone),
          accepted_(false),mode_(-1),ready_(-1),supported_(false),armedUntil_(0),statusWanted_(false),statusAt_(0),
          barUntil_(0),firstPress_(0),page_(0),tickRunning_(false),cdsRegistered_(false),
          dashVisible_(false),dashFocused_(true),visibleMask_(0),focusMask_(0),lastPage_(0),noPageSince_(0),
          noFocusSince_(0),knob_(0) {
        out_[0]=0; bar_[0]=0; dsc_[0]=0; lmv_[0]=0;
        memset(text_,0,sizeof text_);
        for (unsigned i=0;i<2u;++i) pageKnob_[i]=kFsFirstPlace[i];
    }
    virtual ~MxDrive() {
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
        loadAccepted();
        Action action;
        action.m_obj=this;
        addPresses<kRear>(action,Place<5u>());         // 20-24
#define MXD_PAGE(id) \
        action.m_exec=&Action::execImpl<MxDrive,&MxDrive::pageVisibility<id> >; addHandler(id,11u,action); \
        action.m_exec=&Action::execImpl<MxDrive,&MxDrive::pageFocus<id> >; addHandler(id,1u,action);
        MXD_PAGE(100u) MXD_PAGE(101u)
#undef MXD_PAGE
        action.m_exec=&Action::execImpl<MxDrive,&MxDrive::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action,Place<0u>());
        const bool fullscreen=dash_.init(this,kDash);
        trace_event("MxDrive",fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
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
PluginAppInfo pluginAppInfo={1,"MxDrive","owner-development",1,create_app<MxDrive>,destroy_app};
}
