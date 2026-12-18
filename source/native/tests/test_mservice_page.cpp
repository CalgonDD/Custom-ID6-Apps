// MService's plugin (src/mservice.cpp) on the host: the real class with a stand-in worker. List and km jobs answer at
// once; write / delete / restore jobs stay running until the test ends them, so presses during a job can be tested.
// Checks the page texts, the exact bytes of a write, the delete / restore picks and the design-v2 rules for pressing
// quickly (owner 2026-12-08): 20 presses of Write entry in one tick start one job; presses during a job are ignored;
// page turns: the last press wins; digits / items / date steps: every press counts; Read current: once, then 2 s
// quiet; closing the app never kills a write job; nothing is ever written to iDrive (no updateModel at all), also in
// a 200-press random "button bash". The date-format tile (owner 2026-12-09): UK by default, US on a push, every date
// MService shows follows it, and the choice is kept in MServiceData for the next start. The units tile (owner
// 2026-12-09): km by default, miles on a push; the mileage is shown and entered in miles, the car is always written km.
#include "bmw_list.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

uint64_t hmi_test_now=10000;
HmiTestWrite hmi_test_writes[4096];
unsigned hmi_test_write_count=0;
extern "C" int hmi_test_clock_gettime(clockid_t clock,struct timespec* out){
    uint64_t now=hmi_test_now+(clock==CLOCK_REALTIME ? 1700000000000ull : 0ull);   // 14.11.2023 UTC
    out->tv_sec=now/1000;out->tv_nsec=(now%1000)*1000000;return 0;
}
extern "C" int hmi_test_open(const char*,int,...){errno=ENOENT;return -1;}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}

// ---- the stand-in worker ----
static const char* OLD="0C050" "7E300" "0000C822" "00" "30313233342020" "0104"   // 12.05.2019, 51,234 km, "01234" (all made up)
                       "010100000000" "0000" "040100000000" "0000" "0B0100000000" "0000" "100100000000" "0000";
static char list_reply[4096];
static const char* km_reply="K 132102\nDONE\n";
static unsigned n_list=0,n_km=0,n_write=0,n_delete=0,n_restore=0,n_cbs_list=0,n_cbs_reset=0,kills=0,kills_of_job=0;
static char cbs_reply[4096]="DONE\n";
static char last_args[1024];
static int held=-1;            // the running job's end of its pipe
static const pid_t kJob=7100, kQuick=7001;
static bool job_running=false;
static int test_kill(pid_t pid,int){++kills;if(pid==kJob)++kills_of_job;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){host[0]=0;return true;}
static void say(int fd,const char* text){size_t n=strlen(text);while(n){ssize_t w=write(fd,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static inline pid_t launch(const char* const* args,int output,bool=false){
    last_args[0]=0;
    for(unsigned i=1;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    if(!strcmp(args[1],"--list")){++n_list;say(output,list_reply);return kQuick;}
    if(!strcmp(args[1],"--km")){++n_km;say(output,km_reply);return kQuick;}
    if(!strcmp(args[1],"--cbs-list")){++n_cbs_list;say(output,cbs_reply);return kQuick;}
    assert(!job_running && held<0);   // never two jobs at once
    if(!strcmp(args[1],"--write"))++n_write;
    else if(!strcmp(args[1],"--delete"))++n_delete;
    else if(!strcmp(args[1],"--restore"))++n_restore;
    else if(!strcmp(args[1],"--cbs-reset"))++n_cbs_reset;
    else assert(!"unknown worker command");
    held=dup(output);job_running=true;
    return kJob;
}
static inline void reap_worker(pid_t& child){if(child==kQuick || (child==kJob && !job_running))child=-1;}
static void end_job(const char* output){assert(held>=0);say(held,output);close(held);held=-1;job_running=false;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MSERVICE_DASH_PROGRAM "build/no-such-program"
#define MSERVICE_DASH_PACK "plugin/MService_screen.pak"
#define MSERVICE_DATA_DIR "build/test-mservice-data"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mservice.cpp"
#undef class

static void expect_text(MService* app,unsigned page,unsigned model,const char* want){
    app->fillTexts(page);
    const char* got=app->text_[model-kFirstText];
    if(strcmp(got,want)){fprintf(stderr,"page %u model %u: expected \"%s\", got \"%s\"\n",page,model,want,got);abort();}
}
static void expect_prefix(MService* app,unsigned page,unsigned model,const char* want){
    app->fillTexts(page);
    const char* got=app->text_[model-kFirstText];
    if(strncmp(got,want,strlen(want))){fprintf(stderr,"page %u model %u: expected \"%s...\", got \"%s\"\n",page,model,want,got);abort();}
}
static void open_page(MService* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+600);}
static void leave_page(MService* app,unsigned page){app->event(page,1,false);app->event(page,11,false);}
static void press(MService* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void knob(MService* app,unsigned place){app->event(0,kFsSelect[place],true);}
static void tick(MService* app){app->advance(hmi_test_now+600);}
static const char kDateFileForTest[]="build/test-mservice-data/date-format";
static const char kUnitsFileForTest[]="build/test-mservice-data/units";
static void expect_units_file(const char* want){
    char got[16]="";
    FILE* f=fopen(kUnitsFileForTest,"r");
    if(f){if(!fgets(got,sizeof got,f))got[0]=0;fclose(f);}
    if(strcmp(got,want)){fprintf(stderr,"units file: expected \"%s\", got \"%s\"\n",want,got);abort();}
}
static void put_date_file(const char* text){
    mkdir("build/test-mservice-data",0755);
    FILE* f=fopen(kDateFileForTest,"w");assert(f);fputs(text,f);fclose(f);
}
static void expect_date_file(const char* want){
    char got[16]="";
    FILE* f=fopen(kDateFileForTest,"r");
    if(f){if(!fgets(got,sizeof got,f))got[0]=0;fclose(f);}
    if(strcmp(got,want)){fprintf(stderr,"date-format file: expected \"%s\", got \"%s\"\n",want,got);abort();}
}
static MService* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MService* app=static_cast<MService*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

int main(){
    signal(SIGPIPE,SIG_IGN);   // a job ending after the app closed its end (the worker ignores SIGPIPE too)
    unlink(kDateFileForTest);   // a first start: no choice saved, so UK
    unlink(kUnitsFileForTest);  // and km
    snprintf(list_reply,sizeof list_reply,"F ok 1\nR 0 %s\nC 1765200000 f 1 c1765200000-f-1.bin\nDONE\n",OLD);
    MService* app=make();
    assert(!app->dash_.available());

    // Page 1: opening it lists the history once; the dealer number is shown as it is (owner 2026-12-08).
    open_page(app,100u);
    assert(n_list==1);
    expect_text(app,100u,kTBar,"1 entry in iDrive's service history, in iDrive's order");
    expect_text(app,100u,kTRow0,"12.05.2019");
    expect_text(app,100u,kTRow0+1u,"51,234 km   01234 BMW");
    expect_text(app,100u,kTRow0+2u,"Engine oil, Microfilter, Air cleaner element, Spark plugs");
    expect_text(app,100u,kTBarRight,"Page 1 of 1");

    // New entry: today's date (the fake clock: 14.11.2023 UTC); item presses: every press counts.
    open_page(app,101u);
    press(app,kItem0,3);press(app,kItem0+1u,2);tick(app);
    assert(app->items_==1u);
    expect_text(app,101u,kTBarRight,"1 item chosen");
    expect_text(app,101u,kTBar,"14.11.2023  -  0 km  -  service no. 00000");

    // Date, km, number: five presses of a digit raise it by five; Day + past the month's end wraps to 1.
    open_page(app,102u);
    press(app,kKmDigit0+5u,12);press(app,kToday+2u,17);press(app,kNoDigit0+4u,3);tick(app);
    assert(app->kmDigit_[5]==2u && app->day_==1u && app->noDigit_[4]==3u);
    press(app,kToday);tick(app);
    assert(app->day_==14u && app->month_==11u && app->year_==2023u);
    // Read current: one MOST read, then 2 s with every press ignored.
    press(app,kReadKm,5);tick(app);
    assert(n_km==1);
    assert(app->kmValue()==132102ul);
    expect_text(app,102u,kTBar,"Read from the car: 132,102 km");
    press(app,kReadKm,3);tick(app);
    assert(n_km==1);
    app->advance(hmi_test_now+2100);
    press(app,kReadKm);tick(app);
    assert(n_km==2);

    // Check and write: the exact bytes. 20 presses of Write entry within one tick start one job.
    open_page(app,103u);
    expect_text(app,103u,kTValue0+2u,"00003  BMW");
    expect_text(app,103u,kTBytes0,"New entry:  31 01 A0 81 0E 0B 07 E7 00 00 02 04 06 00 30 30 30 30 33 20 20 01 01 01 01 00 ");
    expect_text(app,103u,kTBytes0+1u,"00 00 00 00 00 ");
    expect_text(app,103u,kTStatus,"");
    press(app,kWrite,20);
    tick(app);
    assert(n_write==1 && job_running);
    assert(!strcmp(last_args,"--write 0E0B07E70000020406003030303033202001010101000000000000 "));
    expect_text(app,103u,kTTitle,"Writing...");
    // Presses during the job: ignored (and the worker would refuse a second job too).
    press(app,kWrite,5);press(app,kDelete,2);press(app,kRestore,2);tick(app);tick(app);
    assert(n_write==1 && n_delete==0 && n_restore==0);
    // The tick's own guard (a press noted just before the job was queued): still one job, also after it ends.
    app->presses_[kWrite]=3;app->presses_[kDelete]=1;tick(app);
    assert(n_write==1 && n_delete==0);
    // The progress lines follow the worker.
    {
        char reply[4096];
        const char* fresh="0E0B07E70000020406003030303033202001010101000000000000";
        snprintf(reply,sizeof reply,"S write: copy saved\nS write: erasing the history\nS write: writing entry 1 of 2\n"
                 "S write: writing entry 2 of 2\nS write: checking the history\nOK\nF ok 2\nR 1 %s\nR 0 %s\n"
                 "C 1765300000 w 1 c1765300000-w-1.bin\nC 1765200000 f 1 c1765200000-f-1.bin\nDONE\n",fresh,OLD);
        end_job(reply);
        tick(app);
        expect_text(app,103u,kTTitle,"Written and checked");
        expect_text(app,103u,kTKey0+4u,"done");
        expect_text(app,103u,kTValue0+4u,"write: checking the history");
        expect_prefix(app,100u,kTBar,"Written and checked. iDrive's page shows it after Home");
        expect_text(app,100u,kTRow0+2u,"Engine oil   - new");
        assert(app->items_==0u);   // the next write needs items chosen again
        tick(app);tick(app);
        assert(n_write==1 && !job_running);
        assert(app->copyCount_==2u);
    }
    leave_page(app,103u);

    // Delete: the row the knob was on when it was pushed; only MService's own entries.
    open_page(app,105u);
    expect_text(app,105u,kTRow0+2u+3u,"not added in MService - can't be deleted");
    knob(app,kFsFirstPlace[MService::pageIndex(105u)]+1u);   // the 2019 entry
    open_page(app,106u);
    expect_text(app,106u,kTTitle,"This entry can't be deleted");
    press(app,kDelete,3);tick(app);
    assert(n_delete==0);
    leave_page(app,106u);
    open_page(app,105u);   // BACK: the knob stays on the row it was on (iDrive keeps it there)
    assert(app->knob_==kFsFirstPlace[MService::pageIndex(105u)]+1u);
    open_page(app,102u);open_page(app,105u);   // from another page again: iDrive's knob is still on that row too
    assert(app->knob_==kFsFirstPlace[MService::pageIndex(105u)]+1u);
    knob(app,kFsFirstPlace[MService::pageIndex(105u)]);
    open_page(app,106u);
    expect_text(app,106u,kTTitle,"Delete this entry from iDrive's service history?");
    press(app,kDelete,9);tick(app);
    assert(n_delete==1);
    assert(!strncmp(last_args,"--delete 0 0E0B07E7",19));
    // Closing the app during the job: the job is not killed.
    const unsigned killsBefore=kills_of_job;
    assert(app->onFinalize());
    assert(kills_of_job==killsBefore);
    end_job("E no answer to erase\nX unchanged\nDONE\n");

    // A new instance (iDrive restarted the app): restore pick.
    MService* again=make();
    open_page(again,100u);
    open_page(again,107u);
    expect_text(again,107u,kTRow0+1u,"13:20  on first open");
    knob(again,kFsFirstPlace[MService::pageIndex(107u)]);
    open_page(again,108u);
    expect_prefix(again,108u,kTCenter,"Copy from 08.12.2025 13:20 (on first open)");
    press(again,kRestore,4);tick(again);
    assert(n_restore==1 && !strcmp(last_args,"--restore c1765200000-f-1.bin "));
    end_job("S restore: copy saved\nE no answer to erase\nS putting the old history back\nX restored\nDONE\n");
    tick(again);
    expect_text(again,108u,kTTitle,"Not restored");
    expect_text(again,108u,kTStatus,"no answer to erase. The history was put back as it was.");

    // Button bash: 200 random presses over every button, knob place and page, with Write entry pressed 20 times in
    // one tick; exactly one job at a time (launch() asserts it) and nothing ever written to iDrive.
    {
        static const unsigned pages[]={100u,101u,102u,103u,105u,106u,107u,108u,109u,110u};
        static const unsigned ids[]={21,22,23,24,25,26,31,32,33,34,40,41,42,43,44,45,46,47,48,50,51,52,53,54,55,56,60,61,62,63,64,70,71,72,73,74,75,76};
        unsigned seed=12345u;
        for(unsigned i=0;i<200u;++i){
            seed=seed*1103515245u+12345u;
            const unsigned r=(seed>>8)%100u;
            if(r<15u){const unsigned p=pages[(seed>>16)%10u];open_page(again,p);}
            else if(r<35u)knob(again,(seed>>16)%kFsPlaces);
            else press(again,ids[(seed>>16)%(sizeof ids/sizeof ids[0])]);
            if(i==100u){open_page(again,103u);press(again,kItem0);press(again,kKmDigit0,1);press(again,kWrite,20);}
            if((seed>>20)%4u==0u)tick(again);
            if(job_running && (seed>>24)%5u==0u)end_job("E no answer to erase\nX unchanged\nDONE\n");
        }
        if(job_running)end_job("E no answer to erase\nX unchanged\nDONE\n");
        tick(again);
        assert(!again->actionLocked_ && !again->cbsLocked_);
    }
    // An item code MService has no name for shows as "code N" (spec, MSERVICE_APP_HANDOFF.md decision 6), next
    // to named ones: a listed entry with engine oil (1), front brake pads (2; named since 2026-12-14 from BMW's
    // ARG_WARTUNGSTEXT table, car-tested) and code 99.
    {
        char saved[sizeof list_reply];
        memcpy(saved,list_reply,sizeof saved);
        snprintf(list_reply,sizeof list_reply,"F ok 1\nR 0 %s\nDONE\n",
                 "0E0B07E7" "00" "00020406" "00" "30303030302020" "0103"
                 "010100000000" "0000" "020100000000" "0000" "630100000000" "0000");
        MService* codes=make();
        open_page(codes,100u);
        expect_text(codes,100u,kTRow0+2u,"Engine oil, Front brake pads, code 99");
        memcpy(list_reply,saved,sizeof saved);
    }
    // The brake items (2026-12-14): tiles 4-6 on page 101 write codes 2 (front pads), 6 (rear pads), 3 (brake fluid).
    {
        MService* b=make();
        open_page(b,101u);
        press(b,kItem0+4u);press(b,kItem0+5u,2);press(b,kItem0+6u);tick(b);
        assert(b->items_==((1u<<4)|(1u<<6)));
        expect_text(b,101u,kTBarRight,"2 items chosen");
        assert(b->tilePicture(kFsItemPlace[4])==kFsItemBadge[4] && b->tilePicture(kFsItemPlace[6])==kFsItemBadge[6]);
        assert(b->tilePicture(kFsItemPlace[5])==kFsTileImage[kFsItemPlace[5]]);
        for(unsigned j=0;j<kFsItems;++j) assert(kFsPlacePage[kFsItemPlace[j]]==101u);
        unsigned char req[SH_MAX_REQUEST];
        const size_t n=b->buildRequest(req);
        assert(n==SH_HEADER_LEN+2u*SH_ITEM_LEN && req[SH_HEADER_LEN-1u]==2u);
        assert(req[SH_HEADER_LEN]==2u && req[SH_HEADER_LEN+1u]==SH_STATUS_DONE);
        assert(req[SH_HEADER_LEN+SH_ITEM_LEN]==3u && req[SH_HEADER_LEN+SH_ITEM_LEN+1u]==SH_STATUS_DONE);
        open_page(b,103u);
        expect_text(b,103u,kTValue0+3u,"Front brake pads, Brake fluid  -  done on time");
    }
    // The date-format tile (owner 2026-12-09). Until now everything was UK and no file was written.
    {
        // (the button bash above pushes the date and units tiles too, so start again from no saved choice)
        unlink(kDateFileForTest);
        MService* d=make();
        assert(!d->usDates_);
        open_page(d,100u);
        expect_text(d,100u,kTRow0,"12.05.2019");
        open_page(d,101u);
        expect_prefix(d,101u,kTBar,"14.11.2023  -  0 km");
        open_page(d,102u);
        assert(d->tilePicture(kFsDatePlace)==kFsTileImage0+kFsDatePlace);   // "Date: UK  day.month.year"
        expect_text(d,102u,kTDate,"14.11.2023");
        // One push: US, saved; the day, month and year themselves don't change.
        press(d,kDateFormat);tick(d);
        assert(d->usDates_ && d->day_==14u && d->month_==11u && d->year_==2023u);
        expect_date_file("US\n");
        assert(d->tilePicture(kFsDatePlace)==kFsDateUsImage);
        expect_text(d,102u,kTDate,"11/14/2023");
        expect_prefix(d,101u,kTBar,"11/14/2023  -  0 km");
        expect_prefix(d,101u,kTSub,"11/14/2023  -  0 km");
        expect_text(d,100u,kTRow0,"05/12/2019");
        expect_text(d,103u,kTValue0,"11/14/2023");
        open_page(d,105u);
        expect_text(d,105u,kTRow0,"05/12/2019");
        knob(d,kFsFirstPlace[MService::pageIndex(105u)]);
        open_page(d,106u);
        expect_prefix(d,106u,kTCenter,"05/12/2019  -  51,234 km");
        open_page(d,107u);
        expect_text(d,107u,kTRow0,"12/08/2025");
        knob(d,kFsFirstPlace[MService::pageIndex(107u)]);
        open_page(d,108u);
        expect_prefix(d,108u,kTCenter,"Copy from 12/08/2025 13:20 (on first open)");
        // The record a write sends is the same in both formats (day, month, year bytes).
        {
            unsigned char us[SH_MAX_REQUEST],uk[SH_MAX_REQUEST];
            d->items_=1u;d->setKm(1234ul);
            const size_t nUs=d->buildRequest(us);
            d->usDates_=false;
            const size_t nUk=d->buildRequest(uk);
            d->usDates_=true;
            assert(nUs && nUs==nUk && !memcmp(us,uk,nUs) && us[4]==14u && us[5]==11u);
        }
        // A restart keeps it.
        MService* d2=make();
        assert(d2->usDates_);
        // Two pushes in one tick leave it as it was; one more push goes back to UK, saved.
        open_page(d2,101u);open_page(d2,102u);
        press(d2,kDateFormat,2);tick(d2);
        assert(d2->usDates_);
        press(d2,kDateFormat);tick(d2);
        assert(!d2->usDates_);
        expect_date_file("UK\n");
        expect_text(d2,102u,kTDate,"14.11.2023");
        assert(d2->tilePicture(kFsDatePlace)==kFsTileImage0+kFsDatePlace);
        // Anything but US in the file (damaged, empty) is UK.
        put_date_file("xx\n");
        assert(!make()->usDates_);
        put_date_file("");
        assert(!make()->usDates_);
        put_date_file("US");
        assert(make()->usDates_);
        // The tile is on page 102 only, next to "Use these values", and pushes ra 47.
        assert(kFsPlacePage[kFsDatePlace]==102u && kFsDatePlace==kFsFirstPlace[MService::pageIndex(103u)]-1u);
        unlink(kDateFileForTest);
    }
    // The units tile (owner 2026-12-09, previews in Previews/MService_units_2026-12-09).
    {
        unlink(kUnitsFileForTest);unlink(kDateFileForTest);
        MService* u=make();
        assert(!u->miles_);
        open_page(u,100u);
        expect_text(u,100u,kTRow0+1u,"51,234 km   01234 BMW");
        open_page(u,101u);open_page(u,102u);
        expect_text(u,102u,kTKmLabel,"MILEAGE (KM)");
        assert(u->tilePicture(kFsUnitsPlace)==kFsTileImage0+kFsUnitsPlace);
        assert(u->tilePicture(kFsReadPlace)==kFsTileImage0+kFsReadPlace);
        press(u,kReadKm);tick(u);
        assert(u->kmValue()==132102ul && u->digitsValue()==132102ul);
        // One push: miles, saved; the mileage entered stays the same, now in miles.
        press(u,kUnits);tick(u);
        assert(u->miles_);
        expect_units_file("mi\n");
        assert(u->digitsValue()==82084ul);           // 132,102 km = 82,084.0 mi
        assert(u->kmValue()==132101ul);              // 82,084 mi = 132,101.4 km: written as 132,101
        assert(u->tilePicture(kFsUnitsPlace)==kFsUnitsMilesImage);
        assert(u->tilePicture(kFsReadPlace)==kFsReadMilesImage);
        expect_text(u,102u,kTKmLabel,"MILEAGE (MILES)");
        expect_text(u,102u,kTKm,"82,084");
        expect_text(u,102u,kTKmDigit0+1u,"8");
        expect_prefix(u,102u,kTBar,"Push a digit");
        expect_prefix(u,101u,kTBar,"14.11.2023  -  82,084 mi  -  service no.");
        expect_prefix(u,101u,kTSub,"14.11.2023  -  82,084 mi");
        expect_text(u,100u,kTRow0+1u,"31,835 mi   01234 BMW");   // 51,234 km
        open_page(u,105u);
        expect_text(u,105u,kTRow0+1u,"31,835 mi   01234 BMW");
        knob(u,kFsFirstPlace[MService::pageIndex(105u)]);
        open_page(u,106u);
        expect_prefix(u,106u,kTCenter,"12.05.2019  -  31,835 mi");
        // Read current in miles: the car's km, converted.
        open_page(u,102u);
        u->advance(hmi_test_now+2100);
        press(u,kReadKm);tick(u);
        assert(u->digitsValue()==82084ul);
        expect_text(u,102u,kTBar,"Read from the car: 82,084 mi");
        // Digits typed in miles: 000100 mi is written as 161 km (160.9344).
        u->setDigits(0ul);
        press(u,kKmDigit0+3u);tick(u);
        assert(u->digitsValue()==100ul && u->kmValue()==161ul);
        u->items_=1u;
        open_page(u,103u);
        expect_text(u,103u,kTValue0+1u,"100 mi  (written as 161 km)");
        {
            unsigned char req[SH_MAX_REQUEST];
            const size_t n=u->buildRequest(req);
            sh_entry e;
            assert(n>4u && sh_parse_record(req+4,n-4u,&e) && e.km==161ul);
        }
        // The largest entry, 999,999 mi, still fits the record (1,609,342 km).
        u->setDigits(999999ul);
        assert(u->kmValue()==1609342ul);
        // Two pushes in one tick leave it; a restart keeps it; one more push goes back to km, saved.
        open_page(u,102u);
        press(u,kUnits,2);tick(u);
        assert(u->miles_);
        MService* u2=make();
        assert(u2->miles_);
        open_page(u2,101u);open_page(u2,102u);
        u2->setDigits(82084ul);
        press(u2,kUnits);tick(u2);
        assert(!u2->miles_ && u2->digitsValue()==132101ul);
        expect_units_file("km\n");
        expect_text(u2,102u,kTKmLabel,"MILEAGE (KM)");
        expect_text(u2,103u,kTValue0+1u,"132,101 km");
        // Anything but mi in the file is km.
        {FILE* f=fopen(kUnitsFileForTest,"w");assert(f);fputs("xx\n",f);fclose(f);}
        assert(!make()->miles_);
        // The tile is on page 102, left of "Use these values", and pushes ra 48.
        assert(kFsPlacePage[kFsUnitsPlace]==102u && kFsUnitsPlace+2u==kFsDatePlace && kFsPlacePage[kFsReadPlace]==102u);
        unlink(kUnitsFileForTest);
    }
    // Service status (spec 2026-12-12-mservice-service-reset-design.md). history_pages_unchanged: places 0-54 keep
    // their page, model and knob action ids (the table is today's, from before the new pages).
    {
        static const unsigned oldPage[55]={100, 100, 100, 100, 100, 101, 101, 101, 101, 101, 101, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 103, 103, 105, 105, 105, 105, 105, 105, 105, 105, 106, 106, 107, 107, 107, 107, 107, 107, 107, 107, 108, 108};
        assert(kFsPlaces==71u && kFsPlacePage[kFsStatusPlace]==100u && kFsPlacePage[kFsResetPlace]==110u);
        for(unsigned k=0;k<55u;++k)
            assert(kFsPlacePage[k]==oldPage[k] && kFsSelect[k]==640u+k && kFsTileModel[k]==710u+k && kFsRingModel[k]==770u+k &&
                   kFsTileImage[k]==56910u+k);
        // service_status_tile_opens_109: the knob on place 55, the press opens 109, which reads the list once.
        snprintf(cbs_reply,sizeof cbs_reply,"%s","V 60 0F163A 6\nV 12 0F2428 6\nV 29 0F1860 6\n"
                 "I 01 1500 km 0 6 2026 3 12 1\nI 20 0 - 0 5 2027 0 60 0\nT 01 2E10010101641F80000FFF0F3FFF00\nDONE\n");
        const unsigned lists0=n_cbs_list, resets0=n_cbs_reset;   // the button bash above opened 109 too
        MService* s=make();
        open_page(s,100u);
        knob(s,kFsStatusPlace);
        assert(s->knob_==kFsStatusPlace);
        open_page(s,109u);tick(s);
        assert(n_cbs_list==lists0+1u);
        // rows_show_items_and_offer_only_resettable
        expect_text(s,109u,kTRow0,"Engine oil");
        expect_text(s,109u,kTRow0+1u,"1,500 km  -  due 06.2026");
        expect_text(s,109u,kTRow0+2u,"ok");
        expect_text(s,109u,kTRow0+3u,"MOT");
        expect_text(s,109u,kTRow0+4u,"due 05.2027");
        expect_text(s,109u,kTRow0+5u,"reset not offered");
        expect_text(s,109u,kTBarRight,"Page 1 of 1");
        const unsigned row0=kFsFirstPlace[MService::pageIndex(109u)];
        assert(s->tilePicture(row0+1u)==kFsTileImage[row0+1u] && s->tilePicture(row0+2u)==kFsBlank);
        knob(s,row0+1u);
        open_page(s,110u);
        expect_text(s,110u,kTTitle,"MOT");
        expect_text(s,110u,kTValue0+2u,"Reset not offered for this item");
        assert(s->tilePicture(kFsResetPlace)==kFsBlank);
        press(s,kCbsReset,3);tick(s);
        assert(n_cbs_reset==resets0 && !job_running);
        leave_page(s,110u);
        open_page(s,109u);   // BACK: the list again is not needed, the rows stay
        knob(s,row0);
        open_page(s,110u);
        expect_text(s,110u,kTTitle,"Engine oil");
        expect_text(s,110u,kTValue0,"engine (0x12)");
        expect_text(s,110u,kTValue0+1u,"CBS 6  (index 0F2428)");
        expect_text(s,110u,kTValue0+2u,"2E 10 01 01 01 64 1F 80 00 0F FF 0F 3F FF 00");
        expect_text(s,110u,kTLine0+5u,"Ignition on, car stopped. The car refuses a reset while moving.");
        assert(s->tilePicture(kFsResetPlace)==kFsTileImage[kFsResetPlace]);
        // reset_press_runs_once: two quick presses, one job; more presses while it runs are ignored.
        press(s,kCbsReset,2);tick(s);
        assert(n_cbs_reset==resets0+1u && job_running && !strcmp(last_args,"--cbs-reset 01 "));
        expect_text(s,110u,kTStatus,"Resetting... Keep the ignition on and the car stopped.");
        assert(s->tilePicture(kFsResetPlace)==kFsBlank);
        press(s,kCbsReset,4);tick(s);tick(s);
        assert(n_cbs_reset==resets0+1u);
        // result_on_110: ok, then a refusal with its reason, then unchanged.
        end_job("V 60 0F163A 6\nI 01 10000 km 0 6 2028 4 12 1\nT 01 2E10010101641F80000FFF0F3FFF00\nQ ok 01\nDONE\n");
        tick(s);
        expect_text(s,110u,kTStatus,"Done: the car shows the reset");
        expect_text(s,109u,kTRow0+1u,"10,000 km  -  due 06.2028");
        press(s,kCbsReset);tick(s);
        assert(n_cbs_reset==resets0+2u);
        end_job("Q refused 01 22 5\nDONE\n");
        tick(s);
        expect_text(s,110u,kTStatus,"The car refused the reset: vehicle moving");
        press(s,kCbsReset);tick(s);
        end_job("Q unchanged 01\nDONE\n");
        tick(s);
        expect_text(s,110u,kTStatus,"Sent, but the car still shows the old value");
        press(s,kCbsReset);tick(s);
        end_job("E Could not confirm the car is stopped\nDONE\n");
        tick(s);
        expect_text(s,110u,kTStatus,"Could not confirm the car is stopped");
        assert(n_cbs_reset==resets0+4u && !s->cbsLocked_);
        // Pads get the wear-sensor warning; a module that didn't answer is named in the bar.
        snprintf(cbs_reply,sizeof cbs_reply,"%s","V 60 0F163A 6\nV 12 none ?\nE No answer from the engine (via MOST)\n"
                 "V 29 0F1860 6\nI 02 40 % 0 - - 1 29 1\nT 02 2E10010102641F80000FFF0F3FFF00\nDONE\n");
        press(s,kCbsRead);tick(s);
        assert(n_cbs_list==lists0+2u);
        expect_text(s,109u,kTBar,"No answer from the engine (via MOST)");
        expect_text(s,109u,kTRow0+1u,"40 %");
        knob(s,row0);
        open_page(s,110u);
        expect_text(s,110u,kTLine0+4u,"Only reset after fitting new pads and wear sensors. A worn sensor sets the warning again.");
        expect_text(s,110u,kTValue0,"DSC (0x29)");
    }
    assert(hmi_test_write_count==0);   // MService never writes a model or a property to iDrive
    printf("mservice page: ok (lists %u, km %u, writes %u, deletes %u, restores %u)\n",n_list,n_km,n_write,n_delete,n_restore);
    return 0;
}
