// MGFlasher's plugin (src/mgflasher.cpp) on the host: the real class with a stand-in worker. Checks No / Off write
// "disabled" and never start a worker; Yes then a generation writes the profile and reads the settings once the page
// has settled; Gen 1 greys the radiator flap; the antilag and ethanol steppers (only Set sends); one worker at a time;
// a change is never killed; a 200-press bash; nothing ever written to iDrive.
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
static const char* status_reply=
    "V map 2\nV burbles 0\nV cooling 0\nV antilag 5000\nV exhaust 0\nV valet 0\nV ethanol-enable 0\n"
    "V ethanol-value 16000\nV radiator 0\nV ethanol-content 32\nOK\n";
static unsigned n_jobs=0,n_status=0,kills_of_job=0;
static char last_args[256], all_args[8192];
static bool hold=false;
static int held=-1;
static const pid_t kJob=7100, kQuick=7001;
static bool job_running=false;
static int test_kill(pid_t pid,int){if(pid==kJob)++kills_of_job;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"169.254.1.2");return true;}
static void say(int fd,const char* text){size_t n=strlen(text);while(n){ssize_t w=write(fd,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static char reply[128];
static inline pid_t launch(const char* const* args,int output,bool=false){
    assert(!job_running && held<0);                       // never two workers at once
    assert(!strcmp(args[1],"--host") && !strcmp(args[3],"--profile"));
    last_args[0]=0;
    for(unsigned i=5;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    if(strlen(all_args)+strlen(last_args)+2<sizeof all_args){strcat(all_args,last_args);strcat(all_args,"|");}
    ++n_jobs;
    if(!strcmp(args[5],"--status")){++n_status;say(output,status_reply);return kQuick;}
    if(hold){hold=false;held=dup(output);job_running=true;return kJob;}
    snprintf(reply,sizeof reply,"OK %s=%s verified\n",args[5]+2,args[6]);
    say(output,reply);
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
#define MGF_DASH_PROGRAM "build/no-such-program"
#define MGF_DASH_PACK "plugin/MGFlasher_screen.pak"
#define MGF_DATA_DIR "build/test-mgf-data"
#define MGF_NAMES_FILE "build/test-mgf-data/MGFlasher-map-names"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mgflasher.cpp"
#undef class

static const char kProfile[]="build/test-mgf-data/MGFlasher-profile";
static void open_page(MGFlasher* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+300);}
static void leave_page(MGFlasher* app,unsigned page){app->event(page,1,false);app->event(page,11,false);}
static void press(MGFlasher* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(MGFlasher* app,unsigned ms=600){app->advance(hmi_test_now+ms);}
static void settle(MGFlasher* app){tick(app,1700);tick(app);}
static void profile(char* out,size_t room){out[0]=0;FILE* f=fopen(kProfile,"r");if(f){if(!fgets(out,static_cast<int>(room),f))out[0]=0;fclose(f);}}
static MGFlasher* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MGFlasher* app=static_cast<MGFlasher*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}
static bool grey(MGFlasher* app,unsigned k){return app->tilePicture(k)==kFsGreyImage0+k;}
static void put_file(const char* path,const char* text){FILE* f=fopen(path,"wb");assert(f);fputs(text,f);fclose(f);}
static const char* text(MGFlasher* app,unsigned model){return app->text_[model-kFirstText];}
// A map button's name is in the letters of the picture it shows (plain, lit or grey); the other two are empty.
static bool named(MGFlasher* app,unsigned slot,unsigned model0,const char* name){
    app->fillTexts(100u);
    static const unsigned all[3]={kTName0,kTNameOn0,kTNameGrey0};
    for(unsigned i=0;i<3u;++i)if(strcmp(text(app,all[i]+slot),all[i]==model0 ? name : ""))return false;
    return true;
}
static void read_again(MGFlasher* app){open_page(app,101u);leave_page(app,101u);open_page(app,100u);settle(app);}
static bool lit(MGFlasher* app,unsigned k){return app->tilePicture(k)==kFsOnImage0+k;}
static void main_page(MGFlasher* app){leave_page(app,103u);leave_page(app,102u);open_page(app,100u);settle(app);}

int main(){
    signal(SIGPIPE,SIG_IGN);
    mkdir("build/test-mgf-data",0755);
    unlink(kProfile);unlink("build/test-mgf-data/MGFlasher-last");unlink(MGF_NAMES_FILE);
    MGFlasher* app=make();
    assert(!app->dash_.available());
    // The map buttons' names are live text (2026-12-27): without a names file "Slot 0".."Slot 4", five buttons.
    assert(named(app,0u,kTNameGrey0,"Slot 0") && named(app,4u,kTNameGrey0,"Slot 4"));

    // Not answered: nothing runs, every control tile greyed, Generation... greyed.
    open_page(app,100u);settle(app);
    press(app,kMap0+1u);tick(app);press(app,kCoolOn);tick(app,2000);
    assert(n_jobs==0);
    for(unsigned k=0;k<21u;++k)assert(grey(app,k));
    assert(!grey(app,21u));
    open_page(app,102u);
    assert(grey(app,35u));
    // Gen 1 pushed without Yes: nothing written.
    open_page(app,103u);press(app,kGen1);tick(app);
    {char t[32];profile(t,sizeof t);assert(!t[0]);}
    // No: "disabled", still nothing.
    open_page(app,102u);press(app,kNo);tick(app);
    {char t[32];profile(t,sizeof t);assert(!strcmp(t,"disabled\n"));}
    main_page(app);press(app,kMap0);tick(app);
    assert(n_jobs==0);
    // Yes then Off: "disabled", nothing.
    open_page(app,102u);press(app,kYes);tick(app);assert(!grey(app,35u));
    open_page(app,103u);press(app,kGenOff);tick(app);
    {char t[32];profile(t,sizeof t);assert(!strcmp(t,"disabled\n"));}
    main_page(app);press(app,kExhaust0+2u);tick(app);
    assert(n_jobs==0);

    // Yes then Gen 1: profile written; the settings are read once page 100 has settled; the radiator flap is greyed.
    open_page(app,102u);press(app,kYes);tick(app);
    open_page(app,103u);press(app,kGen1);tick(app);
    {char t[32];profile(t,sizeof t);assert(!strcmp(t,"MGF73 GEN1\n"));}
    leave_page(app,103u);leave_page(app,102u);
    open_page(app,100u);tick(app,300);
    assert(n_status==0);
    settle(app);
    assert(n_status==1);
    assert(lit(app,2u) && lit(app,5u) && lit(app,11u) && lit(app,15u) && lit(app,17u));
    assert(named(app,2u,kTNameOn0,"Slot 2") && named(app,1u,kTName0,"Slot 1") && named(app,4u,kTName0,"Slot 4"));
    assert(app->shown_==5u && !strcmp(text(app,kTNote0),"Slot 2"));
    assert(grey(app,20u) && grey(app,30u) && grey(app,31u) && grey(app,32u));
    // A new instance keeps Gen 1 (nothing to answer again).
    {MGFlasher* again=make();assert(again->gen_==0);}

    // Gen 2: radiator live.
    open_page(app,102u);press(app,kYes);tick(app);open_page(app,103u);press(app,kGen2);tick(app);
    {char t[32];profile(t,sizeof t);assert(!strcmp(t,"MGF73 GEN2\n"));}
    main_page(app);
    assert(!grey(app,20u) && !grey(app,30u));

    // Map Slot 3: one write, verified, lit.
    all_args[0]=0;
    press(app,kMap0+3u);tick(app);
    assert(!strcmp(last_args,"--map 3 "));
    tick(app);
    assert(lit(app,3u) && !lit(app,2u));

    // Antilag: read 5000 raw = 2500 rpm; - steps 500 down to 1500 and stops; + up to 6000 and stops; only Set sends.
    open_page(app,101u);
    assert(app->pendingAl_==2500);
    const unsigned beforeAl=n_jobs;
    press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);
    assert(app->pendingAl_==1500);
    for(unsigned i=0;i<12;++i){press(app,kAlPlus);tick(app);}
    assert(app->pendingAl_==6000);
    assert(n_jobs==beforeAl);
    press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);
    press(app,kAlMinus);tick(app);press(app,kAlMinus);tick(app);
    assert(app->pendingAl_==3000);
    press(app,kAlSet);tick(app);
    assert(!strcmp(last_args,"--antilag 30 ") && n_jobs==beforeAl+1u);
    // Ethanol: read 16000 raw = 80 %; steps of 5 clamp 0..100; Set sends.
    assert(app->pendingEt_==80);
    for(unsigned i=0;i<30;++i){press(app,kEtPlus);tick(app);}
    assert(app->pendingEt_==100);
    press(app,kEtMinus);tick(app);press(app,kEtMinus);tick(app);press(app,kEtMinus);tick(app);
    assert(app->pendingEt_==85);
    press(app,kEtSet);tick(app);
    assert(!strcmp(last_args,"--ethanol-value 85 "));
    for(unsigned i=0;i<30;++i){press(app,kEtMinus);tick(app);}
    assert(app->pendingEt_==0);
    press(app,kEtOn);tick(app);
    assert(!strcmp(last_args,"--ethanol-enable 1 "));
    press(app,kRad0+2u);tick(app);
    assert(!strcmp(last_args,"--radiator 2 "));

    // 20 presses in one tick: one worker. Presses while it runs: ignored. Leaving never kills it.
    open_page(app,100u);
    hold=true;
    const unsigned jobs=n_jobs;
    press(app,kCoolOn,20);tick(app);
    assert(job_running && !strcmp(last_args,"--cooling 1 ") && n_jobs==jobs+1u);
    press(app,kValetOn,3);press(app,kBurble0+2u);tick(app);tick(app);
    assert(n_jobs==jobs+1u && !strncmp(app->bar_,"Busy",4));
    leave_page(app,100u);tick(app);
    assert(kills_of_job==0);
    end_job("REFUSED MG Flasher refused the setting (NRC 69)\n");tick(app);
    assert(!strcmp(app->bar_,"MG Flasher refused the setting (NRC 69)"));
    // Review 4: NRC 69 may still have changed the value (upstream reads it back): the settings are read again.
    {
        open_page(app,100u);settle(app);
        const unsigned before=n_status;
        hold=true;press(app,kValetOff);tick(app);
        assert(job_running);
        end_job("REFUSED MG Flasher refused the setting (NRC 69)\n");tick(app);tick(app);tick(app);
        assert(n_status==before+1u);
    }
    // Closing the app while a change runs: not killed.
    open_page(app,100u);settle(app);
    hold=true;press(app,kValetOn);tick(app);
    assert(job_running);
    const unsigned killsBefore=kills_of_job;
    assert(app->onFinalize());
    assert(kills_of_job==killsBefore);
    end_job("OK valet=1 verified\n");

    // The user's map names and how many map buttons are shown (2026-12-27; the installer writes the file and takes
    // the hidden buttons out of the page). Read once, on the first tick.
    {
        put_file(MGF_NAMES_FILE,"Street\n\nRace\n\n\nshown=3\n");
        MGFlasher* n=make();
        assert(!n->namesRead_ && n->shown_==5u);            // not in onInit: from the tick
        open_page(n,100u);settle(n);                        // reads the settings: map 2
        assert(n->namesRead_ && n->shown_==3u);
        assert(n->tilePicture(3u)==kFsBlank && n->tilePicture(4u)==kFsBlank && lit(n,2u) && !lit(n,0u));
        assert(named(n,0u,kTName0,"Street") && named(n,1u,kTName0,"Slot 1") && named(n,2u,kTNameOn0,"Race"));
        assert(named(n,3u,0u,"") && named(n,4u,0u,""));     // a hidden button has no name in any letters
        assert(!strcmp(text(n,kTNote0),"Race"));
        // a press on a hidden map can't come (its button is not in the page); if it does, it is ignored
        unsigned jobs=n_jobs;
        press(n,kMap0+3u);tick(n);press(n,kMap0+4u);tick(n);
        assert(n_jobs==jobs);
        press(n,kMap0+1u);tick(n);
        assert(n_jobs==jobs+1u && !strcmp(last_args,"--map 1 "));
        tick(n);
        assert(lit(n,1u) && named(n,1u,kTNameOn0,"Slot 1") && named(n,2u,kTName0,"Race"));
        // the knob's ring is always on a button that is there
        n->event(0,kFsSelect0+3u,true);assert(n->ringPlace()==2u);
        n->event(0,kFsSelect0+4u,true);assert(n->ringPlace()==2u);
        n->event(0,kFsSelect0+5u,true);assert(n->ringPlace()==5u);
        n->event(0,kFsSelect0+1u,true);assert(n->ringPlace()==1u);
        // the car runs a map whose button is hidden: no button lit, the note still says which
        status_reply="V map 4\nV burbles 0\nV cooling 0\nV antilag 5000\nV exhaust 0\nV valet 0\nV ethanol-enable 0\n"
                     "V ethanol-value 16000\nV radiator 0\nV ethanol-content 32\nOK\n";
        read_again(n);
        for(unsigned k=0;k<3u;++k)assert(n->tilePicture(k)==kFsTileImage0+k);
        assert(n->tilePicture(4u)==kFsBlank && named(n,4u,0u,"") && !strcmp(text(n,kTNote0),"Slot 4"));
        status_reply="V map 0\nV burbles 0\nV cooling 0\nV antilag 5000\nV exhaust 0\nV valet 0\nV ethanol-enable 0\n"
                     "V ethanol-value 16000\nV radiator 0\nV ethanol-content 32\nOK\n";
        read_again(n);
        assert(lit(n,0u) && named(n,0u,kTNameOn0,"Street") && !strcmp(text(n,kTNote0),"Street"));
        // read once: a file changed later changes nothing
        put_file(MGF_NAMES_FILE,"Other\n\n\n\n\nshown=1\n");
        tick(n);read_again(n);
        assert(n->shown_==3u && named(n,0u,kTNameOn0,"Street"));
        assert(n->onFinalize());
        // any fault: five buttons, the usual names
        static const char* const damaged[]={"Street\n\n\n\n\nshown=9\n","Street\n\n\n\n\nshown=3x\n",
            "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW"
            "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW"
            "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW\nRace\n"};
        for(unsigned i=0;i<3u;++i){
            put_file(MGF_NAMES_FILE,damaged[i]);
            MGFlasher* d=make();
            open_page(d,100u);settle(d);
            assert(d->namesRead_ && d->shown_==5u && named(d,0u,kTNameOn0,"Slot 0") && named(d,4u,kTName0,"Slot 4"));
            assert(d->tilePicture(4u)==kFsTileImage0+4u);
            d->event(0,kFsSelect0+4u,true);assert(d->ringPlace()==4u);
            assert(d->onFinalize());
        }
        put_file(MGF_NAMES_FILE,"Street\n\nRace\n\n\nshown=3\n");   // the bash below runs with three shown
        all_args[0]=0;
    }

    // Button bash.
    {
        MGFlasher* b=make();
        static const unsigned ids[]={20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,40,41,42,43,44,45,46,47,48,49,50,60,61,62,63,64};
        unsigned seed=4242u;
        for(unsigned i=0;i<200u;++i){
            seed=seed*1103515245u+12345u;
            const unsigned r=(seed>>8)%100u;
            if(r<10u)open_page(b,100u+(seed>>16)%4u);
            else if(r<15u)leave_page(b,100u+(seed>>16)%4u);
            else if(r<30u)b->event(0,kFsSelect0+(seed>>16)%kFsPlaces,true);
            else{if((seed>>12)%7u==0u && !job_running)hold=true;press(b,ids[(seed>>16)%(sizeof ids/sizeof ids[0])]);}
            if((seed>>20)%3u==0u)tick(b);
            if(job_running && (seed>>24)%4u==0u)end_job("WARN map 1 accepted but not confirmed. Read again to check.\n");
        }
        if(job_running)end_job("ERROR no reply\n");
        hold=false;
        tick(b,3000);
        assert(b->shown_==3u && strstr(all_args,"--map ") && !strstr(all_args,"--map 3") && !strstr(all_args,"--map 4"));
        assert(b->onFinalize());
        unlink(MGF_NAMES_FILE);
    }
    assert(hmi_test_write_count==0);   // MGFlasher never writes a model or a property to iDrive
    printf("mgf page: ok (%u workers, %u reads)\n",n_jobs,n_status);
    return 0;
}
