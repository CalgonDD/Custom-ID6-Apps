// MHDLive full-screen control in the real plugin class (src/mhdlive.cpp, 2026-11-27): the program is started at
// page open and told to show 300 ms later with the DME state and the status line; the knob's select events move the
// ring at once; it steps aside AT ONCE (inside the handler) for reverse, park distance control, another iDrive
// screen, focus loss, the Maps / Cooling pages and a hidden page; page 100 (the plain page) is never written; a
// program that dies while up gets "--restore". Control messages are read from the real loopback port; the program
// itself is not started (launch is a stand-in).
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
// The remembered DME state: Map 2, Exhaust OEM, Max Cooling Off. Every other file "does not exist" (nothing saved).
static const char* remembered(const char* path){
    if(strstr(path,"MHDLive-current-map"))return "build/mhd-test-map";
    if(strstr(path,"MHDLive-exhaust"))return "build/mhd-test-exhaust";
    if(strstr(path,"MHDLive-cooling"))return "build/mhd-test-cooling";
    return 0;
}
extern "C" int hmi_test_open(const char* path,int flags,...){
    const char* file=remembered(path);
    if(!file || (flags&3)!=O_RDONLY){errno=ENOENT;return -1;}
    FILE* f=fopen(file,"rb");
    if(!f){errno=ENOENT;return -1;}
    int fd=dup(fileno(f));fclose(f);return fd;
}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}

static bool screen_dead=false;
static unsigned screen_launches=0,restore_launches=0,kills=0;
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
static inline void trace_event(const char*,const char*){}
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

static int control=-1,sender=-1;
static char last_command[256];
static unsigned commands(const char* prefix,unsigned* matching=0){
    char msg[256];unsigned n=0,m=0;ssize_t got;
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
    to.sin_family=AF_INET;to.sin_port=htons(MHD_SCREEN_STATUS_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&s,sizeof s,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof s);
    usleep(500);
}
static void run(bmw::PluginApp* app,uint64_t ms){
    const uint64_t until=hmi_test_now+ms;
    while(hmi_test_now<until){usleep(200);app->advance(hmi_test_now+50<until ? hmi_test_now+50 : until);}
}
// "show <focus> <map> <exhaust> <cooling> <seq> <text>": everything but the seq.
static bool last_show_is(unsigned focus,unsigned map,unsigned exhaust,unsigned cooling,const char* text){
    unsigned f,m,e,c,s;int used=0;
    if(sscanf(last_command,"show %u %u %u %u %u %n",&f,&m,&e,&c,&s,&used)!=5)return false;
    return f==focus && m==map && e==exhaust && c==cooling && !strcmp(last_command+used,text);
}
static bool wrote(unsigned begin,unsigned model){
    for(unsigned i=begin;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)return true;
    return false;
}
static void save(const char* path,const char* text){FILE* f=fopen(path,"wb");assert(f);fputs(text,f);fclose(f);}

int main(){
    save("build/mhd-test-map","2\n");save("build/mhd-test-exhaust","1\n");save("build/mhd-test-cooling","1\n");
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    control=socket(AF_INET,SOCK_DGRAM,0);assert(control>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(MHD_SCREEN_CONTROL_PORT);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(control,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(control,F_SETFL,O_NONBLOCK)==0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    run(app,400);                                                     // first tick: car data subscribed
    assert(app->cds("driving.gear","{\"gear\":1}") && app->cds("sensors.PDCStatus","{\"PDCStatus\":0}"));
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}"));
    assert(screen_launches==0 && count("show")==0);                   // nothing before the page opens

    // Page 100 opens: the program starts on the first tick, "show" from 100 ms on, with the remembered state and
    // "what the DME last accepted" (no knob position yet: 9).
    const unsigned writes_at_open=hmi_test_write_count;
    app->event(100,11,true);app->event(100,1,true);
    run(app,50);
    assert(screen_launches==1);                                       // on the page's first turn, not a poll later (2026-12-21)
    assert(count("show")==0);                                         // show from 100 ms on (2026-12-13, was 300)
    run(app,400);
    assert(screen_launches==1);
    assert(count("show ")>=1);
    assert(last_show_is(9,2,1,1,"Last accepted by DME: Map 2  |  Exhaust OEM  |  Max Cooling Off"));
    run(app,2000);
    assert(count("show ")>=15);
    status(SCREEN_UP);run(app,200);

    // The knob: each select event sends a "show" with the new ring position at once (inside the handler).
    static const unsigned selects[]={421,422,423,424,431,432,433,434,435};
    for(unsigned k=0;k<9;++k){
        commands("");
        app->event(0,selects[k],false);
        assert(count("show ")==1);
        unsigned f,m,e,c,s;assert(sscanf(last_command,"show %u %u %u %u %u",&f,&m,&e,&c,&s)==5 && f==k);
    }
    // A push the plugin cannot do (no gateway on the host): its message on the full-screen status line, for 6 s.
    app->event(0,22,false);
    run(app,300);commands("");
    assert(last_show_is(8,2,1,1,"Could not start the request"));
    run(app,6000);commands("");
    assert(last_show_is(8,2,1,1,"Last accepted by DME: Map 2  |  Exhaust OEM  |  Max Cooling Off"));
    // The plain page 100: never written, whatever happened above.
    assert(hmi_test_write_count==writes_at_open);

    // Reverse: "hide" inside the handler, nothing shown in R; 1.5 s after LEAVING R it is back.
    commands("");
    app->cds("driving.gear","{\"gear\":2}");
    assert(count("hide")==1);
    run(app,1500);assert(count("show")==0);
    status(SCREEN_DOWN);
    app->cds("driving.gear","{\"gear\":1}");
    run(app,1200);assert(count("show")==0);
    run(app,800);assert(count("show")>=3);
    status(SCREEN_UP);
    // Park distance control: same.
    app->cds("sensors.PDCStatus","{\"PDCStatus\":1}");
    assert(count("hide")==1);
    run(app,1000);assert(count("show")==0);
    // Car run 2026-11-27: PDC still reported on after the PDC view went; back on page 100: shown again.
    status(SCREEN_DOWN);
    app->event(100,1,false);app->event(100,1,true);
    run(app,600);assert(count("show")>=1);
    status(SCREEN_UP);
    app->cds("sensors.PDCStatus","{\"PDCStatus\":0}");
    run(app,2000);assert(count("show")>=5);
    // OPTION closed and the focus is back, but iDrive still names OPTION (2) and our page only a second later (750Li log
    // 2026-12-14, issues 20 and 36: the picture went away for 11 s): that is our own page, the picture stays.
    app->event(100,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":2}}");
    app->event(100,1,true);
    run(app,2500);assert(count("show")>=1);
    count("hide");
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50037}}");
    assert(count("hide")==0);
    run(app,1000);assert(count("show")>=1);
    // Another iDrive screen over us: hidden at once, and kept hidden until page 100 has the focus again.
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":301}}");
    assert(count("hide")==1);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55}}");
    run(app,2000);assert(count("show")==0);
    app->event(100,1,false);app->event(100,1,true);
    run(app,2500);assert(count("show")>=5);
    // Focus lost (OPTION): hidden at once; back 100 ms after the focus returns (2026-12-13, was 300).
    app->event(100,1,false);
    assert(count("hide")==1);
    app->event(100,1,true);
    run(app,50);assert(count("show")==0);
    run(app,300);assert(count("show")>=1);
    // OPTION -> the Maps page (iDrive draws it, as before): full-screen hidden, the page's own tiles written.
    status(SCREEN_UP);
    const unsigned writes_before_maps=hmi_test_write_count;
    app->event(100,1,false);app->event(100,11,false);
    app->event(105,11,true);app->event(105,1,true);
    assert(count("hide")>=1 && kills>=1);
    run(app,2500);
    assert(count("show")==0);
    assert(wrote(writes_before_maps,61));                            // map tiles: Map 2 Active
    app->event(105,1,false);app->event(105,11,false);
    // Back to page 100: started again, shown 100 ms later, no "--restore" (the stop was asked for).
    app->event(100,11,true);app->event(100,1,true);
    run(app,600);
    assert(count("show ")>=1 && restore_launches==0);
    assert(!wrote(writes_before_maps,50) && !wrote(writes_before_maps,71));   // page 100's old models: never

    // BACK from Maps / Cooling (emulator 2026-12-17: the picture stayed away): iDrive keeps page 100 "shown" underneath,
    // so it only sends the page's hidden and page 100's focus - in this order, or the other way round.
    for(unsigned k=0;k<4;++k){
        const unsigned sub=k&1u ? 107u : 105u;
        status(SCREEN_UP);run(app,300);
        app->event(100,1,false);
        app->event(0,k&1u ? 434 : 422,false);                         // that page's knob, not page 100's (last on tile 8)
        app->event(sub,11,true);app->event(sub,1,true);
        commands("");
        run(app,2500);assert(count("show")==0);
        status(SCREEN_DOWN);
        app->event(sub,1,false);
        if(k<2)app->event(sub,11,false);
        app->event(100,1,true);
        if(k>=2)app->event(sub,11,false);
        run(app,50);assert(count("show")==0);
        run(app,600);assert(count("show ")>=1);
        unsigned ring;assert(sscanf(last_command,"show %u",&ring)==1 && ring==8);   // iDrive sends no knob event on BACK
    }

    // The program dies while up: "--restore", then no relaunch for 5 s.
    status(SCREEN_UP);run(app,300);
    screen_dead=true;
    run(app,300);
    assert(restore_launches==1);
    const unsigned launches=screen_launches;
    run(app,2500);assert(screen_launches==launches);
    run(app,3000);assert(screen_launches==launches+1);
    // 2026-12-15 (owner's video: half a second of empty page before the picture): resting on MHDLive in the iDrive
    // list (its preview, state 106) starts the program hidden after 150 ms, so opening the page only shows it.
    {
        app->event(100,1,false);app->event(100,11,false);run(app,300);commands("");
        const unsigned l0=screen_launches;
        app->event(106,11,true);
        run(app,100);assert(screen_launches==l0);                        // scrolling past it: nothing started
        run(app,150);assert(screen_launches==l0+1 && count("show")==0);  // started, nothing shown
        run(app,6000);assert(count("keep")>=4);                          // kept from its 5 s idle exit
        const unsigned k0=kills;
        app->event(106,11,false);
        run(app,500);assert(kills==k0);                                  // a press hides the preview just before the page opens
        run(app,800);assert(kills==k0+1);                                // moved on without opening: ended
        app->event(106,11,true);run(app,400);assert(screen_launches==l0+2);
        app->event(106,11,false);app->event(100,11,true);app->event(100,1,true);
        run(app,50);assert(count("show")==0);
        run(app,200);assert(screen_launches==l0+2 && count("show ")>=1); // the same program shows it
        run(app,1500);assert(kills==k0+1);
    }
    // It cannot draw (FAILED): no more "show".
    status(SCREEN_FAILED);commands("");
    run(app,2000);assert(count("show")==0);
    // Page hidden: the program is told to quit.
    const unsigned kills_before=kills;
    app->event(100,11,false);
    assert(kills>kills_before);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    printf("MHDLive full-screen control: shown 100 ms after page open with the DME state, the knob ring follows "
           "every select event at once, messages on the status line, steps aside at once for reverse, park distance "
           "control, another iDrive screen, focus loss and the Maps page; page 100 never written; restore after a "
           "crash.\n");
    close(control);close(sender);
    return 0;
}
