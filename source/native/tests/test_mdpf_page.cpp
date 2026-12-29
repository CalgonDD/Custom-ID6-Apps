// MDPF's plugin (src/mdpf.cpp) on the host: the real class with a stand-in worker. Checks opening only reads; Start
// regeneration needs two separate presses within 6 s and only when everything allows it; the new-filter reset needs its
// own two buttons in order; values are never shown from an earlier visit; "Done" only when the distance starts again; a
// command is never killed or repeated; nothing written to iDrive.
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
#define CAR "I dde 0F2670\nI family 8\n"
#define VALUES(dist,run,due,lock,engine,fuel) VALUESC(dist,run,due,lock,engine,fuel,"0")
#define VALUESC(dist,run,due,lock,engine,fuel,cancel) CAR "V soot 183\nV ash 305\nV temp -5\nV dist " dist "\nV fuel " fuel "\nV run " run "\nV due " due "\nV lock " lock "\nV engine " engine "\nV cancel " cancel "\nOK\n"
static const char kGood[]=VALUES("612000","0","0","0","1","200");
static const char* status_reply=kGood;
static const char* start_reply=CAR "V cancel 1\nOK start\n";
static const char* cancel_reply=CAR "OK cancel\n";
static const char* filter_reply=CAR "OK filter\n";
static unsigned n_status=0,n_start=0,n_filter=0,n_cancel=0,kills_of_job=0;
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
    assert(!strcmp(args[1],"--host") && !args[4]);
    if(!strcmp(args[3],"--status")){++n_status;say(output,status_reply);return kQuick;}
    if(!strcmp(args[3],"--cancel")){++n_cancel;say(output,cancel_reply);return kQuick;}
    const bool start=!strcmp(args[3],"--start");
    assert(start || !strcmp(args[3],"--filter"));
    ++(start ? n_start : n_filter);
    if(hold){hold=false;held=dup(output);job_running=true;return kJob;}
    say(output,start ? start_reply : filter_reply);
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
#define MDPF_DASH_PROGRAM "build/no-such-program"
#define MDPF_DASH_PACK "plugin/MDPF_screen.pak"
#define MDPF_DATA_DIR "build/test-mdpf-data"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mdpf.cpp"
#undef class

static void open_page(MDPF* app,unsigned page){app->event(page,11,true);app->event(page,1,true);app->advance(hmi_test_now+300);}
static void leave_page(MDPF* app,unsigned page){app->event(page,1,false);app->event(page,11,false);}
static void press(MDPF* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(MDPF* app,unsigned ms=600){app->advance(hmi_test_now+ms);}
static void settle(MDPF* app){tick(app,1700);tick(app);}
static void reread(MDPF* app,const char* reply){status_reply=reply;press(app,kRead);tick(app);tick(app);}
static const char* shown(MDPF* app,unsigned model,unsigned page=100u){app->fillTexts(page);return app->text_[model-kFirstText];}
static bool is(MDPF* app,unsigned model,const char* text){return !strcmp(shown(app,model),text);}
static bool grey(MDPF* app,unsigned k){return app->tilePicture(k)==kFsGreyImage0+k;}
static MDPF* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MDPF* app=static_cast<MDPF*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

// The seconds after "Regenerating, keep driving" (">" before them: it ran already when first seen), or -1.
static int seconds(MDPF* app){
    int m,s;const char* t=shown(app,kTState);const char* head="Regenerating, keep driving   ";
    if(strncmp(t,head,strlen(head)))return -1;
    t+=strlen(head);if(*t=='>')++t;
    return sscanf(t,"%d:%2d",&m,&s)==2 ? m*60+s : -1;
}

int main(){
    signal(SIGPIPE,SIG_IGN);
    MDPF* app=make();

    // Opening only reads, once the page has settled.
    open_page(app,100u);
    assert(n_status==0 && is(app,kTState,"Reading...") && is(app,kTSoot,"--") && is(app,kTDist,"--") && grey(app,kPlaceStart));
    press(app,kStart);tick(app);press(app,kStart);tick(app,300);
    assert(n_start==0);                                                   // nothing known yet
    settle(app);tick(app);
    assert(n_status>=1 && is(app,kTState,"Not regenerating") && is(app,kTSoot,"18.3 g") && is(app,kTAsh,"30.5 g"));
    assert(is(app,kTTemp,"-5 \xb0" "C") && is(app,kTDist,"612 km") && is(app,kTMiles,"380 miles"));
    assert(is(app,kTCar,"Engine computer 0F2670 (DDE 8)") && !grey(app,kPlaceStart));
    tick(app,21000);tick(app);assert(is(app,kTMsg,""));

    // A parked car is left alone (issue 99): engine off, the page open: after 10 minutes nothing more is asked.
    for(unsigned i=0;i<70;++i)tick(app,10000);
    unsigned reads=n_status;tick(app,11000);tick(app);
    assert(n_status>reads);                                               // engine running: read for as long as the page is open
    status_reply=VALUES("612000","0","0","0","0","200");
    for(unsigned i=0;i<70;++i)tick(app,10000);
    reads=n_status;
    for(unsigned i=0;i<30;++i)tick(app,10000);
    assert(n_status==reads);
    status_reply=kGood;
    assert(app->cds("engine.RPMSpeed","{\"RPMSpeed\":0}"));
    tick(app);tick(app);assert(n_status==reads);
    app->cds("engine.RPMSpeed","{\"RPMSpeed\":780}");                     // started: read again
    tick(app);tick(app);assert(n_status==reads+1 && !grey(app,kPlaceStart));
    status_reply=VALUES("612000","0","0","0","0","200");
    for(unsigned i=0;i<70;++i)tick(app,10000);
    reads=n_status;tick(app,20000);assert(n_status==reads);
    status_reply=kGood;press(app,kRead);tick(app);tick(app);
    assert(n_status==reads+1);tick(app,11000);tick(app);assert(n_status>reads+1);
    puts("MDPF: parked with the engine off, the readings stop after 10 minutes; the engine or a press starts them.");

    // Two presses: a double press in one tick is one press; after 6 s or another button it starts over.
    press(app,kStart,20);tick(app);
    assert(n_start==0 && strstr(shown(app,kTMsg),"again within 6"));
    const unsigned armedReads=n_status;
    tick(app,3000);assert(n_status==armedReads);                          // no read gets in the way of the second press
    tick(app,3500);assert(!strstr(shown(app,kTMsg),"again within 6"));
    press(app,kStart);tick(app);assert(n_start==0);
    press(app,kRead);tick(app);tick(app);
    press(app,kStart);tick(app,250);assert(n_start==0);
    press(app,kStart);tick(app,250);                                      // a press in the tick after the arming one is a bounce, not the confirmation
    assert(n_start==0 && strstr(shown(app,kTMsg),"again within 6"));
    press(app,kStart);tick(app,300);assert(n_start==1);
    tick(app,300);
    assert(strstr(shown(app,kTMsg),"accepted"));
    settle(app);tick(app);
    assert(is(app,kTState,"Due: keep driving, the car starts it") && n_start==1);

    // The drive: running, then the distance starts again = Done. A distance that only grows is never "Done".
    reread(app,VALUES("640000","1","1","0","1","190"));
    // How long it has been running, on the same line: from the read that first saw it.
    assert(seconds(app)>=0 && seconds(app)<=2 && !strstr(shown(app,kTState),">") && grey(app,kPlaceStart));
    {const int from=seconds(app);tick(app,65000);assert(seconds(app)>=from+64 && seconds(app)<=from+67);
     reread(app,VALUES("645000","1","1","0","1","190"));assert(seconds(app)>=from+65);}      // another read does not start it again
    press(app,kStart);tick(app);press(app,kStart);tick(app);assert(n_start==1);
    reread(app,VALUES("650000","0","1","0","1","190"));assert(is(app,kTState,"Due: keep driving, the car starts it"));
    leave_page(app,100u);tick(app);open_page(app,100u);                   // still known after another visit
    assert(is(app,kTState,"Reading...") && is(app,kTSoot,"--"));
    reread(app,VALUES("900","1","0","0","1","180"));assert(seconds(app)>=0 && seconds(app)<=2);
    reread(app,VALUES("1500","0","0","0","1","180"));assert(is(app,kTState,"Done"));
    reread(app,VALUES("300000","1","0","0","1","180"));                   // the next one, some day
    reread(app,VALUES("301000","0","0","0","1","180"));assert(is(app,kTState,"Not regenerating"));

    // Everything that keeps the button off, each with its reason.
    const char* const off[][2]={{VALUES("301000","0","0","0","0","180"),"Start the engine"},{VALUES("301000","0","0","1","1","180"),"lock"},
        {VALUES("301000","0","0","0","1","99"),"fuel"},{VALUES("301000","0","0","0","1","-"),"Not every value"},
        {VALUES("301000","0","-","0","1","180"),"Not every value"},{VALUES("301000","0","0","-","1","180"),"Not every value"},
        {VALUES("301000","0","1","0","1","180"),"already due"},{VALUES("301000","-","0","0","1","180"),"not known"},
        {VALUES("301000","0","0","0","-","180"),"Start the engine"}};
    const unsigned starts=n_start;
    for(unsigned i=0;i<sizeof off/sizeof off[0];++i){
        reread(app,off[i][0]);
        assert(grey(app,kPlaceStart));
        press(app,kStart);tick(app);assert(strstr(shown(app,kTMsg),off[i][1]));
        press(app,kStart);tick(app);assert(n_start==starts);
    }

    // Not a supported diesel: said so, no repeated reads.
    reread(app,"I dde 0F19E0\nREFUSED This engine is not supported: diesels with DDE 7 or DDE 8 only. Nothing is sent.\n");
    assert(is(app,kTState,"Not known") && strstr(shown(app,kTMsg),"not supported") && is(app,kTCar,"Engine computer 0F19E0"));
    unsigned before=n_status;
    for(unsigned i=0;i<4u;++i)tick(app,15500);
    assert(n_status==before && grey(app,kPlaceStart));

    // Cancel: grey unless the worker says it can; one press, once; "Cancelled" only on the car's word.
    reread(app,VALUES("301000","0","1","0","1","180"));
    assert(grey(app,kPlaceCancel));
    press(app,kCancel);tick(app);assert(n_cancel==0 && strstr(shown(app,kTMsg),"only before it starts"));
    reread(app,VALUES("301000","1","0","0","1","180"));
    press(app,kCancel);tick(app);assert(n_cancel==0 && strstr(shown(app,kTMsg),"can only be cancelled before it starts"));
    reread(app,VALUESC("301000","0","0","0","1","180","1"));                  // also after a restart: still ours
    assert(!grey(app,kPlaceCancel) && is(app,kTState,"Due: keep driving, the car starts it"));
    cancel_reply=CAR "WARN The car still has the regeneration as due. If it starts, you can park and switch off.\n";
    press(app,kCancel,5);tick(app,300);tick(app,300);
    assert(n_cancel==1 && strstr(shown(app,kTMsg),"still has"));
    settle(app);tick(app);assert(is(app,kTState,"Due: keep driving, the car starts it"));
    cancel_reply=CAR "OK cancel\n";status_reply=VALUES("301000","0","0","0","1","180");
    press(app,kCancel);tick(app,300);tick(app,300);
    assert(n_cancel==2 && strstr(shown(app,kTMsg),"Cancelled.") && grey(app,kPlaceCancel));
    settle(app);tick(app);assert(n_cancel==2 && is(app,kTState,"Not regenerating"));

    // While the page stays open it is read every 10 s; closed, never.
    reread(app,kGood);before=n_status;
    tick(app,10500);tick(app);assert(n_status==before+1u);
    leave_page(app,100u);tick(app);before=n_status;
    for(unsigned i=0;i<5u;++i)tick(app,15500);
    assert(n_status==before);

    // New filter: button 2 does nothing without button 1, after 15 s, or after leaving the page.
    open_page(app,101u);
    assert(grey(app,kPlaceReset));
    press(app,kReset,3);tick(app);assert(n_filter==0 && strstr(shown(app,kTAnswer,101u),"button 1 first"));
    press(app,kConfirm);tick(app);assert(!grey(app,kPlaceReset) && strstr(shown(app,kTAnswer,101u),"within 15"));
    press(app,kConfirm);tick(app);assert(n_filter==0);
    tick(app,15500);assert(grey(app,kPlaceReset));
    press(app,kReset);tick(app);assert(n_filter==0);
    press(app,kConfirm);tick(app);leave_page(app,101u);open_page(app,101u);
    assert(!strstr(shown(app,kTAnswer,101u),"within 15"));                // leaving cancelled it: the hint goes too
    press(app,kReset);tick(app);assert(n_filter==0);
    press(app,kConfirm);tick(app);hold=true;press(app,kReset);tick(app,300);
    assert(n_filter==1 && job_running && strstr(shown(app,kTAnswer,101u),"Asking the car"));
    press(app,kConfirm);tick(app);press(app,kReset);tick(app);assert(n_filter==1);
    leave_page(app,101u);tick(app);                                       // leaving doesn't stop it
    end_job(CAR "OK filter\n");tick(app,300);
    assert(kills_of_job==0 && strstr(shown(app,kTAnswer,101u),"accepted the new filter"));
    open_page(app,100u);status_reply=VALUES("0","0","0","0","0","180");settle(app);tick(app);
    assert(is(app,kTState,"Not regenerating"));                           // the reset is not a finished regeneration

    // No car, or a car it doesn't know: button 1 says so, button 2 stays off and nothing is started.
    reread(app,"ERROR no reply\n");leave_page(app,100u);open_page(app,101u);before=n_filter;
    press(app,kConfirm);tick(app);assert(grey(app,kPlaceReset) && strstr(shown(app,kTAnswer,101u),"not known"));
    press(app,kReset);tick(app);assert(n_filter==before && strstr(shown(app,kTAnswer,101u),"button 1 first"));
    leave_page(app,101u);open_page(app,100u);
    assert(!strstr(shown(app,kTMsg),"button 1"));                         // that page's answer stays on that page

    // A command that fails says so, is never repeated, and never counts as asked for.
    reread(app,kGood);
    press(app,kStart);tick(app);leave_page(app,100u);open_page(app,100u);
    assert(!strstr(shown(app,kTMsg),"again within 6"));
    reread(app,kGood);
    const char* const bad[][2]={{CAR "V cancel 0\nREFUSED The car refused (NRC 22). Switch the ignition off and on, then try once more.\n","NRC 22"},
        {CAR "WARN Not confirmed: the car gave no answer. Drive for 10 minutes and look again before another try.\n","Not confirmed"},{"","No answer"}};
    for(unsigned i=0;i<3u;++i){
        start_reply=bad[i][0];before=n_start;
        press(app,kStart);tick(app);press(app,kStart);tick(app);tick(app,300);
        assert(n_start==before+1u && strstr(shown(app,kTMsg),bad[i][1]));
        settle(app);tick(app);
        assert(n_start==before+1u && strstr(shown(app,kTMsg),bad[i][1]) && is(app,kTState,"Not regenerating"));
    }

    // Closing the app while a command runs: not killed.
    // Review 2026-12-24: a long translated message is kept whole here (the screen's own limit cuts it between letters).
    {char longText[220]="";for(unsigned i=0;i<100u;++i)strcat(longText,"\xc3\xa9");
     app->result(longText);assert(!strcmp(shown(app,kTMsg),longText));app->bar_[0]=0;}
    hold=true;press(app,kStart);tick(app);press(app,kStart);tick(app);assert(job_running);
    assert(app->onFinalize());
    assert(kills_of_job==0);
    end_job("OK start\n");
    {   // the app opened during a regeneration: its start was not seen, so "more than"; closed and opened: it goes on
        MDPF* late=make();
        status_reply=VALUES("640000","1","0","0","1","190");
        open_page(late,100u);settle(late);tick(late);
        assert(seconds(late)>=0 && seconds(late)<=3 && strstr(shown(late,kTState),">"));
        leave_page(late,100u);tick(late);tick(late,120000);open_page(late,100u);settle(late);tick(late);
        assert(seconds(late)>=120 && seconds(late)<=130);
        delete late;
    }
    assert(hmi_test_write_count==0);   // MDPF never writes a model or a property to iDrive
    printf("mdpf page: ok (%u reads, %u starts, %u new filters)\n",n_status,n_start,n_filter);
    return 0;
}
