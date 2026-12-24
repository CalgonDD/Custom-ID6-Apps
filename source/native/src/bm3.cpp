// BM3: changes a bootmod3 CustomROM's map, exhaust flap, Active Sound and burbles (design
// docs/superpowers/specs/2026-12-09-bm3-mgflasher-design.md; owner-approved look Previews/BM3_MGFlasher_2026-12-09/v3).
// Not made or supported by bootmod3. Every diagnostic request is made by bm3-qnx (src/bm3_worker.c): this plugin only
// says "do X" and reads its one result line.
//
// Full-screen only, the MService way (tools/make_bm3.py, tools/tune_app.py): every page is the plain picture plus real
// buttons at the tile places; src/dash_screen.c draws everything. Nothing is written to iDrive.
//   100 Live Control     101 the tune question ("Does this car run bootmod3?")
// Rules (owner-approved design):
//   - Nothing is started at all until the question is answered Yes (BM3-confirmed holds exactly "yes\n").
//   - Handlers only note presses; tick() acts on them. One worker at a time: while one runs, control presses are
//     ignored ("Busy"); of several presses in one tick only the first counts.
//   - Opening page 100 reads the ROM and the current map (--identify) once the page has settled (kSettleMs).
//   - Maps and burbles need a ROM in the list; flap and Active Sound need the bootmod3 marker only.
//   - A forced flap (Open / Closed) is sent again every second while page 100 is shown; leaving the page sends Auto
//     once, and so does a parked car (src/car_use.h). While MCodes holds the flap (MCodes-flap-mode not "0") BM3 sends no flap request.
//   - Only a ROM read (--identify) is ever stopped when the app closes; a change is never killed.
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "BM3"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "dash_models_BM3.h"
#include "dash_ctl.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x424D3354u;      // "BM3T"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const unsigned kSettleMs = 1500u, kFlapRepeatMs = 1000u, kReleaseTries = 5u;
#ifndef BM3_DASH_PROGRAM
#define BM3_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/BM3/dash-screen-qnx"
#define BM3_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/BM3/BM3_screen.pak"
#endif
#ifndef BM3_WORKER
#define BM3_WORKER "/var/opt/hmi/data/ID5/Plugins/BM3/bm3-qnx"
#endif
#ifndef BM3_NAMES_FILE   // the installer writes it beside the app: line i is the owner's name for Map i (2026-12-23)
#define BM3_NAMES_FILE "/var/opt/hmi/data/ID5/Plugins/BM3/BM3-map-names"
#endif
#ifndef BM3_DATA_DIR
#define BM3_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const DashConfig kDash = {"BM3", BM3_DASH_PROGRAM, BM3_DASH_PACK, BM3_SCREEN_CONTROL_PORT, BM3_SCREEN_STATUS_PORT,
                          BM3_SCREEN_SURFACE};
const char kWorker[] = BM3_WORKER;
const char kConfirmedFile[] = BM3_DATA_DIR "/BM3-confirmed";   // "yes\n" or "no\n"
const char kLastFile[] = BM3_DATA_DIR "/BM3-last";             // "ROM MAP BURBLES\n" of the last good read
const char kMCodesFlapFile[] = BM3_DATA_DIR "/MCodes-flap-mode";
const unsigned kTextSize = 288u;   // 3x the longest English: translations are longer, UTF-8 2-3 bytes a letter
// raAction ids and places (tools/make_bm3.py)
enum { kMap0 = 20u, kBurble0 = 24u, kFlap0 = 28u, kSoundOn = 31u, kSoundOff = 32u, kRead = 33u, kYes = 34u,
       kNo = 35u, kPressIds = 36u };
enum { kPlaceMap0 = 0u, kPlaceBurble0 = 4u, kPlaceFlap0 = 8u, kPlaceSoundOn = 11u, kPlaceSoundOff = 12u,
       kPlaceRead = 13u };
enum { kTBar = 60u, kTMap = 61u, kTBurbles = 62u, kTFlap = 63u, kTSound = 64u, kTAnswer = 65u,
       kTName0 = 66u, kTNameOn0 = 70u, kTNameGrey0 = 74u };   // a map button's name: plain, lit, greyed (make_bm3.py)
enum { kNameMax = 10u };   // what fits a map button (the installer allows no more)
enum Job { kNone, kIdentify, kMapJob, kBurblesJob, kFlapJob, kFlapRepeat, kFlapRelease, kSoundJob };
enum Marker { kUnknown, kNoMarker, kMarkerOnly, kRow };
const char* const kFlapName[3] = {N_("Auto"), N_("Open"), N_("Closed")};
const char* const kBurbleName[4] = {N_("Off"), N_("Level 4"), N_("Level 8"), N_("Level 12")};
template <unsigned K> struct Place {};

class BM3 : public bmw::PluginApp {
    pid_t child_;
    CarUse use_;
    int pipe_;
    unsigned generation_;
    char out_[1024];
    size_t used_;
    Job job_;

    int answer_;                 // 1 yes, 0 no, -1 not answered
    Marker marker_;
    char rom_[32];
    int map_, burbles_, flap_, sound_;   // what the DME last reported / accepted; 0 / -1 = unknown
    int lastMap_, lastBurbles_;          // the saved last good read (BM3-last), -1 none
    char lastRom_[32];
    int forcedFlap_;             // 1 open, 2 closed: re-sent every second while page 100 is shown
    bool releaseWanted_;         // send Auto (the page was left with the flap forced); cleared on the worker's OK
    unsigned releaseTries_;      // full review S5: a failed Auto is tried again, at most kReleaseTries times
    uint64_t flapSentAt_;
    bool identifyWanted_;
    uint64_t identifyAt_;
    char bar_[kTextSize];        // the last result or problem (empty: the usual line)

    unsigned presses_[kPressIds];
    unsigned firstPress_;        // the first control press since the last tick (0 = none)

    unsigned page_;
    bool tickRunning_;
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, lastPage_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_, pageKnob_[2];
    char text_[kLastText-kFirstText+1][kTextSize];
    char names_[4][kNameMax+1u];   // the owner's names for Map 1-4; empty: "Map 1"...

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
        trace_event("BM3",event);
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

    // ---- saved files ----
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
    void loadAnswer() {
        char line[16]="";
        answer_=!readLine(kConfirmedFile,line,sizeof line) ? -1 : !strcmp(line,"yes\n") ? 1 : !strcmp(line,"no\n") ? 0 : -1;
    }
    // Only what the screen's letters have (space to ~), at most kNameMax: a damaged file can't break the page.
    void loadNames() {
        memset(names_,0,sizeof names_);
        FILE* f=fopen(BM3_NAMES_FILE,"r");
        if (!f) return;
        char line[128];
        for (unsigned i=0;i<4u && fgets(line,sizeof line,f);++i) {
            unsigned n=0;
            for (const char* c=line;*c && n<kNameMax;++c) if (*c>=' ' && *c<='~') names_[i][n++]=*c;
        }
        fclose(f);
    }
    void mapName(int map, char* out, size_t room) const {
        if (map>=1 && map<=4 && names_[map-1][0]) snprintf(out,room,"%s",names_[map-1]);
        else snprintf(out,room,tr("Map %d"),map);
    }
    void loadLast() {
        char line[64]="";
        lastMap_=lastBurbles_=-1; lastRom_[0]=0;
        if (!readLine(kLastFile,line,sizeof line)) return;
        int m=0,b=-1;
        if (sscanf(line,"%31s %d %d",lastRom_,&m,&b)!=3 || m<0 || m>4 || b<-1 || b>3) { lastRom_[0]=0; return; }
        lastMap_=m; lastBurbles_=b;
    }
    void saveLast() {
        char line[64];
        snprintf(line,sizeof line,"%s %d %d\n",rom_,map_,burbles_);
        if (writeLine(kLastFile,line)) { snprintf(lastRom_,sizeof lastRom_,"%s",rom_); lastMap_=map_; lastBurbles_=burbles_; }
    }
    static bool mcodesHoldsFlap() {
        char line[16]="";
        return readLine(kMCodesFlapFile,line,sizeof line) && line[0] && line[0]!='0';
    }

    // ---- the worker ----
    void reap() { reap_worker(child_); }
    bool busy() { reap(); return pipe_>=0 || child_>0; }
    void leaveWorker() {
        ++generation_;
        tickRunning_=false;
        if (pipe_>=0) { close(pipe_); pipe_=-1; }
        reap();
        if (child_>0 && job_==kIdentify) kill(child_,SIGTERM);   // a change is never stopped
        child_=-1;
        job_=kNone;
    }
    bool startWorker(Job job, const char* what, int value) {
        if (busy() || answer_!=1) return false;
        char host[16];
        if (!installed_gateway(kWorker,host)) host[0]=0;
        char number[8];
        snprintf(number,sizeof number,"%d",value);
        const char* args[]={kWorker,"--host",host,"--confirmed",kConfirmedFile,what,value>=0 ? number : 0,
                            job==kFlapRepeat ? "--repeat" : 0,0};
        int channel[2];
        if (pipe(channel)<0) return false;
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("BM3",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); trace("worker_start_failed %s",what); say("%s",N_("Could not start the BM3 worker. Run the installer again.")); return false; }
        pipe_=channel[0];
        used_=0;
        job_=job;
        trace("worker_start %s %d pid=%d",what,value,child_);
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
    // The worker's one result line (src/bm3_worker.c).
    void finish(Job job) {
        char* line=out_;
        char* last=out_;
        for (char* p=out_;*p;++p) if (*p=='\n' && p[1]) last=p+1;
        line=last;
        line[strcspn(line,"\r\n")]=0;
        trace("worker_result job=%d %s",job,line);
        if (!strcmp(line,"REFUSED Not confirmed")) { answer_=-1; say("%s",N_("Answer the tune question first (Tune question...).")); return; }
        if (!strncmp(line,"ERROR no reply",14)) {
            if (job==kFlapRepeat) forcedFlap_=0;
            if (job==kIdentify && lastRom_[0])
                say(tr("No reply from the DME - try again with the ignition on. Last known: %s, map %d."),lastRom_,lastMap_);
            else say("%s",N_("No reply from the DME - try again with the ignition on."));
            return;
        }
        if (job==kIdentify) {
            char rom[32]="";
            char map[4]="";
            char burbles[4]="";
            if (!strcmp(line,"NOMARKER")) { marker_=kNoMarker; bar_[0]=0; return; }
            if (!strncmp(line,"UNSUPPORTED",11)) { marker_=kMarkerOnly; bar_[0]=0; return; }
            if (sscanf(line,"OK rom=%31s map=%3s burbles=%3s",rom,map,burbles)>=2) {   // "?": that read failed
                marker_=kRow;
                snprintf(rom_,sizeof rom_,"%s",rom);
                map_=map[0]>='1' && map[0]<='4' && !map[1] ? map[0]-'0' : 0;
                burbles_=burbles[0]>='0' && burbles[0]<='3' && !burbles[1] ? burbles[0]-'0' : -1;
                bar_[0]=0;
                if (map_) saveLast();
                return;
            }
            say("%s",line[0] ? line : N_("The ROM could not be read"));
            return;
        }
        int value=-1;
        const bool ok=!strncmp(line,"OK ",3);
        if (ok && job==kMapJob && sscanf(line,"OK map=%d",&value)==1) { map_=value; say(tr("Map %d set and checked"),value); saveLast(); return; }
        if (ok && job==kBurblesJob && sscanf(line,"OK burbles=%d",&value)==1) {
            burbles_=value; say(tr("Burbles %s set and checked"),tr(kBurbleName[value&3])); saveLast(); return;
        }
        if (ok && (job==kFlapJob || job==kFlapRepeat || job==kFlapRelease) && sscanf(line,"OK flap=%d",&value)==1) {
            flap_=value;
            if (job==kFlapRelease) releaseWanted_=false;
            if (job==kFlapJob) {
                const bool forced=value==1 || value==2;
                if (forced && !(visibleMask_&1u)) { forcedFlap_=0; releaseWanted_=true; releaseTries_=0; }   // page left meanwhile
                else forcedFlap_=forced ? value : 0;
                say(tr("Exhaust flap %s sent"),tr(kFlapName[value%3]));
            }
            return;
        }
        if (ok && job==kSoundJob && sscanf(line,"OK sound=%d",&value)==1) { sound_=value; say("%s",value ? N_("Active Sound on sent") : N_("Active Sound off sent")); return; }
        if (job==kFlapRepeat || job==kFlapRelease) forcedFlap_=0;
        if (!strncmp(line,"WARN ",5)) say("%s",line+5);
        else if (!strncmp(line,"REFUSED ",8)) say("%s",line+8);
        else if (!strncmp(line,"ERROR ",6)) say("%s",line+6);
        else if (!strcmp(line,"NOMARKER")) { marker_=kNoMarker; bar_[0]=0; }
        else if (!strncmp(line,"UNSUPPORTED",11)) { marker_=kMarkerOnly; bar_[0]=0; }
        else say("%s",N_("No answer from the BM3 worker"));
    }

    // ---- what may be pushed ----
    bool controlsLive() const { return answer_==1 && (marker_==kRow || marker_==kMarkerOnly); }
    bool mapLive() const { return answer_==1 && marker_==kRow; }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("BM3","press",this,Id);
        if (presses_[Id]<1000u) ++presses_[Id];
        if (Id!=kYes && Id!=kNo && !firstPress_) firstPress_=Id;
        use_.used(nowMs());
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        if (kFsPlacePage[K]!=lastPage_) return true;
        knob_=K;
        use_.used(nowMs());
        pageKnob_[lastPage_-100u]=K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("BM3","pageVisibility",this,Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s",Page,visible ? "shown" : "hidden");
        if (visible) { visibleMask_|=1u<<(Page-100u); page_=Page; use_.used(nowMs()); }
        else {
            visibleMask_&=~(1u<<(Page-100u));
            if (page_==Page) page_=0;
            if (Page==100u && forcedFlap_) { forcedFlap_=0; releaseWanted_=true; releaseTries_=0; }   // tick sends Auto
        }
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(),visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("BM3","pageFocus",this,Page);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_|=1u<<(Page-100u); else focusMask_&=~(1u<<(Page-100u));
        if (focused) {
            const bool fresh=lastPage_!=Page;
            use_.used(nowMs());
            lastPage_=Page;
            dash_.pageSwitched();
            knob_=pageKnob_[Page-100u];
            if (Page==100u && fresh && answer_==1) { identifyWanted_=true; identifyAt_=nowMs()+kSettleMs; }
        }
        ensureTick();
        dashPages(nowMs(),focused);
        return true;
    }

    // ---- tick: acts on the presses ----
    unsigned take(unsigned id) { const unsigned n=presses_[id]; presses_[id]=0; return n; }
    void applyPresses(uint64_t now) {
        const unsigned yes=take(kYes), no=take(kNo);
        if (yes || no) {
            const bool say_yes=yes && !no ? true : !yes ? false : answer_!=1;   // both in one tick: the change wins
            if (writeLine(kConfirmedFile,say_yes ? "yes\n" : "no\n")) {
                answer_=say_yes ? 1 : 0;
                bar_[0]=0;
                if (answer_==1) { identifyWanted_=true; identifyAt_=now; }
                else { marker_=kUnknown; forcedFlap_=0; }
            }
            trace("answer=%s",say_yes ? "yes" : "no");
        }
        const unsigned id=firstPress_;
        firstPress_=0;
        for (unsigned i=0;i<kPressIds;++i) presses_[i]=0;
        if (!id) return;
        if (answer_!=1) { say("%s",N_("Answer the tune question first (Tune question...). Nothing is sent until Yes.")); return; }
        if (busy()) { say("%s",N_("Busy - wait for the last change to finish")); trace("press=%u ignored busy",id); return; }
        if (id==kRead) { startWorker(kIdentify,"--identify",-1); return; }
        if (!controlsLive()) { say("%s",N_("Nothing can be changed: no bootmod3 marker was read. Read again or send Diagnostics.")); return; }
        if (id>=kMap0 && id<kMap0+4u) {
            if (!mapLive()) { say("%s",N_("Maps need a ROM in BM3's list - send Diagnostics")); return; }
            startWorker(kMapJob,"--map",static_cast<int>(id-kMap0+1u));
        } else if (id>=kBurble0 && id<kBurble0+4u) {
            if (!mapLive()) { say("%s",N_("Burbles need a ROM in BM3's list - send Diagnostics")); return; }
            startWorker(kBurblesJob,"--burbles",static_cast<int>(id-kBurble0));
        } else if (id>=kFlap0 && id<kFlap0+3u) {
            if (mcodesHoldsFlap()) { say("%s",N_("The codes app is holding the flap - set it to Disabled there first")); return; }
            if (startWorker(kFlapJob,"--flap",static_cast<int>(id-kFlap0))) flapSentAt_=now;
        } else if (id==kSoundOn || id==kSoundOff) {
            startWorker(kSoundJob,"--sound",id==kSoundOn ? 1 : 0);
        }
    }
    void startJobs(uint64_t now) {
        if (busy() || answer_!=1) return;
        if (releaseWanted_) {
            if (mcodesHoldsFlap() || releaseTries_>=kReleaseTries) { releaseWanted_=false; return; }
            if (now-flapSentAt_<kFlapRepeatMs) return;   // a failed try waits a second before the next
            ++releaseTries_;
            flapSentAt_=now;
            startWorker(kFlapRelease,"--flap",0);
            return;
        }
        if (forcedFlap_ && (visibleMask_&1u) && now-flapSentAt_>=kFlapRepeatMs) {
            if (mcodesHoldsFlap()) { forcedFlap_=0; return; }
            use_.listen(this,"BM3");
            if (!use_.inUse(now)) { forcedFlap_=0; releaseWanted_=true; releaseTries_=0; return; }   // parked: Auto, then nothing more
            if (startWorker(kFlapRepeat,"--flap",forcedFlap_)) flapSentAt_=now;
            return;
        }
        if (identifyWanted_ && now>=identifyAt_) {
            identifyWanted_=false;
            startWorker(kIdentify,"--identify",-1);
        }
    }

    // ---- the screen ----
    void fillTexts(unsigned page) {
        memset(text_,0,sizeof text_);
        if (page==101u) {
            put(kTAnswer,"%s",answer_==1 ? N_("Your answer: Yes - BM3 may send requests to the DME. Push BACK.")
                              : answer_==0 ? N_("Your answer: No - BM3 sends nothing. Push BACK.")
                                           : N_("Not answered yet - BM3 sends nothing."));
            return;
        }
        if (bar_[0]) put(kTBar,"%s",bar_);
        else if (answer_!=1) put(kTBar,"%s",N_("Answer the tune question first: push Tune question... Nothing is sent until you answer Yes."));
        else if (job_==kIdentify) put(kTBar,"%s",N_("Reading the CustomROM..."));
        else if (marker_==kRow) put(kTBar,tr("CustomROM %s  -  supported"),rom_);
        else if (marker_==kMarkerOnly) put(kTBar,"%s",N_("CustomROM not in BM3's list: maps and burbles off. Send Diagnostics."));
        else if (marker_==kNoMarker) put(kTBar,"%s",N_("No bootmod3 marker found - nothing can be changed. Send Diagnostics."));
        else put(kTBar,"%s",N_("Waiting to read the CustomROM..."));
        char name[kTextSize];
        for (unsigned i=0;i<4u;++i) {   // each map button's name, in the letters of the picture it shows now
            const unsigned picture=tilePicture(kPlaceMap0+i);
            mapName(static_cast<int>(i)+1,name,sizeof name);
            put((picture==kFsOnImage0+kPlaceMap0+i ? kTNameOn0 : picture==kFsGreyImage0+kPlaceMap0+i ? kTNameGrey0 : kTName0)+i,"%s",name);
        }
        if (marker_==kRow && map_) { mapName(map_,name,sizeof name); put(kTMap,"%s",name); }
        else if (lastRom_[0] && lastMap_>0 && marker_==kUnknown) put(kTMap,tr("last known: Map %d"),lastMap_);
        if (marker_==kRow && burbles_>=0) put(kTBurbles,"%s",tr(kBurbleName[burbles_]));
        if (controlsLive() && flap_>=0) put(kTFlap,"%s%s",tr(kFlapName[flap_%3]),forcedFlap_ ? tr(" (sent every second)") : "");
        if (controlsLive() && sound_>=0) put(kTSound,"%s",sound_ ? N_("On") : N_("Off"));
    }
    unsigned tilePicture(unsigned k) const {
        if (kFsPlacePage[k]!=100u) return kFsTileImage0+k;
        if (k==kPlaceRead) return answer_==1 ? kFsTileImage0+k : kFsGreyImage0+k;
        if (k>14u) return kFsTileImage0+k;
        if (k==14u) return kFsTileImage0+k;   // Tune question... is always there
        const bool rowTile=k<kPlaceFlap0;
        if (!(rowTile ? mapLive() : controlsLive())) return kFsGreyImage0+k;
        bool lit=false;
        if (k<kPlaceBurble0) lit=map_==static_cast<int>(k-kPlaceMap0+1u);
        else if (k<kPlaceFlap0) lit=burbles_==static_cast<int>(k-kPlaceBurble0);
        else if (k<kPlaceSoundOn) lit=flap_==static_cast<int>(k-kPlaceFlap0);
        else lit=sound_>=0 && (k==kPlaceSoundOn ? sound_==1 : sound_==0);
        return lit && kFsLit[k] ? kFsOnImage0+k : kFsTileImage0+k;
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
        // the map names and the current map are final here: the owner's own word is never looked up in the language
        for (unsigned i=0;i<kTextModelCount;++i) {
            const unsigned model=kTextModels[i];
            dash_.text(model,text_[model-kFirstText],model!=kTMap && model<kTName0);
        }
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
        d.m_exec=&Cds::execImpl<BM3,&BM3::onGear>;
        cds_subscribe(this, "BM3", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<BM3,&BM3::onPdc>;
        cds_subscribe(this, "BM3", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<BM3,&BM3::onContext>;
        cds_subscribe(this, "BM3", context, d);
        cdsRegistered_=true;
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("BM3","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("BM3",shown ? "preview_shown" : "preview_hidden");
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
        HmiTraceCall scope("BM3","tick",this,generation_,!dash_.available());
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
        else if (busy() || identifyWanted_ || releaseWanted_ || forcedFlap_ || firstPress_) ensureTick();
    }

    typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec=&Action::execImpl<BM3,&BM3::onKnob<K> >;
        addHandler(kFsSelect0+K,action);
        addKnobs(action,Place<K+1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec=&Action::execImpl<BM3,&BM3::onPress<Id> >;
        addHandler(Id,action);
    }

public:
    BM3(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
        bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),job_(kNone),
          answer_(-1),marker_(kUnknown),map_(0),burbles_(-1),flap_(-1),sound_(-1),lastMap_(-1),lastBurbles_(-1),
          forcedFlap_(0),releaseWanted_(false),releaseTries_(0),flapSentAt_(0),identifyWanted_(false),identifyAt_(0),firstPress_(0),
          page_(0),tickRunning_(false),cdsRegistered_(false),dashVisible_(false),dashFocused_(true),visibleMask_(0),
          focusMask_(0),lastPage_(0),noPageSince_(0),noFocusSince_(0),knob_(0) {
        out_[0]=0; rom_[0]=0; lastRom_[0]=0; bar_[0]=0;
        memset(presses_,0,sizeof presses_);
        memset(text_,0,sizeof text_);
        pageKnob_[0]=kFsFirstPlace[0]; pageKnob_[1]=kFsFirstPlace[1];
    }
    virtual ~BM3() {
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
        // Auto once, left running. While a repeat still runs, a second worker is started anyway: the diagnostic
        // lease (diag_link_reserve_oneshot) makes it wait for the repeat to finish.
        if ((forcedFlap_ || releaseWanted_) && answer_==1 && !mcodesHoldsFlap()) {
            if (busy()) {   // let the repeat run on (never killed); its result line is no longer wanted
                if (pipe_>=0) { close(pipe_); pipe_=-1; }
                child_=-1;
            }
            startWorker(kFlapRelease,"--flap",0);
        }
        releaseWanted_=false;
        forcedFlap_=0;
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
        loadAnswer();
        loadLast();
        loadNames();
        Action action;
        action.m_obj=this;
        addPress<kMap0>(action); addPress<kMap0+1u>(action); addPress<kMap0+2u>(action); addPress<kMap0+3u>(action);
        addPress<kBurble0>(action); addPress<kBurble0+1u>(action); addPress<kBurble0+2u>(action); addPress<kBurble0+3u>(action);
        addPress<kFlap0>(action); addPress<kFlap0+1u>(action); addPress<kFlap0+2u>(action);
        addPress<kSoundOn>(action); addPress<kSoundOff>(action); addPress<kRead>(action);
        addPress<kYes>(action); addPress<kNo>(action);
#define BM3_PAGE(id) \
        action.m_exec=&Action::execImpl<BM3,&BM3::pageVisibility<id> >; addHandler(id,11u,action); \
        action.m_exec=&Action::execImpl<BM3,&BM3::pageFocus<id> >; addHandler(id,1u,action);
        BM3_PAGE(100u) BM3_PAGE(101u)
#undef BM3_PAGE
        action.m_exec=&Action::execImpl<BM3,&BM3::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action,Place<0u>());
        const bool fullscreen=dash_.init(this,kDash);
        trace_event("BM3",fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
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
PluginAppInfo pluginAppInfo={1,"BM3","owner-development",1,create_app<BM3>,destroy_app};
}
