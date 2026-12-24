// Full-screen MTemps / MBoost / MLaunch control in the real plugin classes (2026-11-27, src/dash_ctl.h): with the
// program and pack "installed", opening the main page starts the program at once and "show" (carrying the page's
// values) follows 100 ms later; it steps aside AT ONCE for reverse, PDC switching on, another iDrive screen, focus
// loss, the app's settings page and a hidden page; PDC still reported on but back on the page shows again; a program
// that stops while up gets "--restore"; the main page is never written. Build with -DDASH_APP=1 (MTemps), 2 (MBoost)
// or 3 (MLaunch), 5 (MStrobe), 6 (MCodes). Control packets are read from the real loopback port; the program itself is a stand-in.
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

static bool program_dead=false;
static unsigned launches=0,restores=0,kills=0;
static char last_args[512];
static int test_kill(pid_t pid,int){++kills;if(pid==4242)program_dead=true;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){host[0]=0;return false;}
static inline pid_t launch(const char* const* args,int,bool=false){
    last_args[0]=0;
    for(unsigned i=0;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    if(strstr(last_args,"--restore")){++restores;return 4243;}
    if(strstr(last_args,"--pack")){++launches;program_dead=false;return 4242;}
    errno=ENOENT;return -1;
}
static inline void reap_worker(pid_t& child){if(child==4243 || (child==4242 && program_dead) || child!=4242)child=-1;}
#define DEBUG_TRACE_H
static int gear_lines;   // a closed app must not write a line to the car's storage at every gear change (125d log, 2026-12-21)
static inline void trace_event(const char*,const char* e){if(strstr(e,"driving.gear="))++gear_lines;}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}

#if DASH_APP==1
#define MTEMPS_DASH_PROGRAM "build/dash-screen"
#define MTEMPS_DASH_PACK "plugin/MTemps_screen.pak"
#include "../src/mtemps.cpp"
static const unsigned kPort=42881, kStatus=42882, kMainPage=100u, kSettingsPage=101u, kProbeModel=53u, kPreviewPage=196u;
#elif DASH_APP==2
#define MBOOST_DASH_PROGRAM "build/dash-screen"
#define MBOOST_DASH_PACK "plugin/MBoost_screen.pak"
#include "../src/mboost.cpp"
static const unsigned kPort=42883, kStatus=42884, kMainPage=100u, kSettingsPage=520u, kProbeModel=119u, kPreviewPage=196u;
#elif DASH_APP==3
#define MLAUNCH_DASH_PROGRAM "build/dash-screen"
#define MLAUNCH_DASH_PACK "plugin/MLaunch_screen.pak"
#include "../src/mlaunch.cpp"
// Split Stealth (2026-11-30): the state word is always sent; the four mode tiles carry the knob ring.
static const unsigned kPort=42885, kStatus=42886, kMainPage=100u, kSettingsPage=0u, kProbeModel=kMWord, kPreviewPage=196u;
#define DASH_KNOB_RING 1
#define KNOB_RING_MODEL0 kMRing0
#define KNOB_SELECT0 kTileSelect0
#define KNOB_BLANK kPBlank
#define KNOB_RING(k) kPRing
#elif DASH_APP==5   // 2026-11-27: MStrobe (knob ring: each tile button's selectAction moves it, sent at once)
#define MSTROBE_DASH_PROGRAM "build/dash-screen"
#define MSTROBE_DASH_PACK "plugin/MStrobe_screen.pak"
#include "../src/mstrobe.cpp"
static const unsigned kPort=42889, kStatus=42890, kMainPage=100u, kSettingsPage=0u, kProbeModel=51u, kPreviewPage=196u;
#define DASH_KNOB_RING 1
#define KNOB_RING_MODEL0 240u
#define KNOB_SELECT0 420u
#define KNOB_BLANK 55979u
#define KNOB_RING(k) 55978u
#elif DASH_APP==6   // 2026-11-27: MCodes (menu page: the knob ring over its three tiles; the codes line)
#define MCODES_DASH_PROGRAM "build/dash-screen"
#define MCODES_DASH_PACK "plugin/MCodes_screen.pak"
#include "../src/mcodes.cpp"
static const unsigned kPort=42893, kStatus=42894, kMainPage=100u, kSettingsPage=0u, kProbeModel=600u, kPreviewPage=106u;
#define DASH_KNOB_RING 1
#define KNOB_RING_MODEL0 kFsRingModel0
#define KNOB_SELECT0 kFsSelect0
#define KNOB_BLANK kFsBlank
#define KNOB_RING(k) kFsRingImage[k]
#define DASH_PAGE_GONE_MS 200   // several pages: the picture goes 200 ms after the last one (no blink between them)
#else
#error DASH_APP must be 1, 2, 3, 5 or 6
#endif

static int control=-1,sender=-1;
static uint32_t last_packet[2048];
static unsigned last_words=0;
// Every packet since the last call; returns how many had `command` (1 show, 2 hide, 3 quit), keeps the last show.
static unsigned count(uint32_t command){
    static uint32_t buf[2048];ssize_t got;unsigned m=0;
    while((got=recv(control,buf,sizeof buf,0))>=16){
        if(buf[0]!=DASH_MAGIC)continue;
        if(buf[1]==command)++m;
        if(buf[1]==1u){memcpy(last_packet,buf,(size_t)got);last_words=(unsigned)got/4u;}
    }
    return m;
}
static bool last_show_has(unsigned model){
    for(unsigned at=4,i=0;i<last_packet[3] && at+3<=last_words;++i){
        if(last_packet[at]==model)return true;
        at+=3+(last_packet[at+1]==1u ? (last_packet[at+2]+3u)/4u : 0u);
    }
    return false;
}
#if defined(DASH_KNOB_RING) || DASH_APP==2
// The image a model shows in the last "show" (0 if absent).
static unsigned last_show_image(unsigned model){
    for(unsigned at=4,i=0;i<last_packet[3] && at+3<=last_words;++i){
        if(last_packet[at]==model)return last_packet[at+1]==0u ? last_packet[at+2] : 0u;
        at+=3+(last_packet[at+1]==1u ? (last_packet[at+2]+3u)/4u : 0u);
    }
    return 0;
}
#endif
static void status(unsigned state){
    screen_status s;s.magic=SCREEN_STATUS_MAGIC;s.state=state;s.seq=0;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(kStatus);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(sendto(sender,&s,sizeof s,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==sizeof s);
    usleep(500);
}
static void run(bmw::PluginApp* app,uint64_t ms){
    const uint64_t until=hmi_test_now+ms;
    while(hmi_test_now<until){usleep(200);app->advance(hmi_test_now+50<until ? hmi_test_now+50 : until);}
}
#if DASH_APP==2
// The text a model shows in the last "show" ("" if absent).
static const char* last_show_text(unsigned model){
    static char out[128];out[0]=0;
    for(unsigned at=4,i=0;i<last_packet[3] && at+3<=last_words;++i){
        if(last_packet[at]==model && last_packet[at+1]==1u)
            snprintf(out,sizeof out,"%.*s",(int)last_packet[at+2],reinterpret_cast<const char*>(last_packet+at+3));
        at+=3+(last_packet[at+1]==1u ? (last_packet[at+2]+3u)/4u : 0u);
    }
    return out;
}
// Live readings for `ms`, every one at `part` of 1000 of its gauge.
static void boost_frames(bmw::PluginApp* app,uint64_t ms,int part){
    const uint64_t until=hmi_test_now+ms;
    double value=-1000;
    while(bd_bar(BD_BOOST,value)<part)value+=1;
    while(hmi_test_now<until){
        bd_frame f;memset(&f,0,sizeof f);
        f.sent_ms=hmi_test_now;f.valid=BD_ALL;
        for(unsigned i=0;i<BD_COUNT;++i)f.value[i]=10;
        f.value[BD_BOOST]=value;
        char packet[BD_MAX_PACKET];const int n=bd_encode(&f,packet,sizeof packet);assert(n>0);
        struct sockaddr_in to;memset(&to,0,sizeof to);
        to.sin_family=AF_INET;to.sin_port=htons(BD_UDP_PORT);to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        assert(sendto(sender,packet,n,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to)==n);
        usleep(200);
        app->advance(hmi_test_now+100);count(1);   // read as they come: the socket holds few of them
    }
}
#endif
// With a file name as argument (tools/design: pictures of a look with filled values): the page with believable readings, its
// last "show" written to the file as sent, and nothing else of this test.
static void preview(bmw::PluginApp* app,const char* out){
    const uint64_t until=hmi_test_now+8000;
    struct sockaddr_in to;memset(&to,0,sizeof to);to.sin_family=AF_INET;to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    while(hmi_test_now<until){
#if DASH_APP==1
        warm_frame f;memset(&f,0,sizeof f);
        for(unsigned i=0;i<WARM_COUNT;++i)f.sample[i]=hmi_test_now;
        f.celsius[WARM_OIL]=102;f.celsius[WARM_COOLANT]=91;f.celsius[WARM_TRANS]=68;
        to.sin_port=htons(WARM_PORT);sendto(sender,&f,sizeof f,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to);
#elif DASH_APP==2
        bd_frame f;memset(&f,0,sizeof f);f.sent_ms=hmi_test_now;f.valid=BD_ALL;
        for(unsigned i=0;i<BD_COUNT;++i){   // every gauge at about two thirds, each a little different
            double v=-1000;while(bd_bar(i,v)<550+(int)(i*37u%300u) && v<100000)v+=bd_bar(i,v+1)==bd_bar(i,v+0.05) ? 1 : 0.05;
            f.value[i]=v;
        }
        char packet[BD_MAX_PACKET];const int n=bd_encode(&f,packet,sizeof packet);
        to.sin_port=htons(BD_UDP_PORT);sendto(sender,packet,n,0,reinterpret_cast<struct sockaddr*>(&to),sizeof to);
#endif
        usleep(200);app->advance(hmi_test_now+100);count(1);
    }
    FILE* file=fopen(out,"wb");assert(file);fwrite(last_packet,4,last_words,file);fclose(file);
}
static bool wrote_main_page(unsigned begin){
    for(unsigned i=begin;i<hmi_test_write_count;++i)
        for(unsigned k=0;k<kDashModelCount;++k)
            if(hmi_test_writes[i].model==kDashModels[k])return true;
    return false;
}

int main(int argc,char** argv){
    sender=socket(AF_INET,SOCK_DGRAM,0);assert(sender>=0);
    control=socket(AF_INET,SOCK_DGRAM,0);assert(control>=0);
    struct sockaddr_in a;memset(&a,0,sizeof a);
    a.sin_family=AF_INET;a.sin_port=htons(kPort);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(bind(control,reinterpret_cast<struct sockaddr*>(&a),sizeof a)==0);
    assert(fcntl(control,F_SETFL,O_NONBLOCK)==0);
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    bmw::PluginApp* app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);
    assert(app->onInit());
    run(app,1200);                                                    // first (hidden, 1 s) tick: car data subscribed
    assert(app->cds("driving.gear","{\"gear\":3}") && app->cds("sensors.PDCStatus","{\"PDCStatus\":2}"));
    assert(gear_lines==0);app->cds("driving.gear","{\"gear\":7}");app->cds("driving.gear","{\"gear\":3}");assert(gear_lines==0);
    assert(app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}"));
    assert(launches==0 && count(1)==0);

    // Page opens: the program starts at once, "show" (with the page's values) from 100 ms on (2026-12-13, was 300:
    // owner "it needs to be almost instant").
    app->event(kMainPage,11,true);app->event(kMainPage,1,true);
    run(app,50);
    assert(launches==1);   // on the page's first turn, not a poll (100 ms) later (2026-12-21)
    assert(count(1)==0);
    run(app,150);
    assert(launches==1 && strstr(last_args,"--pack") && count(1)>=1 && last_show_has(kProbeModel));
    run(app,1000);assert(count(1)>=8);
    status(SCREEN_UP);run(app,200);
    if(argc>1){preview(app,argv[1]);return 0;}
#ifdef DASH_KNOB_RING
    // The knob: the ring starts on the first tile; moving onto the third sends a "show" at once (no tick needed)
    // with the ring there and nowhere else.
    count(1);
    assert(last_show_image(KNOB_RING_MODEL0)==KNOB_RING(0) && last_show_image(KNOB_RING_MODEL0+2)==KNOB_BLANK);
    app->event(0,KNOB_SELECT0+2,true);
    assert(count(1)==1 && last_show_image(KNOB_RING_MODEL0+2)==KNOB_RING(2) &&
           last_show_image(KNOB_RING_MODEL0)==KNOB_BLANK && last_show_image(KNOB_RING_MODEL0+1)==KNOB_BLANK);
    // Left and opened again (emulator 2026-12-16, and every car log): iDrive's knob is still on that button.
    app->event(kMainPage,1,false);app->event(kMainPage,11,false);status(SCREEN_DOWN);run(app,200);
    app->event(kMainPage,11,true);app->event(kMainPage,1,true);run(app,600);count(1);
    assert(last_show_image(KNOB_RING_MODEL0+2)==KNOB_RING(2) && last_show_image(KNOB_RING_MODEL0)==KNOB_BLANK);
    status(SCREEN_UP);run(app,200);
    app->event(0,KNOB_SELECT0,true);count(1);
#endif
#if DASH_APP==6
    // Car 2026-11-27 19:2x: a child page SHOWN as a preview (no focus) must not take the full-screen picture over
    // (it opened "straight into the engine code reader"); a real open (shown + focus in) does.
    app->event(101,11,true);run(app,300);count(1);
    assert(last_show_image(kFsBgModel0)==kFsBgImage0 && last_show_image(kFsBgModel0+1)==kFsBlank);
    app->event(101,11,false);run(app,100);count(1);
    count(2);
    app->event(101,11,true);app->event(101,1,true);
    // iDrive reports each page as its own screen, ~10 ms after (or before) its focus-in (car trace 19:54): not hidden
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50038,\"focusIndex\":0}}");
    assert(count(2)==0);
    run(app,300);count(1);
    assert(last_show_image(kFsBgModel0+1)==kFsBgImage0+1 && last_show_image(kFsBgModel0)==kFsBlank);
    assert(last_show_image(kFsRingModel0+3)==kFsRingImage[3]);   // the knob on its first button
    // a previewed page's button reporting the knob does not move the ring off the page on screen
    app->event(0,KNOB_SELECT0+8,true);assert(count(1)==0);
    // BACK to the menu: the context change first, then the focus-in - shown again at once, ring where it was (tile 0)
    app->event(101,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}");
    app->event(101,11,false);app->event(kMainPage,1,true);run(app,300);
    assert(count(1)>=2);
    assert(last_show_image(kFsBgModel0)==kFsBgImage0 && last_show_image(kFsRingModel0)==kFsRingImage[0]);
    // a real other screen (no focus-in of ours next to it) still hides it
    run(app,600);count(1);count(2);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":60,\"focusIndex\":0}}");
    run(app,100);assert(count(2)>=1);   // after the 60 ms wait for a focus-in of ours
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55,\"focusIndex\":0}}");
    app->event(kMainPage,1,false);app->event(kMainPage,1,true);run(app,600);count(1);
    // Moving to another of the app's pages where iDrive names the new screen ~1 ms BEFORE its focus-in (car trace
    // 2026-12-18, MTools 50065; the owner's video: a quarter second of empty page each time): never taken down.
    app->event(kMainPage,1,false);app->event(kMainPage,1,true);   // the menu named as the car names it
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50037,\"focusIndex\":0}}");
    run(app,600);count(1);
    count(2);
    app->event(kMainPage,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50038,\"focusIndex\":0}}");
    app->event(101,11,true);app->event(101,1,true);run(app,300);
    assert(count(2)==0);
    app->event(101,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50037,\"focusIndex\":0}}");
    app->event(101,11,false);app->event(kMainPage,1,true);run(app,300);
    assert(count(2)==0);
    count(1);
#endif

    // Reverse: hidden at once, back 1.5 s after leaving R.
    count(1);
    app->cds("driving.gear","{\"gear\":2}");
    assert(count(2)==1);
    status(SCREEN_DOWN);
    run(app,1500);assert(count(1)==0);
    app->cds("driving.gear","{\"gear\":3}");
    run(app,1200);assert(count(1)==0);
    run(app,800);assert(count(1)>=3);
    status(SCREEN_UP);
    // PDC on: hidden at once; still reported on, but back on the page: shown again (car run 2026-11-27).
    app->cds("sensors.PDCStatus","{\"PDCStatus\":1}");
    assert(count(2)==1);
    status(SCREEN_DOWN);
    run(app,1000);assert(count(1)==0);
    app->event(kMainPage,1,false);app->event(kMainPage,1,true);
    run(app,600);assert(count(1)>=1);
    status(SCREEN_UP);
    app->cds("sensors.PDCStatus","{\"PDCStatus\":2}");
    run(app,500);count(1);
    // Another iDrive screen: hidden at once, kept hidden until the page has the focus again.
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":301}}");
    run(app,100);assert(count(2)>=1);   // apps with pages of their own: within 0.1 s
    status(SCREEN_DOWN);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55}}");
    run(app,1500);assert(count(1)==0);
    app->event(kMainPage,1,false);app->event(kMainPage,1,true);
    run(app,600);assert(count(1)>=1);
    status(SCREEN_UP);
    // The app's settings page over it: hidden at once; back when it closes and the page has the focus.
    if(kSettingsPage){
        app->event(kMainPage,1,false);
        app->event(kSettingsPage,11,true);app->event(kSettingsPage,1,true);
        assert(count(2)>=1);
        status(SCREEN_DOWN);
        run(app,1000);assert(count(1)==0);
        app->event(kSettingsPage,1,false);app->event(kSettingsPage,11,false);
        app->event(kMainPage,1,true);
        run(app,600);assert(count(1)>=1);
        status(SCREEN_UP);
    }
    // OPTION closed and the focus is back, but iDrive still names OPTION (2) and our page only a second later (750Li log
    // 2026-12-14, issues 20 and 36: the picture went away for 11 s): that is our own page, the picture stays.
    app->event(kMainPage,1,false);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":2}}");
    app->event(kMainPage,1,true);
    run(app,2500);assert(count(1)>=1);
    status(SCREEN_UP);count(2);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":50037}}");
    assert(count(2)==0);
    run(app,1000);assert(count(1)>=1);
    // OPTION or another iDrive screen over the app for 6 s (issue 20): the hidden program keeps hearing from the
    // plugin (an empty packet about once a second), so it never stops by itself and the picture is back at once.
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":301}}");
    run(app,100);assert(count(2)>=1);   // apps with pages of their own: within 0.1 s
    status(SCREEN_DOWN);
    run(app,6000);
    assert(count(0)>=5);
    app->cds("hmi.graphicalContext","{\"graphicalContext\":{\"visibleContext\":55}}");
    app->event(kMainPage,1,false);app->event(kMainPage,1,true);
    run(app,600);assert(count(1)>=1);
    status(SCREEN_UP);
    // The program stops while up: "--restore", then a 5 s pause before the next start.
    run(app,200);
    program_dead=true;
    run(app,300);
    assert(restores==1);
    const unsigned before=launches;
    run(app,2500);assert(launches==before);
    run(app,3000);assert(launches==before+1);
    // Page hidden: "quit" and SIGTERM, no "--restore".
    status(SCREEN_UP);run(app,200);count(1);
    const unsigned kills_before=kills;
    app->event(kMainPage,1,false);app->event(kMainPage,11,false);
#ifdef DASH_PAGE_GONE_MS
    assert(count(3)==0);                       // not at once: another of the app's pages may be opening
    run(app,DASH_PAGE_GONE_MS+150);
#endif
    assert(count(3)==1 && kills>kills_before);
    run(app,500);assert(restores==1);
    // 2026-12-15 (owner's video: half a second of empty page before the picture): resting on the app in the iDrive
    // list (its preview page) starts the program hidden after 150 ms, so opening it only has to show the picture.
    {
        const unsigned l0=launches;
        count(0);count(1);count(3);
        app->event(kPreviewPage,11,true);
        run(app,100);assert(launches==l0);                  // scrolling past it: nothing started
        run(app,150);assert(launches==l0+1 && count(1)==0); // started, nothing shown
        run(app,6000);assert(count(0)>=4 && count(3)==0);   // kept from its 5 s idle exit while the knob rests there
        app->event(kPreviewPage,11,false);
        run(app,500);assert(count(3)==0);                   // a press hides the preview just before the page opens
        run(app,800);assert(count(3)==1);                   // moved on without opening: ended
        app->event(kPreviewPage,11,true);run(app,400);assert(launches==l0+2);
        app->event(kPreviewPage,11,false);app->event(kMainPage,11,true);app->event(kMainPage,1,true);
        run(app,50);assert(count(1)==0);
        run(app,150);assert(launches==l0+2 && count(1)>=1); // the same program shows it, 100 ms after the open
        run(app,1500);assert(count(3)==0);
        app->event(kMainPage,1,false);app->event(kMainPage,11,false);
#ifdef DASH_PAGE_GONE_MS
        run(app,DASH_PAGE_GONE_MS+150);
#endif
        assert(count(3)==1);
    }
#if DASH_APP==5
    // Emulator 2026-12-17, fault A: the ring on the pattern page (101) is where iDrive's knob is. The first time iDrive
    // reports the first button just BEFORE the page is shown; later it opens with the knob where it was left and
    // reports nothing. PATTERNS opens the same page in between (2026-12-21, BACK used to leave the app).
    {
        app->event(kMainPage,11,true);app->event(kMainPage,1,true);run(app,3000);count(1);
        app->event(kMainPage,1,false);app->event(0,kPickAction[2],true);
        app->event(0,kPvSelect[0],true);
        app->event(101,11,true);app->event(101,1,true);run(app,3000);count(1);
        assert(last_show_image(kPvRingModel0)==kTabRingImage);
        app->event(0,kPvSelect[6],true);
        app->event(101,1,false);app->event(101,11,false);app->event(kMainPage,1,true);run(app,3000);count(1);
        app->event(kMainPage,1,false);app->event(0,kMainAction[4],true);
        app->event(101,11,true);app->event(101,1,true);run(app,3000);count(1);
        assert(last_show_image(kPvRingModel0+6)!=kBlankImage);
        app->event(101,1,false);app->event(101,11,false);app->event(kMainPage,1,true);run(app,3000);count(1);
        app->event(kMainPage,1,false);app->event(0,kPickAction[2],true);
        app->event(101,11,true);app->event(101,1,true);run(app,3000);count(1);
        for(unsigned k=0;k<kPvPlaces;++k)
            assert((last_show_image(kPvRingModel0+k)!=kBlankImage)==(k==6));
        app->event(101,1,false);app->event(101,11,false);app->event(kMainPage,1,true);run(app,3000);count(1);
        // Fault C: a tab change on the pattern page is many iDrive writes in one tick (6 s on the emulator) and the program hides the
        // picture after 1 s without a "show": one goes out with every button.
        app->event(kMainPage,1,false);app->event(0,kMainAction[4],true);
        app->event(101,11,true);app->event(101,1,true);run(app,3000);count(1);
        run(app,3000);const unsigned usual=count(1);
        app->event(0,kPvAction[1],true);run(app,3000);
        assert(count(1)>=usual+(kPvBack-kPvGrid0));
        app->event(101,1,false);app->event(101,11,false);app->event(kMainPage,1,true);run(app,3000);count(1);
        app->event(kMainPage,1,false);app->event(kMainPage,11,false);
    }
#endif
#if DASH_APP==2
    // "Last 20 seconds" (Clean look): 48 columns of the tall tile's reading, the newest on the right, 20 heights.
    {
        app->event(kMainPage,11,true);app->event(kMainPage,1,true);
        run(app,3000);count(1);
        assert(!last_show_text(119u)[0]);                                          // the first values take a moment
        run(app,2000);count(1);
        assert(!strcmp(last_show_text(119u),"WAITING FOR THE CAR"));               // emulator 2026-12-21: only a dot
        for(unsigned c=0;c<48;++c)assert(last_show_image(400+c)==57000u);          // no reading: nothing drawn
        boost_frames(app,10000,1000);count(1);
        assert(!strcmp(last_show_text(119u),"OK - ALL SYSTEMS NORMAL"));                                      // full scale for ten seconds
        assert(last_show_image(447)==57020u && last_show_image(426)==57020u && last_show_image(420)==57000u);
        boost_frames(app,5000,0);count(1);                                          // then the lowest reading
        assert(last_show_image(447)==57001u && last_show_image(434)==57020u && last_show_image(405)==57000u);
        for(unsigned s=0;s<8;++s){run(app,1000);count(1);}                                                     // the reading stops: a gap, not a line
        assert(last_show_image(447)==57000u && last_show_image(424)==57001u);
        boost_frames(app,3000,1000);count(1);
        assert(last_show_image(447)==57020u);
        app->event(kMainPage+418,11,true);                                          // gauge 9's list: another signal
        app->event(0,600u+BD_BATTERY,true);
        run(app,300);count(1);
        app->event(kMainPage+418,11,false);
        app->event(kMainPage,1,false);app->event(kMainPage,1,true);
        run(app,600);count(1);
        for(unsigned c=0;c<48;++c)assert(last_show_image(400+c)==57000u);          // another reading starts afresh
        app->event(kMainPage,1,false);app->event(kMainPage,11,false);
    }
#endif
    // The main page was never written (its values went to the program only).
    assert(!wrote_main_page(0));
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    printf("%s full-screen control: program started with the page, shown 100 ms later with the page's values, hidden at "
           "once for reverse, PDC, another iDrive screen, focus loss and the settings page; back on the page with PDC "
           "still on; restored after a crash; the main page never written.\n",pluginAppInfo.name);
    close(control);close(sender);
    return 0;
}
