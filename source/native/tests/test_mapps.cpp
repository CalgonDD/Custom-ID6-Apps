// M Apps (src/mapps.cpp) with the five real app classes and the BMW scheduler double (tests/stubs/bmw_list.h):
//   - every app's page events and buttons answer at its moved ids (MShift +6000, MBoost +0, MTemps +7000,
//     MLaunch +8000, MStrobe +9000), and the merged plugin/MApps.xml has every state the plugin registers;
//   - each car-data property is registered once, and a change reaches every app that asked for it;
//   - each app's poll comes back to that app (MTemps' target page label appears at its moved model);
//   - the strip: the knob on strip button K -> ring K; on MLaunch's or MStrobe's own tiles -> ring off, and the
//     app's own handler still runs; the ring goes out in the full-screen "show";
//   - writes to models the merged pages do not have are dropped;
//   - v2 (2026-12-07): ONE full-screen program (mapps-screen-qnx) for all five apps, started once, never the old
//     per-app programs; the plugin's end says "quit".
//   - single page (2026-12-08): ONE iDrive page (kMAppsState); the apps' own main pages are gone. Its visibility /
//     focus reach the active app only; a strip press switches the app on the same page (the old app's hides soft,
//     reverse plain), names it to the window, and the page then shows the new app's picture and only its own
//     buttons (setProperty, never sooner than 1.5 s after the page opened); leaving the page is a plain hide and
//     reopening starts on MShift, unless it closed for a settings page or reverse; an OPTION entry of another app
//     switches to it and runs its own action from a posted tick; a hidden app's buttons do nothing; no iDrive event
//     is ever fired (BACK is iDrive's own).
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

static unsigned launches=0;
static int test_kill(pid_t,int){return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
// A gateway "installed", so the workers try to start (the stub launch refuses them; MStrobe's tests are counted).
static inline bool installed_gateway(const char*,char (&host)[16]){snprintf(host,sizeof host,"192.0.2.1");return true;}
// The full-screen program "starts" (a pid that stays alive); data workers do not. v2: only mapps-screen-qnx, once,
// with the M Apps folder; the old per-app programs (mshift-screen-qnx, dash-screen-qnx) never.
static unsigned mapps_starts=0,old_programs=0,high_beam_runs=0,strobe_sos_runs=0;
static inline pid_t launch(const char* const* args,int,bool=false){
    if(getenv("MAPPS_TEST_LAUNCHES")){for(unsigned i=0;args[i];++i)fprintf(stderr,"%s ",args[i]);fprintf(stderr,"\n");}
    const size_t n=strlen(args[0]);
    bool restore=false;
    for(unsigned i=0;args[i];++i){
        if(!strcmp(args[i],"--restore"))restore=true;
        if(!strcmp(args[i],"--high-beam-test"))++high_beam_runs;
        if(!strcmp(args[i],"11") && strstr(args[0],"mstrobe"))++strobe_sos_runs;   // MStrobe's SOS from the grid
    }
    if(n>=16 && !strcmp(args[0]+n-16,"mapps-screen-qnx")){
        if(restore)return -1;
        assert(args[1] && !strcmp(args[1],"--dir") && args[2] && !strcmp(args[2],"build/mapps_test/") && !args[3]);
        ++mapps_starts;++launches;return 4242;
    }
    if(n>=10 && !strcmp(args[0]+n-10,"screen-qnx")){++old_programs;return 4243;}
    errno=ENOENT;return -1;
}
static inline void reap_worker(pid_t& child){if(child!=4242)child=-1;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class A,class V>static inline void trace_update(A* app,const char*,unsigned id,const V& value){
    rescue_write_begin();app->updateModel(id,value);rescue_write_end();
}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MAPPS_DIR "build/mapps_test/"
#include "../src/mapps.cpp"

static unsigned count(unsigned begin,unsigned model){
    unsigned n=0;
    for(unsigned i=begin;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)++n;
    return n;
}
static void touch(const char* path){
    // A "#!" first line: MSYS2 only counts a file as executable (access X_OK) by its name or that line.
    FILE* f=fopen(path,"wb");assert(f);fputs("#!/bin/sh\nexit 0\n",f);fclose(f);chmod(path,0755);
}
// The merged pages have this state (plugin/MApps.xml).
static bool xml_has_state(unsigned id){
    static char* xml=0;
    if(!xml){
        FILE* f=fopen("plugin/MApps.xml","rb");assert(f);
        fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);
        xml=static_cast<char*>(malloc(n+1));assert(fread(xml,1,n,f)==(size_t)n);xml[n]=0;fclose(f);
    }
    char want[48];snprintf(want,sizeof want,"<hmiState id=\"%u\"",id);
    return strstr(xml,want)!=0;
}

// A UDP listener on an app's full-screen control port: the last "show" seen.
static int listen_on(unsigned short port){
    int fd=socket(AF_INET,SOCK_DGRAM,0);assert(fd>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(port);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(fd,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(fd,F_SETFL,O_NONBLOCK)==0);
    return fd;
}
// Everything the plugin told the window program (MAPPS_SCREEN_HOST_PORT), as one text.
static char host_said[4096];
static void read_host(int fd){
    char msg[64];ssize_t got;
    while((got=recv(fd,msg,sizeof msg-1,0))>0){
        msg[got]=0;
        if(strlen(host_said)+strlen(msg)+2<sizeof host_said){strcat(host_said,msg);strcat(host_said,";");}
    }
}
static bool host_has(int fd,const char* text){read_host(fd);return strstr(host_said,text)!=0;}
// The last dash "hide" on fd: 1 soft, 0 plain, -1 none.
static int last_hide(int fd){
    static uint32_t buf[2048];ssize_t got;int soft=-1;
    while((got=recv(fd,buf,sizeof buf,0))>=16)if(buf[1]==2u)soft=buf[3]==1u ? 1 : 0;
    return soft;
}
static void drain(int fd){static uint32_t buf[2048];while(recv(fd,buf,sizeof buf,0)>0){}}
// The ring layers in the last "show" datagram on fd: which of models 7990-7994 shows the ring (-1: none, -2: absent).
static int last_ring(int fd){
    static uint32_t buf[2048];ssize_t got;int ring=-2;
    while((got=recv(fd,buf,sizeof buf,0))>=16){
        if(buf[1]!=1u)continue;
        ring=-2;
        for(unsigned at=4,i=0;i<buf[3] && at+3<=(unsigned)got/4u;++i){
            if(buf[at]>=MAPPS_RING_MODEL0 && buf[at]<MAPPS_RING_MODEL0+5u && buf[at+1]==0u){
                if(ring==-2)ring=-1;
                if(buf[at+2]==MAPPS_RING_ON)ring=static_cast<int>(buf[at]-MAPPS_RING_MODEL0);
            }
            at+=3+(buf[at+1]==1u ? (buf[at+2]+3u)/4u : 0u);
        }
    }
    return ring;
}

static unsigned late_gear=0;
static bool late_value(void* to,const bmw::BasicString<unsigned short>& value){
    *static_cast<unsigned*>(to)=value.raw()[0];return true;
}

int main(){
    mkdir("build/mapps_test",0755);
    const char* files[]={"build/mapps_test/mapps-screen-qnx",
        "build/mapps_test/MApps_MShift_screen.pak","build/mapps_test/MApps_MBoost_screen.pak",
        "build/mapps_test/MApps_MTemps_screen.pak","build/mapps_test/MApps_MLaunch_screen.pak",
        "build/mapps_test/MApps_MStrobe_screen.pak"};
    for(unsigned i=0;i<sizeof files/sizeof files[0];++i)touch(files[i]);
    const int temps_screen=listen_on(MTEMPS_SCREEN_CONTROL_PORT);
    const int host_port=listen_on(MAPPS_SCREEN_HOST_PORT);
    const unsigned P=kMAppsState;

    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());

    // One page: it is in the merged pages and answers; the apps' own main pages are gone (no state, no handler).
    assert(xml_has_state(P));
    const unsigned pages[5]={6100,100,7100,8100,9100};
    for(unsigned k=0;k<5;++k){
        assert(!xml_has_state(pages[k]));
        assert(app->deliver(pages[k],11,bmw::Parcel(false))==-1 && app->deliver(pages[k],1,bmw::Parcel(false))==-1);
    }
    assert(xml_has_state(7102) && xml_has_state(7103) && xml_has_state(7105));   // settings pages stay
    assert(app->deliver(0,7208,bmw::Parcel(true))>=0);      // MTemps oil 100 C (raAction 208 + 7000)
    assert(app->deliver(0,208,bmw::Parcel(true))==-1);      // not at its own id
    assert(app->deliver(0,8051,bmw::Parcel(true))>=0);      // MLaunch's first tile (51 + 8000)
    assert(app->deliver(0,9020,bmw::Parcel(true))>=0);      // MStrobe FRONT (20 + 9000)
    assert(app->deliver(0,6080,bmw::Parcel(true))>=0);      // MShift's first shift-point value (80 + 6000)

    // Open M Apps: MShift. Then each app in turn by its strip button (each registers its car data on its first tick).
    app->deliver(P,11,bmw::Parcel(true));app->deliver(P,1,bmw::Parcel(true));
    assert(g_mapps_active==0);
    app->advance(hmi_test_now+5000);
    for(unsigned k=1;k<5;++k){
        assert(app->deliver(0,kMAppsStripPress0+k,bmw::Parcel(true))==1);
        assert(g_mapps_active==(int)k && g_mapps_ring==(int)k);
        app->advance(hmi_test_now+5000);
    }
    if(mapps_starts!=1 || old_programs)fprintf(stderr,"mapps-screen starts %u, old programs %u\n",mapps_starts,old_programs);
    assert(mapps_starts==1 && old_programs==0);
    for(unsigned k=0;k<5;++k){char want[16];snprintf(want,sizeof want,"active %u;",k);assert(host_has(host_port,want));}
    for(unsigned i=0;i<g_cds_count;++i)
        for(unsigned j=i+1;j<g_cds_count;++j)assert(strcmp(g_cds[i].name,g_cds[j].name));
    unsigned gear_apps=0;
    for(unsigned i=0;i<g_cds_count;++i)if(!strcmp(g_cds[i].name,"driving.gear"))gear_apps=g_cds[i].count;
    assert(gear_apps==5);
    assert(app->cds("driving.gear","3"));
    // iDrive gives the current value once, to the first app that asks: an app that joins later gets it from us
    // (emulator 2026-12-17: MShift showed a dash instead of P).
    {
        bmw::BasicString<char> gear("driving.gear"),unknown("host.nothing_yet");
        CdsHandler probe;probe.m_obj=&late_gear;probe.m_exec=&late_value;
        static_cast<MApps*>(app)->subCds(gear,0,probe);
        assert(late_gear=='3');
        late_gear=0;
        static_cast<MApps*>(app)->subCds(unknown,0,probe);
        static_cast<MApps*>(app)->subCds(unknown,0,probe);
        assert(late_gear==0);                                                // no value yet: nothing made up
    }

    // The page follows the active app (MStrobe now): its picture, only its own buttons shown and selectable.
    {
        unsigned image=0;
        for(unsigned i=0;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==kMAppsPlainModel)image=hmi_test_writes[i].image;
        assert(image==kMAppsPlainImage[4]);
        // main_tiles: Button 1-4, PATTERNS, STOP shown; the patterns view's 17 hidden until MStrobe shows them
        const unsigned nStrobe=sizeof kMAppsMStrobeButtons/sizeof kMAppsMStrobeButtons[0];
        assert(nStrobe==23);
        for(unsigned i=0;i<nStrobe;++i){
            const int want=i<6?1:0;
            assert(app->property(kMAppsMStrobeButtons[i],3)==want && app->property(kMAppsMStrobeButtons[i],2)==want);
        }
        for(unsigned i=0;i<4;++i)assert(app->property(kMAppsMLaunchButtons[i],3)==0 && app->property(kMAppsMLaunchButtons[i],2)==0);
        // issues 36, 65: the knob on ANY of MStrobe's own buttons takes the ring off the strip (its own ring is drawn only then)
        for(unsigned i=0;i<nStrobe;++i){
            g_mapps_ring=4;
            assert(app->deliver(0,kMAppsMStrobeSelects[i],bmw::Parcel(true))==1);
            if(g_mapps_ring!=-1){fprintf(stderr,"strip keeps the ring: select %u\n",kMAppsMStrobeSelects[i]);return 1;}
        }
        // PATTERNS (33 + 9000) opens MStrobe's pattern page (101 + 9000) over the one page, so BACK / knob-left come
        // back to M Apps (emulator v17: on the one page iDrive took them as leaving it). CLASSIC: 5 grid tiles.
        const unsigned pick0=9000u+mapps_mstrobe::kPickGridButton[0];
        assert(app->deliver(0,9033,bmw::Parcel(true))==1);
        app->deliver(P,1,bmw::Parcel(false));
        app->deliver(9101,11,bmw::Parcel(true));app->deliver(9101,1,bmw::Parcel(true));
        app->advance(hmi_test_now+3000);
        unsigned grid=0;
        for(unsigned k=0;k<9;++k)grid+=app->property(pick0+k,3)==1;
        assert(grid==5);
        // tabs_switch_grid: QUICK (52 + 9000) has 8; slot 1 (41 + 9000) is SOS: it starts and the page stays
        assert(app->deliver(0,9052,bmw::Parcel(true))==1);
        app->advance(hmi_test_now+3000);
        grid=0;
        for(unsigned k=0;k<9;++k)grid+=app->property(pick0+k,3)==1;
        assert(grid==8);
        assert(app->deliver(0,9041,bmw::Parcel(true))==1);
        app->advance(hmi_test_now+3000);
        assert(strobe_sos_runs==1);
        app->deliver(9101,1,bmw::Parcel(false));app->deliver(9101,11,bmw::Parcel(false));   // BACK
        app->deliver(P,1,bmw::Parcel(true));
        app->advance(hmi_test_now+5000);
        assert(g_mapps_active==4 && strobe_sos_runs==1);
        for(unsigned i=0;i<nStrobe;++i)assert(app->property(kMAppsMStrobeButtons[i],3)==(i<6?1:0));
        // MLaunch: its tiles in, MStrobe's out
        assert(app->deliver(0,kMAppsStripPress0+3,bmw::Parcel(true))==1);
        app->advance(hmi_test_now+300);   // the buttons go out a few per tick (full review M1)
        for(unsigned i=0;i<4;++i)assert(app->property(kMAppsMLaunchButtons[i],3)==1);
        for(unsigned i=0;i<23;++i)assert(app->property(kMAppsMStrobeButtons[i],3)==0 && app->property(kMAppsMStrobeButtons[i],2)==0);
        // the same app again: nothing changes
        const unsigned calls=app->propertyCalls();
        assert(app->deliver(0,kMAppsStripPress0+3,bmw::Parcel(true))==1);
        app->advance(hmi_test_now+100);
        assert(app->propertyCalls()==calls);
        // own tile select: ring off, MLaunch's handler runs; a hidden app's (MStrobe's) select and press: nothing
        g_mapps_ring=1;
        assert(app->deliver(0,8560,bmw::Parcel(true))==1 && g_mapps_ring==-1);
        assert(app->deliver(0,9420,bmw::Parcel(true))==1 && app->deliver(0,9020,bmw::Parcel(true))==1);
    }

    // The knob resting on a strip button only moves the ring: nothing switches, the window is not told.
    host_said[0]=0;read_host(host_port);host_said[0]=0;
    assert(app->deliver(0,kMAppsStripSelect0+1,bmw::Parcel(true))==1 && g_mapps_ring==1 && g_mapps_active==3);
    app->advance(hmi_test_now+1000);
    assert(!host_has(host_port,"active"));

    // MTemps: its show carries the strip ring.
    assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);
    app->advance(hmi_test_now+3000);
    assert(launches>=1);
    assert(app->deliver(0,kMAppsStripSelect0+4,bmw::Parcel(true))==1 && g_mapps_ring==4);
    app->advance(hmi_test_now+500);
    assert(last_ring(temps_screen)==4);

    // A strip press: the window is told MShift at once, MTemps' own hides are soft; reverse is never soft.
    drain(temps_screen);host_said[0]=0;read_host(host_port);host_said[0]=0;
    assert(app->deliver(0,kMAppsStripPress0+0,bmw::Parcel(true))==1 && g_mapps_ring==0);
    assert(host_has(host_port,"active 0;"));
    assert(last_hide(temps_screen)==1);
    assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);
    app->advance(hmi_test_now+2500);
    assert(last_ring(temps_screen)>=-1);                                     // MTemps showing again
    assert(app->deliver(0,kMAppsStripPress0+0,bmw::Parcel(true))==1);
    assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);   // back to MTemps: it shows within the switch
    app->advance(hmi_test_now+400);
    drain(temps_screen);
    assert(app->cds("driving.gear","2"));                                    // reverse inside the switch time
    assert(last_hide(temps_screen)==0);
    assert(app->cds("driving.gear","3"));
    app->advance(hmi_test_now+3000);

    // OPTION over the page (focus only) and back: same app.
    app->deliver(P,1,bmw::Parcel(false));app->deliver(P,1,bmw::Parcel(true));
    assert(g_mapps_active==2);
    app->advance(hmi_test_now+2000);

    // Leaving M Apps (BACK, MENU: the page closes, no press): a plain hide - the window goes at once - and no iDrive
    // event. Opening it again starts on MShift.
    drain(temps_screen);
    const unsigned events=app->eventCount();
    app->deliver(P,1,bmw::Parcel(false));app->deliver(P,11,bmw::Parcel(false));
    assert(last_hide(temps_screen)==0);
    app->advance(hmi_test_now+2000);
    host_said[0]=0;read_host(host_port);host_said[0]=0;
    app->deliver(P,11,bmw::Parcel(true));app->deliver(P,1,bmw::Parcel(true));
    assert(g_mapps_active==0 && host_has(host_port,"active 0;"));
    {   // the page's MShift picture and no buttons, written only once 1.5 s have passed since it opened
        const unsigned w=hmi_test_write_count;const uint64_t opened=hmi_test_now;
        app->advance(hmi_test_now+1400);
        assert(count(w,kMAppsPlainModel)==0);
        app->advance(hmi_test_now+400);
        assert(count(w,kMAppsPlainModel)==1 && hmi_test_writes[hmi_test_write_count-1].at>=opened+1500);
        for(unsigned i=0;i<4;++i)assert(app->property(kMAppsMLaunchButtons[i],3)==0);
    }
    {   // Full review M1 (13 s blank on the emulator): the page's buttons go out a few per tick, so the apps' own
        // ticks (the picture's "show") run in between; all are written well within a second.
        app->advance(hmi_test_now+2000);
        assert(app->deliver(0,kMAppsStripPress0+3,bmw::Parcel(true))==1);   // MLaunch
        const unsigned calls=app->propertyCalls(),w=hmi_test_write_count;
        while(count(w,kMAppsPlainModel)==0)app->advance(hmi_test_now+1);
        assert(app->propertyCalls()-calls<=8);
        app->advance(hmi_test_now+500);
        assert(app->propertyCalls()-calls>8);
        for(unsigned i=0;i<4;++i)assert(app->property(kMAppsMLaunchButtons[i],3)==1);
        for(unsigned i=0;i<6;++i)assert(app->property(kMAppsMStrobeButtons[i],3)==0);
    }

    // Car freeze 2026-12-08 01:47: M Apps reopened (MShift after MLaunch) and OPTION opened within the settle time.
    // The picture / buttons wait while OPTION has the knob and are written 1.5 s after the focus comes back, through
    // the traced, rescued path (one rescue-watched write for the picture, one per button pair).
    assert(app->deliver(0,kMAppsStripPress0+3,bmw::Parcel(true))==1);
    app->advance(hmi_test_now+2000);
    app->deliver(P,1,bmw::Parcel(false));app->deliver(P,11,bmw::Parcel(false));
    app->advance(hmi_test_now+1000);
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50027,\"focusIndex\":0}}"));
    app->deliver(P,11,bmw::Parcel(true));app->deliver(P,1,bmw::Parcel(true));
    assert(g_mapps_active==0);
    {
        const unsigned w=hmi_test_write_count,calls=app->propertyCalls();
        app->advance(hmi_test_now+600);
        assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50029,\"focusIndex\":0}}"));
        app->advance(hmi_test_now+200);
        app->deliver(P,1,bmw::Parcel(false));                            // OPTION has the knob
        app->advance(hmi_test_now+5000);
        assert(count(w,kMAppsPlainModel)==0 && app->propertyCalls()==calls);
        assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50027,\"focusIndex\":0}}"));
        app->deliver(P,1,bmw::Parcel(true));                             // OPTION closed
        const uint64_t back=hmi_test_now;const unsigned seq=hmi_rescue.write_seq;
        app->advance(hmi_test_now+1400);
        assert(count(w,kMAppsPlainModel)==0 && app->propertyCalls()==calls);
        app->advance(hmi_test_now+300);
        assert(count(w,kMAppsPlainModel)==1 && hmi_test_writes[hmi_test_write_count-1].at>=back+1500);
        assert(hmi_test_writes[hmi_test_write_count-1].image==kMAppsPlainImage[0]);
        for(unsigned i=0;i<4;++i)assert(app->property(kMAppsMLaunchButtons[i],3)==0 && app->property(kMAppsMLaunchButtons[i],2)==0);
        if(hmi_rescue.write_seq-seq!=1u+4u+23u)fprintf(stderr,"rescue-watched writes %u\n",hmi_rescue.write_seq-seq);
        assert(hmi_rescue.write_seq-seq==1u+4u+23u);   // the picture, then MLaunch's 4 and MStrobe's 23 buttons hidden
    }
    // An iDrive screen change while the page stays focused also restarts the settle time.
    assert(app->deliver(0,kMAppsStripPress0+1,bmw::Parcel(true))==1);   // MBoost: written at once (calm)
    app->advance(hmi_test_now+100);
    {
        unsigned image=0;
        for(unsigned i=0;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==kMAppsPlainModel)image=hmi_test_writes[i].image;
        assert(image==kMAppsPlainImage[1]);
        const unsigned w=hmi_test_write_count;
        assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50031,\"focusIndex\":0}}"));
        const uint64_t changed=hmi_test_now;
        assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);
        app->advance(hmi_test_now+1000);
        assert(count(w,kMAppsPlainModel)==0);
        app->advance(hmi_test_now+700);
        assert(count(w,kMAppsPlainModel)==1 && hmi_test_writes[hmi_test_write_count-1].at>=changed+1500);
        assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50027,\"focusIndex\":0}}"));
        app->advance(hmi_test_now+2000);
    }

    // A settings page from OPTION (MTemps' "Temperature units"), and back: still MTemps.
    assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);
    app->advance(hmi_test_now+2000);
    assert(app->deliver(0,kMAppsSettingsAlias[3],bmw::Parcel(true))==1);
    app->deliver(P,1,bmw::Parcel(false));app->deliver(P,11,bmw::Parcel(false));
    app->deliver(7101,11,bmw::Parcel(true));app->advance(hmi_test_now+1000);app->deliver(7101,11,bmw::Parcel(false));
    app->deliver(P,11,bmw::Parcel(true));app->deliver(P,1,bmw::Parcel(true));
    assert(g_mapps_active==2);
    app->advance(hmi_test_now+2000);
    // Reverse (the camera takes the page), and back: still MTemps.
    assert(app->cds("driving.gear","2"));
    app->deliver(P,1,bmw::Parcel(false));app->deliver(P,11,bmw::Parcel(false));
    app->advance(hmi_test_now+3000);
    assert(app->cds("driving.gear","3"));
    app->deliver(P,11,bmw::Parcel(true));app->deliver(P,1,bmw::Parcel(true));
    assert(g_mapps_active==2);
    app->advance(hmi_test_now+2000);

    // OPTION: MStrobe's "High beam left/right test" while on MTemps: the window is told MStrobe, the test runs from a
    // posted tick with MStrobe's page open (its own rule), not in the handler.
    {
        unsigned alias=0;
        for(unsigned i=0;i<sizeof kMAppsOptionAlias/sizeof kMAppsOptionAlias[0];++i)
            if(kMAppsOptionAlias[i][1]==9026u)alias=kMAppsOptionAlias[i][0];
        assert(alias);
        host_said[0]=0;read_host(host_port);host_said[0]=0;
        const unsigned runs=high_beam_runs;
        app->deliver(P,1,bmw::Parcel(false));                               // OPTION open over the page
        assert(app->deliver(0,alias,bmw::Parcel(true))==1);
        assert(host_has(host_port,"active 4;") && g_mapps_active==4);
        assert(high_beam_runs==runs);
        app->deliver(P,1,bmw::Parcel(true));
        app->advance(hmi_test_now+1500);
        if(high_beam_runs!=runs+1)fprintf(stderr,"high beam test runs %u (was %u)\n",high_beam_runs,runs);
        assert(high_beam_runs==runs+1);
    }

    // OPTION "Button 2: choose pattern" (90 + 1 + 9000) while on MTemps: M Apps switches to MStrobe and MStrobe's own
    // pattern page (101 + 9000) opens over the one page (issue 58); BACK is MStrobe's main view.
    {
        assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);
        app->advance(hmi_test_now+3000);
        assert(g_mapps_active==2);
        unsigned alias=0;
        for(unsigned i=0;i<sizeof kMAppsPageAlias/sizeof kMAppsPageAlias[0];++i)
            if(kMAppsPageAlias[i][1]==9091u)alias=kMAppsPageAlias[i][0];
        assert(alias);
        assert(g_mapps_ring==2);
        app->deliver(P,1,bmw::Parcel(false));                               // OPTION open over the page
        assert(app->deliver(0,alias,bmw::Parcel(true))==1);
        assert(g_mapps_active==4 && g_mapps_keep);
        app->deliver(9101,11,bmw::Parcel(true));app->deliver(9101,1,bmw::Parcel(true));
        assert(g_mapps_ring==-1);   // emulator 2026-12-17, fault A: the knob is on the pattern page, not on the strip
        assert(app->deliver(0,9446,bmw::Parcel(true))==1 && g_mapps_ring==-1);               // turned there
        app->advance(hmi_test_now+3000);
        assert(app->property(9000u+mapps_mstrobe::kPickGridButton[0],3)==1);                 // QUICK, still chosen: 8 patterns, the last place empty
        assert(app->property(9000u+mapps_mstrobe::kPickGridButton[0]+7,3)==1 && app->property(9000u+mapps_mstrobe::kPickGridButton[0]+8,3)==0);
        app->deliver(9101,1,bmw::Parcel(false));app->deliver(9101,11,bmw::Parcel(false));
        assert(g_mapps_ring==2);    // fault B: BACK, and the knob is on the strip's MTemps again
        app->deliver(P,1,bmw::Parcel(true));
        app->advance(hmi_test_now+5000);
        assert(g_mapps_active==4);
        for(unsigned i=0;i<23;++i)assert(app->property(kMAppsMStrobeButtons[i],3)==(i<6?1:0));
    }

    // MTemps' target page: the label is written at its moved model (56 + 7000), nothing at 56 itself.
    assert(app->deliver(0,kMAppsStripPress0+2,bmw::Parcel(true))==1);
    app->deliver(P,1,bmw::Parcel(false));app->deliver(P,11,bmw::Parcel(false));
    const unsigned before=hmi_test_write_count;
    app->deliver(7102,11,bmw::Parcel(true));app->deliver(7102,1,bmw::Parcel(true));
    app->advance(hmi_test_now+4000);
    assert(count(before,7056)>=1 && count(before,56)==0);
    // A model the merged pages do not have (MTemps' old dial digits, 71 + 7000): dropped.
    for(unsigned i=0;i<hmi_test_write_count;++i)assert(hmi_test_writes[i].model!=7071);
    assert(app->eventCount()==events && events==0);                          // BACK is iDrive's own: nothing fired

    app->deliver(7102,11,bmw::Parcel(false));
    assert(app->onFinalize());
    assert(host_has(host_port,"quit;"));
    pluginAppInfo.destroy(app);close(temps_screen);close(host_port);
    printf("M Apps single page: one page, apps' own pages gone, page events to the active app, strip switches on the"
           " page (soft hides, reverse plain), picture and own buttons follow the app after the settle time, leaving is"
           " plain and reopening is MShift (settings and reverse keep the app), OPTION entries switch and run, no"
           " iDrive event; one window program, one CDS registration per property, unknown models dropped.\n");
    return 0;
}
