// MGFlasher: changes MG Flasher Custom Code 7.3 - 7.3.4 live settings.
// Not made or supported by MG Flasher. Every diagnostic request is made by mgflasher-qnx (src/mgf_worker.c): this
// plugin only says "do X" and reads its result lines.
//
// Full-screen only, the MService way (tools/make_mgflasher.py, tools/tune_app.py): every page is the plain picture
// plus real buttons at the tile places; src/dash_screen.c draws everything. Nothing is written to iDrive.
//   100 Live Control   101 More (antilag, ethanol override, radiator flap)   102 the tune question   103 the generation
// Rules:
//   - Nothing is started at all until the question is answered Yes AND a generation is chosen: only then is
//     MGFlasher-profile "MGF73 GEN1\n" / "MGF73 GEN2\n" (the worker refuses anything else). No / Off write "disabled\n".
//   - Handlers only note presses; tick() acts on them. One worker at a time: while one runs, control presses are
//     ignored ("Busy"); of several presses in one tick only the first counts.
//   - Opening page 100 reads every setting (--status) once the page has settled (kSettleMs).
//   - Antilag and ethanol use - / + to change a value shown on the page; only Set sends it (one write per Set).
//   - The radiator flap is Gen 2 only (greyed on Gen 1).
//   - Only a settings read (--status) is ever stopped when the app closes; a change is never killed.
#ifndef HMI_RESCUE_APP
#define HMI_RESCUE_APP "MGFlasher"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "hmi_deadline.h"
#include "dash_models_MGFlasher.h"
#include "dash_ctl.h"
#include "map_names.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x4D474654u;      // "MGFT"
const unsigned kTickMs = 250u, kDashTickMs = 100u, kPageGoneMs = 200u, kFocusGoneMs = 200u;
const unsigned kSettleMs = 1500u;
#ifndef MGF_DASH_PROGRAM
#define MGF_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MGFlasher/dash-screen-qnx"
#define MGF_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MGFlasher/MGFlasher_screen.pak"
#endif
#ifndef MGF_WORKER
#define MGF_WORKER "/var/opt/hmi/data/ID5/Plugins/MGFlasher/mgflasher-qnx"
#endif
#ifndef MGF_NAMES_FILE   // the installer writes it beside the app: the user's map names and how many map buttons
#define MGF_NAMES_FILE "/var/opt/hmi/data/ID5/Plugins/MGFlasher/MGFlasher-map-names"   // are shown (map_names.h, 2026-12-27)
#endif
#ifndef MGF_DATA_DIR
#define MGF_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const DashConfig kDash = {"MGFlasher", MGF_DASH_PROGRAM, MGF_DASH_PACK, MGF_SCREEN_CONTROL_PORT, MGF_SCREEN_STATUS_PORT,
                          MGF_SCREEN_SURFACE};
const char kWorker[] = MGF_WORKER;
const char kProfileFile[] = MGF_DATA_DIR "/MGFlasher-profile";   // "MGF73 GEN1\n", "MGF73 GEN2\n" or "disabled\n"
const char kLastFile[] = MGF_DATA_DIR "/MGFlasher-last";         // the ten raw values of the last good read
const unsigned kTextSize = 224u;   // 3x the longest English: translations are longer, UTF-8 2-3 bytes a letter
// raAction ids and places (tools/make_mgflasher.py)
enum { kMap0 = 20u, kBurble0 = 25u, kExhaust0 = 31u, kCoolOn = 34u, kCoolOff = 35u, kValetOn = 36u, kValetOff = 37u,
       kAlMinus = 40u, kAlPlus = 41u, kAlSet = 42u, kEtMinus = 43u, kEtPlus = 44u, kEtSet = 45u, kEtOn = 46u,
       kEtOff = 47u, kRad0 = 48u, kYes = 60u, kNo = 61u, kGen1 = 62u, kGen2 = 63u, kGenOff = 64u, kPressIds = 65u };
enum { kPlaceBurble0 = 5u, kPlaceExhaust0 = 11u, kPlaceCoolOn = 14u, kPlaceValetOn = 16u, kPlaceAlTile = 18u,
       kPlaceRadTile = 20u, kPlaceSetup = 21u, kPlaceEtOn = 28u, kPlaceRad0 = 30u, kPlaceGeneration = 35u,
       kPlaceGen0 = 36u };
enum { kTHead = 60u, kTMsg = 61u, kTNote0 = 62u, kTSub0 = 70u, kTAlValue = 74u, kTEtValue = 75u, kTAnswer = 76u,
       kTGen = 77u, kTName0 = 78u, kTNameOn0 = 83u, kTNameGrey0 = 88u };   // a map button's name: plain, lit, greyed
enum { kMaps = 5u, kNameMax = 8u };   // map buttons, and what fits one (the installer allows no more)
// The worker's features, in mgf_proto.h order.
enum Feature { fMap, fBurble, fCool, fAntilag, fExhaust, fValet, fEtEnable, fEtValue, fRadiator, fEtContent, kFeatures };
const char* const kName[kFeatures] = {"map","burbles","cooling","antilag","exhaust","valet","ethanol-enable",
                                      "ethanol-value","radiator","ethanol-content"};
const int kMult[kFeatures] = {1,1,1,200,1,1,1,200,1,1};
enum Job { kNone, kStatus, kWrite };
const char* const kBurbleName[6] = {"OEM",N_("App slider"),N_("Level 1"),N_("Level 2"),N_("Level 3"),N_("Off")};
const char* const kFlapName[3] = {"OEM",N_("Closed"),N_("Open")};
template <unsigned K> struct Place {};

class MGFlasher : public bmw::PluginApp {
    pid_t child_;
    int pipe_;
    unsigned generation_;
    char out_[1024];
    size_t used_;
    Job job_;
    int jobFeature_;

    int gen_;                    // 0 Gen 1, 1 Gen 2, -1 no valid profile
    bool disabled_;              // the profile says "disabled" (No or Off)
    bool yes_;                   // Yes pushed in this run (a generation may now be chosen)
    int raw_[kFeatures];         // the DME's raw values; -1 unknown
    bool fromLast_;              // raw_ came from MGFlasher-last, not a read in this run
    int pendingAl_, pendingEt_;  // the antilag rpm and ethanol % the steppers show
    bool statusWanted_;
    uint64_t statusAt_;
    char bar_[kTextSize];        // the last result or problem (empty: none)
    char names_[kMaps][kNameMax+1u];   // the user's names for Slot 0-4; empty: "Slot 0"...
    unsigned shown_;             // how many map buttons are shown (the first shown_; the installer took the others' buttons out of the page)
    bool namesRead_;             // MGF_NAMES_FILE is read once, on the first tick

    unsigned presses_[kPressIds];
    unsigned firstPress_;

    unsigned page_;
    bool tickRunning_;
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, lastPage_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_, pageKnob_[4];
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
        trace_event("MGFlasher",event);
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
    void loadProfile() {
        char line[32]="";
        gen_=-1; disabled_=false;
        if (!readLine(kProfileFile,line,sizeof line)) return;
        if (!strcmp(line,"MGF73 GEN1\n")) gen_=0;
        else if (!strcmp(line,"MGF73 GEN2\n")) gen_=1;
        else disabled_=!strcmp(line,"disabled\n");
    }
    void loadLast() {
        char line[160]="";
        if (!readLine(kLastFile,line,sizeof line)) return;
        int v[kFeatures];
        if (sscanf(line,"%d %d %d %d %d %d %d %d %d %d",&v[0],&v[1],&v[2],&v[3],&v[4],&v[5],&v[6],&v[7],&v[8],&v[9])!=10) return;
        for (unsigned f=0;f<kFeatures;++f) raw_[f]=v[f];
        fromLast_=true;
        pendingFromRaw();
    }
    void saveLast() {
        char line[160];
        snprintf(line,sizeof line,"%d %d %d %d %d %d %d %d %d %d\n",raw_[0],raw_[1],raw_[2],raw_[3],raw_[4],raw_[5],
                 raw_[6],raw_[7],raw_[8],raw_[9]);
        writeLine(kLastFile,line);
    }
    void pendingFromRaw() {
        if (raw_[fAntilag]>0) {
            int rpm=(raw_[fAntilag]/2+250)/500*500;
            pendingAl_=rpm<1500 ? 1500 : rpm>6000 ? 6000 : rpm;
        }
        if (raw_[fEtValue]>=0) {
            int pc=(raw_[fEtValue]/200+2)/5*5;
            pendingEt_=pc>100 ? 100 : pc;
        }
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
    bool startWorker(Job job, int feature, int value) {
        if (busy() || gen_<0) return false;
        char host[16];
        if (!installed_gateway(kWorker,host)) host[0]=0;
        char option[24], number[8];
        snprintf(option,sizeof option,"--%s",feature>=0 ? kName[feature] : "status");
        snprintf(number,sizeof number,"%d",value);
        const char* args[]={kWorker,"--host",host,"--profile",kProfileFile,option,feature>=0 ? number : 0,0};
        int channel[2];
        if (pipe(channel)<0) return false;
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("MGFlasher",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); trace("worker_start_failed %s",option); say("%s",N_("Could not start the MGFlasher worker. Run the installer again.")); return false; }
        pipe_=channel[0];
        used_=0;
        job_=job;
        jobFeature_=feature;
        trace("worker_start %s %d pid=%d",option,value,child_);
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
    static int featureNamed(const char* name, size_t n) {
        for (unsigned f=0;f<kFeatures;++f) if (strlen(kName[f])==n && !strncmp(kName[f],name,n)) return static_cast<int>(f);
        return -1;
    }
    // The worker's result lines (src/mgf_worker.c): V lines then the result line.
    void finish(Job job) {
        char* last=out_;
        bool sawValue=false;
        int got[kFeatures];
        for (unsigned f=0;f<kFeatures;++f) got[f]=-1;
        for (char* line=out_;*line;) {
            char* end=line+strcspn(line,"\n");
            const bool more=*end!=0;
            *end=0;
            if (line[0]=='V' && line[1]==' ') {
                char* name=line+2;
                char* value=strchr(name,' ');
                if (value) {
                    const int f=featureNamed(name,static_cast<size_t>(value-name));
                    if (f>=0) { sawValue=true; if (value[1]!='-') got[f]=atoi(value+1); }
                }
            } else if (line[0]) last=line;
            if (!more) break;
            line=end+1;
        }
        last[strcspn(last,"\r")]=0;
        trace("worker_result job=%d %s",job,last);
        if (!strncmp(last,"ERROR no reply",14)) {
            say("%s",N_("No reply from the DME - try again with the ignition on."));
            return;
        }
        if (job==kStatus) {
            if (!strcmp(last,"OK") && sawValue) {
                for (unsigned f=0;f<kFeatures;++f) raw_[f]=got[f];
                fromLast_=false;
                pendingFromRaw();
                saveLast();
                bar_[0]=0;
                return;
            }
        } else if (!strncmp(last,"OK ",3)) {
            const char* eq=strchr(last+3,'=');
            const int f=eq ? featureNamed(last+3,static_cast<size_t>(eq-(last+3))) : -1;
            if (f>=0) {
                const int value=atoi(eq+1);
                raw_[f]=value*kMult[f];
                fromLast_=false;
                saveLast();
                say(tr("%s set and checked"),describe(f,value));
                return;
            }
        }
        if (!strncmp(last,"WARN ",5)) { say("%s",last+5); statusWanted_=true; statusAt_=nowMs(); }
        else if (!strncmp(last,"REFUSED ",8)) {
            say("%s",last+8);
            // NRC 69 may still have changed the value (upstream reads it back): read the settings again.
            if (strstr(last,"(NRC 69)")) { statusWanted_=true; statusAt_=nowMs(); }
        }
        else if (!strncmp(last,"ERROR ",6)) say("%s",last+6);
        else say("%s",N_("No answer from the MGFlasher worker"));
    }
    const char* describe(int f, int value) {
        static char text[128];
        switch (f) {
        case fMap: snprintf(text,sizeof text,tr("Map slot %d"),value); break;
        case fBurble: snprintf(text,sizeof text,tr("Burbles %s"),tr(kBurbleName[value%6])); break;
        case fExhaust: snprintf(text,sizeof text,tr("Exhaust flap %s"),tr(kFlapName[value%3])); break;
        case fRadiator: snprintf(text,sizeof text,tr("Radiator flap %s"),tr(kFlapName[value%3])); break;
        case fAntilag: snprintf(text,sizeof text,tr("Antilag %d RPM"),value*100); break;
        case fEtValue: snprintf(text,sizeof text,tr("Ethanol override %d %%"),value); break;
        case fCool: snprintf(text,sizeof text,"%s",value ? tr("Max Cooling on") : tr("Max Cooling off")); break;
        case fValet: snprintf(text,sizeof text,"%s",value ? tr("Valet Mode on") : tr("Valet Mode off")); break;
        case fEtEnable: snprintf(text,sizeof text,"%s",value ? tr("Ethanol override on") : tr("Ethanol override off")); break;
        default: snprintf(text,sizeof text,"%s %d",kName[f],value); break;
        }
        return text;
    }

    // Missing or damaged file: five buttons, "Slot 0".. (map_names_load). One small local read, once.
    void loadNames() {
        namesRead_=true;
        shown_=static_cast<unsigned>(map_names_load(MGF_NAMES_FILE,names_[0],kMaps,static_cast<int>(sizeof names_[0]),kNameMax));
        if (shown_<1u || shown_>kMaps) shown_=kMaps;
        trace("names shown=%u",shown_);
    }
    void mapName(int slot, char* out, size_t room) const {
        if (slot>=0 && slot<static_cast<int>(shown_) && names_[slot][0]) snprintf(out,room,"%s",names_[slot]);
        else snprintf(out,room,tr("Slot %d"),slot);
    }
    // The knob's ring is always on a button that is drawn: a hidden map's button is not in the page, so the knob
    // can't be there; if it is all the same (a page and a names file that don't match), the ring stays on the last one.
    unsigned ringPlace() const { return knob_<kMaps && knob_>=shown_ ? shown_-1u : knob_; }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MGFlasher","press",this,Id);
        if (presses_[Id]<1000u) ++presses_[Id];
        if (!firstPress_) firstPress_=Id;
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        if (kFsPlacePage[K]!=lastPage_) return true;
        knob_=K;
        pageKnob_[kFsPlacePageIndex[K]]=K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MGFlasher","pageVisibility",this,Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s",Page,visible ? "shown" : "hidden");
        if (visible) { visibleMask_|=1u<<(Page-100u); page_=Page; }
        else { visibleMask_&=~(1u<<(Page-100u)); if (page_==Page) page_=0; }
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(),visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MGFlasher","pageFocus",this,Page);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_|=1u<<(Page-100u); else focusMask_&=~(1u<<(Page-100u));
        if (focused) {
            const bool fresh=lastPage_!=Page;
            lastPage_=Page;
            dash_.pageSwitched();
            knob_=pageKnob_[Page-100u];
            if (Page==100u && fresh && gen_>=0) { statusWanted_=true; statusAt_=nowMs()+kSettleMs; }
        }
        ensureTick();
        dashPages(nowMs(),focused);
        return true;
    }

    // ---- tick: acts on the presses ----
    void setProfile(const char* line) {
        if (!writeLine(kProfileFile,line)) { say("%s",N_("Could not save the answer")); return; }
        loadProfile();
        bar_[0]=0;
        trace("profile=%s",gen_==0 ? "gen1" : gen_==1 ? "gen2" : "disabled");
    }
    void applyPresses() {
        const unsigned id=firstPress_;
        firstPress_=0;
        for (unsigned i=0;i<kPressIds;++i) presses_[i]=0;
        if (!id) return;
        if (id>=kMap0+shown_ && id<kMap0+kMaps) { trace("press=%u ignored hidden",id); return; }   // never sent
        if (id==kYes) { yes_=true; bar_[0]=0; return; }
        if (id==kNo || id==kGenOff) { yes_=false; setProfile("disabled\n"); return; }
        if (id==kGen1 || id==kGen2) {
            if (!yes_ && gen_<0) { say("%s",N_("Answer Yes to the tune question first.")); return; }
            setProfile(id==kGen1 ? "MGF73 GEN1\n" : "MGF73 GEN2\n");
            return;
        }
        if (gen_<0) { say("%s",N_("Answer the tune question first (Setup...). Nothing is sent until then.")); return; }
        // The steppers change only the value on the page.
        if (id==kAlMinus || id==kAlPlus) {
            pendingAl_+=id==kAlPlus ? 500 : -500;
            if (pendingAl_<1500) pendingAl_=1500;
            if (pendingAl_>6000) pendingAl_=6000;
            return;
        }
        if (id==kEtMinus || id==kEtPlus) {
            pendingEt_+=id==kEtPlus ? 5 : -5;
            if (pendingEt_<0) pendingEt_=0;
            if (pendingEt_>100) pendingEt_=100;
            return;
        }
        if (busy()) { say("%s",N_("Busy - wait for the last change to finish")); trace("press=%u ignored busy",id); return; }
        int feature=-1, value=0;
        if (id>=kMap0 && id<kMap0+5u) { feature=fMap; value=static_cast<int>(id-kMap0); }
        else if (id>=kBurble0 && id<kBurble0+6u) { feature=fBurble; value=static_cast<int>(id-kBurble0); }
        else if (id>=kExhaust0 && id<kExhaust0+3u) { feature=fExhaust; value=static_cast<int>(id-kExhaust0); }
        else if (id==kCoolOn || id==kCoolOff) { feature=fCool; value=id==kCoolOn; }
        else if (id==kValetOn || id==kValetOff) { feature=fValet; value=id==kValetOn; }
        else if (id==kEtOn || id==kEtOff) { feature=fEtEnable; value=id==kEtOn; }
        else if (id==kAlSet) { feature=fAntilag; value=pendingAl_/100; }
        else if (id==kEtSet) { feature=fEtValue; value=pendingEt_; }
        else if (id>=kRad0 && id<kRad0+3u) {
            if (gen_!=1) { say("%s",N_("The radiator flap is Gen 2 only")); return; }
            feature=fRadiator; value=static_cast<int>(id-kRad0);
        }
        if (feature>=0) startWorker(kWrite,feature,value);
    }
    void startJobs(uint64_t now) {
        if (busy() || gen_<0) return;
        if (statusWanted_ && now>=statusAt_ && (visibleMask_&1u)) {
            statusWanted_=false;
            startWorker(kStatus,-1,0);
        }
    }

    // ---- the screen ----
    static const char* onOff(int raw) { return raw<0 ? "" : raw ? tr("On") : tr("Off"); }
    void fillTexts(unsigned page) {
        memset(text_,0,sizeof text_);
        if (bar_[0]) put(kTMsg,"%s",bar_);
        const char* genName=gen_==0 ? tr("Gen 1 (R0/R1)") : gen_==1 ? tr("Gen 2 (R4/F4)") : disabled_ ? tr("Off") : tr("not chosen");
        if (page==102u) {
            put(kTAnswer,"%s",gen_>=0 ? N_("Your answer: Yes. Push Generation... to change the DME generation.")
                              : yes_ ? N_("Yes - now push Generation... and choose your DME generation.")
                              : disabled_ ? N_("Your answer: No - MGFlasher sends nothing.")
                                          : N_("Not answered yet - MGFlasher sends nothing."));
            return;
        }
        if (page==103u) {
            put(kTGen,tr("Now: %s"),genName);
            return;
        }
        if (page==101u) {
            put(kTHead,"%s",N_("- and + choose, Set sends.  Set is the only tile that changes the car."));
            if (raw_[fAntilag]>=0) put(kTNote0+5u,tr("now %d RPM"),raw_[fAntilag]/2);
            if (raw_[fEtEnable]>=0) put(kTNote0+6u,tr("now %s, %d %%"),onOff(raw_[fEtEnable]),raw_[fEtValue]>=0 ? raw_[fEtValue]/200 : 0);
            if (gen_==1 && raw_[fRadiator]>=0) put(kTNote0+7u,tr("%s  (Gen 2 only)"),tr(kFlapName[raw_[fRadiator]%3]));
            else put(kTNote0+7u,"%s",N_("(Gen 2 only)"));
            put(kTAlValue,"%d RPM",pendingAl_);
            put(kTEtValue,"%d %%",pendingEt_);
            return;
        }
        if (gen_<0) put(kTHead,"%s",N_("Answer the tune question first: push Setup..."));
        else if (job_==kStatus) put(kTHead,"%s",N_("Reading the MG Flasher settings..."));
        else if (raw_[fEtContent]>=0) put(kTHead,tr("Custom Code 7.3  -  %s  -  Ethanol %d %%%s"),genName,raw_[fEtContent],fromLast_ ? tr("  (last known)") : "");
        else put(kTHead,"Custom Code 7.3  -  %s%s",genName,fromLast_ ? tr("  (last known)") : "");
        char name[kTextSize];
        for (unsigned i=0;i<shown_;++i) {   // each shown map button's name, in the letters of the picture it shows now
            const unsigned picture=tilePicture(i);
            mapName(static_cast<int>(i),name,sizeof name);
            put((picture==kFsOnImage0+i ? kTNameOn0 : picture==kFsGreyImage0+i ? kTNameGrey0 : kTName0)+i,"%s",name);
        }
        if (raw_[fMap]>=0) { mapName(raw_[fMap],name,sizeof name); put(kTNote0,"%s",name); }   // a hidden map: "Slot 4"
        if (raw_[fBurble]>=0) put(kTNote0+1u,"%s",tr(kBurbleName[raw_[fBurble]%6]));
        if (raw_[fExhaust]>=0) put(kTNote0+2u,"%s",tr(kFlapName[raw_[fExhaust]%3]));
        put(kTNote0+3u,"%s",onOff(raw_[fCool]));
        put(kTNote0+4u,"%s",onOff(raw_[fValet]));
        if (raw_[fAntilag]>=0) put(kTSub0,"%d RPM",raw_[fAntilag]/2);
        if (raw_[fEtEnable]>=0) put(kTSub0+1u,"%s, %d %%",onOff(raw_[fEtEnable]),raw_[fEtValue]>=0 ? raw_[fEtValue]/200 : 0);
        if (gen_==1 && raw_[fRadiator]>=0) put(kTSub0+2u,"%s",tr(kFlapName[raw_[fRadiator]%3]));
        else if (gen_==0) put(kTSub0+2u,"%s",N_("Gen 2 only"));
        put(kTSub0+3u,"%s",genName);
    }
    bool live(unsigned k) const {
        if (k==kPlaceGeneration) return yes_ || gen_>=0;
        if (k>=33u) return true;                       // Yes, No, the generation tiles
        if (k==kPlaceSetup) return true;
        if (gen_<0) return false;
        if (k==kPlaceRadTile || (k>=kPlaceRad0 && k<kPlaceRad0+3u)) return gen_==1;
        return true;
    }
    bool lit(unsigned k) const {
        if (k<kPlaceBurble0) return raw_[fMap]==static_cast<int>(k);
        if (k<kPlaceExhaust0) return raw_[fBurble]==static_cast<int>(k-kPlaceBurble0);
        if (k<kPlaceCoolOn) return raw_[fExhaust]==static_cast<int>(k-kPlaceExhaust0);
        if (k<kPlaceValetOn) return raw_[fCool]>=0 && raw_[fCool]==(k==kPlaceCoolOn ? 1 : 0);
        if (k<kPlaceAlTile) return raw_[fValet]>=0 && raw_[fValet]==(k==kPlaceValetOn ? 1 : 0);
        if (k==kPlaceEtOn || k==kPlaceEtOn+1u) return raw_[fEtEnable]>=0 && raw_[fEtEnable]==(k==kPlaceEtOn ? 1 : 0);
        if (k>=kPlaceRad0 && k<kPlaceRad0+3u) return gen_==1 && raw_[fRadiator]==static_cast<int>(k-kPlaceRad0);
        if (k>=kPlaceGen0 && k<kPlaceGen0+3u) return k==kPlaceGen0+2u ? disabled_ : gen_==static_cast<int>(k-kPlaceGen0);
        return false;
    }
    unsigned tilePicture(unsigned k) const {
        if (k<kMaps && k>=shown_) return kFsBlank;   // a hidden map button: nothing drawn
        if (kFsGreyable[k] && !live(k)) return kFsGreyImage0+k;
        return kFsLit[k] && lit(k) ? kFsOnImage0+k : kFsTileImage0+k;
    }
    void dashValues() {
        const unsigned page=lastPage_;
        for (unsigned i=0;i<kFsPages;++i) dash_.image(kFsBgModel0+i,kFsPage[i]==page ? kFsBgImage0+i : kFsBlank);
        for (unsigned k=0;k<kFsPlaces;++k) {
            const bool here=kFsPlacePage[k]==page;
            dash_.image(kFsTileModel0+k,here ? tilePicture(k) : kFsBlank);
            dash_.image(kFsRingModel0+k,here && k==ringPlace() ? kFsRingImage[k] : kFsBlank);
        }
        fillTexts(page);
        // the map names and the current map are final here: the user's own word is never looked up in the language
        for (unsigned i=0;i<kTextModelCount;++i) {
            const unsigned model=kTextModels[i];
            dash_.text(model,text_[model-kFirstText],model!=kTNote0 && model<kTName0);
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
        d.m_exec=&Cds::execImpl<MGFlasher,&MGFlasher::onGear>;
        cds_subscribe(this, "MGFlasher", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MGFlasher,&MGFlasher::onPdc>;
        cds_subscribe(this, "MGFlasher", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MGFlasher,&MGFlasher::onContext>;
        cds_subscribe(this, "MGFlasher", context, d);
        cdsRegistered_=true;
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MGFlasher","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MGFlasher",shown ? "preview_shown" : "preview_hidden");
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
        HmiTraceCall scope("MGFlasher","tick",this,generation_,!dash_.available());
        tickRunning_=true;
        if (!namesRead_) loadNames();
        readPipe();
        reap();
        const uint64_t now=nowMs();
        applyPresses();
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
        action.m_exec=&Action::execImpl<MGFlasher,&MGFlasher::onKnob<K> >;
        addHandler(kFsSelect0+K,action);
        addKnobs(action,Place<K+1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec=&Action::execImpl<MGFlasher,&MGFlasher::onPress<Id> >;
        addHandler(Id,action);
    }
    template <unsigned First, unsigned Count> void addPresses(Action& action, Place<Count>) {
        addPress<First>(action);
        addPresses<First+1u>(action,Place<Count-1u>());
    }
    template <unsigned First> void addPresses(Action&, Place<0u>) {}

public:
    MGFlasher(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
              bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),job_(kNone),
          jobFeature_(-1),gen_(-1),disabled_(false),yes_(false),fromLast_(false),pendingAl_(3000),pendingEt_(85),
          statusWanted_(false),statusAt_(0),firstPress_(0),page_(0),tickRunning_(false),cdsRegistered_(false),
          dashVisible_(false),dashFocused_(true),visibleMask_(0),focusMask_(0),lastPage_(0),noPageSince_(0),
          noFocusSince_(0),knob_(0) {
        out_[0]=0; bar_[0]=0;
        memset(names_,0,sizeof names_); shown_=kMaps; namesRead_=false;
        for (unsigned f=0;f<kFeatures;++f) raw_[f]=-1;
        memset(presses_,0,sizeof presses_);
        memset(text_,0,sizeof text_);
        for (unsigned i=0;i<4u;++i) pageKnob_[i]=kFsFirstPlace[i];
    }
    virtual ~MGFlasher() {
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
        loadProfile();
        loadLast();
        Action action;
        action.m_obj=this;
        addPresses<kMap0>(action,Place<18u>());        // 20-37: maps, burbles, exhaust, cooling, valet
        addPresses<kAlMinus>(action,Place<11u>());     // 40-50: steppers, ethanol on/off, radiator
        addPresses<kYes>(action,Place<5u>());        // 60-64: Yes, No, Gen 1, Gen 2, Off
#define MGF_PAGE(id) \
        action.m_exec=&Action::execImpl<MGFlasher,&MGFlasher::pageVisibility<id> >; addHandler(id,11u,action); \
        action.m_exec=&Action::execImpl<MGFlasher,&MGFlasher::pageFocus<id> >; addHandler(id,1u,action);
        MGF_PAGE(100u) MGF_PAGE(101u) MGF_PAGE(102u) MGF_PAGE(103u)
#undef MGF_PAGE
        action.m_exec=&Action::execImpl<MGFlasher,&MGFlasher::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action,Place<0u>());
        const bool fullscreen=dash_.init(this,kDash);
        trace_event("MGFlasher",fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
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
PluginAppInfo pluginAppInfo={1,"MGFlasher","owner-development",1,create_app<MGFlasher>,destroy_app};
}
