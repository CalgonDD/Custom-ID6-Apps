// MService's plugin (src/mservice.cpp) on the host: the real class with a stand-in worker. List and km jobs answer at
// once; write / delete / restore jobs stay running until the test ends them, so presses during a job can be tested.
// Checks the page texts, the exact bytes of a write, the delete / restore picks and the design-v2 rules for pressing
// quickly (owner 2026-12-08): 20 presses of Write entry in one tick start one job; presses during a job are ignored;
// page turns: the last press wins; digits / items / date steps: every press counts; Read current: once, then 2 s
// quiet; closing the app never kills a write job; nothing is ever written to iDrive (no updateModel at all), also in
// a 200-press random "button bash".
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
static unsigned n_list=0,n_km=0,n_write=0,n_delete=0,n_restore=0,kills=0,kills_of_job=0;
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
    assert(!job_running && held<0);   // never two jobs at once
    if(!strcmp(args[1],"--write"))++n_write;
    else if(!strcmp(args[1],"--delete"))++n_delete;
    else if(!strcmp(args[1],"--restore"))++n_restore;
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
static void knob(MService* app,unsigned place){app->event(0,kFsSelect0+place,true);}
static void tick(MService* app){app->advance(hmi_test_now+600);}
static MService* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MService* app=static_cast<MService*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

int main(){
    signal(SIGPIPE,SIG_IGN);   // a job ending after the app closed its end (the worker ignores SIGPIPE too)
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
    expect_text(again,107u,kTRow0+1u,"13:20  when MService first opened");
    knob(again,kFsFirstPlace[MService::pageIndex(107u)]);
    open_page(again,108u);
    expect_prefix(again,108u,kTCenter,"Copy from 08.12.2025 13:20 (when MService first opened)");
    press(again,kRestore,4);tick(again);
    assert(n_restore==1 && !strcmp(last_args,"--restore c1765200000-f-1.bin "));
    end_job("S restore: copy saved\nE no answer to erase\nS putting the old history back\nX restored\nDONE\n");
    tick(again);
    expect_text(again,108u,kTTitle,"Not restored");
    expect_text(again,108u,kTStatus,"no answer to erase. The history was put back as it was.");

    // Button bash: 200 random presses over every button, knob place and page, with Write entry pressed 20 times in
    // one tick; exactly one job at a time (launch() asserts it) and nothing ever written to iDrive.
    {
        static const unsigned pages[]={100u,101u,102u,103u,105u,106u,107u,108u};
        static const unsigned ids[]={21,22,23,24,25,26,31,32,33,34,40,41,42,43,44,45,46,50,51,52,53,54,55,56,60,61,62,63,64,70,71,72};
        unsigned seed=12345u;
        for(unsigned i=0;i<200u;++i){
            seed=seed*1103515245u+12345u;
            const unsigned r=(seed>>8)%100u;
            if(r<15u){const unsigned p=pages[(seed>>16)%8u];open_page(again,p);}
            else if(r<35u)knob(again,(seed>>16)%kFsPlaces);
            else press(again,ids[(seed>>16)%(sizeof ids/sizeof ids[0])]);
            if(i==100u){open_page(again,103u);press(again,kItem0);press(again,kKmDigit0,1);press(again,kWrite,20);}
            if((seed>>20)%4u==0u)tick(again);
            if(job_running && (seed>>24)%5u==0u)end_job("E no answer to erase\nX unchanged\nDONE\n");
        }
        if(job_running)end_job("E no answer to erase\nX unchanged\nDONE\n");
        tick(again);
        assert(!again->actionLocked_);
    }
    // An item code iDrive isn't proven to name shows as "code N" (spec, MSERVICE_APP_HANDOFF.md decision 6), next
    // to a named one: a listed entry with engine oil (1), code 2 and code 99.
    {
        char saved[sizeof list_reply];
        memcpy(saved,list_reply,sizeof saved);
        snprintf(list_reply,sizeof list_reply,"F ok 1\nR 0 %s\nDONE\n",
                 "0E0B07E7" "00" "00020406" "00" "30303030302020" "0103"
                 "010100000000" "0000" "020100000000" "0000" "630100000000" "0000");
        MService* codes=make();
        open_page(codes,100u);
        expect_text(codes,100u,kTRow0+2u,"Engine oil, code 2, code 99");
        memcpy(list_reply,saved,sizeof saved);
    }
    assert(hmi_test_write_count==0);   // MService never writes a model or a property to iDrive
    printf("mservice page: ok (lists %u, km %u, writes %u, deletes %u, restores %u)\n",n_list,n_km,n_write,n_delete,n_restore);
    return 0;
}
