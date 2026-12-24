// MTemps (TEST_WARM) and MLaunch (TEST_LAUNCH) plugins in the real class: frames arrive over the real
// loopback UDP socket the plugin binds, stamped with the fake clock; the BMW scheduler is the host double in
// tests/stubs/bmw_list.h. Checks the freeze rules (nothing at start-up, while settling, unfocused or hidden;
// one write per tick in the ramp, the per-tick budget after; nothing from a button handler) and, for
// MLaunch, that the time shown equals the timer's own result for the same samples, whatever the tick.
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
#ifdef TEST_WARM   // the worker "starts" (a stand-in pid) so its command line can be checked; it ends when stopped
static char worker_args[256];
static unsigned worker_starts=0;
static bool worker_stopped=false;
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"127.0.0.1");return true;}
static inline pid_t launch(const char* const* args,int,bool=false){
    worker_args[0]=0;
    for(unsigned i=0;args[i];++i){strcat(worker_args,args[i]);strcat(worker_args," ");}
    ++worker_starts;worker_stopped=false;return 5151;
}
static inline void reap_worker(pid_t& child){if(child!=5151 || worker_stopped)child=-1;}
static inline int test_kill(pid_t,int){worker_stopped=true;return 0;}
#define kill test_kill
#else
static bool worker_running=false;
static unsigned worker_starts=0;
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"127.0.0.1");return true;}
#endif
#ifdef TEST_LAUNCH
// MLaunch is full-screen only (Split Stealth, 2026-11-30): the drawing program "starts" (a stand-in pid that stays
// alive), and so does the speed worker until it is stopped (frames are sent straight to the plugin's port; it only counts as running).
static inline pid_t launch(const char* const* args,int,bool=false){
    for(unsigned i=0;args[i];++i)if(!strcmp(args[i],"--pack"))return 4242;
    worker_running=true;++worker_starts;return 5151;
}
static inline void reap_worker(pid_t& child){if(child!=4242 && !(child==5151 && worker_running))child=-1;}
static inline int test_kill(pid_t pid,int){if(pid==5151)worker_running=false;return 0;}
#define kill test_kill
#define MLAUNCH_DASH_PROGRAM "build/dash-screen"
#define MLAUNCH_DASH_PACK "plugin/MLaunch_screen.pak"
#endif
#define DEBUG_TRACE_H
static unsigned rpm_subscribes=0;   // the lazy engine.RPMSpeed subscription (src/cds_subscribe.h traces each one)
static inline void trace_event(const char*,const char* event){if(strstr(event,"cds_subscribe engine.RPMSpeed"))++rpm_subscribes;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
static char shown_status[160];   // the last text written (MTemps: the status line)
static char shown_label[57+1][160];   // MTemps: the last text of each settings label (models 55-57)
template<class V>static inline void keep_text(unsigned,const V&){}
static inline void keep_text(unsigned id,const bmw::BasicString<char>& v){
    snprintf(shown_status,sizeof shown_status,"%s",v.raw());
    if(id>=55u && id<=57u)snprintf(shown_label[id],sizeof shown_label[id],"%s",v.raw());
}
#ifdef HMI_RESCUE
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){keep_text(id,value);rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
#else
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){keep_text(id,value);app->updateModel(id,value);}
#endif
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#if defined(TEST_WARM)
#include "../src/mtemps.cpp"
#elif defined(TEST_LAUNCH)
#include "../src/mlaunch.cpp"
#else
#error define TEST_WARM or TEST_LAUNCH
#endif

static int sender=-1;
#ifdef TEST_WARM   // the freeze-rule helpers: MLaunch writes nothing to iDrive (Split Stealth, 2026-11-30)
static unsigned max_per_instant(unsigned begin){
    unsigned best=0,run=0;uint64_t last=~0ull;
    for(unsigned i=begin;i<hmi_test_write_count;++i){
        if(hmi_test_writes[i].at!=last){run=0;last=hmi_test_writes[i].at;}
        if(++run>best)best=run;
    }
    return best;
}
static uint64_t first_at(unsigned begin){ return begin<hmi_test_write_count ? hmi_test_writes[begin].at : ~0ull; }
static unsigned count(unsigned begin,unsigned model){
    unsigned n=0;
    for(unsigned i=begin;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)++n;
    return n;
}
static inline unsigned last(unsigned begin,unsigned model){
    unsigned image=0;
    for(unsigned i=begin;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)image=hmi_test_writes[i].image;
    return image;
}
#endif
static void send_to(unsigned port,const void* data,size_t size){
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(port);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,data,size,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)size);
}

#if defined(TEST_WARM)
static int engine_running=1;
static void warm(bmw::PluginApp* app,uint64_t until,double oil,double coolant,double trans,bool with_trans=true,int differential=0){
    while(hmi_test_now<until){
        warm_frame f;memset(&f,0,sizeof f);
        f.sample[WARM_OIL]=f.sample[WARM_COOLANT]=hmi_test_now;f.sample[WARM_TRANS]=with_trans ? hmi_test_now : 0;
        f.celsius[WARM_OIL]=oil;f.celsius[WARM_COOLANT]=coolant;f.celsius[WARM_TRANS]=trans;
        f.differential=differential;f.running=engine_running;
        send_to(WARM_PORT,&f,sizeof f);usleep(200);
        app->advance(hmi_test_now+1000<until ? hmi_test_now+1000 : until);
    }
}
// A new worker's frames before its first reading.
static void warm_empty(bmw::PluginApp* app,uint64_t until,int differential=0){
    while(hmi_test_now<until){
        warm_frame f;memset(&f,0,sizeof f);f.differential=differential;
        send_to(WARM_PORT,&f,sizeof f);usleep(200);
        app->advance(hmi_test_now+1000<until ? hmi_test_now+1000 : until);
    }
}
// What MTemps cell m shows: its last write after `from`, else the layout default ("--degC", the half-cell set).
static unsigned cell(unsigned from,unsigned m){
    const unsigned v=last(from,m);
    if(v)return v;
    const unsigned k=m>=79u ? 3u : (m-70u)%3u;
    return k==3u ? 58731u : k==2u ? 58732u : 58730u;
}
int main(){
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    assert(hmi_test_write_count==0);                     // nothing at start-up
    uint64_t opened=hmi_test_now;
    app->event(100,11,true);app->event(100,1,true);
    assert(hmi_test_write_count==0);                     // nothing from the show event
    warm(app,opened+1499,40,35,20);
    assert(hmi_test_write_count==0);                     // nothing while settling
    warm(app,opened+3499,40,35,20);                      // up to the end of the 2 s ramp
    assert(hmi_test_write_count>0 && first_at(0)>=opened+1500 && max_per_instant(0)==1);   // ramp: 1 per tick
    unsigned before=hmi_test_write_count;
    warm(app,opened+9000,41,36,21);
    assert(max_per_instant(before)<=3);
    assert(count(0,70)>=1 && count(0,73)>=1 && count(0,76)>=1 && count(0,60)>=1 && count(0,53)>=1);
    // Centred readings (2026-12-09, owner: "102" sat left of the dial and touched the ring): four cells per fluid
    // (models 70-72 and 79 oil, 73-75 and 82 coolant, 76-78 and 85 gearbox), the digits AND the unit centred as one
    // group: an even count of symbols in whole cells (58700+g), an odd one in the half-cell-shifted set (58720+g);
    // g = digit, 10 '-', 11 blank, 12 degC, 13 degF. 41/36/21 C = 3 symbols each: shifted set, cells 0-2.
    // The dials on their steps (oil 41/85*14 = 6, coolant 36/75*14 = 6, gearbox 21/40*14 = 7), and the 2500 rpm
    // guide (oil below 60 C).
    assert(cell(0,70)==58724 && cell(0,71)==58721 && cell(0,72)==58732 && cell(0,79)==58731);
    assert(cell(0,73)==58723 && cell(0,74)==58726 && cell(0,75)==58732);
    assert(cell(0,76)==58722 && cell(0,77)==58721 && cell(0,78)==58732);
    assert(last(0,60)==58106 && last(0,61)==58106 && last(0,62)==58107 && last(0,54)==58161);
    assert(barStep(WARM_OIL,85,85)==15 && barStep(WARM_OIL,129,85)==19 && barStep(WARM_OIL,130,85)==20 &&
           barStep(WARM_TRANS,-5,40)==0 && barStep(WARM_OIL,50,100)==7 && barStep(WARM_OIL,100,100)==15);
    assert(last(0,88)==0 || last(0,88)==58751);          // the default oil mark label (85 C) needs no write
    // Unchanged values: nothing more is written.
    before=hmi_test_write_count;
    app->advance(hmi_test_now+600);
    assert(count(before,70)==0 && count(before,71)==0 && count(before,72)==0 && count(before,60)==0);
    // OPTION over the page: nothing while unfocused, nothing until settled again.
    app->event(100,1,false);before=hmi_test_write_count;
    warm(app,hmi_test_now+3000,60,50,30);
    assert(hmi_test_write_count==before);
    const uint64_t refocus=hmi_test_now;app->event(100,1,true);
    warm(app,refocus+4000,60,50,30);
    assert(hmi_test_write_count>before && first_at(before)>=refocus+1500);
    // No gearbox reading (e.g. an EGS that does not answer): the other two still show.
    before=hmi_test_write_count;
    warm(app,hmi_test_now+12000,70,60,0,false);
    assert(count(before,76)>=1 && count(before,70)>=1);
    assert(cell(before,76)==58730 && cell(before,77)==58730 && cell(before,78)==58732 && last(0,54)==58162);   // "--C"; oil 60-70 C: 3500 rpm
    // Fahrenheit (OPTIONS > Temperature units, 2026-11-26): the button writes nothing; on the page the Fahrenheit
    // background and the same cells with degF: 90/70/40 C = 194/158/104 F, 4 symbols each: whole cells.
    app->event(100,1,false);before=hmi_test_write_count;
    app->event(0,42,false);
    assert(hmi_test_write_count==before);
    const uint64_t back=hmi_test_now;app->event(100,1,true);
    warm(app,back+12000,90,70,40);
    assert(last(before,65)==58151);
    assert(cell(0,70)==58701 && cell(0,71)==58709 && cell(0,72)==58704 && cell(0,79)==58713);   // 194 F
    assert(cell(0,73)==58701 && cell(0,74)==58705 && cell(0,75)==58708 && cell(0,82)==58713);   // 158 F
    assert(cell(0,76)==58701 && cell(0,77)==58700 && cell(0,78)==58704 && cell(0,85)==58713);   // 104 F
    for(unsigned k=80;k<88;++k)if(k!=82 && k!=85)assert(count(0,k)==0);   // the old Fahrenheit row is gone
    // Back to Celsius: 90/70/40 C, 3 symbols: shifted set, cell 3 blank again.
    app->event(0,41,false);
    warm(app,hmi_test_now+12000,90,70,40);
    assert(last(0,65)==58150 && cell(0,70)==58729 && cell(0,71)==58720 && cell(0,72)==58732 && cell(0,79)==58731);
    assert(cell(0,82)==58731 && cell(0,85)==58731 && cell(0,76)==58724 && cell(0,77)==58720 && cell(0,78)==58732);
    // A manual M car (issue 52): the third dial is the differential, so the page names it that, in both units.
    before=hmi_test_write_count;
    warm(app,hmi_test_now+12000,90,70,55,true,1);
    assert(last(before,65)==58152 && cell(0,76)==58725 && cell(0,77)==58725);
    warm(app,hmi_test_now+12000,90,70,0,false,1);
    assert(!strcmp(shown_status,"DIFFERENTIAL TEMPERATURE UNAVAILABLE"));
    warm(app,hmi_test_now+12000,90,70,0,false);
    assert(!strcmp(shown_status,"GEARBOX TEMPERATURE UNAVAILABLE"));
    warm(app,hmi_test_now+12000,90,70,40);
    assert(last(0,65)==58150);
    // Three digits, one digit and a minus (the owner's photo: 102 C): 102 C = 4 symbols in whole cells; 8 C =
    // 2 symbols in cells 1-2; -5 C = 3 symbols, shifted.
    warm(app,hmi_test_now+12000,102,8,-5);
    assert(cell(0,70)==58701 && cell(0,71)==58700 && cell(0,72)==58702 && cell(0,79)==58712);
    assert(cell(0,73)==58711 && cell(0,74)==58708 && cell(0,75)==58712 && cell(0,82)==58711);
    assert(cell(0,76)==58730 && cell(0,77)==58725 && cell(0,78)==58732 && cell(0,85)==58731);
    // The car's own oil temperature (issue 68, a 125d: cluster 100, engine computer 87): shown instead of the engine
    // computer's when the two are within 40 degrees; a far-off value (another unit) and a text with no oil are ignored.
    {
        assert(app->cds("engine.temperature","{\"temperature\":{\"engine\":90,\"oil\":100}}"));
        warm(app,hmi_test_now+12000,87,8,-5);
        assert(cell(0,70)==58701 && cell(0,71)==58700 && cell(0,72)==58700 && cell(0,79)==58712);   // 100 C
        app->cds("engine.temperature","{\"temperature\":{\"engine\":90,\"oil\":149}}");
        warm(app,hmi_test_now+12000,87,8,-5);
        assert(cell(0,70)==58728 && cell(0,71)==58727 && cell(0,72)==58732 && cell(0,79)==58731);   // 87 C
        app->cds("engine.temperature","{\"temperature\":{\"engine\":90}}");
        warm(app,hmi_test_now+12000,87,8,-5);
        assert(cell(0,70)==58728 && cell(0,71)==58727);
        puts("MTemps: the car's own oil temperature is used when near the engine computer's.");
    }
    // Target temperatures (2026-12-07): oil 100 C (action 200 + 8), coolant 50 C (220), gearbox 105 C (240 + 15).
    // The mark labels next to the dials (models 88-90, 58740 + (t-30)/5) follow; the page label (56) is text.
    app->event(102,11,true);app->event(102,1,true);
    app->event(0,208,false);app->event(0,220,false);app->event(0,255,false);
    assert(app->deliver(0,213,bmw::Parcel(true))==-1);    // oil 125 C would be out of range: no button
    before=hmi_test_write_count;
    warm(app,hmi_test_now+6000,90,70,40);
    assert(count(before,56)>=1);
    app->event(102,11,false);
    warm(app,hmi_test_now+6000,90,70,40);
    assert(last(0,88)==58754 && last(0,89)==58744 && last(0,90)==58755);
    assert(last(0,60)==58112 && last(0,61)==58116 && last(0,62)==58105);   // 90/100*14 = 12; 15+20*5/60 = 16; 40/105*14 = 5
    {   // the estimate's "reached" follows the target: 101 C oil is below 105 C, so not reached
        WarmProgress p;p.setTarget(WARM_OIL,105);assert(p.target(WARM_OIL)==105);
        WarmProgress q;assert(q.target(WARM_OIL)==85 && q.target(WARM_COOLANT)==75 && q.target(WARM_TRANS)==40);
    }
    // "Default targets" (action 47): back to 85/75/40.
    app->event(0,47,false);
    warm(app,hmi_test_now+6000,90,70,40);
    assert(last(0,88)==58751 && last(0,89)==58749 && last(0,90)==58742);
    // Third dial (issue 52, OPTIONS > Third dial, page 106): an M car with a gearbox unit (M2 DKG) can choose the M
    // differential; the worker is asked for it from the next start. Gearbox (the default) asks the worker for nothing.
    assert(strstr(worker_args,"--host 127.0.0.1") && !strstr(worker_args,"--third"));
    unsigned starts=worker_starts;
    app->event(100,11,false);app->event(106,11,true);app->event(106,1,true);
    warm(app,hmi_test_now+1000,90,70,40);
    assert(!strcmp(shown_label[57],"Third dial shows: gearbox"));
    app->event(0,50,false);
    warm(app,hmi_test_now+1000,90,70,40);
    assert(!strcmp(shown_label[57],"Third dial shows: M differential"));
    app->event(106,11,false);app->event(100,11,true);app->event(100,1,true);
    before=hmi_test_write_count;
    app->advance(hmi_test_now+6000);   // no answer yet (no car, emulator v3): the dial is named by the choice at once
    assert(last(before,65)==58152);
    warm(app,hmi_test_now+6000,90,70,40);
    assert(worker_starts>starts && strstr(worker_args,"--third differential"));
    starts=worker_starts;
    app->event(0,49,false);                                // gearbox again: the running worker is stopped, restarted
    warm(app,hmi_test_now+6000,90,70,40);
    assert(last(0,65)==58150);
    assert(worker_starts>starts && !strstr(worker_args,"--third"));
    // Lost connection (owner 2026-12-21): a restarted worker has read nothing yet; the values stay until 10.5 s old.
    warm(app,hmi_test_now+3000,90,70,40);
    warm_empty(app,hmi_test_now+8000);
    assert(cell(0,70)==58729 && cell(0,71)==58720 && cell(0,73)==58727 && cell(0,76)==58724);
    warm_empty(app,hmi_test_now+5000);
    assert(cell(0,70)==58730 && cell(0,71)==58730 && cell(0,73)==58730 && cell(0,76)==58730);   // "--"
    // Parked (GitHub battery issue): with the engine running the worker runs for as long as the page is up. Readings
    // alone are no use of the car (an engine computer answers with the engine off too): it is stopped, as below.
    // No running engine for kIdleGraceMs: the worker is stopped and not started again; a press, or the page shown again,
    // starts it again.
    warm(app,hmi_test_now+kIdleGraceMs+60000,90,70,40);
    assert(!worker_stopped);
    engine_running=0;
    warm(app,hmi_test_now+kIdleGraceMs+5000,90,70,40);
    assert(worker_stopped);
    engine_running=1;rpm_subscribes=0;
    app->event(0,41,false);
    warm(app,hmi_test_now+10000,90,70,40);
    assert(!worker_stopped);
    warm_empty(app,hmi_test_now+kIdleGraceMs-30000);
    assert(!worker_stopped);                             // still inside the grace time
    warm_empty(app,hmi_test_now+35000);
    printf("MTemps: worker %s after 10 minutes without a reading\n",worker_stopped ? "stopped" : "still running");
    assert(worker_stopped);
    starts=worker_starts;
    warm_empty(app,hmi_test_now+60000);
    assert(worker_starts==starts);
    app->event(0,41,false);
    warm_empty(app,hmi_test_now+10000);
    assert(worker_starts==starts+1 && !worker_stopped);
    warm_empty(app,hmi_test_now+kIdleGraceMs+5000);
    assert(worker_stopped);
    starts=worker_starts;
    assert(app->cds("engine.RPMSpeed","{\"RPMSpeed\":0}"));   // iDrive's own engine speed: 0 changes nothing, 780 resumes
    warm_empty(app,hmi_test_now+10000);
    assert(worker_starts==starts);
    app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}");
    warm_empty(app,hmi_test_now+10000);
    assert(worker_starts==starts+1 && !worker_stopped);
    warm_empty(app,hmi_test_now+kIdleGraceMs+5000);
    assert(worker_stopped);
    starts=worker_starts;
    app->event(100,11,false);app->event(100,11,true);
    warm_empty(app,hmi_test_now+10000);
    assert(worker_starts==starts+1 && !worker_stopped);
    assert(rpm_subscribes==0);                           // once: at the first stop above
    puts("MTemps: parked = worker stopped after the grace time without a reading; press / engine speed from iDrive / page shown resumes.");
    // Hidden: nothing.
    app->event(100,11,false);before=hmi_test_write_count;
    warm(app,hmi_test_now+3000,70,60,30);
    assert(hmi_test_write_count==before);
    assert(app->onFinalize());pluginAppInfo.destroy(app);close(sender);
    printf("MTemps: nothing at start-up/show/settle/unfocused/hidden, 1 write per tick in the ramp, at most 3 after,"
           " deltas only, gearbox missing handled, Fahrenheit row and background.\n");
    return 0;
}

#elif defined(TEST_LAUNCH)
// Split Stealth (2026-11-30): MLaunch is full-screen only; everything it shows goes to the program in "show"
// datagrams, read here from the real loopback control port. Speed samples every 40 ms like mlaunch-qnx.
typedef int (*speed_fn)(uint64_t t);
static launch_timer reference;
static bool feed_reference=false;
static int control=-1;
static uint32_t show[2048];
static unsigned show_words=0;
static void read_shows(){
    static uint32_t buf[2048];ssize_t got;
    while((got=recv(control,buf,sizeof buf,0))>=16)
        if(buf[0]==DASH_MAGIC && buf[1]==1u){memcpy(show,buf,(size_t)got);show_words=(unsigned)got/4u;}
}
// The picture (or text) a model has in the last "show"; ~0u / "?" if it is not in it.
static unsigned shown_image(unsigned model){
    for(unsigned at=4,i=0;i<show[3] && at+3<=show_words;++i){
        if(show[at]==model)return show[at+1]==0u ? show[at+2] : ~0u;
        at+=3+(show[at+1]==1u ? (show[at+2]+3u)/4u : 0u);
    }
    return ~0u;
}
static const char* shown_text(unsigned model){
    static char out[128];
    for(unsigned at=4,i=0;i<show[3] && at+3<=show_words;++i){
        if(show[at]==model && show[at+1]==1u){
            const unsigned len=show[at+2]<127u ? show[at+2] : 127u;
            memcpy(out,&show[at+3],len);out[len]=0;return out;
        }
        at+=3+(show[at+1]==1u ? (show[at+2]+3u)/4u : 0u);
    }
    return "?";
}
static void drive(bmw::PluginApp* app,uint64_t until,speed_fn kph,uint64_t t0){
    while(hmi_test_now<until){
        drive_frame f;memset(&f,0,sizeof f);
        f.sampled_ms=hmi_test_now;f.rpm=-1;f.kph=kph(hmi_test_now-t0);
        if(feed_reference)lt_update(&reference,f.sampled_ms,f.kph);
        send_to(kLaunchPort,&f,sizeof f);usleep(200);
        app->advance(hmi_test_now+40<until ? hmi_test_now+40 : until);
    }
    read_shows();
}
static int standstill(uint64_t){ return 0; }
static int launch_run(uint64_t t){ return t<1000 ? 0 : static_cast<int>((t-1000)/20 > 150 ? 150 : (t-1000)/20); }  // +1 km/h per 20 ms
static int slow_run(uint64_t t){ return t<1000 ? 0 : static_cast<int>((t-1000)/25 > 150 ? 150 : (t-1000)/25); }  // +1 km/h per 25 ms
int main(int argc,char** argv){
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    control=socket(AF_INET,SOCK_DGRAM,0);assert(control>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(MLAUNCH_SCREEN_CONTROL_PORT);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(control,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(control,F_SETFL,O_NONBLOCK)==0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    app->event(100,11,true);app->event(100,1,true);
    const uint64_t opened=hmi_test_now;
    drive(app,opened+2500,standstill,opened);
    assert(hmi_test_write_count==0);                                     // full-screen only: iDrive is never written
    assert(shown_image(kMWord)==kPWord0+1 && shown_image(kMTree)==kPTree0+2);   // READY, the ready bulb
    assert(shown_image(kMMode)==kPMode0+LT_0_60 && shown_image(kMUnit)==kPUnitMph);
    assert(shown_image(kMTile0)==kPTile0+1 && shown_image(kMTile0+1)==kPTile0+2);   // 0-60 mph chosen
    assert(shown_image(kMRing0)==kPRing && shown_image(kMRing0+1)==kPBlank);        // the knob on the first tile
    assert(!strcmp(shown_text(kTBest),"--") && !strcmp(shown_text(kTSpeed),"0"));

    // A 0-60 mph run: the shown time is the timer's own result for the same 40 ms samples; a first time is a best.
    lt_set_mode(&reference,LT_0_60);feed_reference=true;
    const uint64_t t0=hmi_test_now;
    for(uint64_t t=opened;t<t0;t+=40)lt_update(&reference,t,0);
    // a tile pushed in the middle of the run changes nothing
    drive(app,t0+1500,launch_run,t0);
    assert(shown_image(kMWord)==kPWord0+2 && shown_image(kMTree)==kPTree0+3);   // RUNNING, the green bulb
    app->event(0,kTileAction0+2,true);
    drive(app,t0+5000,launch_run,t0);
    feed_reference=false;
    assert(reference.state==LT_DONE && reference.result_ms>1000 && reference.result_ms<3500);
    char want[16],got[16];
    lt_format_seconds(reference.result_ms,want,sizeof want);
    assert(!strcmp(shown_text(kTTimeGold),want) && !strcmp(shown_text(kTTime),""));   // gold: a new best
    snprintf(got,sizeof got,"%s s",want);
    assert(!strcmp(shown_text(kTBest),got) && !strcmp(shown_text(kTLast),got));
    assert(shown_image(kMWord)==kPWord0+4 && shown_image(kMBar)==kPBar0+32u*2u+kBarSteps);   // NEW BEST, gold bar
    if(argc>1){   // a file name as argument (tools/design): this "show" as sent, for pictures of a look
        FILE* file=fopen(argv[1],"wb");assert(file);fwrite(show,4,show_words,file);fclose(file);
    }
    assert(shown_image(kMMode)==kPMode0+LT_0_60);                         // the tile push was ignored
    assert(!strncmp(shown_text(kTSplit),"0-30 ",5) && !strncmp(shown_text(kTPeak),"PEAK ",5));
    // The 0-100 km/h mode's split is 0-50 km/h (owner 2026-12-09); 0-60 mph keeps 0-30 mph. A steady 10 km/h per
    // 100 ms from 0 crosses 50 km/h 0.5 s after the start, 30 mph (48.28 km/h) 0.4828 s after it.
    {
        launch_timer k,m;
        lt_set_mode(&k,LT_0_100);lt_set_mode(&m,LT_0_60);
        assert(k.split_mkph==50000u && m.split_mkph==48280u);
        for(uint64_t t=0;t<=1000;t+=100){lt_update(&k,10000+t,0);lt_update(&m,10000+t,0);}
        for(int v=10;v<=110;v+=10){lt_update(&k,11000+(uint64_t)v*10,v);lt_update(&m,11000+(uint64_t)v*10,v);}
        assert(k.state==LT_DONE && k.split30_ms>=490u && k.split30_ms<=510u);
        assert(m.split30_ms>=473u && m.split30_ms<=493u);
    }
    assert(!strcmp(shown_text(kTGapGood),"") && !strcmp(shown_text(kTGapBad),""));   // nothing to compare with yet

    // Stop, then a slower second run: white time, the gap to the best in red.
    drive(app,hmi_test_now+2000,standstill,hmi_test_now);
    const uint64_t t1=hmi_test_now;
    drive(app,t1+6000,slow_run,t1);
    assert(shown_image(kMWord)==kPWord0+3 && strcmp(shown_text(kTTime),"") && !strcmp(shown_text(kTTimeGold),""));
    assert(shown_text(kTGapBad)[0]=='+' && !strcmp(shown_text(kTGapGood),""));

    // The knob onto the third tile: the ring moves there at once.
    app->event(0,kTileSelect0+2,true);read_shows();
    assert(shown_image(kMRing0+2)==kPRing && shown_image(kMRing0)==kPBlank);

    // OPTION -> km/h: the tiles switch to the KM/H set at the same place (0-60 km/h), with its own badge.
    app->event(100,1,false);app->event(0,kActionUnitsKmh,true);app->event(100,1,true);
    drive(app,hmi_test_now+1000,standstill,hmi_test_now);
    assert(shown_image(kMMode)==kPMode0+LT_0_60_KMH && shown_image(kMUnit)==kPUnitKmh);
    assert(shown_image(kMTile0)==kPTile0+8u+1u && !strcmp(shown_text(kTBest),"--"));   // its own (empty) records
    // A tile while stopped picks that tile's mode in the current set: place 2 = 0-200 km/h.
    app->event(0,kTileAction0+2,true);drive(app,hmi_test_now+500,standstill,hmi_test_now);
    assert(shown_image(kMMode)==kPMode0+LT_0_200_KMH);
    // back to mph keeps the place: 60-130 mph
    app->event(0,kActionUnitsMph,true);drive(app,hmi_test_now+500,standstill,hmi_test_now);
    assert(shown_image(kMMode)==kPMode0+LT_60_130 && shown_image(kMUnit)==kPUnitMph);

    // A stall mid-run (no samples): the run is abandoned, "no data" shown; nothing is guessed.
    app->event(0,kTileAction0,true);drive(app,hmi_test_now+500,standstill,hmi_test_now);
    const uint64_t t2=hmi_test_now;
    drive(app,t2+1500,launch_run,t2);
    app->advance(hmi_test_now+2000);read_shows();
    assert(shown_image(kMWord)==kPWord0+6 && shown_image(kMTree)==kPTree0);

    // Parked (issue 99): speed 0 and nothing touched for 10 minutes: the car is asked no more. The engine's speed from
    // iDrive (waiting at the start line), the car moving or a press: asked again.
    for(unsigned i=0;i<70;++i){drive(app,hmi_test_now+40,launch_run,hmi_test_now-5000);app->advance(hmi_test_now+10000);}
    assert(worker_running);                                              // driving: for as long as the page is up
    assert(rpm_subscribes==0);
    for(unsigned i=0;i<62;++i){drive(app,hmi_test_now+40,standstill,hmi_test_now);app->advance(hmi_test_now+10000);}
    assert(!worker_running && rpm_subscribes==1);
    unsigned starts=worker_starts;
    app->cds("engine.RPMSpeed","{\"RPMSpeed\":0}");app->cds("driving.speedActual","{\"speedActual\":0.0}");
    app->advance(hmi_test_now+20000);
    assert(!worker_running && worker_starts==starts);
    app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}");app->advance(hmi_test_now+1000);
    assert(worker_running && worker_starts==starts+1);
    app->advance(hmi_test_now+kCarIdleMs+1000);assert(!worker_running);
    app->cds("driving.speedActual","{\"speedActual\":12.4}");app->advance(hmi_test_now+1000);
    assert(worker_running);
    app->advance(hmi_test_now+kCarIdleMs+1000);assert(!worker_running);
    app->event(0,kTileAction0,true);app->advance(hmi_test_now+1000);
    assert(worker_running && rpm_subscribes==1);
    puts("MLaunch: parked = the speed reading stops after 10 minutes; engine, movement or a press starts it again.");

    assert(hmi_test_write_count==0);
    assert(app->onFinalize());pluginAppInfo.destroy(app);close(sender);close(control);
    printf("MLaunch (Split Stealth): nothing written to iDrive; shown time %s s = the timer's result for the same samples"
           " (gold best, red gap after a slower run); a tile is ignored mid-run; knob ring; mph/km/h sets keep the"
           " tile place; a stall shows no data.\n",want);
    return 0;
}
#endif
