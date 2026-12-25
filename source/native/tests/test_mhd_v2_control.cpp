// MHDLive with the V2 look (2026-12-11, docs/superpowers/specs/2026-12-11-mhdlive-v2-design.md), in the real plugin
// class (src/mhdlive.cpp) with the V2 pack installed: the status line rests on "VEHICLE CONTROLS"; the worker's
// "LIVE <mV> <coolant> <oil>" line becomes the readings after a tab in "show" ("--" when unread); the DME is read
// again every 10 s while full-screen is up; a press that lands during that read waits for it instead of "Busy".
// The worker is a stand-in that answers on the plugin's pipe.
#include "bmw_list.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

uint64_t hmi_test_now=10000;
HmiTestWrite hmi_test_writes[4096];
unsigned hmi_test_write_count=0;
extern "C" int hmi_test_clock_gettime(clockid_t clock,struct timespec* out){
    uint64_t now=hmi_test_now+(clock==CLOCK_REALTIME ? 1700000000000ull : 0ull);
    out->tv_sec=now/1000;out->tv_nsec=(now%1000)*1000000;return 0;
}
// The pack opens for real (the plugin reads its version to know it is V2); MHDLive's remembered settings live in
// build/ (cleared at the start, so nothing is remembered until the plugin saves something).
static void remembered(const char* path,char (&out)[200]){snprintf(out,sizeof out,"build/test-mhd-v2-%s",strrchr(path,'/')+1);}
extern "C" int hmi_test_open(const char* path,int flags,...){
    if(strstr(path,"/ID5/MHDLive-")){   // open() itself is this function here, so through stdio
        char local[200];remembered(path,local);
        FILE* f=fopen(local,(flags&O_ACCMODE)==O_RDONLY ? "rb" : "wb");
        if(!f){errno=ENOENT;return -1;}
        int fd=dup(fileno(f));fclose(f);return fd;
    }
    FILE* f=strstr(path,".pak") ? fopen(path,"rb") : 0;
    if(!f){errno=ENOENT;return -1;}
    int fd=dup(fileno(f));fclose(f);return fd;
}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}

// The worker stand-in: what --status prints next, or (slow) keep the pipe open until the test answers.
static const char* status_reply="STATE 3 2 1\nLIVE 14200 88 92\n\n";
static bool slow=false;
static int held=-1;
static unsigned status_runs=0,map_runs=0;
static const char* map_readback=0;   // what the read after a switch reports (0: the new map)
static int test_kill(pid_t,int){return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"169.254.1.1");return true;}
static inline pid_t launch(const char* const* args,int output,bool=false){
    if (!args[1]) return 4242;                                   // the screen program
    if (!strcmp(args[1],"--restore")) return 4243;
    if (!strcmp(args[3],"--status")) {
        ++status_runs;
        if (slow) { held=dup(output); return 5000; }
        ssize_t n=write(output,status_reply,strlen(status_reply));(void)n;
    } else if (!strcmp(args[3],"--map")) {
        ++map_runs;
        char out[64];snprintf(out,sizeof out,"STATE %s 2 1\nConfirmed: Map %s\n",map_readback ? map_readback : args[4],args[4]);
        ssize_t n=write(output,out,strlen(out));(void)n;
    }
    return 5000;
}
static inline void reap_worker(pid_t& child){if(child!=4242)child=-1;}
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

#include "../src/mhdlive.cpp"

static int control=-1;
static char last_command[400];
static unsigned count(const char* prefix){
    char msg[400];unsigned m=0;ssize_t got;
    while((got=recv(control,msg,sizeof msg-1,0))>0){
        msg[got]=0;strcpy(last_command,msg);
        if(!strncmp(msg,prefix,strlen(prefix)))++m;
    }
    return m;
}
static void run(bmw::PluginApp* app,uint64_t ms){
    const uint64_t until=hmi_test_now+ms;
    while(hmi_test_now<until){usleep(200);app->advance(hmi_test_now+50<until ? hmi_test_now+50 : until);}
}
static void up(){
    int s=socket(AF_INET,SOCK_DGRAM,0);
    screen_status st;st.magic=SCREEN_STATUS_MAGIC;st.state=SCREEN_UP;st.seq=0;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(MHD_SCREEN_STATUS_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(s,&st,sizeof st,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof st);
    close(s);usleep(500);
}
static bool last_show_is(unsigned map,unsigned exhaust,unsigned cooling,const char* text){
    unsigned f,m,e,c,s;int used=0;
    count("");
    if(sscanf(last_command,"show %u %u %u %u %u %n",&f,&m,&e,&c,&s,&used)!=5)return false;
    if(strcmp(last_command+used,text))fprintf(stderr,"last show: '%s'\n",last_command+used);
    return m==map && e==exhaust && c==cooling && !strcmp(last_command+used,text);
}

int main(){
    static const char* const names[]={"current-map","exhaust","cooling","untrusted"};
    for(unsigned i=0;i<4;++i){
        char path[100],local[200];snprintf(path,sizeof path,"/ID5/MHDLive-%s",names[i]);remembered(path,local);unlink(local);
    }
    control=socket(AF_INET,SOCK_DGRAM,0);assert(control>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(MHD_SCREEN_CONTROL_PORT);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(control,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(control,F_SETFL,O_NONBLOCK)==0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    run(app,400);
    assert(app->cds("driving.gear","{\"gear\":1}") && app->cds("sensors.PDCStatus","{\"PDCStatus\":0}"));
    assert(gear_lines==0);app->cds("driving.gear","{\"gear\":7}");app->cds("driving.gear","{\"gear\":1}");assert(gear_lines==0);
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}"));

    // Page 100 opens: nothing known yet, then the page-open read brings the state and the readings.
    app->event(100,11,true);app->event(100,1,true);
    run(app,600);
    assert(last_show_is(0,0,0,"Waiting for the DME\t-- V     OIL: --     COOLANT: --"));
    up();
    run(app,1500);
    assert(status_runs==1);
    assert(last_show_is(3,2,1,"VEHICLE CONTROLS\t14.2 V     OIL: 92\xb0" "C     COOLANT: 88\xb0" "C"));

    // Read again every 10 s while it is up; an unread value shows "--".
    status_reply="STATE 3 2 1\nLIVE 12500 -999 -999\n\n";
    run(app,9000);assert(status_runs==1);
    run(app,1500);assert(status_runs==2);
    assert(last_show_is(3,2,1,"VEHICLE CONTROLS\t12.5 V     OIL: --     COOLANT: --"));

    // A press while that read is still running waits for it, then goes out (no "Busy").
    slow=true;
    run(app,10000);assert(status_runs==3 && held>=0);
    app->event(0,24,false);                                          // Map 4
    run(app,300);
    assert(map_runs==0);
    assert(!strstr(last_command,"Busy"));
    status_reply="STATE 3 2 1\nLIVE 14100 90 95\n\n";
    ssize_t n=write(held,status_reply,strlen(status_reply));(void)n;close(held);
    run(app,800);
    assert(map_runs==1);
    assert(last_show_is(4,2,1,"Accepted by DME: Map 4\t14.1 V     OIL: 95\xb0" "C     COOLANT: 90\xb0" "C"));

    // ...and the 10 s reads carry on after a press.
    slow=false;
    const unsigned runs=status_runs;
    run(app,10500);assert(status_runs==runs+1);

    // GitHub issue 28 (G30, another MHD flash): the switch works but MHD's read-back keeps the old value. The DME's
    // echo is trusted, and later reads of that setting are not believed, so the page shows what the car is doing.
    map_readback="4";
    app->event(0,22,false);                                          // Map 2
    run(app,800);
    assert(map_runs==2);
    assert(last_show_is(2,2,1,"Accepted by DME: Map 2\t14.1 V     OIL: 95\xb0" "C     COOLANT: 90\xb0" "C"));
    status_reply="STATE 4 2 1\nLIVE 14100 90 95\n\n";
    run(app,10500);
    assert(last_show_is(2,2,1,"VEHICLE CONTROLS\t14.1 V     OIL: 95\xb0" "C     COOLANT: 90\xb0" "C"));

    // Full review S8 + owner 2026-12-21: a read that ends without a LIVE line (gateway unavailable) keeps the last
    // readings, asks again after 3 s, and shows "--" once they are 20 s old.
    status_reply="STATE 0 0 0\nDiagnostic gateway unavailable\n";
    run(app,10500);
    count("");assert(strstr(last_command,"14.1 V     OIL: 95"));
    const unsigned failed=status_runs;
    run(app,3500);assert(status_runs==failed+1);
    run(app,8000);
    count("");assert(strstr(last_command,"-- V     OIL: --     COOLANT: --"));
    status_reply="STATE 4 2 1\nLIVE 14100 90 95\n\n";   // back to the reply the next part expects
    // ...and when the page is opened again later, until its own read is back (S8).
    run(app,10500);assert(last_show_is(2,2,1,"VEHICLE CONTROLS\t14.1 V     OIL: 95\xb0" "C     COOLANT: 90\xb0" "C"));
    app->event(100,11,false);run(app,2000);
    slow=true;app->event(100,11,true);app->event(100,1,true);
    run(app,1500);
    count("");assert(strstr(last_command,"-- V     OIL: --     COOLANT: --"));
    ssize_t r=write(held,status_reply,strlen(status_reply));(void)r;close(held);slow=false;
    run(app,800);
    assert(last_show_is(2,2,1,"VEHICLE CONTROLS\t14.1 V     OIL: 95\xb0" "C     COOLANT: 90\xb0" "C"));

    // Review 2026-12-24: a worker that prints more than the plugin keeps is not taken as ended while it still runs.
    slow=true;held=-1;
    run(app,10500);assert(held>=0);
    {char big[400];memset(big,'x',sizeof big);memcpy(big,"STATE 4 2 1\nLIVE 14300 90 95\n",29);
     ssize_t w=write(held,big,sizeof big);(void)w;}
    run(app,600);
    count("");assert(!strstr(last_command,"14.3 V"));
    close(held);held=-1;slow=false;
    run(app,600);
    count("");assert(strstr(last_command,"14.3 V"));

    // Review 2026-12-24: page 100 left open in a locked, parked car. Ten minutes with no press, engine or road speed:
    // the DME is left alone (src/car_use.h), and read again with the next sign of use.
    app->advance(hmi_test_now+300000);app->advance(hmi_test_now+300000);   // no worker answer to wait for: straight through
    const unsigned parked=status_runs;
    app->advance(hmi_test_now+60000);assert(status_runs==parked);
    assert(app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}"));
    run(app,1000);assert(status_runs==parked+1);

    app->event(100,11,false);
    assert(app->onFinalize());pluginAppInfo.destroy(app);

    // Issue 28, Dec 14: after iDrive restarts, the same stale read-back must not undo the choice (it showed Map 1,
    // flap open, cooling off again and saved them). What was learned about the read-back is remembered too.
    app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    run(app,400);
    assert(app->cds("driving.gear","{\"gear\":1}") && app->cds("sensors.PDCStatus","{\"PDCStatus\":0}"));
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}"));
    app->event(100,11,true);app->event(100,1,true);
    run(app,600);up();run(app,1500);
    assert(last_show_is(2,2,1,"VEHICLE CONTROLS\t14.1 V     OIL: 95\xb0" "C     COOLANT: 90\xb0" "C"));
    app->event(100,11,false);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    printf("MHDLive V2 control: readings after a tab (-- when unread), \"VEHICLE CONTROLS\" at rest, read again "
           "every 10 s while up, a press during that read waits for it.\n");
    close(control);
    return 0;
}
