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
// Only the settings file (and saveSmallFile's .tmp) is real; open_error makes saving fail with that reason.
static int open_error=0;
extern "C" int hmi_test_open(const char* path,int flags,...){
    if(strncmp(path,"build/settings.txt",18)){errno=ENOENT;return -1;}
    if(open_error && (flags&O_CREAT)){errno=open_error;return -1;}
    return openat(AT_FDCWD,path,flags,0644);
}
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
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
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

static unsigned writes(unsigned model){
    unsigned n=0;
    for(unsigned i=0;i<hmi_test_write_count;++i)if(hmi_test_writes[i].model==model)++n;
    return n;
}
static const char* saved(){
    static char text[128];
    FILE* f=fopen("build/settings.txt","rb");
    size_t n=f ? fread(text,1,sizeof text-1,f) : 0;
    if(f)fclose(f);
    text[n]=0;
    return text;
}
static void save(const char* text){FILE* f=fopen("build/settings.txt","wb");assert(f);fputs(text,f);fclose(f);}
static void press(bmw::PluginApp* app,unsigned action,unsigned times=1){while(times--)app->event(0,action,true);}

int main(){
    // The settings file's reader: anything missing, out of range, off the 20 ms steps or not one of the names is the default.
    {
        int d=7;unsigned n=7;char text[96];
        airplay_settings_parse("delay_ms=60\nname=My BMW\n",d,n);assert(d==60 && n==2);
        airplay_settings_parse("name=Car\r\ndelay_ms=-300\r\n",d,n);assert(d==-300 && n==3);
        airplay_settings_parse("",d,n);assert(d==0 && n==0);
        airplay_settings_parse("delay_ms=320\nname=Somebody's iPhone\n",d,n);assert(d==0 && n==0);
        airplay_settings_parse("delay_ms=30\nname=BMW\n",d,n);assert(d==0 && n==1);
        airplay_settings_parse("delay_ms=abc\nname=BMW iDrive\n",d,n);assert(d==0 && n==0);
        airplay_settings_parse("delay_ms=40x\nname=BM\n",d,n);assert(d==0 && n==0);
        airplay_delay_text(text,sizeof text,60,0);assert(!strcmp(text,"Sound/picture delay: +60 ms"));
        airplay_delay_text(text,sizeof text,0,0);assert(!strcmp(text,"Sound/picture delay: 0 ms"));
        airplay_delay_text(text,sizeof text,-300,0);assert(!strcmp(text,"Sound/picture delay: -300 ms"));
        airplay_delay_text(text,sizeof text,20,ENOSPC);   // a problem is shown with its actual reason
        assert(strstr(text,"+20 ms") && strstr(text,"not saved") && strstr(text,strerror(ENOSPC)));
    }
    remove("build/settings.txt");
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
    assert(strstr(last_args,"--name BMW iDrive "));                   // no settings file: the name as before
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

    // SETTINGS (2026-12-22): OPTION > Settings. The main page stays shown under it and only loses the focus, so the
    // picture hides and the receiver (and a playing video's sound) goes on. Until here nothing was written to iDrive.
    assert(hmi_test_write_count==0);
    status(1);run(app,200);commands("");
    {
        const unsigned launches0=launches,kills0=kills,restores0=restores;
        app->event(100,1,false);
        assert(count("hide")==1);status(0);
        app->event(101,11,true);app->event(101,1,true);
        run(app,1000);assert(hmi_test_write_count==0);                // page just opened: no write yet
        run(app,1500);
        assert(writes(53)==1 && writes(54)==1 && hmi_test_write_count==2);   // the two labels, once
        assert(launches==launches0 && kills==kills0 && count("show")==0);
        assert(air->delayMs()==0 && air->nameIndex()==0 && !saved()[0]);
        // "Picture earlier (+20 ms)" three times: state at once, nothing written or saved inside the handler ...
        press(app,80,3);
        assert(air->delayMs()==60 && !saved()[0] && hmi_test_write_count==2);
        run(app,300);assert(!saved()[0]);
        // ... then one file write and one label write, 0.4 s after the last press; the receiver is NOT restarted.
        run(app,400);
        assert(!strcmp(saved(),"delay_ms=60\nname=BMW iDrive\n"));
        assert(writes(53)==2 && writes(54)==1);
        press(app,81,4);run(app,700);                                 // "Picture later (-20 ms)" four times
        assert(air->delayMs()==-20 && !strcmp(saved(),"delay_ms=-20\nname=BMW iDrive\n"));
        press(app,80,40);assert(air->delayMs()==300);                 // the ends: +300 and -300
        press(app,81,40);assert(air->delayMs()==-300);
        press(app,80,18);run(app,700);
        assert(!strcmp(saved(),"delay_ms=60\nname=BMW iDrive\n"));
        assert(launches==launches0 && kills==kills0 && count("quit")==0);
        // "Receiver name": the next of the fixed names. The receiver takes its name when it starts, so it is started
        // again with it (asked to quit: no "--restore").
        press(app,82);
        assert(air->nameIndex()==1 && kills==kills0);
        run(app,700);
        assert(!strcmp(saved(),"delay_ms=60\nname=BMW\n"));
        assert(kills==kills0+1 && launches==launches0+1 && strstr(last_args,"--name BMW ") && restores==restores0);
        assert(writes(54)==2);
        press(app,82,3);run(app,700);                                 // My BMW, Car, and round to the first again
        assert(air->nameIndex()==0 && !strcmp(saved(),"delay_ms=60\nname=BMW iDrive\n"));
        assert(strstr(last_args,"--name BMW iDrive "));
        press(app,82,2);run(app,700);
        assert(strstr(last_args,"--name My BMW "));
        // "Reset to defaults": no shift, the first name, saved; the receiver starts again for the name.
        const unsigned launches1=launches;
        press(app,83);run(app,700);
        assert(air->delayMs()==0 && air->nameIndex()==0 && !strcmp(saved(),"delay_ms=0\nname=BMW iDrive\n"));
        assert(launches==launches1+1 && strstr(last_args,"--name BMW iDrive "));
        press(app,80);press(app,83);run(app,700);                     // the name did not change: no restart
        assert(launches==launches1+1 && !strcmp(saved(),"delay_ms=0\nname=BMW iDrive\n"));
        // Saving fails: the label says why, the receiver keeps running.
        open_error=ENOSPC;
        press(app,80);run(app,700);
        assert(air->delayMs()==20 && air->saveError()==ENOSPC && !strcmp(saved(),"delay_ms=0\nname=BMW iDrive\n"));
        open_error=0;
        press(app,80);run(app,700);
        assert(air->saveError()==0 && !strcmp(saved(),"delay_ms=40\nname=BMW iDrive\n"));
        // OPTION over the settings page: no label write while it has no focus.
        const unsigned w=hmi_test_write_count;
        app->event(101,1,false);press(app,81);run(app,3000);
        assert(hmi_test_write_count==w && !strcmp(saved(),"delay_ms=20\nname=BMW iDrive\n"));
        app->event(101,1,true);run(app,2500);
        assert(hmi_test_write_count==w+1);
        // BACK: the settings page goes, the main page has the focus again: the picture comes back.
        commands("");
        app->event(101,1,false);app->event(101,11,false);app->event(100,1,true);
        run(app,300);assert(count("show ")>=1);
        status(1);run(app,200);
        assert(restores==restores0);
    }
    const unsigned settings_writes=hmi_test_write_count;
    const unsigned before2=launches;

    // Leaving the page: "hide" and "quit" at once, the receiver is stopped, no "--restore" (asked for).
    status(1);run(app,200);
    commands("");
    const unsigned kills_before=kills;
    app->event(100,1,false);app->event(100,11,false);
    unsigned quits;commands("quit",&quits);
    assert(quits==1 && kills>kills_before);
    run(app,500);
    assert(restores==1);
    run(app,2000);assert(count("show")==0 && launches==before2);    // no receiver while the page is closed
    // The main page is never written (only the settings page's two labels were).
    assert(hmi_test_write_count==settings_writes);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    // The settings are kept: a new start reads them and gives the receiver the name; a wrong file is the defaults.
    save("delay_ms=-140\nname=My BMW\n");
    app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);air=static_cast<Airplay*>(app);
    assert(app->onInit());
    assert(air->delayMs()==-140 && air->nameIndex()==2);
    app->event(100,11,true);app->event(100,1,true);run(app,50);
    assert(strstr(last_args,"--name My BMW "));
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    save("delay_ms=5000\nname=\n\xff\xfe");
    app=pluginAppInfo.create(dispatcher,"host-test",bundle,bundle);air=static_cast<Airplay*>(app);
    assert(app->onInit());
    assert(air->delayMs()==0 && air->nameIndex()==0);
    assert(app->onFinalize());pluginAppInfo.destroy(app);
    remove("build/settings.txt");
    printf("Airplay control: receiver started with the page, shown 100 ms later, hidden at once for reverse, park "
           "distance control, another iDrive screen and focus loss, restored after a crash, stopped with the page; "
           "the main page is never written. Settings: delay in 20 ms steps and the receiver name saved 0.4 s after "
           "the press, the receiver restarted only for a new name, a failed save shown with its reason.\n");
    close(control);close(sender);
    return 0;
}
