// MShift full-screen control in the real plugin class (src/mshift.cpp, 2026-11-26): when it asks the full-screen
// program to show, and that it tells it to step aside AT ONCE (inside the handler, before any tick) for reverse,
// park distance control, another iDrive screen, focus loss, the settings pages and a hidden page; that the iDrive
// page underneath gets no writes while the layer is up; that a program that dies while up gets "--restore"; and the
// new settings (16 shift-light targets, mph / km/h) on the page. Control messages are read from the real loopback
// port; the program itself is not started (launch is a stand-in).
#include "bmw_list.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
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

static bool screen_dead=false;
static unsigned screen_launches=0,restore_launches=0,kills=0;
// Never signals a real process; the stand-in program "exits" when told to.
static int test_kill(pid_t pid,int){++kills;if(pid==4242)screen_dead=true;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){host[0]=0;return false;}
static inline pid_t launch(const char* const* args,int,bool=false){
    if (args[1] && !strcmp(args[1],"--restore")) {++restore_launches;return 4243;}
    if (!args[1]) {++screen_launches;screen_dead=false;return 4242;}
    errno=ENOENT;return -1;
}
static inline void reap_worker(pid_t& child){if(child==4243 || (child==4242 && screen_dead) || child!=4242)child=-1;}
#define DEBUG_TRACE_H
static int gear_lines;   // a closed app must not write a line to the car's storage at every gear change (125d log, 2026-12-21)
static inline void trace_event(const char*,const char* e){if(strstr(e,"driving.gear="))++gear_lines;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#ifdef HMI_RESCUE
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
#else
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){app->updateModel(id,value);}
#endif
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}

#include "../src/mshift.cpp"

static int control=-1,sender=-1;
static char last_command[64];
// Every command the plugin sent since the last call; returns how many, keeps the last one.
static unsigned commands(const char* prefix,unsigned* matching=0){
    char msg[64];unsigned n=0,m=0;ssize_t got;
    while((got=recv(control,msg,sizeof msg-1,0))>0){
        msg[got]=0;++n;strcpy(last_command,msg);
        if(!strncmp(msg,prefix,strlen(prefix)))++m;
    }
    if(matching)*matching=m;
    return n;
}
static unsigned count(const char* prefix){unsigned m;commands(prefix,&m);return m;}
static void status(unsigned state){
    screen_status s;s.magic=SCREEN_STATUS_MAGIC;s.state=state;s.seq=0;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(DRIVE_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&s,sizeof s,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof s);
    usleep(500);
}
static void frame(int rpm,int kph){
    drive_frame f;f.sampled_ms=hmi_test_now;f.rpm=rpm;f.kph=kph;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(DRIVE_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof f);
}
static void drive(bmw::PluginApp* app,uint64_t ms,int rpm=3000,int kph=80){
    const uint64_t until=hmi_test_now+ms;
    while(hmi_test_now<until){frame(rpm,kph);usleep(300);app->advance(hmi_test_now+100<until ? hmi_test_now+100 : until);}
}
static bool wrote(unsigned begin,unsigned model,unsigned image=0){
    for(unsigned i=begin;i<hmi_test_write_count;++i)
        if(hmi_test_writes[i].model==model && (!image || hmi_test_writes[i].image==image))return true;
    return false;
}

int main(){
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    control=socket(AF_INET,SOCK_DGRAM,0);assert(control>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(SCREEN_CONTROL_PORT);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(control,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(control,F_SETFL,O_NONBLOCK)==0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    MShift* shift=static_cast<MShift*>(app);
    assert(app->onInit());
    app->advance(hmi_test_now+1200);                                  // first (hidden, 1 s) tick: car data subscribed
    assert(app->cds("driving.gear","{\"gear\":1}") && app->cds("sensors.PDCStatus","{\"PDCStatus\":0}"));
    assert(gear_lines==0);app->cds("driving.gear","{\"gear\":7}");app->cds("driving.gear","{\"gear\":1}");assert(gear_lines==0);
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}"));

    // Page opens (2026-11-26, owner saw ~2 s of the old page first): the program is started on the first tick, so it
    // loads its pictures meanwhile, and told to show from kScreenShowMs (100 ms since 2026-12-13, was 300) on - not
    // after the 1.5 s settle.
    const unsigned writes_at_open=hmi_test_write_count;
    app->event(100,11,true);app->event(100,1,true);
    drive(app,50);
    assert(count("show")==0);
    drive(app,400);                                                   // hidden tick every 200 ms, then 100 ms
    assert(screen_launches==1);
    unsigned shows=count("show ");
    assert(shows>=1 && !strncmp(last_command,"show 10 0 ",10));      // default 6,500 RPM (index 10), mph
    drive(app,2000);
    assert(count("show ")>=15);
    // The plain page: MShift never writes to the iDrive page, before or during full-screen.
    assert(hmi_test_write_count==writes_at_open);
    // Up: the iDrive page underneath is not written, however the data changes.
    status(SCREEN_UP);
    drive(app,300);
    unsigned before=hmi_test_write_count;
    drive(app,2000,6800,120);
    assert(hmi_test_write_count==before && shift->screenState()==SCREEN_UP);

    // Reverse: "hide" inside the handler, nothing shown while in R; back out of R: shown again.
    commands("");
    app->cds("driving.gear","{\"gear\":2}");
    assert(count("hide")==1);
    drive(app,1500);
    assert(count("show")==0);
    status(SCREEN_DOWN);
    drive(app,1500);                                                  // a long reverse: 3 s in R
    app->cds("driving.gear","{\"gear\":1}");
    drive(app,1200);
    assert(count("show")==0);                                         // 1.5 s from LEAVING R, not from entering it
    drive(app,800);
    assert(count("show")>=3);
    status(SCREEN_UP);
    // Park distance control: same.
    app->cds("sensors.PDCStatus","{\"PDCStatus\":1}");
    assert(count("hide")==1);
    drive(app,1000);
    assert(count("show")==0);
    // Car run 2026-11-27: the PDC view had gone but the car may still report PDC on. Back on our page (focus):
    // full-screen comes back although PDC is still reported on.
    status(SCREEN_DOWN);
    app->event(100,1,false);app->event(100,1,true);
    drive(app,600);
    assert(count("show")>=1);
    status(SCREEN_UP);
    app->cds("sensors.PDCStatus","{\"PDCStatus\":0}");
    drive(app,2000);
    assert(count("show")>=5);
    // OPTION closed and the focus is back, but iDrive still names OPTION (2) and our page only a second later (750Li log
    // 2026-12-14, issues 20 and 36: the picture went away for 11 s): that is our own page, the picture stays.
    app->event(100,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":2}}");
    app->event(100,1,true);
    drive(app,2500);assert(count("show")>=1);
    count("hide");
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50037}}");
    assert(count("hide")==0);
    drive(app,1000);assert(count("show")>=1);
    // Another iDrive screen over us (camera view, Check Control, ...): hidden at once and kept hidden, even when
    // the context goes back, until our page has the focus again.
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":301}}");
    assert(count("hide")==1);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55}}");
    drive(app,2000);
    assert(count("show")==0);
    app->event(100,1,false);app->event(100,1,true);
    drive(app,2500);
    assert(count("show")>=5);
    // Focus lost (OPTION) and the settings pages: hidden at once.
    app->event(100,1,false);
    assert(count("hide")==1);
    app->event(100,1,true);drive(app,2500);
    assert(count("show")>=5);
    app->event(101,11,true);
    assert(count("hide")==1);
    app->event(101,11,false);drive(app,2500);
    assert(count("show")>=1);
    app->event(102,11,true);
    assert(count("hide")==1);
    app->event(102,11,false);drive(app,2500);
    assert(count("show")>=1);
    // The settings: km/h and 7,000 RPM reach the program in "show".
    app->event(0,97,false);app->event(0,95,false);
    drive(app,600);
    commands("");
    assert(!strncmp(last_command,"show 15 1 ",10));
    // Speed: real (default) or like the dial (owner 2026-12-22). The last number of "show" is the dial's speed in
    // km/h, -1 for the real one. The car's value is used in km/h or mph, and not at all when it cannot be this speed.
    #define LAST_IS(tail) (commands(""),strlen(last_command)>=strlen(tail) && !strcmp(last_command+strlen(last_command)-strlen(tail),tail))
    assert(app->cds("driving.speedDisplayed","{\"speedDisplayed\":86}"));
    drive(app,300);assert(LAST_IS(" -1"));                           // real speed until the button is pressed
    app->event(0,99,false);drive(app,600);assert(LAST_IS(" 86"));     // like the dial: 86 on the dial at a real 80
    app->cds("driving.speedDisplayed","{\"speedDisplayed\":53}");
    drive(app,300);assert(LAST_IS(" 85"));                           // a dial in mph: 53 mph is 85 km/h
    app->cds("driving.speedDisplayed","{\"speedDisplayed\":200}");
    drive(app,300);assert(LAST_IS(" -1"));                           // not this car's speed: the real one
    app->cds("driving.speedDisplayed","{\"speedDisplayed\":54}");
    drive(app,300);assert(LAST_IS(" 87"));
    // Above 400 is the car's "no value" (65535), not a speed: the real one. 2720 is a number whose mph sum overflowed to 82.
    app->cds("driving.speedDisplayed","{\"speedDisplayed\":2720}");
    drive(app,300);assert(LAST_IS(" -1"));
    app->cds("driving.speedDisplayed","{\"speedDisplayed\":65535}");
    drive(app,300);assert(LAST_IS(" -1"));
    app->event(0,98,false);drive(app,600);assert(LAST_IS(" -1"));     // back to real
    #undef LAST_IS

    // Leaving and reopening fast, three times (owner 2026-11-26 car run: each fast reopen took longer, ~2.9 s, as
    // the next start waited out the 5 s crash pause): a stop we asked for is no crash - no "--restore", and every
    // reopen starts the program on its first tick and shows it after 300 ms.
    status(SCREEN_UP);drive(app,300);
    for(unsigned round=0;round<3;++round){
        const unsigned launches=screen_launches;
        app->event(100,1,false);app->event(100,11,false);
        drive(app,300);
        assert(restore_launches==0);
        commands("");
        app->event(100,11,true);app->event(100,1,true);
        drive(app,250);
        assert(screen_launches==launches+1);
        drive(app,300);
        assert(count("show ")>=1);
        status(SCREEN_UP);drive(app,200);
    }

    // 2026-12-15 (owner's video: half a second of empty page before the picture): resting on MShift in the iDrive
    // list (its preview, state 106) starts the program hidden after 150 ms, so opening the page only shows it.
    {
        app->event(100,1,false);app->event(100,11,false);drive(app,300);commands("");
        const unsigned l0=screen_launches;
        app->event(106,11,true);
        drive(app,100);assert(screen_launches==l0);                      // scrolling past it: nothing started
        drive(app,150);assert(screen_launches==l0+1 && count("show")==0);// started, nothing shown
        drive(app,6000);assert(count("keep")>=4);                        // kept from its 5 s idle exit
        const unsigned k0=kills;
        app->event(106,11,false);
        drive(app,500);assert(kills==k0);                                // a press hides the preview just before the page opens
        drive(app,800);assert(kills==k0+1);                              // moved on without opening: ended
        app->event(106,11,true);drive(app,400);assert(screen_launches==l0+2);
        app->event(106,11,false);app->event(100,11,true);app->event(100,1,true);
        drive(app,50);assert(count("show")==0);
        drive(app,300);assert(screen_launches==l0+2 && count("show ")>=1);// the same program shows it
        drive(app,1500);assert(kills==k0+1);
        status(SCREEN_UP);drive(app,200);
    }
    // The program dies while up: "--restore" is launched.
    status(SCREEN_UP);drive(app,300);
    screen_dead=true;
    drive(app,300);
    assert(restore_launches==1);
    // It cannot draw (FAILED): no more "show". The plain page has no fallback gauge (owner 2026-11-26: "happy to
    // lose the backup"), so the iDrive page is still not written.
    const unsigned launches_before_crash_pause=screen_launches;
    drive(app,2500);
    assert(screen_launches==launches_before_crash_pause);              // a real crash: no relaunch for 5 s
    drive(app,3000);                                                  // relaunched after the 5 s pause
    assert(screen_launches==launches_before_crash_pause+1);
    status(SCREEN_FAILED);
    commands("");
    before=hmi_test_write_count;
    drive(app,4000,6950,100);
    assert(count("show")==0);
    assert(!wrote(before,73) && !wrote(before,56) && !wrote(before,54) && !wrote(before,70) && !wrote(before,60));
    assert(hmi_test_write_count==before);
    // Page hidden: the program is told to quit.
    app->event(100,11,false);
    assert(kills>=1);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    printf("MShift full-screen control: shows only when allowed, steps aside at once for reverse, park distance "
           "control, another iDrive screen, focus loss, settings and a hidden page; no page writes while up; "
           "restore after a crash; shown 300 ms after the page opens; the plain iDrive page is never written.\n");
    close(control);close(sender);
    return 0;
}
