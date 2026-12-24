// Worker relaunch back-off in the real MBoost (TEST_APP=1) and MShift (TEST_APP=2) plugin classes.
// Fake worker "processes" die a set time after launch (as one does when diag_link reports the OBD
// link lost and exits); the test counts how often the plugin launches a new one. Same host doubles
// as test_plugin_state.cpp; the BMW scheduler and real processes are NOT involved.
#include "bmw_list.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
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

// Fake workers: pid N was launched at launched_at[N] and dies worker_life ms later.
static const unsigned kMaxLaunches=400;
static uint64_t launched_at[kMaxLaunches+1];
static uint64_t worker_life=3000;
static unsigned launches=0;
static uint64_t launch_times[kMaxLaunches];
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){snprintf(host,sizeof host,"169.254.21.3");return true;}
static inline pid_t launch(const char* const*,int,bool=false){
    assert(launches<kMaxLaunches);
    launch_times[launches]=hmi_test_now;
    launched_at[++launches]=hmi_test_now;
    return static_cast<pid_t>(launches);
}
static inline void reap_worker(pid_t& child){
    if(child>0 && hmi_test_now>=launched_at[child]+worker_life) child=-1;
}
// Never signal a real process with a fake pid: a kill() just ends that fake worker now.
static int hmi_test_kill(pid_t pid,int){ if(pid>0 && pid<=static_cast<pid_t>(launches)) launched_at[pid]=0; return 0; }
#define kill hmi_test_kill
#define DEBUG_TRACE_H
static unsigned rpm_subscribes=0;   // the lazy engine.RPMSpeed subscription (src/cds_subscribe.h traces each one)
static inline void trace_event(const char*,const char* event){if(strstr(event,"cds_subscribe engine.RPMSpeed"))++rpm_subscribes;}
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
static const uint64_t kBase=2000;
#elif TEST_APP==2
#include "../src/mshift.cpp"
static const uint64_t kBase=1000;
#else
#error Select TEST_APP 1 (MBoost) or 2 (MShift)
#endif
#undef kill

static unsigned launches_between(uint64_t from,uint64_t to){
    unsigned n=0;
    for(unsigned i=0;i<launches;++i) if(launch_times[i]>=from && launch_times[i]<to) ++n;
    return n;
}

int main(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());

    // Every worker dies 3 s after launch, for two minutes.
    worker_life=3000;
    uint64_t start=hmi_test_now;
    app->event(100,11,true);app->event(100,1,true);
    app->advance(start+120000);
    const unsigned dying=launches_between(start,start+120000);
    // Without back-off: one launch per ~max(3 s life, base pause) - about 30-40 in two minutes.
    // With it the pause grows to 30 s: a handful.
    printf("%s: %u launches in 120 s with every worker dying after 3 s (base pause %llu ms)\n",
           pluginAppInfo.name,dying,static_cast<unsigned long long>(kBase));
    assert(dying>=4 && dying<=9);
    // ...and the gaps really reach the 30 s cap.
    assert(launch_times[launches-1]-launch_times[launches-2]>=3000+kWorkerBackoffMaxMs);

    // Reopening the page starts at once and forgets the earlier failures.
    app->event(100,11,false);app->advance(hmi_test_now+500);
    const unsigned before=launches;const uint64_t reopened=hmi_test_now;
    app->event(100,11,true);app->event(100,1,true);
    app->advance(reopened+3000);
    assert(launches==before+1);                       // a launch right after the settle delay
    assert(launch_times[launches-1]-reopened<=2000);

    // A worker that ran healthily (20 s) and then died: the next launch comes after the base pause.
    worker_life=20000;
    const uint64_t healthy_start=launch_times[launches-1];
    app->advance(healthy_start+20000+kBase+500);
    assert(launches==before+2);
    assert(launch_times[launches-1]-(healthy_start+20000)<=kBase+300);

    // Hiding the page stops the worker; that is not a failure and launches nothing while hidden.
    const unsigned at_hide=launches;
    app->event(100,11,false);app->advance(hmi_test_now+60000);
    assert(launches==at_hide);

    // Parked (GitHub battery issue): the page left open and the car never answers. The worker is tried for
    // kIdleGraceMs as before, then stopped and not launched again; a button, or the page shown again, starts it again.
    app->event(100,11,true);app->event(100,1,true);
    const uint64_t parked=hmi_test_now;
    assert(rpm_subscribes==0);                        // not at start-up, page open or while polling
    app->advance(parked+kIdleGraceMs+5000);
    assert(launches_between(parked,parked+kIdleGraceMs)>=10);
    unsigned at_park=launches;
    app->advance(hmi_test_now+600000);
    printf("%s: %u launches in the 10 minutes after the grace time\n",pluginAppInfo.name,launches-at_park);
    assert(launches==at_park);
    app->event(0,TEST_APP==1 ? 41 : 81,false);
    app->advance(hmi_test_now+5000);
    assert(launches==at_park+1);
    app->advance(hmi_test_now+kIdleGraceMs+5000);
    at_park=launches;
    app->advance(hmi_test_now+600000);
    assert(launches==at_park);
    app->event(100,11,false);app->event(100,11,true);app->event(100,1,true);
    app->advance(hmi_test_now+5000);
    assert(launches==at_park+1);
    assert(rpm_subscribes==1);                        // once, at the first stop
    printf("%s: parked = no launches after %llu s without answers; a press or the page shown resumes.\n",
           pluginAppInfo.name,static_cast<unsigned long long>(kIdleGraceMs/1000));

    assert(app->onFinalize());pluginAppInfo.destroy(app);
    printf("%s: worker relaunch back-off passed.\n",pluginAppInfo.name);
    return 0;
}
