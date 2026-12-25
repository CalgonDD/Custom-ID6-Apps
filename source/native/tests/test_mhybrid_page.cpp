// MHybrid's plugin (src/mhybrid.cpp) on the host: the real class with a stand-in worker and real frames on its UDP
// port. Checks the tile choice and its saved file (damaged files give the defaults), the Battery detail toggle and
// what it asks the worker to read, stale and missing frames, number formats in C and F, the silent-battery status,
// "All back to default", the worker stopping with the page, and that nothing is ever written to iDrive.
#include "bmw_list.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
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

// ---- the stand-in worker: "runs" until killed ----
static const pid_t kWorkerPid=7200;
static bool worker_running=false;
static unsigned n_starts=0,n_kills=0;
static int test_kill(pid_t pid,int){if(pid==kWorkerPid&&worker_running){worker_running=false;++n_kills;}return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"169.254.1.2");return true;}
static inline pid_t launch(const char* const* args,int,bool=false){
    assert(!worker_running);
    assert(!strcmp(args[1],"--host") && !strcmp(args[2],"169.254.1.2") && !args[3]);
    worker_running=true;++n_starts;return kWorkerPid;
}
static inline void reap_worker(pid_t& child){if(child==kWorkerPid&&!worker_running)child=-1;}
#define DEBUG_TRACE_H
static unsigned not_saved=0;
static inline void trace_event(const char*,const char* e){if(strstr(e,"not_saved"))++not_saved;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MHYB_DASH_PROGRAM "build/no-such-program"
#define MHYB_DASH_PACK "plugin/MHybrid_screen.pak"
#define MHYB_DATA_DIR "build/test-mhybrid-data"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mhybrid.cpp"
#undef class

static const char kTilesPath[]="build/test-mhybrid-data/MHybrid-tiles";
static const char kPoll[]="build/test-mhybrid-data/MHybrid-poll";
static const char kUnits[]="build/test-mhybrid-data/MHybrid-units";
static int sender=-1;
static void send_frame(const hybrid_frame& f){
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(HYB_FRAME_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)sizeof f);
    usleep(500);
}
static void read_file(const char* path,char* out,size_t room){
    out[0]=0;FILE* f=fopen(path,"r");if(f){if(!fgets(out,static_cast<int>(room),f))out[0]=0;fclose(f);}
}
static void write_file(const char* path,const char* text){FILE* f=fopen(path,"w");assert(f);fputs(text,f);fclose(f);}
static void open_page(MHybrid* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+300);}
static void leave_page(MHybrid* app,unsigned page){app->event(page,1,false);app->event(page,11,false);app->advance(hmi_test_now+300);}
static void open_detail(MHybrid* app){   // the new page first, or page 100 away first: both without stopping the worker
    app->event(100u,1,false);app->event(100u,11,false);app->event(103u,11,true);app->event(103u,1,true);
}
static void press(MHybrid* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(MHybrid* app,unsigned ms=300){app->advance(hmi_test_now+ms);}
static const char* text(MHybrid* app,unsigned model){app->fillTexts(app->lastPage_);return app->text_[model-kFirstText];}
static MHybrid* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MHybrid* app=static_cast<MHybrid*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}
static hybrid_frame frame(uint32_t cycle){
    hybrid_frame f;memset(&f,0,sizeof f);f.cycle=cycle;strcpy(f.sgbd,"SME_F15");
    const double v[HYB_COUNT]={78.0,78.42,96,352.4,-12.31,24.1,88,14.1,-5.3,24.9,23.8,1,1,8200,90,190,-4.34};
    for(unsigned i=0;i<HYB_COUNT;++i){f.value[i]=v[i];f.sample_cycle[i]=cycle;}
    return f;
}

int main(){
    signal(SIGPIPE,SIG_IGN);
    // issue 13: the detail background shared model 735 with the Celsius tile, which blanked it on every draw.
    assert(kDetailBgModel<kFsTileModel0||kDetailBgModel>=kFsTileModel0+kFsPlaces);
    assert(kDetailBgModel<kFsRingModel0||kDetailBgModel>=kFsRingModel0+kFsPlaces);
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    mkdir("build/test-mhybrid-data",0755);
    unlink(kTilesPath);unlink(kPoll);unlink(kUnits);
    rmdir("build/test-mhybrid-data/MHybrid-units.tmp");rmdir("build/test-mhybrid-data/MHybrid-tiles.tmp");rmdir("build/test-mhybrid-data/MHybrid-poll.tmp");
    MHybrid* app=make();
    assert(!app->dash_.available());

    // Page shown: the worker starts, the poll file asks for the default tiles plus the dial's voltage and current.
    open_page(app,100u);tick(app);
    assert(worker_running&&n_starts==1);
    {char t[64];read_file(kPoll,t,sizeof t);assert(!strcmp(t,"0 2 3 4 5 6 7 9\n"));}
    {char t[64];read_file(kTilesPath,t,sizeof t);assert(!t[0]);}   // opening the page writes no tiles file
    assert(!strcmp(text(app,kTLabel0+7u),"CELL TEMP HIGH"));
    assert(!strcmp(text(app,kTButton),"Battery detail"));

    // Values from a frame; a missed one keeps its last value for 5 s (owner 2026-12-21), also over a worker restart.
    send_frame(frame(8));tick(app);
    {hybrid_frame f=frame(10);f.sample_cycle[HYB_CHARGE]=8;send_frame(f);tick(app);}
    assert(!strcmp(text(app,kTValue0),"78"));
    assert(!strcmp(text(app,kTValue0+3u),"-12.3"));
    assert(!strcmp(text(app,kTDial),"-4.3"));
    {hybrid_frame f;memset(&f,0,sizeof f);f.cycle=1;send_frame(f);tick(app);}   // a new worker has read nothing yet
    assert(!strcmp(text(app,kTValue0),"78") && !strcmp(text(app,kTValue0+3u),"-12.3"));
    tick(app,5001);
    assert(!strcmp(text(app,kTValue0),"--") && !strcmp(text(app,kTValue0+3u),"--"));
    {hybrid_frame f=frame(11);send_frame(f);tick(app);}
    assert(!strcmp(text(app,kTStatus),"OK - hybrid battery answering"));
    // No battery reading yet (no car, emulator 2026-12-16): the worker's frames come, but nothing has answered.
    tick(app,5001);
    {hybrid_frame f=frame(11);for(unsigned r=0;r<HYB_COUNT;++r)if(r!=HYB_ENG_COOL&&r!=HYB_12V)f.sample_cycle[r]=0;f.sgbd[0]=0;send_frame(f);tick(app);}
    assert(!strcmp(text(app,kTStatus),"Waiting for the car"));

    // formats_negative_and_fahrenheit: tile 8 -> Cell temp lowest (-5.3 C), then Fahrenheit.
    open_page(app,101u);press(app,kSelectTile0+7u);tick(app);press(app,kPickReading0+HYB_CELL_MIN);tick(app);
    {char t[64];read_file(kTilesPath,t,sizeof t);assert(!strcmp(t,"0 2 3 4 5 6 7 8\n"));}   // tile_choice_saved
    leave_page(app,101u);open_page(app,100u);tick(app);
    {char t[64];read_file(kPoll,t,sizeof t);assert(!strcmp(t,"0 2 3 4 5 6 7 8\n"));}
    send_frame(frame(12));tick(app);
    assert(!strcmp(text(app,kTLabel0+7u),"CELL TEMP LOW"));
    assert(!strcmp(text(app,kTValue0+7u),"-5.3"));
    assert(!strcmp(text(app,kTUnit0+7u),"\xb0" "C"));
    open_page(app,102u);press(app,kFahrenheit);tick(app);
    {char t[16];read_file(kUnits,t,sizeof t);assert(!strcmp(t,"F\n"));}
    leave_page(app,102u);open_page(app,100u);send_frame(frame(13));tick(app);
    assert(!strcmp(text(app,kTValue0+7u),"22.5"));
    assert(!strcmp(text(app,kTUnit0+7u),"\xb0" "F"));
    tick(app,5001);
    {hybrid_frame f=frame(14);f.sample_cycle[HYB_CELL_MIN]=0;send_frame(f);tick(app);}
    assert(!strcmp(text(app,kTValue0+7u),"--"));

    // detail_poll_set
    const unsigned writes=hmi_test_write_count;
    // Battery detail is a page of its own (emulator 2026-12-21: iDrive's Back left the app and it reopened there).
    open_detail(app);tick(app);
    assert(app->detail_ && app->lastPage_==100u && worker_running);
    assert(app->knob_==0u);
    {char t[64];read_file(kPoll,t,sizeof t);assert(!strcmp(t,"1 8 9 10 11 12 13 14 15\n"));}
    assert(!strcmp(text(app,kTButton),"Back"));
    send_frame(frame(15));tick(app);
    assert(!strcmp(text(app,kTDetail0),"78.4 %"));
    assert(!strcmp(text(app,kTDetailOk0),"CLOSED"));
    assert(!strcmp(text(app,kTDetail0+7u),"SME_F15"));
    app->event(103u,1,false);app->event(103u,11,false);                // Back: iDrive shows page 100 again
    app->event(100u,11,true);app->event(100u,1,true);tick(app);
    assert(!app->detail_ && worker_running && n_kills==0);
    {char t[64];read_file(kPoll,t,sizeof t);assert(!strcmp(t,"0 2 3 4 5 6 7 8\n"));}
    open_detail(app);tick(app);leave_page(app,103u);                   // left the app from there: it opens on its first page
    open_page(app,100u);tick(app,3000);
    assert(!app->detail_ && worker_running);
    n_kills=0;n_starts=1;
    send_frame(frame(15));tick(app);
    assert(hmi_test_write_count==writes);

    // silent_battery_status
    {hybrid_frame f=frame(16);f.battery_silent=1;f.sample_cycle[HYB_CHARGE]=0;send_frame(f);tick(app);}
    assert(!strcmp(text(app,kTWarn),"Hybrid battery not answering - get diagnostics and send them"));
    assert(!text(app,kTStatus)[0]);
    assert(!strcmp(text(app,kTValue0+5u),"190"));
    {hybrid_frame f=frame(17);strcpy(f.sgbd,"0F1234");send_frame(f);tick(app);}
    assert(!strcmp(text(app,kTWarn),"Battery unit 0F1234 not recognised - send diagnostics"));

    // no_frame_for_10s_dashes_all
    tick(app,10001);
    assert(!strcmp(text(app,kTValue0),"--") && !strcmp(text(app,kTValue0+5u),"--") && !strcmp(text(app,kTDial),"--"));
    assert(!strcmp(text(app,kTStatus),"Waiting for the car"));
    assert(!text(app,kTUnit0+5u)[0]);   // review: no unit beside "--"

    // defaults_action
    press(app,kDefaults);tick(app);
    {char t[64];read_file(kTilesPath,t,sizeof t);assert(!strcmp(t,"0 2 3 4 5 6 7 9\n"));}
    {char t[16];read_file(kUnits,t,sizeof t);assert(!strcmp(t,"C\n"));}

    // Parked (issue 99): the high-voltage battery resting (contactors open), nothing touched for 10 minutes: the car is
    // asked no more. Driving on the battery alone (no engine) is use; iDrive's engine or road speed starts it again.
    for(unsigned i=0;i<70;++i){send_frame(frame(20u+i));tick(app,10000);}
    assert(worker_running);
    for(unsigned i=0;i<62;++i){hybrid_frame f=frame(100u+i);f.value[HYB_CURRENT]=0.02;send_frame(f);tick(app,10000);}
    assert(!worker_running&&n_kills==1);
    app->cds("driving.speedActual","{\"speedActual\":0}");tick(app,20000);assert(!worker_running);
    app->cds("driving.speedActual","{\"speedActual\":8}");tick(app,1000);assert(worker_running&&n_starts==2);
    n_kills=0;n_starts=1;

    // hidden_stops_worker; then a restart after the back-off when the page comes back
    leave_page(app,100u);tick(app);
    assert(!worker_running&&n_kills==1);
    unlink(kPoll);tick(app,2000);
    {char t[64];read_file(kPoll,t,sizeof t);assert(!t[0]);}
    open_page(app,100u);tick(app,3000);
    assert(worker_running&&n_starts==2);

    // Review 2026-12-24. A long translated text is kept whole here: the screen's own limit cuts it between letters.
    {char longText[220]="";for(unsigned i=0;i<100u;++i)strcat(longText,"\xc3\xa9");
     app->put(kTStatus,"%s",longText);assert(!strcmp(app->text_[kTStatus-kFirstText],longText));}
    // Files that cannot be written are tried once and said in the trace, not again at every tick; with the app closed
    // no tick is left running for them.
    mkdir("build/test-mhybrid-data/MHybrid-units.tmp",0755);mkdir("build/test-mhybrid-data/MHybrid-tiles.tmp",0755);mkdir("build/test-mhybrid-data/MHybrid-poll.tmp",0755);
    press(app,kFahrenheit);tick(app);
    assert(app->fahrenheit_&&!app->unitsDirty_&&not_saved==1);
    press(app,kDefaults);tick(app);
    assert(!app->tilesDirty_&&!app->unitsDirty_&&not_saved==3);
    open_detail(app);tick(app);assert(not_saved==4);   // the worker's list: once for each change
    tick(app,3000);assert(not_saved==4);
    rmdir("build/test-mhybrid-data/MHybrid-units.tmp");rmdir("build/test-mhybrid-data/MHybrid-tiles.tmp");rmdir("build/test-mhybrid-data/MHybrid-poll.tmp");
    leave_page(app,103u);tick(app,2000);assert(!app->tickRunning_);
    open_page(app,100u);tick(app,3000);
    {char t[64];read_file(kPoll,t,sizeof t);assert(!strcmp(t,"0 2 3 4 5 6 7 9\n"));}

    // tiles_file_damaged_gives_defaults (a fresh app reads the file at start)
    const char* bad[]={"1 2\n","0 2 3 4 5 6 7 16\n","abc\n","","0 2 3 4 5 6 7 9 1\n"};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;++i){
        write_file(kTilesPath,bad[i]);
        MHybrid* other=make();
        for(unsigned t=0;t<8u;++t)assert(other->tiles_[t]==kDefaultTiles[t]);
        {char t[64];read_file(kTilesPath,t,sizeof t);assert(!strcmp(t,bad[i]));}
        other->onFinalize();
    }
    puts("mhybrid page: ok");
    return 0;
}
