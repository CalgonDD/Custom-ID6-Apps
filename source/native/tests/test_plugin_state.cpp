// Compile the actual plugin class against a deterministic host dispatcher.
// Network workers, preference-file access and diagnostic tracing are stubbed;
// the proprietary BMW scheduler, ABI and IPC are NOT simulated.
#include "bmw_list.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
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
// No libstdc++ dependency: the host double needs no STL or exception runtime.
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){host[0]=0;return false;}
static inline pid_t launch(const char* const*,int,bool=false){errno=ENOENT;return -1;}
static inline void reap_worker(pid_t& child){child=-1;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
// Same hook as the real debug_trace.h: every write is timed by the freeze rescue in HMI_RESCUE builds.
#ifdef HMI_RESCUE
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
#else
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){app->updateModel(id,value);}
#endif
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}

#if TEST_APP==1
#include "../src/mboost.cpp"
#elif TEST_APP==2
#include "../src/mshift.cpp"
#elif TEST_APP==3
#include "../src/mhdlive.cpp"
#elif TEST_APP==4
#include "../src/mcodes.cpp"
#elif TEST_APP==6
#include "../src/mstrobe.cpp"
#else
#error Select TEST_APP 1..4 or 6
#endif

static bmw::PluginApp* make_app(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());return app;
}
static void no_write_before(unsigned begin,uint64_t earliest){
    for(unsigned i=begin;i<hmi_test_write_count;++i)assert(hmi_test_writes[i].at>=earliest);
}
static void budget_since(unsigned begin,unsigned budget){
    unsigned at_time=0;uint64_t last=0;
    for(unsigned i=begin;i<hmi_test_write_count;++i){
        if(hmi_test_writes[i].at!=last){at_time=0;last=hmi_test_writes[i].at;}
        assert(++at_time<=budget);
    }
}
int main(){
    bmw::PluginApp* app=make_app();
    const uint64_t opened=hmi_test_now;
    app->event(TEST_PAGE,11,true);app->event(TEST_PAGE,1,true);
    app->advance(opened+100);app->event(0,TEST_BUTTON,false);
    app->advance(opened+1499);
    assert(hmi_test_write_count==0); // the historical early-click regression
    app->advance(opened+2000);assert(hmi_test_write_count>0);
    no_write_before(0,opened+1500);budget_since(0,TEST_BUDGET);

    // OPTION focus loss suppresses even a button-induced dirty model.
    unsigned before=hmi_test_write_count;
    app->event(TEST_PAGE,1,false);app->advance(opened+2100);
    app->event(0,TEST_BUTTON,false);app->advance(opened+4000);
    assert(hmi_test_write_count==before);
    app->event(TEST_PAGE,1,true);app->advance(opened+4100);
    app->event(0,TEST_BUTTON,false);app->advance(opened+5499);
    assert(hmi_test_write_count==before);
    app->advance(opened+6000);no_write_before(before,opened+5500);

    // Hiding invalidates screen writes, including pending settings labels.
    before=hmi_test_write_count;
    app->event(TEST_PAGE,11,false);app->event(0,TEST_BUTTON,false);
    app->advance(opened+8000);assert(hmi_test_write_count==before);
    assert(app->onFinalize());app->advance(opened+10000);
    assert(hmi_test_write_count==before);pluginAppInfo.destroy(app);

#if defined(TEST_OVERLAP)
    // Preview/main and settings visibility can overlap: one per-app budget.
    app=make_app();before=hmi_test_write_count;
    app->event(100,11,true);app->event(100,1,true);
    app->event(TEST_PAGE,11,true);app->event(TEST_PAGE,1,true);
    app->event(0,TEST_BUTTON,false);app->advance(hmi_test_now+2500);
    assert(hmi_test_write_count>before);budget_since(before,TEST_BUDGET);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
#endif
#if TEST_APP==4
    // BACK from a page opened over this one: iDrive kept this one "shown", so it only gives it the focus again.
    app=make_app();
    app->event(TEST_PAGE,11,true);app->event(TEST_PAGE,1,true);app->advance(hmi_test_now+3000);
    app->event(TEST_PAGE,1,false);app->event(102,11,true);app->event(102,1,true);app->advance(hmi_test_now+3000);
    app->event(102,1,false);app->event(102,11,false);app->event(TEST_PAGE,1,true);
    before=hmi_test_write_count;
    app->event(0,TEST_BUTTON,false);app->advance(hmi_test_now+3000);
    assert(hmi_test_write_count>before);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
#endif
#if TEST_APP==3
    // Knob test (2026-11-26): every tile button's selectAction (action + 400) has a handler that only traces -
    // turning the knob across all nine tiles, even mid-settle, never writes to the screen and starts nothing.
    app=make_app();
    app->event(100,11,true);app->event(100,1,true);app->advance(hmi_test_now+3000);
    before=hmi_test_write_count;
    static const unsigned selects[]={431,432,433,421,422,423,424,434,435};
    for(unsigned r=0;r<3;++r)for(unsigned i=0;i<sizeof selects/sizeof selects[0];++i){
        app->event(0,selects[i],false);app->advance(hmi_test_now+40);
    }
    app->advance(hmi_test_now+3000);assert(hmi_test_write_count==before);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
#endif
    printf("%s: real handlers/timers passed early-click, focus, hide and budget checks.\n",pluginAppInfo.name);
    return 0;
}
