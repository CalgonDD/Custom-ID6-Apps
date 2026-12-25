// MDrive's plugin (src/mdrive.cpp) on the host: the real class, car-data values fed to its handlers, a stand-in
// collector and real frames on its UDP port. Checks G values and the dot, dyno peaks, Reset per page, the raw view,
// defaults, recording (the collector runs only then), and that nothing is ever written to iDrive.
// Built a second time with -DTEST_MTYRES (build/test-mtyres-page): the MTyres app, the same source as the Tyres view
// and its Options alone (src/mtyres.cpp); its own short main() is at the end.
#ifdef TEST_MTYRES
#define TEST_APP "MTyres"
#define TEST_TYRE_PORT "42938"
#define TEST_UNITS "build/test-mdrive-data/MTyres-units"
#else
#define TEST_APP "MDrive"
#define TEST_TYRE_PORT "42931"
#define TEST_UNITS "build/test-mdrive-data/MDrive-tyre-units"
#endif
#include "bmw_list.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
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

static const pid_t kSidePid=7400;
static bool side_running=false;
static unsigned side_starts=0;
static char side_args[256];
// The Engine Health helper (2026-12-19): health_reply is written at once and the helper ends; 0 = it never answers.
static const pid_t kHealthPid=7500;
static bool health_running=false;
static unsigned health_starts=0;
static const char* health_reply=0;
static int health_hold=-1;
// The tyre reader (2026-12-21, MTyres became MDrive's Tyres view): "runs" until killed.
static const pid_t kTyrePid=7600;
static bool tyre_running=false;
static unsigned tyre_starts=0;
static int test_kill(pid_t pid,int){
    if(pid==kTyrePid&&tyre_running)tyre_running=false;
    if(pid==kSidePid&&side_running)side_running=false;
    if(pid==kHealthPid&&health_running){health_running=false;close(health_hold);health_hold=-1;}
    return 0;
}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){host[0]=0;return true;}   // no OBD: MOST
static inline pid_t launch(const char* const* args,int output,bool=false){
    if(strstr(args[0],"Plugins/" TEST_APP "/mtyres-qnx")){
        assert(!tyre_running&&!strcmp(args[1],"--udp-port")&&!strcmp(args[2],TEST_TYRE_PORT)&&!args[3]);
        tyre_running=true;++tyre_starts;return kTyrePid;
    }
    if(strstr(args[0],"Plugins/" TEST_APP "/mdrive-health-qnx")){
        assert(!health_running&&output>=0&&!strcmp(args[1],"--host"));
        ++health_starts;
        if(health_reply)assert(write(output,health_reply,strlen(health_reply))==(ssize_t)strlen(health_reply));
        else{health_running=true;health_hold=dup(output);}
        return kHealthPid;
    }
    assert(strstr(args[0],"Plugins/" TEST_APP "/mboost-collector-qnx")&&!side_running);
    side_args[0]=0;
    for(unsigned i=1;args[i];++i){strcat(side_args,args[i]);strcat(side_args," ");}
    side_running=true;++side_starts;return kSidePid;
}
static inline void reap_worker(pid_t& child){if((child==kSidePid&&!side_running)||(child==kHealthPid&&!health_running)||(child==kTyrePid&&!tyre_running))child=-1;}
#define DEBUG_TRACE_H
static char last_trace[256];
static unsigned trace_count=0;
static inline void trace_event(const char*,const char* e){snprintf(last_trace,sizeof last_trace,"%s",e);++trace_count;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MDRIVE_DATA_DIR "build/test-mdrive-data"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#ifdef TEST_MTYRES
#include "../src/mtyres.cpp"
#else
#include "../src/mdrive.cpp"
#endif
#undef class

static int sender=-1;
static void send_side(double volts,double oil){
    bd_frame f;memset(&f,0,sizeof f);
    f.seq=1;f.sent_ms=bd_mono_ms();
    f.value[BD_BATTERY]=volts;f.value[BD_OIL_TEMP]=oil;f.value[BD_COOLANT]=95;f.value[BD_BOOST]=14.5;
    f.valid=(1u<<BD_BATTERY)|(1u<<BD_OIL_TEMP)|(1u<<BD_COOLANT)|(1u<<BD_BOOST);
    char data[BD_MAX_PACKET];
    const int n=bd_encode(&f,data,sizeof data);assert(n>0);
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(kSidePort);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,data,n,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==n);
    usleep(500);
}
static void open_page(MDrive* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+300);}
static void leave_page(MDrive* app,unsigned page){app->event(page,1,false);app->event(page,11,false);app->advance(hmi_test_now+300);}
static void press(MDrive* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(MDrive* app,unsigned ms=300){app->advance(hmi_test_now+ms);}
static const char* text(MDrive* app,unsigned model){app->fillTexts(app->view_);return app->text_[model-kFirstText];}
// The strip (2026-12-18): one iDrive page; strip button k shows view 100 + k.
__attribute__((unused)) static void show(MDrive* app,unsigned view){press(app,kStrip0+view-100u);tick(app);assert(app->view_==view);}
// Options (2026-12-24): the Tyres button opens it, button n steps setting n, its button goes back.
static void option(MDrive* app,unsigned n,unsigned times=1){
    press(app,kButton);tick(app);assert(app->view_==kOptionsView);
    for(unsigned i=0;i<times;++i){press(app,kOpt0+n);tick(app);}
    press(app,kButton);tick(app);assert(app->view_==104u);
}
static const char* saved(){
    static char line[96];line[0]=0;
    FILE* f=fopen(TEST_UNITS,"r");assert(f&&fgets(line,sizeof line,f));fclose(f);
    return line;
}
static void save_line(const char* line){FILE* f=fopen(TEST_UNITS,"w");assert(f);fputs(line,f);fclose(f);}
static void send_tyres(unsigned seq,const uint16_t* pr,const uint16_t* te){
    tyre_frame f;memset(&f,0,sizeof f);f.magic=TYRE_FRAME_MAGIC;f.seq=seq;f.have_status=f.have_press=f.have_temp=1;f.status[2]=0x20;
    memcpy(f.press,pr,sizeof f.press);memcpy(f.temp,te,sizeof f.temp);
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(kTyrePort);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)sizeof f);usleep(500);
}
static bool asked_for(uint64_t mask){char want[48];snprintf(want,sizeof want,"--signals %llu ",(unsigned long long)mask);return strstr(side_args,want)!=0;}
static void cds(MDrive* app,unsigned i,const char* t){app->cdsValue(i,t,app->nowMs());}
static MDrive* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MDrive* app=static_cast<MDrive*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

#ifdef MTYRES_APP
// MTyres (owner 2026-12-25): the same source as an app of its own. It opens straight on Tyres with its reader and the
// collector for the six side readings, under its own name, ports and settings file; the button is Options / Back;
// there is no strip, and nothing of MDrive's other views runs. The shared logic itself is checked in the MDrive build.
int main(){
    signal(SIGPIPE,SIG_IGN);
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    mkdir("build/test-mdrive-data",0755);
    rmdir(TEST_UNITS ".tmp");
    save_line("1 1\n");   // the first MTyres' own settings file (two values) still loads
    assert(!strcmp(kDash.app,"MTyres")&&strstr(kDash.pack,"Plugins/MTyres/MTyres_screen.pak")&&!strcmp(pluginAppInfo.name,"MTyres")&&kFsPlaces==2u+kOptCount&&kStripPlaces==0u);
    assert(kSidePort==42932u&&kTyrePort==42938u&&kTyrePort!=TYRE_FRAME_PORT);   // not MDrive's: both apps can be installed
    MDrive* app=make();
    const unsigned writes=hmi_test_write_count;
    assert(app->fahrenheit_&&app->psi_&&app->tyreCold_==kColdLimit.def&&app->tyreLow_==kLowLimit.def&&app->slots_[5]==BD_TRANS);
    assert(!tyre_running&&!side_running);   // nothing runs before the page is shown
    const uint64_t kSix=BD_BIT(BD_IAT)|BD_BIT(BD_OIL)|BD_BIT(BD_RAIL)|BD_BIT(BD_OIL_TEMP)|BD_BIT(BD_COOLANT)|BD_BIT(BD_TRANS);
    open_page(app,100u);tick(app);
    assert(app->view_==104u&&tyre_running&&tyre_starts==1&&side_running&&asked_for(kSix));
    assert(!strcmp(text(app,kTButton),"Options")&&!strcmp(text(app,kTStatus),"Waiting for the car"));
    assert(app->tileImage(0)==kFsTileImage0&&app->tileImage(kOptPlace0)==kFsBlank&&kOptPlace0==1u);   // place 0 is the button
    {const uint16_t pr[4]={24,24,17,35},te[4]={100,101,78,79};send_tyres(1,pr,te);}
    send_side(13.9,100);tick(app);
    assert(!strcmp(text(app,kTPress0),"35")&&!strcmp(text(app,kTTemp0),"140\xb0" "F")&&app->tyreUnitImage()==kTyreUnitPsi);
    assert(app->tyrePressImage(2,app->nowMs())==kTyrePressBand0+1u&&app->tyrePressImage(3,app->nowMs())==kTyrePressBand0+2u);
    assert(!strcmp(text(app,kTSideName0+3u),"Oil temp")&&!strcmp(text(app,kTSideValue0+3u),"212")&&!strcmp(text(app,kTSideValue0),"--"));
    press(app,kButton);tick(app);
    assert(app->view_==kOptionsView&&!strcmp(text(app,kTButton),"Back")&&app->tileImage(kOptPlace0+11u)==kFsTileImage0+kOptPlace0+11u);
    assert(!strcmp(text(app,kTOpt0+1u),"psi"));
    press(app,kOpt0+1u);tick(app);
    assert(!strcmp(text(app,kTOpt0+1u),"bar")&&!strcmp(saved(),"1 0 25 80 18 32 3 6 5 9 7 4\n"));
    press(app,kOpt0+6u);tick(app);assert(app->slots_[0]==BD_TRANS);
    press(app,kButton);tick(app);tick(app);tick(app);
    assert(app->view_==104u&&tyre_starts==1&&side_running&&asked_for((kSix&~BD_BIT(BD_IAT))|BD_BIT(BD_TRANS)));
    option(app,0u);assert(!app->fahrenheit_&&tyre_starts==1);   // a visit to Options leaves the reader running
    press(app,kDefaults);tick(app);
    assert(!strcmp(saved(),"0 0 25 80 18 32 3 6 5 9 7 4\n"));
    // Nothing of G-Force, Dyno, Record or Health: no value kept, no recording, no helper, nothing drawn for them.
    assert(!app->log_&&health_starts==0&&app->dotImageShown()==kFsBlank&&app->dyno_.peak_kw==0&&app->graphAt_==0);
    assert(hmi_test_write_count==writes);   // and nothing ever went to iDrive
    // Left open: while the engine runs the car is in use; parked, reader and collector stop after ten minutes; and with the page.
    cds(app,kRpm,"{\"RPMSpeed\":780}");tick(app,300000);cds(app,kRpm,"{\"RPMSpeed\":780}");tick(app,300001);
    assert(tyre_running&&side_running&&app->dyno_.peak_kw==0);
    tick(app,300000);tick(app,300001);
    assert(!tyre_running&&!side_running);
    press(app,kRaw);tick(app,5000);assert(tyre_running&&side_running);press(app,kRaw);tick(app);
    leave_page(app,100u);tick(app);
    assert(!tyre_running&&!side_running);
    tick(app,1000);assert(!app->tickRunning_);
    app->shutdown();
    puts("mtyres page: ok");
    return 0;
}
#else
int main(){
    signal(SIGPIPE,SIG_IGN);
    assert(kDotModel<kFsTileModel0||kDotModel>=kFsRingModel0+kFsPlaces);
    // A look adds a model of its own (tools/menu_look.py BEHIND) and a screen file holds fewer than 255
    // (tools/fs_pack.py): at 254 no MDrive look could be built (2026-12-25). The four tyres' unit is one picture now.
    assert(kDashModelCount<=251u&&kTyreUnitModel);
    assert(kColModel0>=kFsRingModel0+kFsPlaces);
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    mkdir("build/test-mdrive-data",0755);
    MDrive* app=make();
    const unsigned writes=hmi_test_write_count;

    // G-Force: values, peaks, dot; the collector does not run here
    open_page(app,100u);tick(app);
    assert(!side_running);
    assert(!strcmp(text(app,kTGLat),"--")&&!strcmp(text(app,kTStatus),"Waiting for the car"));
    assert(app->dotImage(app->nowMs())==kFsBlank);
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":-9.80665}}");
    assert(strstr(last_trace,"cds driving.acceleration="));
    assert(!strcmp(text(app,kTGLat),"0.50")&&!strcmp(text(app,kTGLon),"-1.00"));
    assert(!strcmp(text(app,kTGPeak0+1u),"0.00"));   // one sample is not a peak yet (2026-12-23)
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":-9.80665}}");cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":-9.80665}}");
    assert(!strcmp(text(app,kTGPeak0+1u),"0.50")&&!strcmp(text(app,kTGPeak0+3u),"1.00"));
    assert(kDotSteps==25u);
    assert(app->dotImage(app->nowMs())==kDot0+(12u-8u)*kDotSteps+(12u+4u));   // 0.5 g right, 1 g braking (up: owner 2026-12-18)
    // the peak marks: right at 0.5 g (4 steps), brake at 1 g (8 steps), none left or under acceleration
    assert(app->markImage(1u)==kMark0+12u+3u&&app->markImage(3u)==kMark0+36u+7u);
    assert(app->markImage(0u)==kFsBlank&&app->markImage(2u)==kFsBlank);
    // the trail: where the dot was before, newest first, while the screen is up
    tick(app);
    assert(app->ghostImage(0u)==kFsBlank);
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":0,\"longitudinal\":0}}");tick(app);
    assert(app->ghostImage(0u)==kGhost0+(12u-8u)*kDotSteps+(12u+4u)&&app->ghostImage(1u)==kFsBlank);
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":1.2258,\"longitudinal\":0}}");tick(app);   // 0.125 g right: one step
    assert(app->dotImage(app->nowMs())==kDot0+12u*kDotSteps+13u);
    assert(app->ghostImage(0u)==kGhost0+12u*kDotSteps+12u&&app->ghostImage(1u)==kGhost0+(12u-8u)*kDotSteps+(12u+4u));
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":40,\"longitudinal\":40}}");   // off the scale: on the ring, not in the corner
    assert(app->dotImage(app->nowMs())==kDot0+20u*kDotSteps+20u);   // accelerating is at the bottom; 1.5 g at 45 degrees = 8.5 steps each way
    // a reading that rounds to nothing never shows a minus sign
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":-0.04,\"longitudinal\":-0.04}}");
    assert(!strcmp(text(app,kTGLat),"0.00")&&!strcmp(text(app,kTGLon),"0.00"));
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":-9.80665}}");cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":-9.80665}}");cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":-9.80665}}");
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":40,\"longitudinal\":40}}");
    // iDrive's own "no value" (emulator, 2026-12-16) is not a reading: no value, no peak, and it ends an earlier one
    {const md_gforce before=app->g_;
     cds(app,kAccel,"{\"acceleration\":{\"lateral\":65535.00,\"longitudinal\":65535.00}}");
     assert(!strcmp(text(app,kTGLat),"--")&&!strcmp(text(app,kTStatus),"Waiting for the car")&&app->dotImage(app->nowMs())==kFsBlank);
     cds(app,kAccel,"{\"acceleration\":{\"lateral\":1,\"longitudinal\":65535.00}}");
     assert(!memcmp(&before,&app->g_,sizeof before));
     cds(app,kTorque,"{\"torque\":65535}");cds(app,kRpm,"{\"RPMSpeed\":65535}");
     cds(app,kSpeed,"{\"speedActual\":65535}");
     for(unsigned i=kTorque;i<kCdsCount;++i)assert(!app->fresh(i,app->nowMs()));
     assert(app->dyno_.peak_kw==0);
     cds(app,kTorque,"{\"torque\":-35}");assert(app->fresh(kTorque,app->nowMs()));   // overrun is a real value
     cds(app,kTorque,"{\"torque\":-1}");assert(app->fresh(kTorque,app->nowMs()));}   // so is -1 (car 2026-12-19, idle)
    // trace is rate-limited per property
    const unsigned traced=trace_count;
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":0,\"longitudinal\":0}}");
    assert(trace_count==traced);
    // raw view
    press(app,kRaw);tick(app);
    assert(!strcmp(text(app,kTRaw),"driving.acceleration: {\"acceleration\":{\"lateral\":0,\"longitudinal\":0}}"));
    press(app,kRaw);tick(app);assert(!text(app,kTRaw)[0]);
    // Reset peaks (only while the page itself has focus)
    app->event(100u,1,false);press(app,kButton);tick(app);
    assert(app->g_.peak_brake>0.9);
    app->event(100u,1,true);press(app,kButton,50);tick(app);
    assert(app->g_.peak_brake==0&&app->ghostImage(0u)==kFsBlank&&app->markImage(3u)==kFsBlank);   // the trail and marks go too
    // standing still: the car's resting offset is taken off (car 2026-12-19: parked showed 0.03 g / 0.06 g)
    cds(app,kSpeed,"{\"speedActual\":0}");
    for(int i=0;i<20;++i)cds(app,kAccel,"{\"acceleration\":{\"lateral\":0.25,\"longitudinal\":0.58}}");
    assert(!strcmp(text(app,kTGLat),"0.00")&&!strcmp(text(app,kTGLon),"0.00"));
    cds(app,kSpeed,"{\"speedActual\":40}");
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":5.153325,\"longitudinal\":0.58}}");
    assert(!strcmp(text(app,kTGLat),"0.50")&&!strcmp(text(app,kTGLon),"0.00"));
    cds(app,kSpeed,"{\"speedActual\":0}");   // level again: the offset follows (back to about 0 for the rest)
    for(int i=0;i<60;++i)cds(app,kAccel,"{\"acceleration\":{\"lateral\":0,\"longitudinal\":0}}");
    assert(app->g_.off_lat*app->g_.off_lat<1e-6&&app->g_.off_lon*app->g_.off_lon<1e-6);
    cds(app,kSpeed,"{\"speedActual\":40}");
    tick(app,5001);
    assert(!strcmp(text(app,kTGLat),"--"));
    leave_page(app,100u);

    {   // the Dyno's small line (review 2026-12-23: Greek was 145 bytes of 120 and was cut inside a letter)
        char o[120],a[130],b[60],c[30];
        memset(a,'x',60);a[60]=0;memset(b,'y',50);b[50]=0;memset(c,'z',20);c[20]=0;
        detailLine(o,sizeof o,a,b,c);
        assert(strlen(o)==113&&o[112]=='y');                      // the last part did not fit: left out whole
        for(int i=0;i<60;++i){a[2*i]='\xce';a[2*i+1]='\xb1';}a[120]=0;
        detailLine(o,sizeof o,a,"","");
        assert(strlen(o)==118&&(unsigned char)o[117]==0xb1);      // cut between letters, never inside one
    }
    // Dyno
    open_page(app,100u);show(app,101u);
    cds(app,kRpm,"{\"RPMSpeed\":4200}");cds(app,kTorque,"{\"torque\":350}");
    assert(!strcmp(text(app,kTNm),"350")&&!strcmp(text(app,kTRpm),"4,200"));
    assert(!strcmp(text(app,kTKw),"206"));   // 350 Nm x 4200 / 9549 = 153.9 kW = 206 hp
    assert(!strcmp(text(app,kTPeakKw),"--"));          // a peak needs three samples (2026-12-23)
    cds(app,kTorque,"{\"torque\":350}");cds(app,kTorque,"{\"torque\":350}");
    assert(!strcmp(text(app,kTPeakKw),"206")&&!strcmp(text(app,kTPeakNm),"350"));
    assert(strstr(text(app,kTRaw),"Peak 206 hp (154 kW) at 4,200 rpm   Peak 350 Nm at 4,200 rpm")==text(app,kTRaw));
    // the power graph: a column a tick (every 200 ms at most), the newest on the right, full height = the highest power seen
    assert(app->columnStep(kCols-1u)==0u);
    tick(app,250);
    assert(app->columnStep(kCols-1u)==kColSteps&&app->columnStep(kCols-2u)==0u);
    cds(app,kTorque,"{\"torque\":300}");tick(app,250);
    assert(app->columnStep(kCols-1u)==17u&&app->columnStep(kCols-2u)==kColSteps);   // 300 of 350 Nm
    cds(app,kTorque,"{\"torque\":-35}");tick(app,250);   // lifting off: the line eases down (3/4 a column), never below zero
    assert(app->columnStep(kCols-1u)==13u&&app->columnStep(kCols-3u)==kColSteps);   // 177 hp x 0.75 of 206
    tick(app,250);assert(app->columnStep(kCols-1u)==10u);
    assert(app->columnImage(kCols-1u)==kCol0+13u*(kColSteps+1u)+10u);   // its picture slopes from the column before it
    assert(app->columnImage(0u)==kCol0);
    for(int i=0;i<20;++i)tick(app,250);
    assert(app->columnStep(kCols-1u)==0u&&app->graph_[kCols-1u]==0);   // and ends at nothing
    // gentle driving after a big peak is still drawn: any power shows at least the lowest step (owner's car video, 2026-12-23)
    cds(app,kRpm,"{\"RPMSpeed\":1500}");cds(app,kTorque,"{\"torque\":10}");tick(app,250);
    assert(app->graph_[kCols-1u]>0&&app->columnStep(kCols-1u)==1u);
    cds(app,kTorque,"{\"torque\":-35}");for(int i=0;i<20;++i)tick(app,250);
    assert(app->columnStep(kCols-1u)==0u);
    // the big numbers change at most every 250 ms on the screen itself
    hmi_test_now+=300;cds(app,kRpm,"{\"RPMSpeed\":4200}");cds(app,kTorque,"{\"torque\":350}");app->fillTexts(101u,true);
    assert(!strcmp(app->text_[kTNm-kFirstText],"350"));
    hmi_test_now+=100;cds(app,kTorque,"{\"torque\":100}");app->fillTexts(101u,true);
    assert(!strcmp(app->text_[kTNm-kFirstText],"350"));
    hmi_test_now+=200;app->fillTexts(101u,true);
    assert(!strcmp(app->text_[kTNm-kFirstText],"100"));
    // torque and engine speed are a pair only when both came within a second
    press(app,kButton);tick(app,1500);
    cds(app,kRpm,"{\"RPMSpeed\":6000}");cds(app,kRpm,"{\"RPMSpeed\":6000}");cds(app,kRpm,"{\"RPMSpeed\":6000}");
    assert(app->dyno_.peak_kw==0);
    // a run: the revs climb 1500 rpm or more in one gear; shown when it ends
    assert(!strcmp(text(app,kTRuns),"--"));
    for(unsigned rpm=2000;rpm<=5000;rpm+=250){char t[40];snprintf(t,sizeof t,"{\"RPMSpeed\":%u}",rpm);
        cds(app,kTorque,"{\"torque\":350}");cds(app,kRpm,t);}
    assert(!strcmp(text(app,kTRuns),"--"));
    cds(app,kTorque,"{\"torque\":-35}");cds(app,kTorque,"{\"torque\":-35}");
    assert(!strcmp(text(app,kTRuns),"246")&&strstr(text(app,kTRaw),"Last run 246 hp, best run 246 hp"));   // 350 Nm x 5000 / 9549 = 183.3 kW
    cds(app,kRpm,"{\"RPMSpeed\":4200}");cds(app,kTorque,"{\"torque\":350}");
    press(app,kButton);tick(app);
    assert(app->dyno_.peak_kw==0&&!strcmp(text(app,kTPeakKw),"--")&&!strcmp(text(app,kTRuns),"--"));
    // idle (car 2026-12-19): torque swings below zero; never shown below 0 and no peak from it
    cds(app,kRpm,"{\"RPMSpeed\":774}");cds(app,kTorque,"{\"torque\":-9}");
    assert(!strcmp(text(app,kTNm),"0")&&!strcmp(text(app,kTKw),"0"));
    cds(app,kTorque,"{\"torque\":192}");
    assert(app->dyno_.peak_kw==0&&!strcmp(text(app,kTPeakKw),"--"));
    // lifting off at driving revs: still 0, and no bar or peak from it
    cds(app,kTorque,"{\"torque\":-35}");cds(app,kRpm,"{\"RPMSpeed\":3000}");
    assert(!strcmp(text(app,kTNm),"0")&&!strcmp(text(app,kTKw),"0"));
    assert(app->dyno_.peak_kw==0&&!strcmp(text(app,kTPeakKw),"--"));
    // standing still (owner 2026-12-23, 3 Nm in Park): 0, no peak and no graph from it; moving shows it again
    cds(app,kSpeed,"{\"speedActual\":0}");cds(app,kRpm,"{\"RPMSpeed\":3000}");
    for(int i=0;i<4;++i)cds(app,kTorque,"{\"torque\":60}");
    assert(!strcmp(text(app,kTNm),"0")&&!strcmp(text(app,kTKw),"0")&&app->dyno_.peak_kw==0);
    for(int i=0;i<40;++i){cds(app,kSpeed,"{\"speedActual\":0}");cds(app,kRpm,"{\"RPMSpeed\":3000}");cds(app,kTorque,"{\"torque\":60}");tick(app,250);}
    assert(app->graph_[kCols-1u]==0);   // whatever was drawn before has eased away
    for(int i=0;i<4;++i){cds(app,kSpeed,"{\"speedActual\":20}");cds(app,kRpm,"{\"RPMSpeed\":3000}");cds(app,kTorque,"{\"torque\":60}");tick(app,250);}
    assert(!strcmp(text(app,kTNm),"60")&&app->dyno_.peak_kw>0);
    press(app,kButton);tick(app);
    leave_page(app,100u);

    // the strip: the shown view's button lit, the others plain; no dot or bars from another view
    open_page(app,100u);show(app,101u);
    assert(app->tileImage(1u)==kFsOnImage0+1u&&app->tileImage(0u)==kFsTileImage0&&app->tileImage(3u)==kFsTileImage0+3u);
    assert(app->dotImageShown()==kFsBlank&&!strcmp(text(app,kTButton),"Reset")&&!text(app,kTGLat)[0]);
    show(app,100u);assert(app->tileImage(0u)==kFsOnImage0&&app->tileImage(1u)==kFsTileImage0+1u);
    leave_page(app,100u);
    // defaults: raw view off, peaks cleared
    press(app,kRaw);tick(app);assert(app->raw_);
    for(int i=0;i<3;++i)cds(app,kAccel,"{\"acceleration\":{\"lateral\":4.903325,\"longitudinal\":0}}");
    assert(app->g_.peak_right>0.4);
    press(app,kDefaults);tick(app);
    assert(!app->raw_&&app->g_.peak_right==0&&app->dyno_.peak_kw==0);
    assert(!side_running&&side_starts==0);   // no page but Record ever runs the collector
    assert(hmi_test_write_count==writes);   // nothing ever went to iDrive

    // Record (#46): start keeps the collector on with the wider set whatever page shows; rows 5 a second; stop
    // saves; only 5 recordings are kept.
    system("rm -rf build/test-mdrive-data/MDrive-logs");
    mkdir("build/test-mdrive-data/MDrive-logs",0755);
    for(int n=1;n<=6;++n){char p[96];snprintf(p,sizeof p,"build/test-mdrive-data/MDrive-logs/drive-%d.csv",n);FILE* o=fopen(p,"w");fputs("x\n",o);fclose(o);}
    open_page(app,100u);show(app,102u);
    assert(!strcmp(text(app,kTButton),"Start recording")&&!strcmp(text(app,kTRecState),"Not recording"));
    assert(!strcmp(text(app,kTRecSlot0),"0.0 MB")&&!strcmp(text(app,kTRecSlot0+4u),"0.0 MB"));   // the newest five of six
    app->event(100u,1,false);press(app,kButton);tick(app);assert(!app->log_);   // OPTION open: ignored
    press(app,kStrip0);tick(app);assert(app->view_==102u);   // the strip too
    app->event(100u,1,true);press(app,kButton,20);tick(app);
    assert(app->log_&&!strcmp(app->logName_,"drive-7.csv"));
    {FILE* o=fopen("build/test-mdrive-data/MDrive-logs/drive-2.csv","r");assert(!o);}   // 1 and 2 removed: 4 old + new
    {FILE* o=fopen("build/test-mdrive-data/MDrive-logs/drive-3.csv","r");assert(o);fclose(o);}
    leave_page(app,100u);tick(app,3000);
    assert(side_running);
    {char want[32];snprintf(want,sizeof want,"--signals %u ",kRecordMask);assert(strstr(side_args,want));}
    cds(app,kAccel,"{\"acceleration\":{\"lateral\":1,\"longitudinal\":2}}");
    send_side(13.9,100);
    assert(!app->builds());   // recording with the screen away: nothing is built for it (2026-12-23)
    for(int k=0;k<10;++k)tick(app,100);   // 1 s: about 5 rows
    open_page(app,100u);show(app,102u);
    assert(app->builds()&&!strncmp(text(app,kTRecState),"Recording  0:0",14));
    press(app,kButton);tick(app);
    assert(!app->log_&&!strcmp(text(app,kTRecFiles),"drive-7.csv saved"));
    remove("build/test-mdrive-data/MDrive-logs/drive-3.csv");remove("build/test-mdrive-data/MDrive-logs/drive-4.csv");
    show(app,100u);tick(app);show(app,102u);tick(app);
    assert(!strcmp(text(app,kTRecSlot0+2u),"0.0 MB")&&!strcmp(text(app,kTRecSlot0+3u),"empty")&&!strcmp(text(app,kTRecSlot0+4u),"empty"));
    leave_page(app,100u);tick(app);
    assert(!side_running);
    {FILE* o=fopen("build/test-mdrive-data/MDrive-logs/drive-7.csv","r");assert(o);char line[512];unsigned rows=0;
     assert(fgets(line,sizeof line,o)&&!strcmp(line,"seconds,g_sideways,g_forward,torque_nm,rpm_car,speed_car_kmh,Boost_bar,"
        "Engine_RPM_rpm,Speed_km_h,Intake_air_C,Coolant_C,Oil_temp_C,Throttle_pct,Timing_deg,AFR,Voltage_V\n"));
     unsigned with_values=0;double last=-1;
     while(fgets(line,sizeof line,o)){
         ++rows;const double t=atof(line);assert(t>last+0.19&&t<last+0.21+(last<0));last=t;   // every 200 ms
         if(strstr(line,",0.10,0.20,")&&strstr(line,",13.90\n"))++with_values;
     }
     fclose(o);assert(rows>=10&&with_values>=5);}

    // A forgotten recording (issue 99): it goes on for as long as the engine runs, and ends after 10 minutes without.
    open_page(app,100u);show(app,102u);press(app,kButton);tick(app);assert(app->log_&&side_running);
    leave_page(app,100u);
    for(int k=0;k<70;++k){cds(app,kRpm,"{\"RPMSpeed\":780}");tick(app,10000);}
    assert(app->log_&&side_running);
    for(int k=0;k<62;++k){cds(app,kRpm,"{\"RPMSpeed\":0}");cds(app,kSpeed,"{\"speedActual\":0}");send_side(12.1,40);tick(app,10000);}
    assert(!app->log_&&!side_running);
    open_page(app,100u);show(app,102u);assert(strstr(text(app,kTRecFiles)," saved"));
    show(app,100u);leave_page(app,100u);tick(app);
    puts("MDrive: a recording ends by itself 10 minutes after the engine.");

    // Tyres (2026-12-21, owner: MTyres merged into MDrive): the fifth strip view. Its reader runs only while it is
    // shown; iDrive's own scaling (raw / 10 bar, raw - 40 C, FL FR RL RR); a red frame where the car flags a wheel;
    // the button changes the units; raw words with "Show car's raw values"; no frame for 10 s: "--".
    unlink("build/test-mdrive-data/MDrive-tyre-units");
    rmdir("build/test-mdrive-data/MDrive-tyre-units.tmp");   // left by a run that stopped in the "cannot be written" part below
    open_page(app,100u);show(app,100u);tick(app);
    assert(!tyre_running);
    show(app,104u);tick(app);
    assert(tyre_running&&tyre_starts==1&&app->tileImage(4)==kFsOnImage0+4);
    assert(!strcmp(text(app,kTPress0),"--")&&!strcmp(text(app,kTStatus),"Waiting for the car"));
    assert(!strcmp(text(app,kTButton),"Options"));
    {tyre_frame f;memset(&f,0,sizeof f);f.magic=TYRE_FRAME_MAGIC;f.seq=1;f.have_status=f.have_press=f.have_temp=1;
     f.status[2]=0xA0;f.status[3]=0x22;   // warning, FL flagged
     const uint16_t pr[4]={24,24,25,25},te[4]={100,101,78,79};memcpy(f.press,pr,sizeof pr);memcpy(f.temp,te,sizeof te);
     struct sockaddr_in to;memset(&to,0,sizeof to);
     to.sin_family=AF_INET;to.sin_port=htons(TYRE_FRAME_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
     assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)sizeof f);usleep(500);}
    tick(app);
    assert(!strcmp(text(app,kTPress0),"2.4")&&!strcmp(text(app,kTPress0+3u),"2.5"));
    assert(!strcmp(text(app,kTTemp0),"60\xb0" "C")&&!strcmp(text(app,kTTemp0+2u),"38\xb0" "C")&&!text(app,kTStatus)[0]);
    assert(app->cornerImage(0,app->nowMs())==kCornerRed&&app->cornerImage(1,app->nowMs())==kFsBlank);
    assert(app->tyreUnitImage()==kTyreUnitBar);
    // the line under each tyre: 60 C good, 38 C good, and (below) cold / hot / no value
    assert(app->tyreBandImage(0,app->nowMs())==kTyreBand0+2u&&app->tyreBandImage(2,app->nowMs())==kTyreBand0+2u);
    {tyre_frame f;memset(&f,0,sizeof f);f.magic=TYRE_FRAME_MAGIC;f.seq=2;f.have_status=f.have_press=f.have_temp=1;f.status[2]=0x20;
     const uint16_t pr[4]={24,24,0,0xFFFF},te[4]={50,125,0,0xFFFF};memcpy(f.press,pr,sizeof pr);memcpy(f.temp,te,sizeof te);
     struct sockaddr_in to;memset(&to,0,sizeof to);
     to.sin_family=AF_INET;to.sin_port=htons(TYRE_FRAME_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
     assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)sizeof f);usleep(500);
     tick(app);
     assert(app->tyreBandImage(0,app->nowMs())==kTyreBand0+1u&&app->tyreBandImage(1,app->nowMs())==kTyreBand0+3u);   // 10 C cold, 85 C hot
     // the user's own limits (owner 2026-12-23): OPTION steps each one, the line under the car says them, they are kept
     assert(!strcmp(text(app,kTRaw),"Cold below 25\xb0" "C, hot above 80\xb0" "C   Low below 1.8 bar, high above 3.2 bar"));
     press(app,kTyreCold);tick(app);press(app,kTyreHot);tick(app);   // one press is acted on per tick
     assert(!strcmp(text(app,kTRaw),"Cold below 30\xb0" "C, hot above 85\xb0" "C   Low below 1.8 bar, high above 3.2 bar"));
     assert(app->tyreBandImage(1,app->nowMs())==kTyreBand0+2u);   // 85 C is not above 85: good now
     assert(!strcmp(saved(),"0 0 30 85 18 32 3 6 5 9 7 4\n"));
     press(app,kTyreCold);tick(app);press(app,kTyreCold);tick(app);assert(!strncmp(text(app,kTRaw),"Cold below 40",13));   // 35, then 40: OPTION steps up
     press(app,kDefaults);tick(app);
     assert(!strcmp(text(app,kTRaw),"Cold below 25\xb0" "C, hot above 80\xb0" "C   Low below 1.8 bar, high above 3.2 bar")&&app->tyreBandImage(1,app->nowMs())==kTyreBand0+3u);
     // both words 0: no sensor value, not "0.0 bar, -40 C"
     assert(!strcmp(text(app,kTPress0+2u),"--")&&!strcmp(text(app,kTTemp0+2u),"--")&&app->tyreBandImage(2,app->nowMs())==kTyreBand0);
     assert(!strcmp(text(app,kTPress0+3u),"2.5")&&!strcmp(text(app,kTTemp0+3u),"39\xb0" "C"));   // FFFF: the value before stays
     // after a gap with no frames, "the value before" is gone: FFFF shows "--", not a number from before the gap
     tick(app,10001);f.seq=3;
     assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)sizeof f);usleep(500);
     tick(app);
     assert(!strcmp(text(app,kTPress0),"2.4")&&!strcmp(text(app,kTPress0+3u),"--")&&!strcmp(text(app,kTTemp0+3u),"--"));
     const uint16_t pr2[4]={24,24,25,25},te2[4]={100,101,78,79};memcpy(f.press,pr2,sizeof pr2);memcpy(f.temp,te2,sizeof te2);f.seq=4;
     assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==(ssize_t)sizeof f);usleep(500);
     tick(app);}
    option(app,1u);   // Options' Pressure: psi (the button itself opens Options since 2026-12-24)
    assert(app->tyreUnitImage()==kTyreUnitPsi);
    assert(!strcmp(text(app,kTPress0),"35")&&!strcmp(text(app,kTButton),"Options"));
    option(app,1u);assert(!app->psi_);option(app,1u);   // bar, psi again
    press(app,kTyreTemp);tick(app);   // OPTION: F (owner 2026-12-23: the two units are set apart)
    assert(!strcmp(text(app,kTTemp0),"140\xb0" "F"));
    assert(!strcmp(saved(),"1 1 25 80 18 32 3 6 5 9 7 4\n"));
    press(app,kRaw);tick(app);
    assert(!strcmp(text(app,kTPress0),"24")&&!strcmp(text(app,kTTemp0),"100")&&app->tyreUnitImage()==kFsBlank);   // raw words: no unit
    press(app,kRaw);tick(app);
    show(app,100u);tick(app);
    assert(!tyre_running&&app->cornerImage(0,app->nowMs())==kFsBlank);   // another view: reader stopped, no frames
    show(app,104u);tick(app,10001);
    assert(tyre_running&&tyre_starts==2&&!strcmp(text(app,kTPress0),"--"));
    press(app,kDefaults);tick(app);
    assert(!strcmp(saved(),"0 0 25 80 18 32 3 6 5 9 7 4\n"));

    // Side readings (owner 2026-12-24): three down each side of the car, from the collector, which runs with those
    // six while Tyres is shown. A reading the car does not give shows "--"; no tyre sensors (as here) changes nothing.
    const uint64_t kSix=BD_BIT(BD_IAT)|BD_BIT(BD_OIL)|BD_BIT(BD_RAIL)|BD_BIT(BD_OIL_TEMP)|BD_BIT(BD_COOLANT)|BD_BIT(BD_TRANS);
    assert(side_running&&asked_for(kSix));
    assert(!strcmp(text(app,kTSideName0),"Intake air")&&!strcmp(text(app,kTSideName0+5u),"Trans temp"));
    assert(!strcmp(text(app,kTSideValue0+3u),"--")&&!strcmp(text(app,kTSideUnit0+3u),"\xb0" "C")&&!strcmp(text(app,kTSideUnit0+1u),"bar"));
    send_side(13.9,100);tick(app);
    assert(!strcmp(text(app,kTSideValue0+3u),"100")&&!strcmp(text(app,kTSideValue0+4u),"95")&&!strcmp(text(app,kTSideValue0),"--"));
    assert(!strcmp(text(app,kTPress0),"--"));
    // Options: the Tyres button opens it (view 105; Tyres stays lit, the reader and the collector keep running), there
    // the button is Back. Each of its twelve buttons steps one setting, round again after the last; all are kept.
    press(app,kOpt0+1u);tick(app);assert(!app->psi_&&app->tileImage(kOptPlace0)==kFsBlank);   // not on Options: not drawn, does nothing
    press(app,kOptDir);tick(app);assert(!app->optDown_&&app->tileImage(kOptPlace0+kOptCount)==kFsBlank);
    assert(app->placeShown(5u)&&!app->placeShown(kOptPlace0+11u)&&!app->placeShown(kOptPlace0+kOptCount));   // nor is the knob's ring
    {const unsigned starts=side_starts;
     press(app,kButton);tick(app);
     assert(app->view_==kOptionsView&&!strcmp(text(app,kTButton),"Back")&&!text(app,kTPress0)[0]);
     assert(app->tileImage(4)==kFsOnImage0+4&&app->tileImage(kOptPlace0+11u)==kFsTileImage0+kOptPlace0+11u&&app->placeShown(kOptPlace0));
     assert(app->cornerImage(0,app->nowMs())==kFsBlank&&tyre_running&&tyre_starts==2&&side_running);
     static const char* const before[12]={"\xb0" "C","bar","77\xb0" "F","176\xb0" "F","26 psi","46 psi","Intake air","Oil pressure",
                                          "Rail pressure","Oil temp","Coolant","Trans temp"};
     static const char* const after[12]={"\xb0" "F","psi","86\xb0" "F","185\xb0" "F","28 psi","48 psi","Trans temp","Coolant",
                                         "Oil pressure","Voltage","Active ethanol","Rail pressure"};
     assert(!strcmp(text(app,kTOpt0+2u),"25\xb0" "C")&&!strcmp(text(app,kTOpt0+4u),"1.8 bar")&&!strcmp(text(app,kTOpt0+5u),"3.2 bar"));
     for(unsigned n=0;n<kOptCount;++n){
         assert(!strcmp(text(app,kTOpt0+n),before[n]));
         press(app,kOpt0+n);tick(app);
         assert(!strcmp(text(app,kTOpt0+n),after[n]));
     }
     assert(!strcmp(saved(),"1 1 30 85 19 33 4 7 6 10 8 5\n"));   // limits step by 5 C and by 0.1 bar (owner 2026-12-25)
     app->event(100u,1,false);press(app,kOpt0);tick(app);assert(app->fahrenheit_);app->event(100u,1,true);   // OPTION open: ignored
     // "Change: up / down" beside Back (owner 2026-12-25) turns the way all twelve step; it is not saved.
     assert(!strcmp(text(app,kTOptDir),"Change: up")&&app->tileImage(kOptPlace0+kOptCount)==kFsTileImage0+kOptPlace0+kOptCount);
     app->event(100u,1,false);press(app,kOptDir);tick(app);assert(!app->optDown_);app->event(100u,1,true);   // OPTION open: ignored
     press(app,kOptDir);tick(app);assert(!strcmp(text(app,kTOptDir),"Change: down")&&!strcmp(saved(),"1 1 30 85 19 33 4 7 6 10 8 5\n"));
     press(app,kOpt0+4u);tick(app);assert(!strcmp(text(app,kTOpt0+4u),"26 psi")&&app->tyreLow_==18);
     press(app,kOpt0+6u);tick(app);assert(!strcmp(text(app,kTOpt0+6u),"Intake air"));
     press(app,kOpt0);tick(app);press(app,kOpt0);tick(app);assert(app->fahrenheit_);                     // the two-way ones just change over
     app->slots_[0]=0u;press(app,kOpt0+6u);tick(app);assert(app->slots_[0]==BD_COUNT-1u);                 // before the first reading: the last
     // A step that would put low at or above high (cold at or above hot) is passed over: on to the next value that fits.
     app->tyreLow_=39;app->tyreHigh_=40;
     press(app,kOpt0+5u);tick(app);assert(app->tyreHigh_==50);                                            // down: 39...15 do not fit, round to 5.0
     app->tyreHigh_=40;press(app,kOpt0+4u);tick(app);assert(app->tyreLow_==38);
     app->tyreCold_=35;app->tyreHot_=40;press(app,kOpt0+3u);tick(app);assert(app->tyreHot_==130);
     press(app,kOptDir);tick(app);assert(!app->optDown_);
     app->tyreLow_=39;press(app,kOpt0+4u);tick(app);assert(app->tyreLow_==10);                            // up: 4.0 does not fit under 4.0, round to 1.0
     app->tyreHot_=40;press(app,kOpt0+2u);tick(app);assert(app->tyreCold_==0);                            // 40, 45, 50 do not fit under 40
     app->tyreLow_=40;app->tyreHigh_=50;press(app,kOpt0+5u);tick(app);assert(app->tyreHigh_==41);         // 5.0 is the last: round to the first above low
     for(unsigned i=0;i<31u;++i){press(app,kOpt0+4u);tick(app);}assert(app->tyreLow_==40);                // 1.0 ... 4.0: every tenth, round again
     app->tyreCold_=30;app->tyreHot_=85;app->tyreLow_=18;app->tyreHigh_=33;
     press(app,kOpt0+3u);tick(app);press(app,kOpt0+5u);tick(app);assert(app->tyreHot_==90&&app->tyreHigh_==34);
     app->slots_[0]=BD_COUNT-1u;press(app,kOpt0+6u);tick(app);assert(!strcmp(text(app,kTOpt0+6u),"Boost"));   // the last reading: the first again
     app->slots_[0]=BD_TRANS;
     press(app,kOptDir);tick(app);assert(app->optDown_);   // left on "down": the next visit starts on "up" again (below)
     assert(side_starts==starts&&asked_for(kSix));   // the collector is left alone while the readings are being chosen
     press(app,kButton);tick(app);tick(app);tick(app);
     assert(app->view_==104u&&side_running&&side_starts==starts+1u);   // back on Tyres: one restart with the new six
     assert(asked_for(BD_BIT(BD_TRANS)|BD_BIT(BD_COOLANT)|BD_BIT(BD_OIL)|BD_BIT(BD_BATTERY)|BD_BIT(BD_ETHANOL)|BD_BIT(BD_RAIL)));
     press(app,kButton);tick(app);assert(!app->optDown_&&!strcmp(text(app,kTOptDir),"Change: up"));
     press(app,kButton);tick(app);assert(app->view_==104u&&!text(app,kTOptDir)[0]&&side_starts==starts+1u);}
    send_side(13.9,100);tick(app);
    assert(!strcmp(text(app,kTSideName0+3u),"Voltage")&&!strcmp(text(app,kTSideValue0+3u),"13.9")&&!strcmp(text(app,kTSideUnit0+3u),"V"));
    assert(!strcmp(text(app,kTSideValue0+1u),"203")&&!strcmp(text(app,kTSideUnit0+1u),"\xb0" "F")&&!strcmp(text(app,kTSideUnit0+2u),"psi"));
    assert(!strcmp(text(app,kTRaw),"Cold below 86\xb0" "F, hot above 194\xb0" "F   Low below 26 psi, high above 49 psi"));
    // The line under each pressure (limits 1.8 and 3.4 bar now): nothing without a value, amber below the low
    // limit, green from it to the high one, red above.
    assert(app->tyrePressImage(0,app->nowMs())==kFsBlank);
    {const uint16_t pr[4]={17,18,34,35},te[4]={100,101,78,79};send_tyres(10,pr,te);tick(app);}
    assert(app->tyrePressImage(0,app->nowMs())==kTyrePressBand0+1u&&app->tyrePressImage(1,app->nowMs())==kTyrePressBand0);
    assert(app->tyrePressImage(2,app->nowMs())==kTyrePressBand0&&app->tyrePressImage(3,app->nowMs())==kTyrePressBand0+2u);
    {const uint16_t pr[4]={0,18,34,35},te[4]={0,101,78,79};send_tyres(11,pr,te);tick(app);}
    assert(app->tyrePressImage(0,app->nowMs())==kFsBlank);   // no sensor value
    // "All back to default" resets every one of them.
    press(app,kDefaults);tick(app);
    assert(!strcmp(saved(),"0 0 25 80 18 32 3 6 5 9 7 4\n")&&!strcmp(text(app,kTSideName0),"Intake air"));
    assert(app->tyrePressImage(3,app->nowMs())==kTyrePressBand0+2u);   // 3.5 bar is above 3.2 too
    tick(app);tick(app);assert(side_running&&asked_for(kSix));
    // Settings files of the versions before load, with the defaults for what they lack; readings the collector does not know: the defaults.
    save_line("1 0\n");app->loadUnits();
    assert(app->fahrenheit_&&!app->psi_&&app->tyreCold_==kColdLimit.def&&app->tyreLow_==kLowLimit.def&&app->slots_[5]==BD_TRANS);
    save_line("0 1 30 90\n");app->loadUnits();
    assert(!app->fahrenheit_&&app->psi_&&app->tyreCold_==30&&app->tyreHot_==90);
    assert(app->tyreLow_==kLowLimit.def&&app->tyreHigh_==kHighLimit.def&&app->slots_[0]==BD_IAT);
    save_line("1 1 30 90 20 34 4 7 6 10 8 5\n");app->loadUnits();
    assert(app->tyreLow_==20&&app->tyreHigh_==34&&app->slots_[0]==BD_TRANS&&app->slots_[5]==BD_RAIL);
    save_line("0 0 0 130 10 50 3 6 5 9 7 4\n");app->loadUnits();   // the widest limits (2026-12-25)
    assert(app->tyreCold_==0&&app->tyreHot_==130&&app->tyreLow_==10&&app->tyreHigh_==50);
    save_line("0 0 45 40 33 33 3 6 5 9 7 4\n");app->loadUnits();   // cold not below hot, low not below high: the defaults
    assert(app->tyreCold_==25&&app->tyreHot_==80&&app->tyreLow_==18&&app->tyreHigh_==32);
    save_line("0 0 23 80 9 51 3 6 5 9 7 4\n");app->loadUnits();    // not a step, outside the range: the defaults
    assert(app->tyreCold_==25&&app->tyreHot_==80&&app->tyreLow_==18&&app->tyreHigh_==32);
    save_line("0 0 25 80 18 32 3 6 5 99 7 4\n");app->loadUnits();
    assert(app->slots_[3]==BD_OIL_TEMP&&app->slots_[0]==BD_IAT&&!app->psi_);
    save_line("0 0 25 80 18 32 3 6 5 9 7 4\n");app->loadUnits();
    // The readings are asked for on Tyres only: another view stops the collector, and a recording gets its own set
    // back when Tyres is left (and both sets while Tyres is shown).
    show(app,100u);tick(app);tick(app);
    assert(!side_running);
    show(app,102u);press(app,kButton);tick(app);tick(app);
    assert(app->log_&&side_running&&asked_for(kRecordMask));
    show(app,104u);tick(app);tick(app);
    assert(side_running&&asked_for(kRecordMask|kSix));
    show(app,102u);tick(app);tick(app);
    assert(side_running&&asked_for(kRecordMask));
    press(app,kButton);tick(app);tick(app);
    assert(!app->log_&&!side_running);
    show(app,104u);tick(app);
    assert(side_running&&asked_for(kSix));
    // Review 2026-12-24. A long translated text is kept whole here: the screen's own limit cuts it between letters.
    {char longText[220]="";for(unsigned i=0;i<100u;++i)strcat(longText,"\xc3\xa9");
     app->put(kTStatus,"%s",longText);assert(!strcmp(app->text_[kTStatus-kFirstText],longText));}
    // A units file that cannot be written is tried once, not again at every tick.
    mkdir("build/test-mdrive-data/MDrive-tyre-units.tmp",0755);
    press(app,kButton);tick(app);press(app,kOpt0+1u);tick(app);
    assert(app->psi_&&!app->unitsDirty_&&strstr(last_trace,"units_not_saved"));
    rmdir("build/test-mdrive-data/MDrive-tyre-units.tmp");
    press(app,kOpt0+1u);tick(app);press(app,kButton);tick(app);
    assert(!strcmp(saved(),"0 0 25 80 18 32 3 6 5 9 7 4\n"));
    // The Tyres view left open in a parked car: the reader stops ten minutes after the last sign of use (src/car_use.h)
    // and comes back with the next one.
    {const unsigned starts=tyre_starts;
     tick(app,300000);tick(app,300001);
     assert(!tyre_running&&!side_running);
     press(app,kRaw);tick(app,5000);
     assert(tyre_running&&tyre_starts==starts+1u&&side_running);}
    press(app,kRaw);tick(app);
    leave_page(app,100u);tick(app);
    assert(!tyre_running&&!side_running);
    // Closed, nothing waiting and no full-screen program to listen for: no tick is left running.
    tick(app,1000);assert(!app->tickRunning_);
    open_page(app,100u);leave_page(app,100u);tick(app,1000);assert(!app->tickRunning_);

    // Engine Health (2026-12-19, docs/superpowers/specs/2026-12-19-mdrive-engine-health-design.md): switching to
    // Health reads the engine once; Read again reads again; one helper at a time; 60 s without an answer stops it.
    open_page(app,100u);
    health_reply=0;
    show(app,103u);
    assert(health_starts==1&&health_running&&app->tileImage(3)==kFsOnImage0+3);
    assert(!strcmp(text(app,kTButton),"Read again")&&!strcmp(text(app,kTStatus),"Reading the engine..."));
    press(app,kButton);tick(app);assert(health_starts==1);              // still reading: no second helper
    tick(app,61000);
    assert(!health_running&&!strcmp(text(app,kTStatus),"No answer from the engine"));
    health_reply="V misfire 1 0\nV misfire 2 0\nV misfire 3 2\nV misfire 4 -\nV misfire 5 0\nV misfire 6 0\nV mil 12.34\n"
                 "V band coolant 0 90.0\nV band coolant 1 8.0\nV band coolant 2 1.0\nV band coolant 3 0.0\n"
                 "V band coolant 4 1.0\nV band oil 0 18.0\nV band oil 1 79.0\nV band oil 2 3.0\nV band oil 3 -\n"
                 "V band gearbox 0 25.0\nV band gearbox 1 74.0\nV band gearbox 2 1.0\nV band gearbox 3 0.0\n"
                 "V band gearbox 4 0.0\nOK\n";
    press(app,kButton);tick(app);tick(app);
    assert(health_starts==2);
    assert(!strncmp(text(app,kTStatus),"Read ",5)&&strstr(text(app,kTStatus),"Since the last engine software update."));
    assert(!strcmp(text(app,kTMil),"Engine light on for 12 km"));
    assert(!strcmp(text(app,kTMis0+2),"2")&&!strcmp(text(app,kTMis0),"0")&&!text(app,kTMis0+3)[0]);
    assert(app->misImage(2)==kMisBadImage0+2u&&app->misImage(0)==kMisImage0&&app->misImage(3)==kFsBlank);
    assert(!strcmp(text(app,kTBand0),"90.0 %"));
    assert(app->healthBarImage(0)==kHealthBar0+18&&app->healthBarImage(3)==kHealthBar0);
    assert(app->healthBarImage(4)==kHealthBarBad0+1);                  // above 125 C: orange, and always visible
    assert(app->healthBarImage(5)==kFsBlank&&!text(app,kTBand0+5)[0]);  // oil: one band unknown, so left off
    assert(app->healthBarImage(9)==kHealthBar0+5);                      // gearbox 0: 25 %
    show(app,100u);
    assert(app->healthBarImage(0)==kHealthBar0+18);                     // kept while away (drawn only on Health)
    health_reply="V misfire 1 -\nV mil -\nOK\n";
    show(app,103u);tick(app);
    assert(health_starts==3&&!strcmp(text(app,kTStatus),"Not available on this engine")&&!text(app,kTMil)[0]);
    health_reply="ERROR Another app is using the diagnostics\n";
    press(app,kButton);tick(app);tick(app);
    assert(health_starts==4&&!strcmp(text(app,kTStatus),"Another app is using the diagnostics"));
    // A V8 (owner 2026-12-19): more than 6 cylinders use the narrow row of 12 boxes, one per cylinder.
    health_reply="V misfire 1 0\nV misfire 2 0\nV misfire 3 0\nV misfire 4 0\nV misfire 5 0\nV misfire 6 0\n"
                 "V misfire 7 0\nV misfire 8 3\nV mil 0.00\nOK\n";
    press(app,kButton);tick(app);tick(app);
    assert(health_starts==5&&app->health_.cylinders==8);
    assert(!text(app,kTMis0)[0]&&!strcmp(text(app,kTMisN0),"0")&&!strcmp(text(app,kTMisN0+7),"3")&&!text(app,kTMisN0+8)[0]);
    assert(app->misImage(7)==kMisNBadImage0+7u&&app->misImage(0)==kMisNImage0&&app->misImage(8)==kFsBlank);
    health_reply=0;
    press(app,kButton);tick(app);assert(health_running);
    app->shutdown();
    assert(!health_running);                                            // leaving MDrive stops the helper

    puts("mdrive page: ok");
    return 0;
}
#endif
