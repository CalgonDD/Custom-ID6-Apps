// Save Diagnostics' plugin (src/savediag.cpp) on the host: the real class with a stand-in snapshot script on a real
// pipe. Checks the button starts one `/bin/sh savediag-snapshot.sh`, a second press or leaving the page starts no
// second one, presses while the page is hidden start nothing, the script's lines (P/W/K/L/F/DONE/E) become plain
// statuses, the list shows the five newest finished snapshots (never .part), the plugin's destroy leaves a save
// running, and that nothing is ever written to iDrive.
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

// ---- the stand-in script: holds its end of the pipe until the test ends it ----
static const pid_t kWorkerPid=7400;
static bool running=false;
static int held=-1;
static unsigned n_starts=0,n_terms=0;
static char last_args[256];
static int test_kill(pid_t pid,int sig){if(pid==kWorkerPid&&running&&sig!=0)++n_terms;return 0;}
#define kill test_kill
#define DIAGNOSTIC_WORKER_H
static void say(const char* text){assert(held>=0);size_t n=strlen(text);while(n){ssize_t w=write(held,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static void finish(const char* text){say(text);close(held);held=-1;running=false;}
static inline pid_t launch(const char* const* args,int output,bool=false){
    assert(!running&&held<0);   // never two saves
    last_args[0]=0;
    for(unsigned i=0;args[i];++i){strcat(last_args,args[i]);strcat(last_args," ");}
    held=dup(output);running=true;++n_starts;
    return kWorkerPid;
}
static inline void reap_worker(pid_t& child){if(child==kWorkerPid&&!running)child=-1;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define SAVEDIAG_DASH_PROGRAM "build/no-such-program"
#define SAVEDIAG_DASH_PACK "plugin/SaveDiag_screen.pak"
#define SAVEDIAG_SNAP_DIR "build/savediag-test-snaps"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/savediag.cpp"
#undef class

static void open_page(SaveDiag* app){app->event(100u,11,true);app->event(100u,1,true);app->advance(hmi_test_now+300);}
static void leave_page(SaveDiag* app){app->event(100u,1,false);app->event(100u,11,false);app->advance(hmi_test_now+300);}
static void press(SaveDiag* app,unsigned id,unsigned times=1){for(unsigned i=0;i<times;++i)app->event(0,id,true);}
static void tick(SaveDiag* app,unsigned ms=300){app->advance(hmi_test_now+ms);}
static const char* text(SaveDiag* app,unsigned model){app->fillTexts();return app->text_[model-kFirstText];}
static void snapshot(const char* name,long bytes){
    char path[256];snprintf(path,sizeof path,SAVEDIAG_SNAP_DIR "/%s",name);
    FILE* f=fopen(path,"wb");assert(f);if(bytes>0){fseek(f,bytes-1,SEEK_SET);fputc(0,f);}fclose(f);
}
static SaveDiag* make(){
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    SaveDiag* app=static_cast<SaveDiag*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}

int main(){
    signal(SIGPIPE,SIG_IGN);
    system("rm -rf " SAVEDIAG_SNAP_DIR);
    mkdir("build",0755);mkdir(SAVEDIAG_SNAP_DIR,0755);
    SaveDiag* app=make();

    // A press while the page is not showing (a page switch, the knob) starts nothing.
    press(app,kSave);tick(app);
    assert(n_starts==0);

    open_page(app);
    assert(n_starts==0);
    assert(!strcmp(text(app,kTButton),"Save diagnostics"));
    assert(!strcmp(text(app,kTStatus),"Press Save diagnostics straight after a problem."));
    assert(!strcmp(text(app,kTSnap0),"No snapshots saved yet"));

    // One press (50 in one tick are one): one script, run by /bin/sh.
    press(app,kSave,50);tick(app);
    assert(n_starts==1&&!strcmp(last_args,"/bin/sh /var/opt/hmi/data/ID5/Plugins/SaveDiag/savediag-snapshot.sh "));
    assert(!strcmp(text(app,kTStatus),"Saving... (about 2 minutes)"));
    assert(!strcmp(text(app,kTButton),"Saving..."));

    // Pressing again, or leaving and coming back, starts no second save (launch() asserts it).
    press(app,kSave);tick(app);
    leave_page(app);tick(app,2000);open_page(app);
    assert(n_starts==1&&n_terms==0);
    assert(!strcmp(text(app,kTStatus),"Saving... (about 2 minutes)"));

    // The script's lines, the second one split across two reads.
    say("P syslog\nW mboost-col");tick(app);
    assert(!strcmp(text(app,kTStep),"Now saving: system log"));
    say("lector-qnx\n");tick(app);
    assert(!strcmp(text(app,kTStep),"Waiting for MBoost to stop..."));
    say("P lighting\n");tick(app);
    assert(!strcmp(text(app,kTStep),"Now saving: lighting module"));

    // Done, with the module checks skipped; the list shows it (and never a .part).
    snapshot("snapshot-20261212-143200.txt",1258291);
    snapshot("snapshot-20261212-150000.txt.part",10);
    finish("K mmemory-qnx\nDONE snapshot-20261212-143200.txt 1258291\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Saved 14:32"));
    assert(!strcmp(text(app,kTStep),"Module checks skipped: M Memory was running"));
    assert(!strcmp(text(app,kTButton),"Save diagnostics"));
    assert(!strcmp(text(app,kTSnap0),"14:32  12 Dec  1.2 MB"));
    assert(!strcmp(text(app,kTSnap0+1u),""));

    // Six on the car (the script keeps five; the page never shows more than five), newest first.
    snapshot("snapshot-20261210-090500.txt",400000);
    snapshot("snapshot-20261211-101000.txt",2000);
    snapshot("snapshot-20261211-111100.txt",3000000);
    snapshot("snapshot-20261209-080000.txt",1000);
    snapshot("snapshot-20261208-070000.txt",1000);
    leave_page(app);tick(app,2000);open_page(app);
    assert(!strcmp(text(app,kTSnap0),"14:32  12 Dec  1.2 MB"));
    assert(!strcmp(text(app,kTSnap0+1u),"11:11  11 Dec  2.9 MB"));
    assert(!strcmp(text(app,kTSnap0+2u),"10:10  11 Dec  0.1 MB"));
    assert(!strcmp(text(app,kTSnap0+4u),"08:00  9 Dec  0.1 MB"));

    // Stopped early: low space, then the 3 MB limit.
    press(app,kSave);tick(app);
    finish("P syslog\nL\nDONE snapshot-20261212-143200.txt 5000\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Saved 14:32 (stopped early: the iDrive is low on space)"));
    press(app,kSave);tick(app);
    finish("F\nDONE snapshot-20261212-143200.txt 3145728\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Saved 14:32 (3 MB limit reached)"));

    // Refusals and a script that ends without DONE.
    press(app,kSave);tick(app);
    finish("E space\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Not enough space on the iDrive"));
    press(app,kSave);tick(app);
    finish("E busy\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Already saving"));
    press(app,kSave);tick(app);
    finish("P syslog\n");tick(app);tick(app);
    assert(!strcmp(text(app,kTStatus),"Could not save"));
    assert(!strcmp(text(app,kTStep),""));

    // Destroy while saving: the save carries on (no signal sent).
    press(app,kSave);tick(app);
    assert(running);
    const unsigned terms=n_terms;
    app->onFinalize();
    assert(n_terms==terms);

    assert(hmi_test_write_count==0);   // nothing written to iDrive
    system("rm -rf " SAVEDIAG_SNAP_DIR);
    puts("savediag page: ok");
    return 0;
}
