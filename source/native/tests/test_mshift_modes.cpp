// MShift freeze test builds (src/mshift.cpp MSHIFT_WRITE_MODE / MSHIFT_LEAN_DRAW) in the real plugin
// class. Drive frames arrive over the real loopback UDP socket the plugin binds, stamped with the fake
// clock; the BMW scheduler is the host double in tests/stubs/bmw_list.h. Build once per mode (Makefile).
#include "bmw_list.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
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
static unsigned opens=0;   // file opens (the shift-light target file is the only file MShift writes)
extern "C" int hmi_test_open(const char*,int,...){++opens;errno=ENOENT;return -1;}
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

#include "../src/mshift.cpp"

static inline bool app_shift_on(bmw::PluginApp* app){return static_cast<MShift*>(app)->shiftShown();}
static int sender=-1;
static void send_frame(int rpm,int kph){
    drive_frame f;f.sampled_ms=hmi_test_now;f.rpm=rpm;f.kph=kph;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(DRIVE_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof f);
}
// Live data every 100 ms (like the worker), timers run in between.
static inline void drive(bmw::PluginApp* app,uint64_t until,int rpm,int kph){
    while(hmi_test_now<until){
        send_frame(rpm,kph);
        usleep(200);   // let loopback deliver before the next tick reads
        app->advance(hmi_test_now+100<until ? hmi_test_now+100 : until);
    }
}
static inline unsigned max_per_instant(unsigned begin){
    unsigned best=0,run=0;uint64_t last=~0ull;
    for(unsigned i=begin;i<hmi_test_write_count;++i){
        if(hmi_test_writes[i].at!=last){run=0;last=hmi_test_writes[i].at;}
        if(++run>best)best=run;
    }
    return best;
}
static inline bool wrote(unsigned begin,unsigned model){
    for(unsigned i=begin;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)return true;
    return false;
}

int main(){
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());

    // Open the main page with no live data until halfway through the ramp (the 03:37:51 situation: worker just
    // started): 4 s at the 250 ms tick, 2 s at the default 100 ms tick (1 s ramp).
    const uint64_t opened=hmi_test_now;
    app->event(100,11,true);app->event(100,1,true);
    app->advance(opened+kSettleMs+kRampMs/2);
    const unsigned no_data_writes=hmi_test_write_count;(void)no_data_writes;

#if MSHIFT_WRITE_MODE==1
    drive(app,opened+20000,6800,120);                 // live data, shift light on
    app->event(101,11,true);app->event(101,1,true);   // settings page: its label too
    app->event(0,81,false);app->advance(hmi_test_now+5000);
    assert(hmi_test_write_count==0);
    printf("MShift mode 1: no updateModel at all (page open, live data, settings, button).\n");

#elif MSHIFT_WRITE_MODE==2
    // Fake clock starts 10 s after "boot": nothing until 300 s, data or not.
    drive(app,290000,3000,50);
    assert(hmi_test_write_count==0);
    const unsigned at_quiet_end=hmi_test_write_count;
    drive(app,330000,3000,50);
    assert(hmi_test_write_count>at_quiet_end);
    for(unsigned i=at_quiet_end;i<hmi_test_write_count;++i){
        assert(hmi_test_writes[i].at>=300000);
        if(i>at_quiet_end)assert(hmi_test_writes[i].at-hmi_test_writes[i-1].at>=1000);   // max 1/s
    }
    printf("MShift mode 2: nothing in the first 300 s after boot, then at most one write a second (%u writes).\n",
           hmi_test_write_count-at_quiet_end);

#else   // mode 0
#if MSHIFT_LEAN_DRAW
    // Lean: the layout already shows the no-data picture, so opening the page writes nothing.
    assert(no_data_writes==0);
    // Data arrives during the ramp (settle ends at +kSettleMs, then kRampMs: 5 s at the 250 ms tick, 1 s at the
    // default 100 ms tick): one write per tick.
    const unsigned before=hmi_test_write_count;
    drive(app,opened+kSettleMs+kRampMs-100,3000,50);   // stops just before the ramp ends
    assert(hmi_test_write_count>before);
    assert(max_per_instant(before)==1);
    // After the ramp: normal budget, and everything that differs has been written.
    const unsigned after_ramp=hmi_test_write_count;
    drive(app,opened+kSettleMs+kRampMs+5500,3000,50);
    assert(max_per_instant(after_ramp)<=3);
    assert(wrote(before,54) && !wrote(before,59) && wrote(before,61) && wrote(before,62) && wrote(before,71) && wrote(before,72));   // speed right-aligned; 3000 rpm lights only the tachometer's lower half (model 54)
    assert(!wrote(0,56) && !wrote(0,68) && !wrote(0,57));   // default target, shift flag never changed
    // Back to no data: the dashes come back (they differ from what is on screen now).
    const unsigned stale=hmi_test_write_count;
    app->advance(hmi_test_now+3000);
    assert(wrote(stale,61) && wrote(stale,71));
    // M-View status strip (model 69): "TARGET" while data is live, back to "NO DATA" once it is stale.
    assert(wrote(before,69) && wrote(stale,69));
    // Live speed scale (model 58): lit for 50 km/h (31 mph = 9 of 45 ticks), back to none once data is stale.
    assert(wrote(before,58) && wrote(stale,58));
    // SHIFT flag hysteresis (default target 6500): on at 6500, still on at 6450, off only below 6400.
    unsigned mark=hmi_test_write_count;
    drive(app,hmi_test_now+3000,6500,90);
    assert(wrote(mark,57) && app_shift_on(app));
    assert(wrote(mark,54) && wrote(mark,59));   // 6500 rpm lights both halves of the tachometer
    mark=hmi_test_write_count;
    drive(app,hmi_test_now+3000,6450,90);
    assert(!wrote(mark,57) && app_shift_on(app));
    drive(app,hmi_test_now+3000,6300,90);
    assert(wrote(mark,57) && !app_shift_on(app));
    // A target button saves nothing itself; the tick saves it after the 0.4 s quiet time.
    const unsigned opens_before=opens;
    app->event(0,81,false);
    assert(opens==opens_before);
    app->advance(hmi_test_now+1000);
    assert(opens>opens_before);
    printf("MShift lean draw: 0 writes opening with no data, 1 per tick during the ramp, deltas only; status strip,"
           " SHIFT hysteresis (off below target-100), target saved by the tick.\n");
#else
    // Old draw, kept as the baseline build: re-sends the no-data picture on every page open.
    assert(no_data_writes>=9);
    printf("MShift old draw (baseline): %u writes opening the page with no data.\n",no_data_writes);
#endif
#endif
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    close(sender);
    return 0;
}
