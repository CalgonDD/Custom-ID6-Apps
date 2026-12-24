// BM3's plugin (src/bm3.cpp) on the host: the real class with a stand-in worker. Checks the tune-question gate (no
// worker at all before Yes), the ROM read after the page settles, the greyed tiles for no marker / an unlisted ROM,
// one worker at a time (20 presses in one tick start one; presses during a job are ignored), a change is never killed,
// the forced flap re-sent every second and released once on leaving, MCodes holding the flap, and a 200-press bash
// with nothing ever written to iDrive.
#include "bmw_list.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

uint64_t hmi_test_now=10000;
HmiTestWrite hmi_test_writes[4096];
unsigned hmi_test_write_count=0;
extern "C" int hmi_test_clock_gettime(clockid_t clock,struct timespec* out){
    uint64_t now=hmi_test_now+(clock==CLOCK_REALTIME ? 1700000000000ull : 0ull);
    out->tv_sec=now/1000;out->tv_nsec=(now%1000)*1000000;return 0;
}
extern "C" int hmi_test_open(const char*,int,...){errno=ENOENT;return -1;}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}

// ---- the stand-in worker ----
static char reply_for[8][64];      // per job word: the line it answers
static unsigned n_jobs=0,n_identify=0,kills=0,kills_of_job=0;
static char last_args[256], all_args[8192];
static bool hold=false;            // the next job stays running until end_job()
static int held=-1;
static const pid_t kJob=7100, kQuick=7001;
static bool job_running=false;
static int test_kill(pid_t pid,int){++kills;if(pid==kJob)++kills_of_job;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"169.254.1.2");return true;}
static void say(int fd,const char* text){size_t n=strlen(text);while(n){ssize_t w=write(fd,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static const char* answer(const char* word){
    static const char* words[]={"--identify","--map","--burbles","--flap","--sound"};
    for(unsigned i=0;i<5;++i)if(!strcmp(word,words[i]))return reply_for[i];
    return "ERROR unknown\n";
}
static bool allow_second=false;   // onFinalize's flap release may start while a repeat still runs (the lease orders them)
static inline pid_t launch(const char* const* args,int output,bool=false){
    if(allow_second && job_running){
        last_args[0]=0;
        for(unsigned i=5;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
        strcat(all_args,last_args);strcat(all_args,"|");++n_jobs;
        return kQuick+1;
    }
    assert(!job_running && held<0);                       // never two workers at once
    assert(!strcmp(args[1],"--host") && !strcmp(args[3],"--confirmed"));
    last_args[0]=0;
    for(unsigned i=5;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    if(strlen(all_args)+strlen(last_args)+2<sizeof all_args){strcat(all_args,last_args);strcat(all_args,"|");}
    ++n_jobs;
    if(!strcmp(args[5],"--identify"))++n_identify;
    if(hold){hold=false;held=dup(output);job_running=true;return kJob;}
    say(output,answer(args[5]));
    return kQuick;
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
#define BM3_DASH_PROGRAM "build/no-such-program"
#define BM3_DASH_PACK "plugin/BM3_screen.pak"
#define BM3_DATA_DIR "build/test-bm3-data"
#define BM3_NAMES_FILE "build/test-bm3-data/BM3-map-names"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#define private public
#include "../src/bm3.cpp"
#undef class
#undef private

static void open_page(BM3* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+300);}
static void leave_page(BM3* app,unsigned page){app->event(page,1,false);app->event(page,11,false);}
static void press(BM3* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(BM3* app,unsigned ms=600){app->advance(hmi_test_now+ms);}
static void settle(BM3* app){tick(app,1700);tick(app);}
static void read_file(const char* path,char* out,size_t room){out[0]=0;FILE* f=fopen(path,"r");if(f){if(!fgets(out,static_cast<int>(room),f))out[0]=0;fclose(f);}}
static void put_file(const char* path,const char* text){FILE* f=fopen(path,"w");assert(f);fputs(text,f);fclose(f);}
static unsigned count(const char* hay,const char* needle){unsigned n=0;for(const char* p=strstr(hay,needle);p;p=strstr(p+1,needle))++n;return n;}
static BM3* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    BM3* app=static_cast<BM3*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}
static void replies(const char* identify){
    snprintf(reply_for[0],64,"%s",identify);
    strcpy(reply_for[1],"OK map=3 verified\n");strcpy(reply_for[2],"OK burbles=2 verified\n");
    strcpy(reply_for[3],"OK flap=1 sent\n");strcpy(reply_for[4],"OK sound=0 sent\n");
}
static bool grey(BM3* app,unsigned k){return app->tilePicture(k)==kFsGreyImage0+k;}

int main(){
    signal(SIGPIPE,SIG_IGN);
    mkdir("build/test-bm3-data",0755);
    unlink("build/test-bm3-data/BM3-confirmed");unlink("build/test-bm3-data/BM3-last");
    unlink("build/test-bm3-data/MCodes-flap-mode");
    replies("OK rom=R4C9H5V02 map=2 burbles=0\n");
    // The owner's own names for the map buttons (2026-12-23): line i names Map i; an empty line keeps "Map i".
    put_file(BM3_NAMES_FILE,"Street\n\nRace\tGas 123456789\n");
    BM3* app=make();
    assert(!app->dash_.available());
    app->fillTexts(100u);   // not answered: every map button greyed, its name in the grey letters
    assert(!strcmp(app->text_[kTNameGrey0-kFirstText],"Street") && !strcmp(app->text_[kTNameGrey0+1u-kFirstText],"Map 2"));
    assert(!strcmp(app->text_[kTNameGrey0+2u-kFirstText],"RaceGas 12") && !strcmp(app->text_[kTNameGrey0+3u-kFirstText],"Map 4"));
    assert(!app->text_[kTName0-kFirstText][0] && !app->text_[kTNameOn0-kFirstText][0]);

    // Not answered: no worker at all, whatever is pushed; every control tile greyed.
    open_page(app,100u);settle(app);
    press(app,kMap0+1u);press(app,kRead);press(app,kFlap0+1u);tick(app);tick(app,2000);
    assert(n_jobs==0);
    for(unsigned k=0;k<=13u;++k)assert(grey(app,k));
    // No: still nothing.
    open_page(app,101u);press(app,kNo);tick(app);
    {char t[16];read_file("build/test-bm3-data/BM3-confirmed",t,sizeof t);assert(!strcmp(t,"no\n"));}
    leave_page(app,101u);open_page(app,100u);settle(app);press(app,kMap0);tick(app);
    assert(n_jobs==0);

    // Yes: saved as exactly "yes\n"; the ROM is read once the page has settled.
    open_page(app,101u);press(app,kYes);tick(app);
    {char t[16];read_file("build/test-bm3-data/BM3-confirmed",t,sizeof t);assert(!strcmp(t,"yes\n"));}
    leave_page(app,101u);
    const unsigned before=n_identify;
    open_page(app,100u);
    tick(app,300);
    tick(app,1700);tick(app);
    assert(n_identify>=before+1u && n_identify<=before+2u);   // the Yes and the page open: at most one each
    assert(app->marker_==kRow && app->map_==2 && app->burbles_==0);
    assert(app->tilePicture(1)==kFsOnImage0+1u && app->tilePicture(4)==kFsOnImage0+4u);
    app->fillTexts(100u);   // Map 2 is lit: its name in the lit letters, the others in the plain ones
    assert(!strcmp(app->text_[kTNameOn0+1u-kFirstText],"Map 2") && !strcmp(app->text_[kTName0-kFirstText],"Street"));
    assert(!app->text_[kTName0+1u-kFirstText][0] && !app->text_[kTNameGrey0-kFirstText][0]);
    assert(!strcmp(app->text_[kTMap-kFirstText],"Map 2"));
    app->map_=1;app->fillTexts(100u);assert(!strcmp(app->text_[kTMap-kFirstText],"Street"));
    // A name is the owner's word, never looked up in the language: "Street" stays although the language has it.
    {static lang_pair pairs[]={{"Street","Strasse"}};lang_pair* was=lang_pairs_;const unsigned n=lang_count_;
     tr("x");lang_pairs_=pairs;lang_count_=1;
     app->dashValues();   // Map 1 is the lit one here

     assert(!strcmp(app->dash_.text_[DashCtl::index(kTNameOn0)],"Street") && !strcmp(app->dash_.text_[DashCtl::index(kTMap)],"Street"));
     lang_pairs_=was;lang_count_=n;}
    app->map_=2;
    {char t[64];read_file("build/test-bm3-data/BM3-last",t,sizeof t);assert(!strcmp(t,"R4C9H5V02 2 0\n"));}

    // 20 presses of Map 3 in one tick: one worker. Presses while it runs: ignored ("Busy"); leaving never kills it.
    hold=true;
    press(app,kMap0+2u,20);tick(app);
    assert(job_running && !strcmp(last_args,"--map 3 "));
    const unsigned jobs=n_jobs;
    press(app,kMap0,3);press(app,kBurble0+1u);press(app,kSoundOn);tick(app);tick(app);
    assert(n_jobs==jobs);
    assert(!strncmp(app->bar_,"Busy",4));
    leave_page(app,100u);tick(app);
    assert(kills_of_job==0);
    end_job("OK map=3 verified\n");tick(app);
    assert(app->map_==3);

    // NOMARKER: every control tile greyed (Read again and Tune question stay).
    replies("NOMARKER\n");
    open_page(app,100u);press(app,kRead);tick(app);
    assert(app->marker_==kNoMarker);
    for(unsigned k=0;k<=12u;++k)assert(grey(app,k));
    assert(!grey(app,13u));
    const unsigned noMarkerJobs=n_jobs;
    press(app,kFlap0+1u);press(app,kMap0);tick(app);
    assert(n_jobs==noMarkerJobs);
    // UNSUPPORTED: maps and burbles greyed, flap and sound live.
    replies("UNSUPPORTED rom=?\n");
    press(app,kRead);tick(app);
    assert(app->marker_==kMarkerOnly);
    for(unsigned k=0;k<8u;++k)assert(grey(app,k));
    for(unsigned k=8;k<13u;++k)assert(!grey(app,k));
    const unsigned unsupportedJobs=n_jobs;
    press(app,kMap0+1u);press(app,kBurble0+2u);tick(app);
    assert(n_jobs==unsupportedJobs);

    // The flap: Open is sent again every second while the page is shown; leaving sends Auto once.
    replies("OK rom=R4C9H5V02 map=3 burbles=0\n");
    press(app,kRead);tick(app);
    all_args[0]=0;
    press(app,kFlap0+1u);tick(app);
    assert(app->forcedFlap_==1);
    for(unsigned i=0;i<10;++i)tick(app,250);    // 2.5 s
    assert(count(all_args,"--flap 1 ")>=3u && count(all_args,"--flap 1 ")<=4u);
    // Full review S6: only the first send identifies the car; the repeats skip it.
    assert(count(all_args,"--flap 1 |")==1u && count(all_args,"--flap 1 --repeat ")>=2u);
    leave_page(app,100u);tick(app);tick(app,2000);
    assert(count(all_args,"--flap 0 ")==1u);
    const unsigned afterLeave=count(all_args,"--flap 1 ");
    tick(app,3000);
    assert(count(all_args,"--flap 1 ")==afterLeave && count(all_args,"--flap 0 ")==1u);
    // Full review S5: putting the flap back to Auto is retried when the worker fails, at most 5 times.
    open_page(app,100u);settle(app);
    press(app,kFlap0+1u);tick(app);assert(app->forcedFlap_==1);
    strcpy(reply_for[3],"ERROR no reply\n");
    all_args[0]=0;leave_page(app,100u);
    for(unsigned i=0;i<20;++i)tick(app,600);
    assert(count(all_args,"--flap 0 ")==5u);
    // ...and stops at the first OK.
    strcpy(reply_for[3],"OK flap=1 sent\n");
    open_page(app,100u);settle(app);
    press(app,kFlap0+1u);tick(app);assert(app->forcedFlap_==1);
    strcpy(reply_for[3],"ERROR no reply\n");
    all_args[0]=0;leave_page(app,100u);tick(app,600);tick(app,600);
    strcpy(reply_for[3],"OK flap=0 sent\n");
    for(unsigned i=0;i<20;++i)tick(app,600);
    assert(count(all_args,"--flap 0 ")==2u);
    strcpy(reply_for[3],"OK flap=1 sent\n");
    // MCodes holding the flap: BM3 sends nothing for the flap.
    put_file("build/test-bm3-data/MCodes-flap-mode","1\n");
    open_page(app,100u);settle(app);
    all_args[0]=0;
    press(app,kFlap0+2u);tick(app);
    assert(!strstr(all_args,"--flap"));
    assert(!strncmp(app->bar_,"The codes app is holding the flap",33));
    unlink("build/test-bm3-data/MCodes-flap-mode");

    // A parked car is left alone (issue 99): with the page left open the forced flap goes back to Auto 10 minutes after
    // the engine (iDrive's engine speed) and the last press, and is not sent again.
    open_page(app,100u);settle(app);
    press(app,kFlap0+1u);tick(app);assert(app->forcedFlap_==1);
    for(unsigned i=0;i<70;++i){app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}");tick(app,10000);}
    assert(app->forcedFlap_==1);
    app->cds("engine.RPMSpeed","{\"RPMSpeed\":0}");
    strcpy(reply_for[3],"OK flap=0 sent\n");
    for(unsigned i=0;i<62;++i)tick(app,10000);
    assert(app->forcedFlap_==0 && !app->releaseWanted_ && app->flap_==0);
    strcpy(reply_for[3],"OK flap=1 sent\n");
    all_args[0]=0;for(unsigned i=0;i<10;++i)tick(app,10000);
    assert(!strstr(all_args,"--flap"));
    leave_page(app,100u);tick(app);
    puts("BM3: a forced flap goes back to Auto 10 minutes after the engine stops.");

    // Review 1: a listed ROM whose map read failed ("map=? burbles=?") is still a ROM row: flap and sound live.
    open_page(app,100u);settle(app);
    replies("NOMARKER\n");press(app,kRead);tick(app);assert(app->marker_==kNoMarker);
    replies("OK rom=R4C9H5V02 map=? burbles=?\n");
    press(app,kRead);tick(app);
    assert(app->marker_==kRow && !grey(app,8u) && !grey(app,11u));
    replies("OK rom=R4C9H5V02 map=3 burbles=0\n");
    // Review 2: Open pushed, the page left before the worker finished: Auto is sent once and nothing repeats later.
    hold=true;press(app,kFlap0+1u);tick(app);
    assert(job_running && !strcmp(last_args,"--flap 1 "));
    leave_page(app,100u);tick(app);
    all_args[0]=0;
    end_job("OK flap=1 sent\n");tick(app);tick(app,2000);
    assert(app->forcedFlap_==0 && count(all_args,"--flap 0 ")==1u);
    open_page(app,100u);settle(app);tick(app,3000);
    assert(count(all_args,"--flap 1 ")==0u);
    // Review 3: closing the app while a repeat of a forced flap runs still sends Auto.
    strcpy(reply_for[3],"OK flap=2 sent\n");
    press(app,kFlap0+2u);tick(app);tick(app);
    assert(app->forcedFlap_==2);
    hold=true;tick(app,1100);
    assert(job_running && !strcmp(last_args,"--flap 2 --repeat "));
    all_args[0]=0;allow_second=true;
    {BM3* closing=app;assert(closing->onFinalize());}
    assert(count(all_args,"--flap 0 ")==1u);
    allow_second=false;
    end_job("OK flap=2 sent\n");

    // A new instance keeps the answer.
    BM3* again=make();
    assert(again->answer_==1 && again->lastMap_==3);

    // Button bash: 200 random presses, knob moves and page changes; launch() asserts one worker at a time.
    {
        static const unsigned ids[]={20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35};
        unsigned seed=777u;
        for(unsigned i=0;i<200u;++i){
            seed=seed*1103515245u+12345u;
            const unsigned r=(seed>>8)%100u;
            if(r<10u)open_page(again,100u+(seed>>16)%2u);
            else if(r<15u)leave_page(again,100u+(seed>>16)%2u);
            else if(r<30u)again->event(0,kFsSelect0+(seed>>16)%kFsPlaces,true);
            else{if((seed>>12)%7u==0u && !job_running)hold=true;press(again,ids[(seed>>16)%16u]);}
            if((seed>>20)%3u==0u)tick(again);
            if(job_running && (seed>>24)%4u==0u)end_job("OK flap=0 sent\n");
        }
        if(job_running)end_job("OK flap=0 sent\n");
        hold=false;
        tick(again,3000);
    }
    // Closing the app while a change runs: the change is not killed (a ROM read may be).
    open_page(again,100u);settle(again);
    open_page(again,101u);press(again,kYes);tick(again);leave_page(again,101u);open_page(again,100u);settle(again);
    again->marker_=kRow;
    hold=true;press(again,kMap0+3u);tick(again);
    assert(job_running && !strcmp(last_args,"--map 4 "));
    const unsigned killsBefore=kills_of_job;
    assert(again->onFinalize());
    assert(kills_of_job==killsBefore);
    end_job("OK map=4 verified\n");
    assert(hmi_test_write_count==0);   // BM3 never writes a model or a property to iDrive
    printf("bm3 page: ok (%u workers, %u ROM reads)\n",n_jobs,n_identify);
    return 0;
}
