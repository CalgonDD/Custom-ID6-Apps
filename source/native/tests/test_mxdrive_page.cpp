// MxDrive's plugin (src/mxdrive.cpp) on the host: the real class with a stand-in worker. Checks opening only reads; rear
// needs the accepted warning, a known mode and two separate presses within 6 s; going back to xDrive needs one; a mode is
// never shown from an earlier visit or from anything but the car; a change is never killed; nothing written to iDrive.
#include "bmw_list.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

// ---- the stand-in worker ----
#define CAR "I dsc 0F1860\nI lmv 0F1480\n"
static const char* status_reply=CAR "V mode 1\nV engine 1\nV ready 1\nOK\n";
static unsigned n_status=0,n_rear=0,n_xdrive=0,kills_of_job=0;
static bool hold=false;
static int held=-1;
static const pid_t kJob=7100, kQuick=7001;
static bool job_running=false;
static int test_kill(pid_t pid,int){if(pid==kJob)++kills_of_job;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"169.254.1.2");return true;}
static void say(int fd,const char* text){size_t n=strlen(text);while(n){ssize_t w=write(fd,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static inline pid_t launch(const char* const* args,int output,bool=false){
    assert(!job_running && held<0);                       // never two workers at once
    assert(!strcmp(args[1],"--host") && !strcmp(args[3],"--accepted") && !args[6]);
    if(!strcmp(args[5],"--status")){++n_status;say(output,status_reply);return kQuick;}
    const bool rear=!strcmp(args[5],"--rear");
    assert(rear || !strcmp(args[5],"--xdrive"));
    ++(rear ? n_rear : n_xdrive);
    if(hold){hold=false;held=dup(output);job_running=true;return kJob;}
    say(output,rear ? CAR "OK rear\n" : CAR "OK xdrive\n");
    return kQuick;
}
static inline void reap_worker(pid_t& child){if(child==kQuick || (child==kJob && !job_running))child=-1;}
static void end_job(const char* output){assert(held>=0);say(held,output);close(held);held=-1;job_running=false;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MXD_DASH_PROGRAM "build/no-such-program"
#define MXD_DASH_PACK "plugin/MxDrive_screen.pak"
#define MXD_DATA_DIR "build/test-mxdrive-data"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mxdrive.cpp"
#undef class

static const char kFile[]="build/test-mxdrive-data/MxDrive-accepted";
static void open_page(MxDrive* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+300);}
static void leave_page(MxDrive* app,unsigned page){app->event(page,1,false);app->event(page,11,false);}
static void press(MxDrive* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(MxDrive* app,unsigned ms=600){app->advance(hmi_test_now+ms);}
static void settle(MxDrive* app){tick(app,1700);tick(app);}
static const char* shown(MxDrive* app,unsigned model){app->fillTexts(100u);return app->text_[model-kFirstText];}
static bool grey(MxDrive* app,unsigned k){return app->tilePicture(k)==kFsGreyImage0+k;}
static bool lit(MxDrive* app,unsigned k){return app->tilePicture(k)==kFsOnImage0+k;}
static MxDrive* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MxDrive* app=static_cast<MxDrive*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

int main(){
    signal(SIGPIPE,SIG_IGN);
    mkdir("build/test-mxdrive-data",0755);
    unlink(kFile);
    MxDrive* app=make();

    // Opening only reads, once the page has settled. Without the accepted warning rear stays off, however often pressed.
    open_page(app,100u);
    assert(n_status==0 && !strcmp(shown(app,kTMode),"Reading...") && grey(app,0u) && grey(app,1u));
    settle(app);
    assert(n_status==1 && !strcmp(shown(app,kTMode),"xDrive") && lit(app,1u) && grey(app,0u));
    assert(!strcmp(shown(app,kTReady),"Ready to switch"));
    for(unsigned i=0;i<4u;++i){press(app,kRear);tick(app);}
    assert(n_rear==0 && strstr(app->bar_,"warning"));

    // Not now, then I understand: the file holds exactly what the worker wants, and a new instance keeps it.
    leave_page(app,100u);open_page(app,101u);
    press(app,kDecline);tick(app);assert(!app->accepted_);
    press(app,kAccept);tick(app);assert(app->accepted_);
    {char t[40]="";FILE* f=fopen(kFile,"rb");assert(f);const size_t n=fread(t,1,sizeof t,f);fclose(f);
     assert(n==18 && !memcmp(t,"RWD RISK ACCEPTED\n",18));}
    assert(make()->accepted_);
    leave_page(app,101u);open_page(app,100u);
    assert(!strstr(shown(app,kTMsg),"warning"));                          // accepted: the old answer is gone
    assert(!strcmp(shown(app,kTMode),"Reading...") && grey(app,0u));     // not the mode of the earlier visit
    press(app,kRear);tick(app);press(app,kRear);tick(app,300);
    assert(n_rear==0);                                                    // mode not known yet
    settle(app);tick(app);
    assert(!grey(app,0u));

    // Two presses: a double press in one tick is one press; after 6 s or another button it starts over.
    press(app,kRear,20);tick(app);
    assert(n_rear==0 && strstr(shown(app,kTMsg),"again within 6"));
    leave_page(app,100u);open_page(app,100u);assert(!strstr(shown(app,kTMsg),"again within 6"));   // leaving cancels it
    settle(app);press(app,kRear);tick(app);assert(n_rear==0 && strstr(shown(app,kTMsg),"again within 6"));
    tick(app,6500);assert(!strstr(shown(app,kTMsg),"again within 6"));
    press(app,kRear);tick(app);assert(n_rear==0);
    press(app,kRead);tick(app);tick(app);
    press(app,kRear);tick(app,250);assert(n_rear==0);
    press(app,kRear);tick(app,250);                                       // a press in the tick after the arming one is a bounce, not the confirmation
    assert(n_rear==0 && strstr(shown(app,kTMsg),"again within 6"));
    const unsigned armedReads=n_status;
    tick(app,3000);assert(n_status==armedReads);                          // no read gets in the way of the second press
    press(app,kRear);tick(app,300);
    assert(n_rear==1);
    tick(app,300);
    assert(!strcmp(shown(app,kTMode),"Rear-wheel drive") && lit(app,0u) && !lit(app,1u));
    // The next read decides what is shown (here the car is back on xDrive).
    settle(app);
    assert(!strcmp(shown(app,kTMode),"xDrive") && lit(app,1u));

    // Back to xDrive: one press.
    press(app,kXdrive);tick(app);assert(n_xdrive==1);tick(app);settle(app);

    // While the page stays open the mode is read every 15 s; closed, never.
    unsigned before=n_status;
    tick(app,15500);tick(app);assert(n_status==before+1u);
    leave_page(app,100u);tick(app);before=n_status;
    for(unsigned i=0;i<5u;++i)tick(app,15500);
    assert(n_status==before && app->mode_==-1);

    // Leaving while a change runs: not killed; presses meanwhile are ignored; an unconfirmed change shows no mode.
    open_page(app,100u);settle(app);
    hold=true;
    const unsigned rears=n_rear;
    press(app,kRear);tick(app);press(app,kRear);tick(app);
    assert(job_running && n_rear==rears+1u && !strcmp(shown(app,kTMode),"Switching..."));
    press(app,kXdrive);tick(app);assert(n_xdrive==1 && !strncmp(app->bar_,"Busy",4));
    leave_page(app,100u);tick(app);open_page(app,100u);
    end_job(CAR "WARN Not confirmed. Switch the ignition off and on to be sure xDrive is back.\n");tick(app,300);
    assert(kills_of_job==0 && app->mode_==-1 && strstr(shown(app,kTMsg),"Not confirmed"));
    settle(app);
    assert(strstr(shown(app,kTMsg),"Not confirmed"));                     // the read that follows doesn't wipe it

    // The worker dies without a word: never "on".
    hold=true;press(app,kRear);tick(app);press(app,kRear);tick(app);assert(job_running);
    end_job("");tick(app,300);
    assert(app->mode_==-1 && strstr(app->bar_,"ignition off and on"));

    // A parked car is left alone (issue 99): engine off, the page open: after 10 minutes nothing more is asked.
    status_reply=CAR "V mode 1\nV engine 1\nV ready 0\nOK\n";                  // driving: not ready to switch, but in use
    for(unsigned i=0;i<70;++i)tick(app,10000);
    unsigned parked=n_status;tick(app,16000);tick(app);assert(n_status>parked);
    status_reply=CAR "V mode -\nV engine 0\nV ready 0\nOK\n";
    for(unsigned i=0;i<70;++i)tick(app,10000);
    parked=n_status;
    for(unsigned i=0;i<30;++i)tick(app,10000);
    assert(n_status==parked);
    app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}");tick(app);tick(app);
    assert(n_status==parked+1);
    puts("MxDrive: parked with the engine off, the readings stop after 10 minutes; the engine starts them again.");

    // Engine off: read, but both buttons off. A car without xDrive: said so, buttons off, no repeated reads.
    status_reply=CAR "V mode -\nV ready 0\nOK\n";
    settle(app);tick(app);
    assert(grey(app,0u) && grey(app,1u) && app->mode_==-1);
    assert(!strcmp(shown(app,kTReady),"Needs Park, engine running"));
    status_reply="I dsc 0F1860\nI lmv -\nREFUSED No xDrive transfer case answered. Nothing is sent to this car.\n";
    press(app,kRead);tick(app);tick(app);
    assert(grey(app,0u) && grey(app,1u) && strstr(app->bar_,"No xDrive") && !strcmp(shown(app,kTMode),"Not known"));
    assert(strstr(shown(app,kTCar),"not found"));
    before=n_status;
    for(unsigned i=0;i<4u;++i)tick(app,15500);
    assert(n_status==before);
    const unsigned r=n_rear,x=n_xdrive;
    press(app,kRear);tick(app);press(app,kRear);tick(app);press(app,kXdrive);tick(app);
    assert(n_rear==r && n_xdrive==x);

    // Closing the app while a change runs: not killed.
    status_reply=CAR "V mode 1\nV ready 1\nOK\n";
    press(app,kRead);tick(app);tick(app);
    // Review 2026-12-24: a long translated message is kept whole here (the screen's own limit cuts it between letters).
    {char longText[220]="";for(unsigned i=0;i<100u;++i)strcat(longText,"\xc3\xa9");
     app->result(longText);assert(!strcmp(shown(app,kTMsg),longText));app->bar_[0]=0;}
    hold=true;press(app,kRear);tick(app);press(app,kRear);tick(app);assert(job_running);
    assert(app->onFinalize());
    assert(kills_of_job==0);
    end_job("OK rear\n");
    assert(hmi_test_write_count==0);   // MxDrive never writes a model or a property to iDrive
    printf("mxdrive page: ok (%u reads, %u rear, %u xdrive)\n",n_status,n_rear,n_xdrive);
    return 0;
}
