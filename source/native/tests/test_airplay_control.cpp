// Airplay app control in the real plugin class (src/airplay_app.cpp, 2026-11-27): the receiver is started when the
// page opens and told "show" from 100 ms on; it is told to "hide" AT ONCE (inside the handler) for reverse, park
// distance control, another iDrive screen, focus loss and a hidden page, and stopped when the page goes; a receiver
// that stops while its picture is up gets "--restore"; the iDrive page is never written. Control messages are read
// from the real loopback port; the receiver itself is not started (launch is a stand-in).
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

static bool receiver_dead=false;
static unsigned launches=0,restores=0,kills=0;
static char last_args[256];
static int test_kill(pid_t pid,int){++kills;if(pid==4242)receiver_dead=true;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline pid_t launch(const char* const* args,int,bool=false){
    last_args[0]=0;
    for(unsigned i=0;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    if (args[1] && !strcmp(args[1],"--restore")) {++restores;return 4243;}
    if (args[1] && !strcmp(args[1],"--app")) {++launches;receiver_dead=false;return 4242;}
    errno=ENOENT;return -1;
}
static inline void reap_worker(pid_t& child){if(child==4243 || (child==4242 && receiver_dead) || child!=4242)child=-1;}
#define DEBUG_TRACE_H
static int gear_lines;   // a closed app must not write a line to the car's storage at every gear change (125d log, 2026-12-21)
static inline void trace_event(const char*,const char* e){if(strstr(e,"driving.gear="))++gear_lines;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#ifdef HMI_RESCUE
#include "../src/hmi_rescue.h"
#endif
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}

#include "../src/airplay_app.cpp"

static int control=-1,sender=-1;
static char last_command[64];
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
    struct { uint32_t magic, state, seq; } s;s.magic=0x4D534352u;s.state=state;s.seq=0;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(42880);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&s,sizeof s,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof s);
    usleep(500);
}
static void run(bmw::PluginApp* app,uint64_t ms){
    const uint64_t until=hmi_test_now+ms;
    while(hmi_test_now<until){usleep(200);app->advance(hmi_test_now+50<until ? hmi_test_now+50 : until);}
}

int main(){
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    control=socket(AF_INET,SOCK_DGRAM,0);assert(control>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(42879);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(control,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(control,F_SETFL,O_NONBLOCK)==0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    Airplay* air=static_cast<Airplay*>(app);
    assert(app->onInit());
    run(app,400);
    assert(app->cds("driving.gear","{\"gear\":3}") && app->cds("sensors.PDCStatus","{\"PDCStatus\":2}"));
    assert(gear_lines==0);app->cds("driving.gear","{\"gear\":7}");app->cds("driving.gear","{\"gear\":3}");assert(gear_lines==0);
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}"));
    assert(launches==0 && count("show")==0);                          // nothing until the page opens

    // Page opens: the receiver starts at once ("--app <dir>"), "show" from 100 ms on (2026-12-21, was 300), and keeps coming.
    app->event(100,11,true);app->event(100,1,true);
    run(app,50);
    assert(launches==1 && strstr(last_args,"--app") && count("show")==0);
    run(app,150);
    assert(count("show ")>=1);
    run(app,1000);
    assert(count("show ")>=8);
    status(1);run(app,200);
    assert(air->pictureState()==1);

    // Reverse: "hide" inside the handler; back 1.5 s after LEAVING reverse.
    commands("");
    app->cds("driving.gear","{\"gear\":2}");
    assert(count("hide")==1);
    status(0);
    run(app,1500);assert(count("show")==0);
    app->cds("driving.gear","{\"gear\":3}");
    run(app,1200);assert(count("show")==0);
    run(app,800);assert(count("show")>=3);
    status(1);
    // Park distance control: same.
    app->cds("sensors.PDCStatus","{\"PDCStatus\":1}");
    assert(count("hide")==1);
    status(0);
    run(app,1000);assert(count("show")==0);
    // Car run 2026-11-27: PDC still reported on after the PDC view went; back on the page: shown again.
    app->event(100,1,false);app->event(100,1,true);
    run(app,600);assert(count("show")>=1);
    status(1);
    app->cds("sensors.PDCStatus","{\"PDCStatus\":2}");
    run(app,2000);assert(count("show")>=3);
    status(1);
    // OPTION closed and the focus is back, but iDrive still names OPTION (2) and our page only a second later (750Li log
    // 2026-12-14, issues 20 and 36: the picture went away for 11 s): that is our own page, the picture stays.
    app->event(100,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":2}}");
    app->event(100,1,true);
    run(app,2500);assert(count("show")>=1);
    status(1);count("hide");
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50037}}");
    assert(count("hide")==0);
    run(app,1000);assert(count("show")>=1);
    // Another iDrive screen (camera, call, menu): hidden at once, kept hidden until the page has the focus again.
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":301}}");
    assert(count("hide")==1);
    status(0);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55}}");
    run(app,2000);assert(count("show")==0);
    app->event(100,1,false);app->event(100,1,true);
    run(app,600);assert(count("show")>=1);
    status(1);
    // Focus lost (OPTION, a menu): hidden at once; back 100 ms after the focus returns.
    app->event(100,1,false);
    assert(count("hide")==1);
    status(0);
    app->event(100,1,true);
    run(app,50);assert(count("show")==0);
    run(app,200);assert(count("show")>=1);
    status(1);

    // The receiver stops while its picture is up: "--restore <dir>", then no relaunch for 5 s.
    run(app,200);
    receiver_dead=true;
    run(app,300);
    assert(restores==1 && strstr(last_args,"--restore"));
    const unsigned before=launches;
    run(app,2500);assert(launches==before);
    run(app,3000);assert(launches==before+1);

    // Leaving the page: "hide" and "quit" at once, the receiver is stopped, no "--restore" (asked for).
    status(1);run(app,200);
    commands("");
    const unsigned kills_before=kills;
    app->event(100,1,false);app->event(100,11,false);
    unsigned quits;commands("quit",&quits);
    assert(quits==1 && kills>kills_before);
    run(app,500);
    assert(restores==1);
    run(app,2000);assert(count("show")==0 && launches==before+1);   // no receiver while the page is closed
    // The iDrive page is never written.
    assert(hmi_test_write_count==0);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    printf("Airplay control: receiver started with the page, shown 100 ms later, hidden at once for reverse, park "
           "distance control, another iDrive screen and focus loss, restored after a crash, stopped with the page; "
           "the iDrive page is never written.\n");
    close(control);close(sender);
    return 0;
}
