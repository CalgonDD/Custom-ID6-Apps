// MService: shows iDrive's service history and adds, deletes or restores entries (owner-approved design v2,
// 2026-12-08: design/mservice/MSERVICE_DESIGN_v2_2026-12-08.md and previews_v2). All slow work is done by
// mservice-qnx (src/mservice_worker.c): reading the file, the copies, the km over MOST and every diagnostic request.
// This plugin only says "do X" and reads the answer.
//
// Full-screen only (as MCodes, tools/make_mservice.py): every page is the plain picture plus real buttons at the tile
// places, each with selectAction 640 + place (the knob); src/dash_screen.c draws everything. Nothing is written to
// iDrive at all - no updateModel, no setProperty, no OPTION menu of its own (design v2 freeze rules 1-3).
//   100 history   101 new entry   102 date, km, service no.   103 check and write
//   105/106 delete (pick, check)   107/108 restore (pick, check)   196 the list preview
// Pressing quickly (design v2): handlers only note the press (presses_ / lastTurn_); tick() acts on it.
//   - Write entry / Delete entry / Restore copy start one job; while it is queued or running every further press of
//     any of them is ignored (the worker refuses a second job too: its lock on 127.0.0.1:42897).
//   - Previous/Next page: the last press wins.  Digits, date steps and item tiles: every press counts.
//   - Read current: one MOST read at a time, and nothing for 2 s after it.
//   - Leaving a page or closing the app never stops a write job (it is not killed; the worker blocks SIGTERM).
// Date format (owner-approved 2026-12-09): the "Date: UK / Date: US" tile on page 102 switches every date MService
// shows between day.month.year and month/day/year. Only the display changes (the record keeps day, month and year
// bytes). The choice is a one-line file in MServiceData, which no reinstall or uninstall removes; missing = UK.
#ifndef HMI_RESCUE_APP   // freeze rescue trace tag (host tests may have set it already)
#define HMI_RESCUE_APP "MService"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "hmi_deadline.h"
#include "dash_models_MService.h"
#include "dash_ctl.h"
#include "sh_request.h"
#include "cbs.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x53525643u;      // the app's single timer
const unsigned kTickMs = 250u, kDashTickMs = 100u;
const unsigned kPageGoneMs = 200u, kFocusGoneMs = 200u;
#ifndef MSERVICE_DASH_PROGRAM   // host tests point these at files that exist
#define MSERVICE_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MService/dash-screen-qnx"
#define MSERVICE_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MService/MService_screen.pak"
#endif
#ifndef MSERVICE_WORKER
#define MSERVICE_WORKER "/var/opt/hmi/data/ID5/Plugins/MService/mservice-qnx"
#endif
const DashConfig kDash = {"MService", MSERVICE_DASH_PROGRAM, MSERVICE_DASH_PACK, MSERVICE_SCREEN_CONTROL_PORT,
                          MSERVICE_SCREEN_STATUS_PORT, MSERVICE_SCREEN_SURFACE};
const char kWorker[] = MSERVICE_WORKER;
#ifndef MSERVICE_DATA_DIR   // the worker's MS_DATA_DIR: outside the plugin folder, so a reinstall keeps it
#define MSERVICE_DATA_DIR "/var/opt/hmi/data/ID5/MServiceData"
#endif
const char kDataDir[] = MSERVICE_DATA_DIR;
const char kDateFile[] = MSERVICE_DATA_DIR "/date-format";   // "US" or "UK"
const char kUnitsFile[] = MSERVICE_DATA_DIR "/units";         // "mi" or "km"
const unsigned kFirstText = 60u, kLastText = 119u, kTextSize = 384u;   // 3x: a translated text can be longer, in 2-3 byte letters
const unsigned kRows = 6u, kMaxEntries = 64u, kMaxCopies = 60u, kSteps = 6u;
const unsigned kHexMax = 2u*(SH_RECORD_HEAD+SH_MAX_ITEMS*SH_ITEM_LEN)+1u;
const unsigned kKmWaitMs = 2000u, kListRetryMs = 2000u, kListTries = 5u;
const unsigned char kItemCode[4] = {1u, 4u, 11u, 16u};   // engine oil, microfilter, air cleaner element, spark plugs
const char* const kItemName[4] = {N_("Engine oil"), N_("Microfilter"), N_("Air cleaner element"), N_("Spark plugs")};
// raAction ids (tools/make_mservice.py PLACES)
enum { kPrev100 = 21u, kNext100 = 22u, kPrev105 = 23u, kNext105 = 24u, kPrev107 = 25u, kNext107 = 26u,
       kItem0 = 31u, kToday = 40u, kDateFormat = 47u, kUnits = 48u, kKmDigit0 = 50u, kReadKm = 56u, kNoDigit0 = 60u,
       kWrite = 70u, kDelete = 71u, kRestore = 72u, kCbsPrev = 73u, kCbsNext = 74u, kCbsRead = 75u, kCbsReset = 76u,
       kPressIds = 80u };
const unsigned kListPages[3] = {100u, 105u, 107u};

enum Job { kNone, kList, kKm, kWriteJob, kDeleteJob, kRestoreJob, kCbsListJob, kCbsResetJob };
const unsigned kMaxCbs = 32u, kNoCbs = 0x100u;
enum FileState { kUnknown, kOk, kMissing, kBad, kUnreadable };

struct Entry { char hex[kHexMax]; bool mine, ok; sh_entry e; };
struct Copy { long epoch; char why; unsigned count; char name[40]; };

int hexValue(char c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}
size_t fromHex(const char* hex, unsigned char* out, size_t room) {
    size_t n=0;
    while (hex[0] && hex[1] && n<room) {
        const int a=hexValue(hex[0]), b=hexValue(hex[1]);
        if (a<0 || b<0) return 0;
        out[n++]=static_cast<unsigned char>(a*16+b);
        hex+=2;
    }
    return hex[0] ? 0 : n;
}
// km <-> miles, to the nearest whole one (1 mile = 1.609344 km exactly).
unsigned long kmToMiles(unsigned long km) { return static_cast<unsigned long>((static_cast<unsigned long long>(km)*1000000ull+804672ull)/1609344ull); }
unsigned long milesToKm(unsigned long mi) { return static_cast<unsigned long>((static_cast<unsigned long long>(mi)*1609344ull+500000ull)/1000000ull); }
void groupKm(unsigned long km, char* out, size_t room) {
    if (km>=1000000ul) snprintf(out,room,"%lu,%03lu,%03lu",km/1000000ul,km/1000ul%1000ul,km%1000ul);
    else if (km>=1000ul) snprintf(out,room,"%lu,%03lu",km/1000ul,km%1000ul);
    else snprintf(out,room,"%lu",km);
}
unsigned daysIn(unsigned month, unsigned year) {
    static const unsigned days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    if (month==2u && ((year%4u==0u && year%100u!=0u) || year%400u==0u)) return 29u;
    return days[(month-1u)%12u];
}
const char* whyWord(char why) {
    switch (why) {
    case 'f': return N_("on first open");   // short: the restore row's column is 290 px (2026-12-09)
    case 'w': return N_("before a write");
    case 'd': return N_("before a delete");
    case 'r': return N_("before a restore");
    }
    return "";
}
template <unsigned K> struct Place {};
}

class MService : public bmw::PluginApp {
    pid_t child_;
    int pipe_;
    unsigned generation_;
    char out_[32768];
    size_t used_;
    bool overflow_;
    Job job_;

    // The history and the copies, as the worker last listed them.
    Entry entries_[kMaxEntries];
    unsigned entryCount_;
    FileState file_;
    unsigned badAt_;
    Copy copies_[kMaxCopies];
    unsigned copyCount_;
    bool loaded_;
    char bar_[kTextSize];            // page 100's bar: the last result or an unfinished job (empty: the usual line)
    char newHex_[kHexMax];           // the entry MService just wrote: its row says "new"
    bool listWanted_;
    uint64_t listRetryAt_;
    unsigned listTries_;

    bool usDates_;                   // the date-format tile: month/day/year (false: day.month.year)
    bool miles_;                     // the units tile: mileage shown and entered in miles (the car is always written km)

    // The new entry.
    unsigned items_;                 // bit j: kItemCode[j] chosen
    unsigned day_, month_, year_;
    bool dateSet_;
    unsigned kmDigit_[6], noDigit_[5];   // kmDigit_: the mileage in the units tile's unit
    char kmNote_[kTextSize];
    uint64_t kmQuietUntil_;          // Read current: nothing until then

    // The last write / delete / restore: its page, progress and result.
    bool actionLocked_;              // a job is queued or running: every action press is ignored
    Job actionJob_;                  // queued (job_ not yet this) or running
    unsigned actionPage_;            // 103 / 106 / 108: the page that shows it; 0 = none
    bool actionDone_;
    char steps_[kSteps][kTextSize];
    unsigned stepCount_;
    char resultTitle_[kTextSize], resultText_[kTextSize], problem_[kTextSize];
    char jobArg1_[kHexMax], jobArg2_[kHexMax];
    int delPick_, resPick_;          // the row picked on 105 / 107 (entry / copy index), -1 = none

    // Service status (pages 109 / 110, spec 2026-12-12-mservice-service-reset-design.md): the cluster's items as the
    // worker's --cbs-list reported them, the three modules, and one reset at a time.
    struct CbsRow { unsigned id, value, status, month, year, owner; char unit[8]; bool resettable; char hex[40]; };
    struct CbsModule { unsigned ecu; char index[8]; char version; };
    CbsRow cbsRows_[kMaxCbs];
    unsigned cbsCount_, cbsListPage_;
    CbsModule cbsMod_[3];
    char cbsBar_[kTextSize], cbsResult_[kTextSize];
    bool cbsLoaded_, cbsWanted_, cbsLocked_, cbsResetWanted_;
    unsigned cbsPick_, cbsResultId_;  // item ids; kNoCbs = none

    // Presses, noted by the handlers (nothing else happens in a handler).
    unsigned presses_[kPressIds];
    unsigned lastTurn_[3];           // per list page: the last Previous/Next press (last wins), 0 = none
    unsigned listPage_[3];

    // Pages, focus and the full-screen program (as MCodes).
    unsigned page_;
    bool tickRunning_;
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_, openedMask_;   // bit (page - 100)
    unsigned lastPage_;
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_;
    unsigned pageKnob_[11];
    char text_[kLastText-kFirstText+1][kTextSize];   // what the program draws for lastPage_ (kept for the tests)

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        return static_cast<uint64_t>(t.tv_sec)*1000u+static_cast<uint64_t>(t.tv_nsec)/1000000u;
    }
    static unsigned parentOf(unsigned page) {   // tools/make_mservice.py PARENT
        switch (page) {
        case 101u: case 105u: case 107u: return 100u;
        case 102u: case 103u: return 101u;
        case 106u: return 105u;
        case 108u: return 107u;
        case 109u: return 100u;
        case 110u: return 109u;
        }
        return 0u;
    }
    static unsigned pageIndex(unsigned page) {
        for (unsigned i=0;i<kFsPages;++i) if (kFsPage[i]==page) return i;
        return 0u;
    }
    __attribute__((format(printf,2,3))) void trace(const char* fmt, ...) {
        char event[200];
        va_list ap;
        va_start(ap,fmt);
        vsnprintf(event,sizeof event,fmt,ap);
        va_end(ap);
        trace_event("MService",event);
    }

    // ---- the new entry ----
    // The six digits as entered (km or miles, as the units tile says).
    unsigned long digitsValue() const {
        unsigned long v=0;
        for (unsigned i=0;i<6;++i) v=v*10ul+kmDigit_[i];
        return v;
    }
    void setDigits(unsigned long v) {
        if (v>999999ul) v=999999ul;
        for (int i=5;i>=0;--i) { kmDigit_[i]=static_cast<unsigned>(v%10ul); v/=10ul; }
    }
    // The km the entry is written with: the car keeps km whatever the tile says.
    unsigned long kmValue() const { return miles_ ? milesToKm(digitsValue()) : digitsValue(); }
    void setKm(unsigned long km) { setDigits(miles_ ? kmToMiles(km) : km); }
    const char* unitWord() const { return miles_ ? "mi" : "km"; }
    // A km value from the car or the history, grouped, in the units tile's unit.
    void showMileage(unsigned long km, char* out, size_t room) const { groupKm(miles_ ? kmToMiles(km) : km,out,room); }
    void serviceNo(char (&out)[8]) const {
        for (unsigned i=0;i<5;++i) out[i]=static_cast<char>('0'+noDigit_[i]);
        out[5]=out[6]=' ';
        out[7]=0;
    }
    void setToday() {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME,&t);
        time_t seconds=t.tv_sec;
        struct tm utc;
        gmtime_r(&seconds,&utc);
        day_=static_cast<unsigned>(utc.tm_mday);
        month_=static_cast<unsigned>(utc.tm_mon+1);
        year_=static_cast<unsigned>(utc.tm_year+1900);
        if (year_<2010u || year_>2099u) { year_=2026u; month_=1u; day_=1u; }   // a clock not set yet
        dateSet_=true;
    }
    // A date as the date-format tile says (UK day.month.year, US month/day/year).
    void showDate(unsigned day, unsigned month, unsigned year, char (&out)[16]) const {
        if (usDates_) snprintf(out,sizeof out,"%02u/%02u/%04u",month%100u,day%100u,year%10000u);
        else snprintf(out,sizeof out,"%02u.%02u.%04u",day%100u,month%100u,year%10000u);
    }
    void loadDateFormat() {
        char line[8]="";
        FILE* f=fopen(kDateFile,"r");
        if (f) { if (!fgets(line,sizeof line,f)) line[0]=0; fclose(f); }
        usDates_=!strncmp(line,"US",2);
        trace("date_format=%s%s",usDates_ ? "US" : "UK",f ? "" : " (no file)");
    }
    // A small file, written whole (temp file, then rename), so a power cut leaves the old choice or the new one.
    static bool saveChoice(const char* path, const char* line) {
        char temp[sizeof kDataDir+32];
        snprintf(temp,sizeof temp,"%s.tmp",path);
        mkdir(kDataDir,0755);
        FILE* f=fopen(temp,"w");
        if (!f) return false;
        const bool written=fputs(line,f)>=0;
        if (fclose(f)!=0 || !written || rename(temp,path)!=0) { unlink(temp); return false; }
        return true;
    }
    bool saveDateFormat() { return saveChoice(kDateFile,usDates_ ? "US\n" : "UK\n"); }
    void loadUnits() {
        char line[8]="";
        FILE* f=fopen(kUnitsFile,"r");
        if (f) { if (!fgets(line,sizeof line,f)) line[0]=0; fclose(f); }
        miles_=!strncmp(line,"mi",2);
        trace("units=%s%s",miles_ ? "mi" : "km",f ? "" : " (no file)");
    }
    bool saveUnits() { return saveChoice(kUnitsFile,miles_ ? "mi\n" : "km\n"); }
    unsigned itemCount() const {
        unsigned n=0;
        for (unsigned j=0;j<4;++j) if (items_&(1u<<j)) ++n;
        return n;
    }
    void itemList(char* out, size_t room) const {
        out[0]=0;
        for (unsigned j=0;j<4;++j)
            if (items_&(1u<<j)) snprintf(out+strlen(out),room-strlen(out),"%s%s",out[0] ? ", " : "",tr(kItemName[j]));
    }
    // The UDS request for the new entry (31 01 A0 81 + the record): its length, or 0.
    size_t buildRequest(unsigned char* request) const {
        sh_item items[4];
        unsigned n=0;
        for (unsigned j=0;j<4;++j) {
            if (!(items_&(1u<<j))) continue;
            items[n].code=kItemCode[j]; items[n].status=SH_STATUS_DONE; items[n].rest_km=0; items[n].rest_time=0;
            ++n;
        }
        char dealer[8];
        serviceNo(dealer);
        sh_record r;
        r.day=day_; r.month=month_; r.year=year_; r.correction=0; r.km=kmValue(); r.bmw_dealer=0;
        r.dealer=dealer; r.status=SH_STATUS_DONE; r.items=items; r.count=n;
        return n ? sh_build_add(&r,request) : 0u;
    }
    // Why the new entry can't be written yet, or 0.
    const char* writeProblem() const {
        if (!itemCount()) return N_("Can't write yet: choose at least one item");
        if (!digitsValue()) return N_("Can't write yet: set a mileage above 0 (Date, km, service no...)");
        if (!loaded_) return N_("Can't write yet: the history has not been read. Open the list again.");
        if (file_==kBad) return N_("Can't write: an entry of the history is unreadable. Use Restore...");
        if (file_==kUnreadable) return N_("Can't write: the service history file can't be read");
        if (entryCount_>=kMaxEntries) return N_("Can't write: the history is full");
        return 0;
    }

    // ---- the worker ----
    void reap() { reap_worker(child_); }
    bool busy() { reap(); return pipe_>=0 || child_>0; }
    // Leaves the worker: a list or km read is ended, a write / delete / restore is never stopped.
    void leaveWorker() {
        ++generation_;
        tickRunning_=false;
        if (pipe_>=0) { close(pipe_); pipe_=-1; }
        reap();
        const bool readOnly=job_==kList || job_==kKm || job_==kCbsListJob;
        if (child_>0 && readOnly) kill(child_,SIGTERM);
        if (child_>0 && !readOnly && job_!=kNone) trace("worker_left_running job=%d pid=%d",job_,child_);
        child_=-1;
        job_=kNone;
    }
    bool startWorker(Job job, const char* a, const char* b=0, const char* c=0) {
        if (busy()) return false;
        int channel[2];
        if (pipe(channel)<0) return false;
        const char* args[]={kWorker,a,b,c,0};
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("MService",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); trace("worker_start_failed %s",a); return false; }
        pipe_=channel[0];
        used_=0;
        overflow_=false;
        job_=job;
        trace("worker_start %s pid=%d",a,child_);
        ensureTick();
        return true;
    }
    void readPipe() {
        if (pipe_<0) return;
        for (unsigned chunk=0;chunk<8;++chunk) {
            char scratch[512];
            const bool room=used_<sizeof out_-1;
            ssize_t n=room ? read(pipe_,out_+used_,sizeof out_-1-used_) : read(pipe_,scratch,sizeof scratch);
            if (n>0) { if (room) used_+=static_cast<size_t>(n); else overflow_=true; continue; }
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
    void addStep(const char* step) {
        if (stepCount_==kSteps) {
            for (unsigned i=1;i<kSteps;++i) memcpy(steps_[i-1],steps_[i],kTextSize);
            --stepCount_;
        }
        snprintf(steps_[stepCount_++],kTextSize,"%s",step);
    }
    // The worker's answer (src/mservice_worker.c "Output lines").
    void finish(Job job) {
        bool sawDone=false, sawFile=false, sawCopy=false, ok=false, running=false, sawCbs=false, sawQ=false;
        char error[kTextSize]="", outcome[48]="", recovery[kTextSize]="", errors[kTextSize]="";
        char* line=out_;
        while (line && *line) {
            char* next=strchr(line,'\n');
            if (next) *next++=0;
            const size_t length=strlen(line);
            if (length && line[length-1]=='\r') line[length-1]=0;
            if (!strcmp(line,"DONE")) sawDone=true;
            else if (!strcmp(line,"OK")) ok=true;
            else if (line[0]=='F' && line[1]==' ') {
                sawFile=true;
                entryCount_=0; badAt_=0;
                unsigned n=0;
                if (sscanf(line+2,"ok %u",&n)==1) file_=kOk;
                else if (!strcmp(line+2,"missing")) file_=kMissing;
                else if (sscanf(line+2,"bad %u",&n)==1) { file_=kBad; badAt_=n; }
                else file_=kUnreadable;
            } else if (line[0]=='R' && line[1]==' ' && entryCount_<kMaxEntries) {
                int mine=0, used=0;
                if (sscanf(line+2,"%d %n",&mine,&used)>=1 && used>0) {
                    Entry& e=entries_[entryCount_++];
                    snprintf(e.hex,sizeof e.hex,"%s",line+2+used);
                    e.mine=mine!=0;
                    unsigned char bytes[kHexMax/2];
                    const size_t n=fromHex(e.hex,bytes,sizeof bytes);
                    memset(&e.e,0,sizeof e.e);
                    e.ok=n && sh_parse_record(bytes,n,&e.e)==n;
                }
            } else if (line[0]=='C' && line[1]==' ') {
                if (!sawCopy) { sawCopy=true; copyCount_=0; }
                Copy c;
                memset(&c,0,sizeof c);
                if (copyCount_<kMaxCopies && sscanf(line+2,"%ld %c %u %39s",&c.epoch,&c.why,&c.count,c.name)==4)
                    copies_[copyCount_++]=c;
            } else if (line[0]=='J' && line[1]==' ') {
                if (!strcmp(line+2,"running")) running=true;
                else if (!strcmp(line+2,"ok")) snprintf(recovery,sizeof recovery,"%s",N_("The last job was cut off after it finished; it was checked and kept."));
                else if (!strcmp(line+2,"undone")) snprintf(recovery,sizeof recovery,"%s",N_("The last job was cut off before it changed anything. Nothing changed."));
                else if (!strncmp(line+2,"restore ",8))
                    snprintf(recovery,sizeof recovery,"%s",N_("The last job was cut off half way. Use Restore... and pick the newest copy."));
            } else if (line[0]=='S' && line[1]==' ') addStep(line+2);
            else if (line[0]=='E' && line[1]==' ') {
                snprintf(error,sizeof error,"%s",line+2);
                snprintf(errors+strlen(errors),sizeof errors-strlen(errors),"%s%s",errors[0] ? ";  " : "",line+2);
            } else if ((line[0]=='V' || line[0]=='I') && line[1]==' ') {
                if (!sawCbs) { sawCbs=true; cbsCount_=0; memset(cbsMod_,0,sizeof cbsMod_); }
                cbsLine(line);
            } else if (line[0]=='T' && line[1]==' ') {
                unsigned id=0;
                char hex[40]="";
                if (sscanf(line+2,"%x %39s",&id,hex)==2)
                    for (unsigned i=0;i<cbsCount_;++i) if (cbsRows_[i].id==id) snprintf(cbsRows_[i].hex,sizeof cbsRows_[i].hex,"%s",hex);
            } else if (line[0]=='Q' && line[1]==' ') {
                char kind[12]="", reason[8]="-";
                unsigned id=0, nrc=0;
                sawQ=sscanf(line+2,"%11s %x %x %7s",kind,&id,&nrc,reason)>=2;
                if (!strcmp(kind,"ok")) snprintf(cbsResult_,sizeof cbsResult_,"%s",N_("Done: the car shows the reset"));
                else if (!strcmp(kind,"unchanged")) snprintf(cbsResult_,sizeof cbsResult_,"%s",N_("Sent, but the car still shows the old value"));
                else if (reason[0]=='-') snprintf(cbsResult_,sizeof cbsResult_,"%s",N_("The car refused the reset (no reason given)"));
                else snprintf(cbsResult_,sizeof cbsResult_,tr("The car refused the reset: %s"),tr(cbs_refusal_text(static_cast<unsigned>(atoi(reason)))));
            }
            else if (line[0]=='X' && line[1]==' ') snprintf(outcome,sizeof outcome,"%s",line+2);
            else if (line[0]=='K' && line[1]==' ') {
                unsigned long km=0;
                char grouped[24];
                if (!strcmp(line+2,"none")) snprintf(kmNote_,sizeof kmNote_,"%s",N_("The car gave no km (no value)"));
                else if (!strncmp(line+2,"error ",6)) snprintf(kmNote_,sizeof kmNote_,tr("No km from the car: %s"),line+8);
                else if (sscanf(line+2,"%lu",&km)==1 && km<=999999ul) {
                    setKm(km);
                    showMileage(km,grouped,sizeof grouped);
                    snprintf(kmNote_,sizeof kmNote_,tr("Read from the car: %s %s"),grouped,unitWord());
                } else snprintf(kmNote_,sizeof kmNote_,"%s",N_("The car's km does not fit 6 digits"));
            }
            line=next;
        }
        if (sawFile) { loaded_=true; if (!sawCopy) copyCount_=0; }
        trace("worker_end job=%d done=%d ok=%d file=%d entries=%u copies=%u outcome=%s error=%s",job,sawDone,ok,file_,
              entryCount_,copyCount_,outcome,error);
        if (recovery[0]) snprintf(bar_,sizeof bar_,"%s",recovery);
        const uint64_t now=nowMs();
        if (job==kCbsListJob || job==kCbsResetJob) {
            if (sawCbs) { cbsLoaded_=true; snprintf(cbsBar_,sizeof cbsBar_,"%s",errors); }
            else if (job==kCbsListJob) {
                cbsLoaded_=true;
                snprintf(cbsBar_,sizeof cbsBar_,"%s",errors[0] ? errors : N_("The service status could not be read. Use Read again."));
            }
            if (job==kCbsResetJob) {
                if (!sawQ) snprintf(cbsResult_,sizeof cbsResult_,"%s",error[0] ? error
                                    : N_("The program behind this page stopped. Use Read again to see whether it took."));
                cbsLocked_=false;
            }
        } else if (job==kList) {
            if (running) {   // a write is still finishing (the app was closed and opened again): ask again shortly
                snprintf(bar_,sizeof bar_,"%s",N_("A write is still finishing. The list follows in a moment."));
                listWanted_=true; listRetryAt_=now+kListRetryMs;
            } else if (!sawDone || overflow_) {
                if (++listTries_<kListTries) { listWanted_=true; listRetryAt_=now+kListRetryMs*listTries_; }
                else snprintf(bar_,sizeof bar_,"%s",N_("The history could not be read. Close this app and open it again."));
            } else listTries_=0;
        } else if (job==kKm) {
            if (!sawDone) snprintf(kmNote_,sizeof kmNote_,"%s",N_("No km from the car: the worker stopped"));
            kmQuietUntil_=now+kKmWaitMs;
        } else if (job==kWriteJob || job==kDeleteJob || job==kRestoreJob) {
            static const char* const done[]={N_("Written and checked"),N_("Deleted and checked"),N_("Restored and checked")};
            static const char* const failed[]={N_("Not written"),N_("Not deleted"),N_("Not restored")};
            const unsigned k=job==kWriteJob ? 0u : job==kDeleteJob ? 1u : 2u;
            if (sawDone && ok) {
                snprintf(resultTitle_,sizeof resultTitle_,"%s",done[k]);
                snprintf(resultText_,sizeof resultText_,"%s",N_("iDrive's own page shows it after Home, then reopen Service history."));
                snprintf(bar_,sizeof bar_,tr("%s. iDrive's page shows it after Home, then reopen Service history."),tr(done[k]));
                if (job==kWriteJob) { snprintf(newHex_,sizeof newHex_,"%s",jobArg1_); items_=0; }
            } else {
                snprintf(resultTitle_,sizeof resultTitle_,"%s",failed[k]);
                if (!strncmp(outcome,"needs-restore",13))
                    snprintf(resultText_,sizeof resultText_,tr("%s. The old history could not be put back: use Restore..., newest copy."),
                             error[0] ? error : tr("A step failed"));
                else if (!strcmp(outcome,"restored"))
                    snprintf(resultText_,sizeof resultText_,tr("%s. The history was put back as it was."),
                             error[0] ? error : tr("A step failed"));
                else if (error[0]) snprintf(resultText_,sizeof resultText_,"%s",error);
                else if (!sawDone) snprintf(resultText_,sizeof resultText_,"%s",N_("The program behind this page stopped. Open the list again to check the history."));
                else snprintf(resultText_,sizeof resultText_,"%s",N_("Nothing changed."));
                snprintf(bar_,sizeof bar_,"%s: %s",tr(failed[k]),tr(resultText_));
                if (!sawFile) listWanted_=true;
            }
            actionDone_=true;
            actionLocked_=false;
            actionJob_=kNone;
        }
    }

    // One V or I line of --cbs-list / --cbs-reset (src/mservice_worker.c).
    void cbsLine(const char* line) {
        if (line[0]=='V') {
            unsigned ecu=0;
            char index[8]="", version='?';
            if (sscanf(line+2,"%x %7s %c",&ecu,index,&version)!=3) return;
            for (unsigned i=0;i<3;++i) if (!cbsMod_[i].ecu || cbsMod_[i].ecu==ecu) {
                cbsMod_[i].ecu=ecu; cbsMod_[i].version=version;
                snprintf(cbsMod_[i].index,sizeof cbsMod_[i].index,"%s",strcmp(index,"none") ? index : "");
                return;
            }
            return;
        }
        CbsRow r;
        memset(&r,0,sizeof r);
        char month[8]="", year[8]="";
        unsigned count=0;
        int resettable=0;
        if (cbsCount_<kMaxCbs && sscanf(line+2,"%x %u %7s %u %7s %7s %u %x %d",&r.id,&r.value,r.unit,&r.status,month,year,
                                        &count,&r.owner,&resettable)==9) {
            r.month=static_cast<unsigned>(atoi(month));
            r.year=static_cast<unsigned>(atoi(year));
            r.resettable=resettable==1;
            cbsRows_[cbsCount_++]=r;
        }
    }
    const CbsRow* cbsRow(unsigned id) const {
        for (unsigned i=0;i<cbsCount_;++i) if (cbsRows_[i].id==id) return &cbsRows_[i];
        return 0;
    }
    const CbsModule* cbsModule(unsigned ecu) const {
        for (unsigned i=0;i<3;++i) if (cbsMod_[i].ecu==ecu) return &cbsMod_[i];
        return 0;
    }
    static const char* moduleName(unsigned ecu) { return ecu==0x12u ? N_("engine") : ecu==0x29u ? "DSC" : N_("cluster"); }
    // What is left: km (in the units choice), % or days, then the due month per the date choice.
    void cbsLeft(const CbsRow& r, char* out, size_t room) const {
        char left[40]="", due[48]="";
        if (!strcmp(r.unit,"km")) { char grouped[24]; showMileage(r.value,grouped,sizeof grouped); snprintf(left,sizeof left,"%s %s",grouped,unitWord()); }
        else if (!strcmp(r.unit,"%")) snprintf(left,sizeof left,"%u %%",r.value);
        else if (!strcmp(r.unit,"days")) snprintf(left,sizeof left,tr("%u days"),r.value);
        if (r.month && r.year) snprintf(due,sizeof due,tr("due %02u%c%u"),r.month,usDates_ ? '/' : '.',r.year);
        snprintf(out,room,"%s%s%s",left,left[0] && due[0] ? "  -  " : "",due);
    }

    // ---- events: only note the press ----
    template <unsigned Id> bool onPress(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MService","press",this,Id);
        if ((Id==kWrite || Id==kDelete || Id==kRestore) && actionLocked_) { trace("press=%u ignored job_running",Id); return true; }
        if (Id==kCbsReset && cbsLocked_) { trace("press=%u ignored reset_running",Id); return true; }
        if (Id==kReadKm && (job_==kKm || presses_[kReadKm] || nowMs()<kmQuietUntil_)) { trace("press=%u ignored km_busy",Id); return true; }
        if (presses_[Id]<1000u) ++presses_[Id];
        if (Id>=kPrev100 && Id<=kNext107) lastTurn_[(Id-kPrev100)/2u]=Id;
        ensureTick();
        return true;
    }
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        trace("knob_select=%u page=%u%s",K,lastPage_,kFsPlacePage[K]==lastPage_ ? "" : " ignored");
        if (kFsPlacePage[K]!=lastPage_) return true;   // a previewed page's buttons report the knob too
        knob_=K;
        pageKnob_[lastPage_-100u]=K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MService","pageVisibility",this,Page);
        bool visible;
        if (!event.readBool(visible)) return true;
        trace("page%u_%s",Page,visible ? "shown" : "hidden");
        if (visible) { visibleMask_|=1u<<(Page-100u); openedMask_|=1u<<(Page-100u); page_=Page; }
        else {
            visibleMask_&=~(1u<<(Page-100u)); openedMask_&=~(1u<<(Page-100u));
            if (page_==Page) page_=0;
        }
        ensureTick(visible ? 0u : kTickMs);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        dashPages(nowMs(),visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MService","pageFocus",this,Page);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_|=1u<<(Page-100u); else focusMask_&=~(1u<<(Page-100u));
        if (focused) {
            const unsigned from=lastPage_;
            lastPage_=Page;
            dash_.pageSwitched();
            // iDrive keeps each page's knob, also when it is opened again, so the ring (and the delete / restore pick,
            // which follows it) stays there too.
            knob_=pageKnob_[Page-100u];
            if (openedMask_ & (1u<<(Page-100u))) {   // a real open (shown, then focus): what the page starts with
                openedMask_&=~(1u<<(Page-100u));
                opened(Page,from);
            }
            trace("page%u_focus_in knob=%u",Page,knob_);
        } else trace("page%u_focus_out",Page);
        ensureTick();
        dashPages(nowMs(),focused);
        return true;
    }
    void opened(unsigned page, unsigned from) {
        if (page==109u && parentOf(from)!=109u) { cbsWanted_=true; cbsListPage_=0; }   // not when BACK from 110
        if (page==110u) {   // the row the knob was on when the row was pushed
            const unsigned k=pageKnob_[9], first=kFsFirstPlace[pageIndex(109u)];
            const unsigned i=k-first+kRows*cbsListPage_;
            cbsPick_=k>=first && k<first+kRows && i<cbsCount_ ? cbsRows_[i].id : kNoCbs;
            if (!cbsLocked_) cbsResult_[0]=0;
            trace("cbs_pick=%X",cbsPick_);
        }
        if (page==100u) { listWanted_=true; listTries_=0; listRetryAt_=0; }
        if (page==101u && !dateSet_) setToday();
        if ((page==103u || page==106u || page==108u) && !actionLocked_ && actionPage_==page) {
            actionPage_=0; actionDone_=false; stepCount_=0;   // a new look at the page: the old result has been seen
        }
        if (page==103u || page==106u || page==108u) problem_[0]=0;
        if (page==106u) {   // the row the knob was on when the row was pushed
            const unsigned k=pageKnob_[5], first=kFsFirstPlace[pageIndex(105u)];
            delPick_=k>=first && k<first+kRows ? static_cast<int>(k-first+kRows*listPage_[1]) : -1;
            trace("delete_pick=%d",delPick_);
        }
        if (page==108u) {
            const unsigned k=pageKnob_[7], first=kFsFirstPlace[pageIndex(107u)];
            resPick_=k>=first && k<first+kRows ? static_cast<int>(k-first+kRows*listPage_[2]) : -1;
            trace("restore_pick=%d",resPick_);
        }
    }

    // ---- tick: acts on the presses ----
    unsigned take(unsigned id) { const unsigned n=presses_[id]; presses_[id]=0; return n; }
    void applyPresses(uint64_t now) {
        for (unsigned j=0;j<4;++j) if (take(kItem0+j)%2u) items_^=1u<<j;
        if (take(kToday)) setToday();
        if (take(kDateFormat)%2u) {   // every press counts: an even number leaves it as it was
            usDates_=!usDates_;
            const bool saved=saveDateFormat();
            trace("date_format=%s%s",usDates_ ? "US" : "UK",saved ? " saved" : " not_saved");
        }
        if (take(kUnits)%2u) {   // as the date tile: an even number of presses leaves it as it was
            const unsigned long km=kmValue();   // the mileage stays the same, in the other unit
            miles_=!miles_;
            setKm(km);
            kmNote_[0]=0;
            const bool saved=saveUnits();
            trace("units=%s km=%lu%s",miles_ ? "mi" : "km",km,saved ? " saved" : " not_saved");
        }
        for (unsigned id=kToday+1u;id<=kToday+6u;++id) {
            unsigned n=take(id);
            if (n) dateSet_=true;
            while (n--) {
                switch (id-kToday) {
                case 1: day_=day_>1u ? day_-1u : daysIn(month_,year_); break;
                case 2: day_=day_<daysIn(month_,year_) ? day_+1u : 1u; break;
                case 3: month_=month_>1u ? month_-1u : 12u; break;
                case 4: month_=month_<12u ? month_+1u : 1u; break;
                case 5: if (year_>2010u) --year_; break;
                case 6: if (year_<2099u) ++year_; break;
                }
                if (day_>daysIn(month_,year_)) day_=daysIn(month_,year_);
            }
        }
        for (unsigned i=0;i<6;++i) kmDigit_[i]=(kmDigit_[i]+take(kKmDigit0+i))%10u;
        for (unsigned i=0;i<5;++i) noDigit_[i]=(noDigit_[i]+take(kNoDigit0+i))%10u;
        for (unsigned l=0;l<3;++l) {
            const unsigned last=lastTurn_[l];
            take(kPrev100+2u*l); take(kNext100+2u*l);
            lastTurn_[l]=0;
            if (!last) continue;
            const unsigned count=l==2u ? copyCount_ : entryCount_;
            const unsigned pages=count ? (count+kRows-1u)/kRows : 1u;
            listPage_[l]=(listPage_[l]+((last-kPrev100)%2u ? 1u : pages-1u))%pages;
        }
        if (take(kReadKm) && job_!=kKm && now>=kmQuietUntil_) {
            if (busy()) presses_[kReadKm]=1;   // after the list that is running
            else if (startWorker(kKm,"--km")) snprintf(kmNote_,sizeof kmNote_,"%s",N_("Reading the km over MOST..."));
            else { snprintf(kmNote_,sizeof kmNote_,"%s",N_("Could not start. Reinstall?")); kmQuietUntil_=now+kKmWaitMs; }
        }
        {   // Service status: Previous / Next page (every press counts), Read again, Reset (one at a time).
            const unsigned prev=take(kCbsPrev), next=take(kCbsNext);
            const unsigned pages=cbsCount_ ? (cbsCount_+kRows-1u)/kRows : 1u;
            cbsListPage_=(cbsListPage_+next%pages+pages-prev%pages)%pages;
            if (take(kCbsRead)) cbsWanted_=true;
            const CbsRow* row=cbsRow(cbsPick_);
            if (take(kCbsReset) && !cbsLocked_ && lastPage_==110u && row && row->resettable) {
                cbsLocked_=true; cbsResetWanted_=true; cbsResultId_=row->id; cbsResult_[0]=0;
                trace("cbs_reset_queued %02X",row->id);
            }
        }
        // One action at a time: the first press is taken, the rest were ignored by the handler or are dropped here.
        const unsigned write=take(kWrite), del=take(kDelete), restore=take(kRestore);
        if (actionLocked_ || !(write || del || restore)) return;
        problem_[0]=0;
        if (write && lastPage_==103u) queueWrite();
        else if (del && lastPage_==106u) queueDelete();
        else if (restore && lastPage_==108u) queueRestore();
        else trace("action_press_off_page write=%u delete=%u restore=%u page=%u",write,del,restore,lastPage_);
    }
    void lockAction(Job job, unsigned page) {
        actionLocked_=true; actionJob_=job; actionPage_=page; actionDone_=false; stepCount_=0;
        resultTitle_[0]=resultText_[0]=0;
        trace("action_queued job=%d %s",job,jobArg1_);
    }
    void queueWrite() {
        const char* why=writeProblem();
        if (why) { snprintf(problem_,sizeof problem_,"%s",why); trace("write_refused %s",why); return; }
        unsigned char request[SH_MAX_REQUEST];
        const size_t n=buildRequest(request);
        if (n<4u+SH_RECORD_HEAD) { snprintf(problem_,sizeof problem_,"%s",N_("Can't write: the entry is not valid")); return; }
        for (size_t i=4;i<n;++i) snprintf(jobArg1_+2u*(i-4u),3,"%02X",request[i]);
        jobArg2_[0]=0;
        lockAction(kWriteJob,103u);
    }
    void queueDelete() {
        if (delPick_<0 || static_cast<unsigned>(delPick_)>=entryCount_) { snprintf(problem_,sizeof problem_,"%s",N_("No entry there. Go back and pick one.")); return; }
        const Entry& e=entries_[delPick_];
        if (!e.mine) { snprintf(problem_,sizeof problem_,"%s",N_("Not added here - can't be deleted")); return; }
        snprintf(jobArg1_,sizeof jobArg1_,"%d",delPick_);
        snprintf(jobArg2_,sizeof jobArg2_,"%s",e.hex);
        lockAction(kDeleteJob,106u);
    }
    void queueRestore() {
        if (resPick_<0 || static_cast<unsigned>(resPick_)>=copyCount_) { snprintf(problem_,sizeof problem_,"%s",N_("No copy there. Go back and pick one.")); return; }
        snprintf(jobArg1_,sizeof jobArg1_,"%s",copies_[resPick_].name);
        jobArg2_[0]=0;
        lockAction(kRestoreJob,108u);
    }
    void startJobs(uint64_t now) {
        if (busy()) return;
        if (actionLocked_ && job_==kNone) {
            const bool started=actionJob_==kWriteJob ? startWorker(kWriteJob,"--write",jobArg1_)
                             : actionJob_==kDeleteJob ? startWorker(kDeleteJob,"--delete",jobArg1_,jobArg2_)
                             : startWorker(kRestoreJob,"--restore",jobArg1_);
            if (!started) {
                snprintf(resultTitle_,sizeof resultTitle_,"%s",N_("Not started"));
                snprintf(resultText_,sizeof resultText_,"%s",N_("Could not start the program behind this page. Nothing changed. Reinstall?"));
                actionDone_=true; actionLocked_=false; actionJob_=kNone;
            }
            return;
        }
        if (cbsResetWanted_) {
            char id[4];
            snprintf(id,sizeof id,"%02X",cbsResultId_&0xFFu);
            cbsResetWanted_=false;
            if (!startWorker(kCbsResetJob,"--cbs-reset",id)) {
                snprintf(cbsResult_,sizeof cbsResult_,"%s",N_("Could not start the program behind this page. Nothing changed. Reinstall?"));
                cbsLocked_=false;
            }
            return;
        }
        if (cbsWanted_) {
            cbsWanted_=false;
            if (!startWorker(kCbsListJob,"--cbs-list")) snprintf(cbsBar_,sizeof cbsBar_,"%s",N_("The program behind this page could not start. Reinstall?"));
            return;
        }
        if (listWanted_ && now>=listRetryAt_) {
            listWanted_=false;
            if (!startWorker(kList,"--list")) {
                if (++listTries_<kListTries) { listWanted_=true; listRetryAt_=now+kListRetryMs*listTries_; }
                else snprintf(bar_,sizeof bar_,"%s",N_("The program behind this page could not start. Reinstall?"));
            }
        }
    }

    // ---- what the program draws ----
    __attribute__((format(printf,3,4))) void put(unsigned model, const char* fmt, ...) {
        va_list ap;
        va_start(ap,fmt);
        vsnprintf(text_[model-kFirstText],kTextSize,tr(fmt),ap);   // fmt in the chosen language (src/lang.h)
        va_end(ap);
    }
    void entryDate(const sh_entry& e, char (&out)[16]) const { showDate(e.day,e.month,e.year,out); }
    void entryNumber(const sh_entry& e, char (&out)[12]) const {
        size_t n=strlen(e.dealer);
        while (n && e.dealer[n-1]==' ') --n;
        snprintf(out,sizeof out,"%.*s",static_cast<int>(n),e.dealer);
        for (size_t i=0;out[i];++i) if (out[i]<32 || out[i]>126) out[i]='?';
    }
    void entryItems(const sh_entry& e, char* out, size_t room) const {
        out[0]=0;
        for (unsigned i=0;i<e.count && i<SH_MAX_ITEMS;++i) {
            const char* label=tr(sh_item_label(e.items[i].code));
            char unknown[48];
            // A code iDrive isn't proven to name: its number, as the spec says ("code N").
            if (!label) { snprintf(unknown,sizeof unknown,tr("code %u"),e.items[i].code); label=unknown; }
            snprintf(out+strlen(out),room-strlen(out),"%s%s",out[0] ? ", " : "",label);
        }
    }
    // One entry in the three row columns (date | km and number | items).
    void entryRow(unsigned row, unsigned i, bool forDelete) {
        const Entry& entry=entries_[i];
        if (!entry.ok) { put(kTRow0+3u*row,"%s","?"); put(kTRow0+3u*row+2u,"%s",N_("unreadable entry")); return; }
        char date[16], number[12], km[24], items[kTextSize];
        entryDate(entry.e,date);
        entryNumber(entry.e,number);
        showMileage(entry.e.km,km,sizeof km);
        entryItems(entry.e,items,sizeof items);
        put(kTRow0+3u*row,"%s",date);
        put(kTRow0+3u*row+1u,"%s %s   %s BMW",km,unitWord(),number);
        if (forDelete && !entry.mine) put(kTRow0+3u*row+2u,N_("not added here - can't be deleted"));
        else put(kTRow0+3u*row+2u,entry.mine && newHex_[0] && !strcmp(entry.hex,newHex_) && !forDelete ? N_("%s   - new") : "%s",items);
    }
    void copyWhen(const Copy& c, char (&date)[16], char (&clock)[8]) const {
        time_t seconds=c.epoch;
        struct tm utc;
        gmtime_r(&seconds,&utc);
        showDate(static_cast<unsigned>(utc.tm_mday),static_cast<unsigned>(utc.tm_mon+1),static_cast<unsigned>(utc.tm_year+1900),date);
        snprintf(clock,sizeof clock,"%02d:%02d",utc.tm_hour,utc.tm_min);
    }
    void listBar(unsigned l, unsigned count) {
        const unsigned pages=count ? (count+kRows-1u)/kRows : 1u;
        if (listPage_[l]>=pages) listPage_[l]=pages-1u;
        put(kTBarRight,N_("Page %u of %u"),listPage_[l]+1u,pages);
    }
    void historyLine() {
        if (bar_[0]) put(kTBar,"%s",bar_);
        else if (!loaded_) put(kTBar,"%s",N_("Reading the service history..."));
        else if (file_==kMissing || (file_==kOk && !entryCount_)) put(kTBar,"%s",N_("iDrive's service history is empty"));
        else if (file_==kBad) put(kTBar,N_("Entry %u of the history is unreadable - use Restore..."),badAt_);
        else if (file_==kUnreadable) put(kTBar,"%s",N_("The service history file can't be read"));
        else put(kTBar,entryCount_==1u ? N_("%u entry in iDrive's service history, in iDrive's order")
                                         : N_("%u entries in iDrive's service history, in iDrive's order"),entryCount_);
    }
    void progress(unsigned page) {
        static const char* const running[]={N_("Writing..."),N_("Deleting..."),N_("Restoring...")};
        const unsigned k=page==103u ? 0u : page==106u ? 1u : 2u;
        put(kTTitle,"%s",actionDone_ ? resultTitle_ : running[k]);
        for (unsigned i=0;i<stepCount_;++i) {
            put(kTKey0+i,"%s",!actionDone_ && i+1u==stepCount_ ? "..." : N_("done"));
            put(kTValue0+i,"%s",steps_[i]);
        }
        if (!actionDone_ && !stepCount_) { put(kTKey0,"%s","..."); put(kTValue0,"%s",N_("Starting")); }
        if (actionDone_) put(kTStatus,"%s",resultText_);
        else put(kTStatus,"%s",N_("Keep the ignition on. Leaving this page doesn't stop it."));
    }
    void checkWrite() {
        char date[16], km[24], items[kTextSize], number[8];
        showDate(day_,month_,year_,date);
        groupKm(digitsValue(),km,sizeof km);
        serviceNo(number);
        number[5]=0;
        itemList(items,sizeof items);
        put(kTTitle,"%s",N_("Add this entry to iDrive's service history?"));
        put(kTKey0,"%s",N_("Date"));          put(kTValue0,"%s",date);
        put(kTKey0+1u,"%s",N_("Mileage"));
        if (miles_) {   // the car keeps km: the exact km written, after rounding
            char exact[24];
            groupKm(kmValue(),exact,sizeof exact);
            put(kTValue0+1u,N_("%s mi  (written as %s km)"),km,exact);
        } else put(kTValue0+1u,"%s km",km);
        put(kTKey0+2u,"%s",N_("Service no.")); put(kTValue0+2u,"%s  BMW",number);
        put(kTKey0+3u,"%s",N_("Items"));      put(kTValue0+3u,N_("%s  -  done on time"),items[0] ? items : tr("none chosen"));
        put(kTLine0+4u,"%s",N_("So it shows at the top, this app saves a copy, erases the history, writes this entry,"));
        if (entryCount_) put(kTLine0+5u,entryCount_==1u ? N_("then writes the %u existing entry back after it, unchanged. Each step is checked.")
                                                 : N_("then writes the %u existing entries back after it, unchanged. Each step is checked."),entryCount_);
        else put(kTLine0+5u,"%s",N_("and that is all: the history is empty now. Each step is checked."));
        unsigned char request[SH_MAX_REQUEST];
        const size_t n=itemCount() ? buildRequest(request) : 0u;
        if (n) {
            char line[kTextSize];
            snprintf(line,sizeof line,"%s",tr("New entry:  "));
            for (size_t i=0;i<n && i<26u;++i) snprintf(line+strlen(line),sizeof line-strlen(line),"%02X ",request[i]);
            put(kTBytes0,"%s",line);
            line[0]=0;
            for (size_t i=26;i<n;++i) snprintf(line+strlen(line),sizeof line-strlen(line),"%02X ",request[i]);
            put(kTBytes0+1u,"%s",line);
        }
        put(kTBytes0+2u,"%s",N_("Erase:  31 01 A0 80        Each existing entry:  31 01 A0 81 + its own bytes"));
        const char* why=problem_[0] ? problem_ : writeProblem();
        put(kTStatus,"%s",why ? why : "");
    }
    void checkDelete() {
        if (delPick_<0 || static_cast<unsigned>(delPick_)>=entryCount_) {
            put(kTTitle,"%s",N_("No entry there"));
            put(kTLine0+1u,"%s",N_("Go back and pick an entry from the list."));
            return;
        }
        const Entry& entry=entries_[delPick_];
        char date[16]="?", number[12]="", km[24]="", items[kTextSize]="";
        if (entry.ok) { entryDate(entry.e,date); entryNumber(entry.e,number); showMileage(entry.e.km,km,sizeof km); entryItems(entry.e,items,sizeof items); }
        put(kTCenter,"%s  -  %s %s  -  %s  -  %s",date,km,unitWord(),number,items);
        if (!entry.mine) {
            put(kTTitle,"%s",N_("This entry can't be deleted"));
            put(kTLine0+2u,"%s",N_("Only entries added in this app can be deleted."));
            return;
        }
        put(kTTitle,"%s",N_("Delete this entry from iDrive's service history?"));
        put(kTLine0+1u,"%s",N_("iDrive can't remove one entry, so this app will:"));
        put(kTLine0+2u,"%s",N_("1.  save a copy of the whole history on the head unit,"));
        put(kTLine0+3u,"%s",N_("2.  erase the history,"));
        put(kTLine0+4u,entryCount_==2u ? N_("3.  write the other %u entry back, exactly as it was, in the same order.")
                                        : N_("3.  write the other %u entries back, exactly as it was, in the same order."),entryCount_-1u);
        put(kTLine0+5u,"%s",N_("If anything fails, the history is put back; Restore... can always bring back a copy."));
        put(kTStatus,"%s",problem_);
    }
    void checkRestore() {
        if (resPick_<0 || static_cast<unsigned>(resPick_)>=copyCount_) {
            put(kTTitle,"%s",N_("No copy there"));
            put(kTLine0+1u,"%s",N_("Go back and pick a copy from the list."));
            return;
        }
        const Copy& c=copies_[resPick_];
        char date[16], clock[8];
        copyWhen(c,date,clock);
        put(kTTitle,"%s",N_("Restore this copy?"));
        put(kTCenter,c.count==1u ? N_("Copy from %s %s (%s)  -  %u entry") : N_("Copy from %s %s (%s)  -  %u entries"),date,clock,tr(whyWord(c.why)),c.count);
        put(kTLine0+1u,"%s",N_("This app will:"));
        put(kTLine0+2u,"%s",N_("1.  save a copy of the history as it is now,"));
        put(kTLine0+3u,"%s",N_("2.  erase the history and write the copy's entries back, in the same order."));
        put(kTLine0+4u,"%s",N_("Entries iDrive added itself since the copy are kept, after the copy's entries."));
        put(kTLine0+5u,"%s",N_("If anything fails, the history is put back as it is now."));
        put(kTStatus,"%s",problem_);
    }
    void fillTexts(unsigned page) {
        memset(text_,0,sizeof text_);
        char line[kTextSize];
        switch (page) {
        case 100u: {
            historyLine();
            listBar(0u,entryCount_);
            for (unsigned r=0;r<kRows;++r) {
                const unsigned i=listPage_[0]*kRows+r;
                if (i<entryCount_) entryRow(r,i,false);
            }
            break;
        }
        case 101u: case 102u: {
            char date[16], km[24], number[8];
            showDate(day_,month_,year_,date);
            groupKm(digitsValue(),km,sizeof km);
            serviceNo(number);
            number[5]=0;
            if (page==101u) {
                put(kTBar,N_("%s  -  %s %s  -  service no. %s"),date,km,unitWord(),number);
                put(kTBarRight,itemCount()==1u ? N_("%u item chosen") : N_("%u items chosen"),itemCount());
                put(kTSub,"%s  -  %s %s  -  %s",date,km,unitWord(),number);
            } else {
                if (kmNote_[0]) put(kTBar,"%s",kmNote_);
                else put(kTBar,"%s",N_("Push a digit to raise it by one (9 goes to 0).  Check and write needs a mileage above 0."));
                put(kTKmLabel,"%s",miles_ ? N_("MILEAGE (MILES)") : N_("MILEAGE (KM)"));
                put(kTDate,"%s",date);
                put(kTKm,"%s",km);
                put(kTNo,"%s",number);
                for (unsigned i=0;i<6;++i) put(kTKmDigit0+i,"%u",kmDigit_[i]);
                for (unsigned i=0;i<5;++i) put(kTNoDigit0+i,"%u",noDigit_[i]);
            }
            break;
        }
        case 103u: case 106u: case 108u:
            if (actionPage_==page && (actionLocked_ || actionDone_)) progress(page);
            else if (page==103u) checkWrite();
            else if (page==106u) checkDelete();
            else checkRestore();
            break;
        case 105u:
            put(kTBar,"%s",N_("Only entries added in this app can be deleted"));
            listBar(1u,entryCount_);
            for (unsigned r=0;r<kRows;++r) {
                const unsigned i=listPage_[1]*kRows+r;
                if (i<entryCount_) entryRow(r,i,true);
            }
            break;
        case 109u: {
            if (cbsBar_[0]) put(kTBar,"%s",cbsBar_);
            else if (!cbsLoaded_ || job_==kCbsListJob) put(kTBar,"%s",N_("Reading the service status..."));
            else put(kTBar,cbsCount_==1u ? N_("%u item the cluster reports") : N_("%u items the cluster reports"),cbsCount_);
            const unsigned pages=cbsCount_ ? (cbsCount_+kRows-1u)/kRows : 1u;
            if (cbsListPage_>=pages) cbsListPage_=pages-1u;
            put(kTBarRight,N_("Page %u of %u"),cbsListPage_+1u,pages);
            for (unsigned r=0;r<kRows;++r) {
                const unsigned i=cbsListPage_*kRows+r;
                if (i>=cbsCount_) continue;
                put(kTRow0+3u*r,"%s",cbs_item_name(cbsRows_[i].id));
                cbsLeft(cbsRows_[i],line,sizeof line);
                put(kTRow0+3u*r+1u,"%s",line);
                put(kTRow0+3u*r+2u,"%s",cbsRows_[i].resettable ? cbs_status_text(cbsRows_[i].status) : N_("reset not offered"));
            }
            break;
        }
        case 110u: {
            const CbsRow* row=cbsRow(cbsPick_);
            if (!row) { put(kTTitle,"%s",N_("No item there")); put(kTLine0+1u,"%s",N_("Go back and pick an item from the list.")); break; }
            const CbsModule* m=cbsModule(row->owner);
            put(kTTitle,"%s",cbs_item_name(row->id));
            put(kTKey0,"%s",N_("Module"));       put(kTValue0,"%s (0x%02X)",tr(moduleName(row->owner)),row->owner);
            put(kTKey0+1u,"%s",N_("CBS version"));
            if (!m || !m->index[0]) put(kTValue0+1u,N_("No answer from the %s"),tr(moduleName(row->owner)));
            else if (m->version=='5' || m->version=='6') put(kTValue0+1u,N_("CBS %c  (index %s)"),m->version,m->index);
            else put(kTValue0+1u,"%s",N_("not supported on this car yet"));
            put(kTKey0+2u,"%s",N_("Request"));
            if (row->resettable && row->hex[0]) {
                line[0]=0;
                for (size_t i=0;row->hex[i] && row->hex[i+1];i+=2)
                    snprintf(line+strlen(line),sizeof line-strlen(line),"%s%c%c",i ? " " : "",row->hex[i],row->hex[i+1]);
                put(kTValue0+2u,"%s",line);
            } else put(kTValue0+2u,"%s",N_("Reset not offered for this item"));
            put(kTKey0+3u,"%s",N_("Now"));
            cbsLeft(*row,line,sizeof line);
            put(kTValue0+3u,"%s",line);
            if (row->id==0x02u || row->id==0x06u)
                put(kTLine0+4u,"%s",N_("Only reset after fitting new pads and wear sensors. A worn sensor sets the warning again."));
            put(kTLine0+5u,"%s",N_("Ignition on, car stopped. The car refuses a reset while moving."));
            if (cbsLocked_) put(kTStatus,"%s",N_("Resetting... Keep the ignition on and the car stopped."));
            else if (cbsResultId_==row->id) put(kTStatus,"%s",cbsResult_);
            break;
        }
        case 107u:
            put(kTBar,"%s",copyCount_ ? N_("Saved copies of the history, newest first") : N_("No copies saved yet"));
            listBar(2u,copyCount_);
            for (unsigned r=0;r<kRows;++r) {
                const unsigned i=listPage_[2]*kRows+r;
                if (i>=copyCount_) continue;
                char date[16], clock[8];
                copyWhen(copies_[i],date,clock);
                put(kTRow0+3u*r,"%s",date);
                put(kTRow0+3u*r+1u,"%s  %s",clock,tr(whyWord(copies_[i].why)));
                put(kTRow0+3u*r+2u,copies_[i].count==1u ? N_("%u entry") : N_("%u entries"),copies_[i].count);
            }
            break;
        }
    }
    // The tile picture for place k (blank: nothing there to push, or a job running on that page).
    unsigned tilePicture(unsigned k) const {
        const unsigned page=kFsPlacePage[k];
        const unsigned first=kFsFirstPlace[pageIndex(page)];
        if ((page==105u || page==107u) && k<first+kRows) {
            const unsigned l=page==105u ? 1u : 2u;
            const unsigned i=listPage_[l]*kRows+(k-first);
            return i<(page==105u ? entryCount_ : copyCount_) ? kFsTileImage[k] : kFsBlank;
        }
        if ((page==103u || page==106u || page==108u) && k==first && actionLocked_ && actionPage_==page) return kFsBlank;
        if (page==109u && k<first+kRows) return cbsListPage_*kRows+(k-first)<cbsCount_ ? kFsTileImage[k] : kFsBlank;
        if (k==kFsResetPlace) { const CbsRow* row=cbsRow(cbsPick_); return row && row->resettable && !cbsLocked_ ? kFsTileImage[k] : kFsBlank; }
        if (page==101u && k>=first && k<first+4u && (items_&(1u<<(k-first)))) return kFsBadgeImage0+(k-first);
        if (k==kFsDatePlace && usDates_) return kFsDateUsImage;
        if (k==kFsUnitsPlace && miles_) return kFsUnitsMilesImage;
        if (k==kFsReadPlace && miles_) return kFsReadMilesImage;
        return kFsTileImage[k];
    }
    // No knob ring round a button that is not there; an empty list row keeps it, or the knob would seem dead.
    bool ringShown(unsigned k) const {
        const unsigned page=kFsPlacePage[k];
        return page==105u || page==107u || page==109u || tilePicture(k)!=kFsBlank;
    }
    void dashValues() {
        const unsigned page=lastPage_;
        for (unsigned i=0;i<kFsPages;++i) dash_.image(kFsBgModel0+i,kFsPage[i]==page ? kFsBgImage0+i : kFsBlank);
        for (unsigned k=0;k<kFsPlaces;++k) {
            const bool here=kFsPlacePage[k]==page;
            dash_.image(kFsTileModel[k],here ? tilePicture(k) : kFsBlank);
            dash_.image(kFsRingModel[k],here && k==knob_ && ringShown(k) ? kFsRingImage[k] : kFsBlank);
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
        d.m_exec=&Cds::execImpl<MService,&MService::onGear>;
        cds_subscribe(this, "MService", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MService,&MService::onPdc>;
        cds_subscribe(this, "MService", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MService,&MService::onContext>;
        cds_subscribe(this, "MService", context, d);
        cdsRegistered_=true;
        trace_event("MService","cds_registered gear pdc graphicalContext");
    }

    // The app's preview in the iDrive list (state 196): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MService","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MService",shown ? "preview_shown" : "preview_hidden");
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
    bool pressesPending() const {
        for (unsigned i=0;i<kPressIds;++i) if (presses_[i]) return true;
        return lastTurn_[0] || lastTurn_[1] || lastTurn_[2];
    }
    void tick() {
        HmiTraceCall scope("MService","tick",this,generation_,!dash_.available());
        tickRunning_=true;
        readPipe();
        reap();
        const uint64_t now=nowMs();
        applyPresses(now);
        startJobs(now);
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
        if (dash_.available()) {   // the only screen: nothing is ever written to iDrive
            dashValues();
            dash_.tick();
        }
        tickRunning_=false;
        if (dashVisible_ || dash_.wantsFastTick()) ensureTick(kDashTickMs);
        else if (busy() || listWanted_ || actionLocked_ || cbsWanted_ || cbsLocked_ || pressesPending()) ensureTick();
    }

    typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
    template <unsigned K> void addKnobs(Action& action, Place<K>) {
        action.m_exec=&Action::execImpl<MService,&MService::onKnob<K> >;
        addHandler(kFsSelect[K],action);
        addKnobs(action,Place<K+1u>());
    }
    void addKnobs(Action&, Place<kFsPlaces>) {}
    template <unsigned Id> void addPress(Action& action) {
        action.m_exec=&Action::execImpl<MService,&MService::onPress<Id> >;
        addHandler(Id,action);
    }

public:
    MService(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
             bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),overflow_(false),
          job_(kNone),entryCount_(0),file_(kUnknown),badAt_(0),copyCount_(0),loaded_(false),listWanted_(false),
          listRetryAt_(0),listTries_(0),usDates_(false),miles_(false),items_(0),day_(1),month_(1),year_(2026),dateSet_(false),kmQuietUntil_(0),
          actionLocked_(false),actionJob_(kNone),actionPage_(0),actionDone_(false),stepCount_(0),delPick_(-1),
          resPick_(-1),page_(0),tickRunning_(false),cdsRegistered_(false),dashVisible_(false),dashFocused_(true),
          visibleMask_(0),focusMask_(0),openedMask_(0),lastPage_(100u),noPageSince_(0),noFocusSince_(0),knob_(0) {
        out_[0]=0; bar_[0]=0; newHex_[0]=0; kmNote_[0]=0;
        resultTitle_[0]=resultText_[0]=problem_[0]=0; jobArg1_[0]=jobArg2_[0]=0;
        memset(kmDigit_,0,sizeof kmDigit_);
        memset(noDigit_,0,sizeof noDigit_);
        memset(presses_,0,sizeof presses_);
        memset(lastTurn_,0,sizeof lastTurn_);
        memset(listPage_,0,sizeof listPage_);
        memset(text_,0,sizeof text_);
        for (unsigned i=0;i<11;++i) pageKnob_[i]=0;
        cbsCount_=cbsListPage_=0;
        memset(cbsMod_,0,sizeof cbsMod_);
        cbsBar_[0]=cbsResult_[0]=0;
        cbsLoaded_=cbsWanted_=cbsLocked_=cbsResetWanted_=false;
        cbsPick_=cbsResultId_=kNoCbs;
        for (unsigned i=0;i<kFsPages;++i) pageKnob_[kFsPage[i]-100u]=kFsFirstPlace[i];
    }
    virtual ~MService() {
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
        leaveWorker();   // a write / delete / restore keeps going: the next --list checks it (job marker)
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        leaveWorker();
        page_=0;
        loadDateFormat();
        loadUnits();
        Action action;
        action.m_obj=this;
        addPress<kPrev100>(action); addPress<kNext100>(action); addPress<kPrev105>(action);
        addPress<kNext105>(action); addPress<kPrev107>(action); addPress<kNext107>(action);
        addPress<kItem0>(action); addPress<kItem0+1u>(action); addPress<kItem0+2u>(action); addPress<kItem0+3u>(action);
        addPress<kToday>(action); addPress<kToday+1u>(action); addPress<kToday+2u>(action); addPress<kToday+3u>(action);
        addPress<kToday+4u>(action); addPress<kToday+5u>(action); addPress<kToday+6u>(action);
        addPress<kDateFormat>(action);
        addPress<kUnits>(action);
        addPress<kKmDigit0>(action); addPress<kKmDigit0+1u>(action); addPress<kKmDigit0+2u>(action);
        addPress<kKmDigit0+3u>(action); addPress<kKmDigit0+4u>(action); addPress<kKmDigit0+5u>(action);
        addPress<kReadKm>(action);
        addPress<kNoDigit0>(action); addPress<kNoDigit0+1u>(action); addPress<kNoDigit0+2u>(action);
        addPress<kNoDigit0+3u>(action); addPress<kNoDigit0+4u>(action);
        addPress<kWrite>(action); addPress<kDelete>(action); addPress<kRestore>(action);
        addPress<kCbsPrev>(action); addPress<kCbsNext>(action); addPress<kCbsRead>(action); addPress<kCbsReset>(action);
        // Event 11 = page shown/hidden, event 1 = focus (lost while iDrive's OPTION pop-up is open).
#define MS_PAGE(id) \
        action.m_exec=&Action::execImpl<MService,&MService::pageVisibility<id> >; addHandler(id,11u,action); \
        action.m_exec=&Action::execImpl<MService,&MService::pageFocus<id> >; addHandler(id,1u,action);
        MS_PAGE(100u) MS_PAGE(101u) MS_PAGE(102u) MS_PAGE(103u) MS_PAGE(105u) MS_PAGE(106u) MS_PAGE(107u) MS_PAGE(108u) MS_PAGE(109u) MS_PAGE(110u)
#undef MS_PAGE
        action.m_exec=&Action::execImpl<MService,&MService::previewVisibility>; addHandler(196u,11u,action);
        addKnobs(action,Place<0u>());
        const bool fullscreen=dash_.init(this,kDash);
        trace_event("MService",fullscreen ? "build fullscreen=1" : "build fullscreen=0 (nothing is drawn)");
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

extern "C" {
PluginAppInfo pluginAppInfo={1,"MService","owner-development",1,
                            create_app<MService>,destroy_app};
}
