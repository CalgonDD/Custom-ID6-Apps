// The redesigned MBoost plugin (src/mboost.cpp) in the real class: NBG7 frames arrive over the real loopback socket,
// stamped with the fake clock; the BMW scheduler is the host double (tests/stubs/bmw_list.h). Checks:
//  - nothing at start-up, from a page event, from any button, while settling, unfocused or hidden;
//  - at most kMaxUpdatesPerTick (3) writes per tick, also while the settings menu syncs;
//  - live values reach the nine gauges; "circular dials" swaps bars for dials;
//  - a gauge reassignment changes only that gauge's list radio states (two writes), its name and its caption;
//  - a coolant alert latches after 1.2 s over its limit and shows the banner;
//  - Option A (2026-11-23): fresh-install gauges (oil temp first), the Range colour (silver for a normal coolant),
//    the normal strip text, and step hysteresis (a value wobbling across one step boundary writes no bar).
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
extern "C" int hmi_test_open(const char*,int,...){errno=ENOENT;return -1;}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}
#define DIAGNOSTIC_WORKER_H
static unsigned launches=0;
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"127.0.0.1");return true;}
static inline pid_t launch(const char* const*,int,bool=false){++launches;errno=ENOENT;return -1;}
static inline void reap_worker(pid_t& child){child=-1;}
#define DEBUG_TRACE_H
static unsigned rpm_subscribes=0;   // the lazy engine.RPMSpeed subscription (src/cds_subscribe.h traces each one)
static inline void trace_event(const char*,const char* event){if(strstr(event,"cds_subscribe engine.RPMSpeed"))++rpm_subscribes;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#include "../src/mboost.cpp"

static int sender=-1;
static double coolant=90;
static uint64_t valid=BD_ALL;
static double rpm=2000,speed=50;
static unsigned rpm_period=0;   // the engine speed is read only this often (a slow link); 0 = in every frame
static void frames(bmw::PluginApp* app,uint64_t until,unsigned step=150){
    while(hmi_test_now<until){
        bd_frame f;memset(&f,0,sizeof f);
        f.sent_ms=hmi_test_now;f.valid=valid;
        for(unsigned i=0;i<BD_COUNT;++i)f.value[i]=10+i;
        f.value[BD_COOLANT]=coolant;f.value[BD_RPM]=rpm;f.value[BD_SPEED]=speed;
        f.age_ms[BD_RPM]=rpm_period ? static_cast<unsigned>(hmi_test_now%rpm_period) : 0u;f.value[BD_BATTERY]=14.1;
        char packet[BD_MAX_PACKET];int n=bd_encode(&f,packet,sizeof packet);assert(n>0);
        struct sockaddr_in to;memset(&to,0,sizeof to);
        to.sin_family=AF_INET;to.sin_port=htons(BD_UDP_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        assert(sendto(sender,packet,n,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==n);
        usleep(200);
        app->advance(hmi_test_now+step<until ? hmi_test_now+step : until);
    }
}
// One frame per 100 ms tick, coolant alternating between two values either side of one bar step.
static void wobble(bmw::PluginApp* app,uint64_t until,double a,double b){
    for(unsigned k=0;hmi_test_now<until;++k){
        coolant=k&1u ? b : a;
        frames(app,hmi_test_now+100);
    }
}
static unsigned max_per_instant(unsigned begin){
    unsigned best=0,run=0;uint64_t last=~0ull;
    for(unsigned i=begin;i<hmi_test_write_count;++i){
        if(hmi_test_writes[i].at!=last){run=0;last=hmi_test_writes[i].at;}
        if(++run>best)best=run;
    }
    return best;
}
static unsigned count(unsigned begin,unsigned model){
    unsigned n=0;
    for(unsigned i=begin;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)++n;
    return n;
}
static unsigned count_range(unsigned begin,unsigned first,unsigned last){
    unsigned n=0;
    for(unsigned i=begin;i<hmi_test_write_count;++i)
        if(hmi_test_writes[i].model>=first && hmi_test_writes[i].model<=last)++n;
    return n;
}
static int last_image(unsigned model){
    for(unsigned i=hmi_test_write_count;i>0;--i)if(hmi_test_writes[i-1].model==model)return (int)hmi_test_writes[i-1].image;
    return -1;
}
static uint64_t first_at(unsigned begin){ return begin<hmi_test_write_count ? hmi_test_writes[begin].at : ~0ull; }
// A button press: nothing may be written by the handler itself.
static void press(bmw::PluginApp* app,unsigned action){
    const unsigned before=hmi_test_write_count;
    app->event(0,action,false);
    assert(hmi_test_write_count==before);
}

// 2026-12-21: subscribing to sensors.fuel 1.5 s after the first open froze iDrive (HmiMain3D.core): the rescue did not see it.
static bool rescue_watching(){return hmi_rescue.in_flight!=0;}
int main(){
    {   // captions in capitals: only a caption of plain letters (emulator 2026-12-23: German showed "KüHLMITTEL")
        char a[]="Oil temp",b[]="K\xc3\xbchlmittel";
        captionCaps(a);captionCaps(b);
        assert(!strcmp(a,"OIL TEMP")&&!strcmp(b,"K\xc3\xbchlmittel"));
        // German tester 2026-12-25: "GETRIEBETEMP." beside "Öltemp." - with a language loaded no caption is put in capitals
        char c[]="Getriebetemp.";
        lang_count_=1;captionCaps(c);lang_count_=0;
        assert(!strcmp(c,"Getriebetemp."));
    }
    hmi_test_rescue_watching=rescue_watching;
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    assert(hmi_test_write_count==0);
    // 1. Gauge page: settle, then live values in all nine gauges, at most 3 writes per tick.
    const uint64_t opened=hmi_test_now;
    unsigned before=0;
    app->event(100,11,true);app->event(100,1,true);
    assert(hmi_test_write_count==0);
    frames(app,opened+1499);
    assert(hmi_test_write_count==0 && launches==0);   // nothing (not even the worker) while settling
    frames(app,opened+8000);
    assert(launches>=1 && first_at(0)>=opened+1500 && max_per_instant(0)<=3);
    for(unsigned i=0;i<9;++i)assert(count(0,300+i)>=1);
    // Fresh install: Range colour; coolant (slot 1) at 90 C is "normal" = silver (palette 3), step 11 of 16.
    assert(last_image(321)==(int)(kBarFirst+3*16+11));
    assert(count(0,68)==0 && count(0,119)==1);   // strip = layout default (no write); "OK - ALL SYSTEMS NORMAL" once
    // Hysteresis: 93 C and 94 C sit either side of the 11/12 step boundary; alternating every tick writes no bar.
    wobble(app,hmi_test_now+600,93,93);
    before=0;
    {
        const unsigned mark=hmi_test_write_count;
        wobble(app,hmi_test_now+3000,93,94);
        assert(count(mark,321)==0);
    }
    coolant=90;
    // 2. Gauge style is no longer offered: a stray "circular dials" action changes nothing, the bars stay.
    before=hmi_test_write_count;
    press(app,2400+20*3+1);
    frames(app,hmi_test_now+6000);
    assert(max_per_instant(before)<=3);
    for(unsigned i=0;i<9;++i)assert(last_image(330+i)<(int)kDialFirst);
    // 3. Settings menu open over the gauges: the menu's models sync, 3 writes per tick at most.
    before=hmi_test_write_count;
    app->event(520,11,true);app->event(520,1,true);
    frames(app,hmi_test_now+20000);
    // (They usually synced already in the background while the gauges were up: no re-send when unchanged.)
    assert(count_range(0,120,127)>=8 && count(0,110)>=1 && count(0,123)>=1 && max_per_instant(before)<=3);
    // Every radio list is ready: 37 choice texts, and the one selected state per list (the rest start unselected).
    assert(count_range(0,5000,5145)>=8 && count_range(0,700,845)>=37);
    // 4. Gauge 1's list (oil temp on a fresh install), choose Voltage: only the two radio states that change, plus
    //    name and caption.
    app->event(510,11,true);app->event(510,1,true);
    frames(app,hmi_test_now+6000);
    before=hmi_test_write_count;
    press(app,600+BD_BATTERY);
    frames(app,hmi_test_now+6000);
    assert(count(before,5300+BD_OIL_TEMP)==1 && count(before,5300+BD_BATTERY)==1);
    assert(count_range(before,5300,5300+BD_COUNT-1)==2);
    assert(count(before,340)==1 && count(before,370)==1);
    // Active ethanol is offered again (owner 2026-12-11, GitHub issue 19): choosing it works like any other reading.
    before=hmi_test_write_count;
    press(app,600+BD_ETHANOL);
    frames(app,hmi_test_now+3000);
    assert(count(before,5300+BD_BATTERY)==1 && count(before,5300+BD_ETHANOL)==1);
    assert(count_range(before,5300,5300+BD_COUNT-1)==2 && count(before,340)==1 && count(before,370)==1);
    // Fuel level (issue 41): the OBD value (30 % here) until iDrive's own litres arrive, then those.
    press(app,600+BD_FUEL_LEVEL);
    frames(app,hmi_test_now+6000);
    assert((last_image(320)-(int)kBarFirst)%16==5);
    before=hmi_test_write_count;
    assert(app->cds("sensors.fuel","{\"fuel\":{\"range\":512,\"reserve\":0,\"tanklevel\":45}}"));
    assert(hmi_test_write_count==before);
    frames(app,hmi_test_now+6000);
    assert(count(before,300)==1 && (last_image(320)-(int)kBarFirst)%16==12);
    app->cds("sensors.fuel","{\"fuel\":{\"range\":0,\"reserve\":0,\"tanklevel\":0}}");   // not known: OBD again
    frames(app,hmi_test_now+6000);
    assert((last_image(320)-(int)kBarFirst)%16==5);
    // Oil temperature (issue 68): the car's own value (engine.temperature) replaces the engine computer's when the
    // two are within 40 degrees; a far-off one, or a text without oil, leaves the engine computer's.
    {
        press(app,600+BD_OIL_TEMP);
        frames(app,hmi_test_now+6000);
        const int ecu=(last_image(320)-(int)kBarFirst)%16;
        assert(app->cds("engine.temperature","{\"temperature\":{\"engine\":90,\"oil\":50}}"));
        frames(app,hmi_test_now+6000);
        const int car=(last_image(320)-(int)kBarFirst)%16;
        assert(car>ecu);
        app->cds("engine.temperature","{\"temperature\":{\"engine\":90,\"oil\":150}}");
        frames(app,hmi_test_now+6000);
        assert((last_image(320)-(int)kBarFirst)%16==ecu);
        app->cds("engine.temperature","{\"temperature\":{\"oil\":50}}");
        frames(app,hmi_test_now+6000);
        assert((last_image(320)-(int)kBarFirst)%16==car);
        app->cds("engine.temperature","{}");
        frames(app,hmi_test_now+6000);
        assert((last_image(320)-(int)kBarFirst)%16==ecu);
    }
    {
        char t[24];
        fuelText(45,true,t,sizeof t);assert(!strcmp(t,"45 L"));
        fuelText(45,false,t,sizeof t);assert(!strcmp(t,"11.9 gal"));
        assert(!fuelLitres("{\"fuel\":{\"tanklevel\":65535}}") && !fuelLitres("{}") && fuelBar(68)==100.0);
    }
    app->event(510,11,false);app->event(520,11,false);
    // 5. Coolant alert (row 5, choice 1 = 220 F = 104.4 C): 110 C for over 1.2 s latches the banner.
    press(app,2400+20*5+1);
    before=hmi_test_write_count;
    coolant=110;
    frames(app,hmi_test_now+6000);
    assert(count(before,119)>=1 && last_image(68)==(int)kBannerImage);
    // 6. Lost connection (owner 2026-12-21): the worker's frames carry nothing. The values stay (no write) and so
    //    does the coolant warning that was on; after 10 s every gauge is "--" (empty bar) and the banner is empty, not "OK".
    frames(app,hmi_test_now+3000);
    before=hmi_test_write_count;
    valid=0;
    frames(app,hmi_test_now+4000);
    assert(count_range(before,300,308)==0 && count_range(before,320,328)==0);
    assert(last_image(68)==(int)kBannerImage && !strcmp(static_cast<MBoost*>(app)->bannerShown(),"COOLANT HOT"));
    frames(app,hmi_test_now+8000);
    assert(count_range(before,300,308)==9 && count(before,321)==1);
    assert(last_image(68)==(int)kStripNormal && !strcmp(static_cast<MBoost*>(app)->bannerShown(),""));
    valid=BD_ALL;coolant=90;before=hmi_test_write_count;
    frames(app,hmi_test_now+4000);                    // back: the values return by themselves
    assert(count_range(before,300,308)==9);
    // 6b. "All systems normal" is only said once every reading with an alarm has come (emulator 2026-12-23: it was
    //     said with oil temperature alone).
    {const unsigned all=valid;
     assert(!strcmp(static_cast<MBoost*>(app)->bannerShown(),"OK - ALL SYSTEMS NORMAL"));
     valid=BD_BIT(BD_OIL_TEMP);frames(app,hmi_test_now+8000);
     assert(!strcmp(static_cast<MBoost*>(app)->bannerShown(),"WAITING FOR MORE READINGS"));
     valid=all;frames(app,hmi_test_now+4000);
     assert(!strcmp(static_cast<MBoost*>(app)->bannerShown(),"OK - ALL SYSTEMS NORMAL"));}
    // 6c. Parked (GitHub battery issue): engine running, the worker is tried for as long as the page is up, as
    //     before. Engine speed 0 (or no answers) for kIdleGraceMs: no more launches; a press, or the page shown
    //     again, resumes them.
    {frames(app,hmi_test_now+kIdleGraceMs+5000,1000);
     unsigned at=launches;
     frames(app,hmi_test_now+60000,1000);
     assert(launches>at);
     rpm=0;frames(app,hmi_test_now+kIdleGraceMs+60000,1000);   // a hybrid driving electric: engine speed 0, road speed 50
     at=launches;
     frames(app,hmi_test_now+60000,1000);
     assert(launches>at);
     assert(rpm_subscribes==0);                       // no engine.RPMSpeed listener before the first stop
     speed=0;frames(app,hmi_test_now+kIdleGraceMs-60000,1000);
     at=launches;
     frames(app,hmi_test_now+30000,1000);
     assert(launches>at);                             // engine off, still inside the grace time
     frames(app,hmi_test_now+35000,1000);
     at=launches;
     frames(app,hmi_test_now+60000,1000);
     printf("MBoost: %u launches in a minute after 10 minutes at engine speed 0\n",launches-at);
     assert(launches==at);
     press(app,41);frames(app,hmi_test_now+10000,1000);
     assert(launches>at);
     // A slow link: engine speed 0 read only every 3.4 s. (At 2.4 s it never went stale: its limit is 3.5 s.)
     rpm_period=3400;frames(app,hmi_test_now+kIdleGraceMs+5000,1000);
     at=launches;
     frames(app,hmi_test_now+60000,1000);
     printf("MBoost: %u launches in a minute after 10 minutes at engine speed 0 read every 3.4 s\n",launches-at);
     assert(launches==at);
     rpm_period=0;
     app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}");frames(app,hmi_test_now+10000,1000);   // iDrive's engine speed resumes
     assert(launches>at);
     valid=0;frames(app,hmi_test_now+kIdleGraceMs+5000,1000);
     at=launches;
     frames(app,hmi_test_now+60000,1000);
     assert(launches==at);                            // no answers
     app->event(100,11,false);app->event(100,11,true);
     frames(app,hmi_test_now+10000,1000);
     assert(launches>at);
     assert(rpm_subscribes==1);                       // once, at the first stop
     rpm=2000;speed=50;valid=BD_ALL;frames(app,hmi_test_now+10000);
     puts("MBoost: parked = no launches after the grace time at engine speed 0 or without answers; press / page shown resumes.");}
    // 7. Hidden: nothing.
    app->event(100,11,false);before=hmi_test_write_count;
    frames(app,hmi_test_now+4000);
    assert(hmi_test_write_count==before);
    assert(app->onFinalize());pluginAppInfo.destroy(app);close(sender);
    printf("MBoost: nothing at start-up or from events/buttons/settling/hidden, <=3 writes per tick (gauges and menu),"
           " bars only (no style/colour options), gauge reassignment = 2 radio writes, coolant alert banner; Option A defaults, Range colour,"
           " normal strip, step hysteresis.\n");
    return 0;
}
