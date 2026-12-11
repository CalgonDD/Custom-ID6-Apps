// M Memory's plugin (src/mmemory.cpp) on the host: the real class with a stand-in worker on a real pipe. Checks Record
// starts one `--record 300` worker, Record again means Stop (SIGTERM), leaving the page does not stop it, the time
// left, the function and M1/M2 lines from the worker's lines, the M none / no MOST / DONE statuses, the plugin's
// destroy stopping a running recording, and that nothing is ever written to iDrive.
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
    uint64_t now=hmi_test_now+(clock==CLOCK_REALTIME ? 1700000000000ull : 0ull);
    out->tv_sec=now/1000;out->tv_nsec=(now%1000)*1000000;return 0;
}
extern "C" int hmi_test_open(const char*,int,...){errno=ENOENT;return -1;}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}

// ---- the stand-in worker: holds its end of the pipe until the test ends it ----
static const pid_t kWorkerPid=7300;
static bool running=false;
static int held=-1;
static unsigned n_starts=0,n_terms=0;
static char last_args[256];
static int test_kill(pid_t pid,int sig){if(pid==kWorkerPid&&running&&sig==SIGTERM)++n_terms;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static void say(const char* text){assert(held>=0);size_t n=strlen(text);while(n){ssize_t w=write(held,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static void finish(const char* text){say(text);close(held);held=-1;running=false;}
static inline pid_t launch(const char* const* args,int output,bool=false){
    assert(!running&&held<0);   // never two recordings
    last_args[0]=0;
    for(unsigned i=0;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    held=dup(output);running=true;++n_starts;
    return kWorkerPid;
}
static inline void reap_worker(pid_t& child){if(child==kWorkerPid&&!running)child=-1;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MMEM_DASH_PROGRAM "build/no-such-program"
#define MMEM_DASH_PACK "plugin/MMemory_screen.pak"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mmemory.cpp"
#undef class

static void open_page(MMemory* app){app->event(100u,11,true);app->event(100u,1,true);app->advance(hmi_test_now+300);}
static void leave_page(MMemory* app){app->event(100u,1,false);app->event(100u,11,false);app->advance(hmi_test_now+300);}
static void press(MMemory* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(MMemory* app,unsigned ms=300){app->advance(hmi_test_now+ms);}
static const char* text(MMemory* app,unsigned model){app->fillTexts();return app->text_[model-kFirstText];}
static MMemory* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MMemory* app=static_cast<MMemory*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

int main(){
    signal(SIGPIPE,SIG_IGN);
    MMemory* app=make();
    open_page(app);
    assert(n_starts==0);   // nothing runs until Record
    assert(!strcmp(text(app,kTButton),"Record"));
    assert(!strcmp(text(app,kTFn0),"C72 M_DriveTwo: no answer"));
    assert(!strcmp(text(app,kTM1),"M1: --"));

    // Record: one worker, --record 300, 5:00 left; 50 presses in one tick are one press.
    press(app,kRecord,50);tick(app);
    assert(n_starts==1&&!strcmp(last_args,"/var/opt/hmi/data/ID5/Plugins/MMemory/mmemory-qnx --record 300 "));
    assert(!strcmp(text(app,kTStatus),"Recording: 5:00 left"));
    assert(!strcmp(text(app,kTButton),"Stop"));

    // Values from the worker's lines (sent in two pieces, the second line split).
    say("M up\nA C72 0000030102030201010002\nA CF");tick(app);
    say("3 02020103020301000203FFFF\nL 299\n");tick(app);
    assert(!strcmp(text(app,kTFn0),"C72 M_DriveTwo: 00 00 03 01 02 03 02 01 01 00 02"));
    assert(!strcmp(text(app,kTFn0+1u),"CF3 M_DriveTwo2: 02 02 01 03 02 03 01 00 02 03 FF FF"));
    assert(!strcmp(text(app,kTFn0+2u),"C73 VehicleDynamic: no answer"));
    assert(!strcmp(text(app,kTM1),"M1: engine 3, chassis 2, steering 1"));
    assert(!strcmp(text(app,kTM2),"M2: engine 3, chassis 2, steering 3"));

    // Leaving the page keeps recording; back after 61.5 s shows the time left.
    leave_page(app);tick(app,2000);
    assert(running&&n_terms==0);
    hmi_test_now+=58000;
    open_page(app);
    assert(n_starts==1);
    assert(!strcmp(text(app,kTStatus),"Recording: 3:59 left"));

    // Record again = Stop: SIGTERM, no second worker; then DONE.
    press(app,kRecord);tick(app);
    assert(n_terms==1&&n_starts==1);
    assert(!strcmp(text(app,kTStatus),"Stopping..."));
    finish("DONE\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Recording saved. Use Pull diagnostics to send it."));
    assert(!strcmp(text(app,kTButton),"Record"));

    // A car without M Drive values; MOST not available.
    press(app,kRecord);tick(app);
    assert(n_starts==2);
    assert(!strcmp(text(app,kTFn0),"C72 M_DriveTwo: no answer"));   // a new recording starts clean
    finish("M none\nDONE\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"This car does not report M Drive values"));
    press(app,kRecord);tick(app);
    finish("E MOST not available\nDONE\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"MOST not available"));

    // A worker that dies without DONE.
    press(app,kRecord);tick(app);
    finish("M up\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Recording ended early. Use Pull diagnostics to send what was saved."));

    // Destroy while recording: SIGTERM.
    press(app,kRecord);tick(app);
    assert(running);
    const unsigned terms=n_terms;
    app->onFinalize();
    assert(n_terms==terms+1u);

    assert(hmi_test_write_count==0);   // nothing written to iDrive
    puts("mmemory page: ok");
    return 0;
}
