// MCodes' forced exhaust flap on the host: the real class with a stand-in worker.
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
// Reads only, from the test's own folder (the plugin's open() is this one).
extern "C" int hmi_test_open(const char* path,int flags,...){
    if((flags&O_ACCMODE)!=O_RDONLY){errno=EACCES;return -1;}
    FILE* f=fopen(path,"r");
    if(!f){errno=ENOENT;return -1;}
    int fd=dup(fileno(f));fclose(f);return fd;
}
void* operator new(size_t size){void* p=malloc(size);if(!p)abort();return p;}
void operator delete(void* p) throw(){free(p);}

// ---- the stand-in worker: answers each --flap job at once with `reply` ----
static char reply[64]="P E OK\nDONE\n";
static char all_args[8192];
static unsigned n_jobs=0;
static const pid_t kQuick=7001;
#define DIAGNOSTIC_WORKER_H
static inline bool installed_gateway(const char*,char (&host)[16]){strcpy(host,"169.254.1.2");return true;}
static void say(int fd,const char* text){size_t n=strlen(text);while(n){ssize_t w=write(fd,text,n);if(w<=0)return;text+=w;n-=static_cast<size_t>(w);}}
static inline pid_t launch(const char* const* args,int output,bool=false){
    assert(!strcmp(args[1],"--host") && !strcmp(args[3],"--flap"));
    if(strlen(all_args)+8<sizeof all_args){strcat(all_args,args[4]);strcat(all_args," ");}
    ++n_jobs;
    say(output,reply);
    return kQuick;
}
static inline void reap_worker(pid_t& child){if(child==kQuick)child=-1;}
#define DEBUG_TRACE_H
static inline void trace_event(const char*,const char*){}
static inline void trace_start(const char*){}
static inline void trace_stop(){}
class HmiTraceCall{public:HmiTraceCall(const char*,const char*,const void*,unsigned,bool=true){}};
#include "../src/hmi_rescue.h"
template<class V>static inline void trace_update(bmw::PluginApp* app,const char*,unsigned id,const V& value){rescue_write_begin();app->updateModel(id,value);rescue_write_end();}
static inline pid_t trace_launch(const char*,const void*,const char* const* args,int output){return launch(args,output);}
#define MCODES_DASH_PROGRAM "build/no-such-program"
#define MCODES_DASH_PACK "plugin/MCodes_screen.pak"
#define MCODES_DATA_DIR "build/test-mcodes-data"
#include "plugin_factory.h"
#include "hmi_deadline.h"
#define class struct
#include "../src/mcodes.cpp"
#undef class

static void put_file(const char* path,const char* text){FILE* f=fopen(path,"w");assert(f);fputs(text,f);fclose(f);}
static void wait_s(MCodes* app,unsigned seconds){for(unsigned i=0;i<seconds;++i)app->advance(hmi_test_now+1000);}
static void prefs(const char* resend,const char* restart){
    if(resend)put_file(kFlapResendFile,resend);else unlink(kFlapResendFile);
    if(restart)put_file(kFlapRestartFile,restart);else unlink(kFlapRestartFile);
}
static MCodes* start(const char* saved){
    put_file(MCODES_DATA_DIR "/MCodes-flap-mode",saved);
    all_args[0]=0;n_jobs=0;strcpy(reply,"P E OK\nDONE\n");
    static bmw::IDispatcher dispatcher;static bmw::Bundle bundle;
    MCodes* app=static_cast<MCodes*>(pluginAppInfo.create(dispatcher,"host-test",bundle,bundle));
    assert(app->onInit());
    return app;
}
static void stop(MCodes* app){assert(app->onFinalize());pluginAppInfo.destroy(app);}

static void parse_checks(){
    flap_settings s;
    flap_settings_parse(&s,"");
    assert(s.resend_s==15u && !s.release_on_start);
    flap_settings_parse(&s,"resend=300\nrestart=release\n");
    assert(s.resend_s==300u && s.release_on_start);
    flap_settings_parse(&s,"restart=release\r\nresend=600\r\n");
    assert(s.resend_s==600u && s.release_on_start);
    // Out of range, not a number or unknown: the default for that setting.
    static const char* const bad[]={"resend=14\n","resend=601\n","resend=\n","resend=30s\n","resend=-30\n",
                                    "resend=0000300\n","restart=maybe\n","resend300\n"};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];++i){
        flap_settings_parse(&s,bad[i]);
        assert(s.resend_s==15u && !s.release_on_start);
    }
}

int main(){
    signal(SIGPIPE,SIG_IGN);
    mkdir("build/test-mcodes-data",0755);
    put_file(MCODES_DATA_DIR "/MHDLive-exhaust","1\n");
    parse_checks();

    // No settings file (v2.0.0 as released): a saved Force Open is put back at start, then sent every 15 s.
    prefs(0,0);
    MCodes* app=start("1\n");
    wait_s(app,1);
    assert(!strcmp(all_args,"1 ") && app->flapMode_==1u);
    wait_s(app,13);assert(n_jobs==1u);
    wait_s(app,2);assert(n_jobs==2u);
    stop(app);

    // resend=300: put back at start, then nothing until 5 minutes have passed.
    prefs("resend=300\n",0);
    app=start("1\n");
    wait_s(app,1);assert(n_jobs==1u && app->flapMode_==1u);
    wait_s(app,298);assert(n_jobs==1u);
    wait_s(app,2);assert(n_jobs==2u);
    // A refused re-send is tried again after 15 s, not 5 minutes; once taken, back to 5 minutes.
    strcpy(reply,"P E NRC 13\nDONE\n");
    wait_s(app,301);assert(n_jobs==3u && app->flapMode_==1u);
    strcpy(reply,"P E OK\nDONE\n");
    wait_s(app,16);assert(n_jobs==4u);
    wait_s(app,290);assert(n_jobs==4u);
    wait_s(app,12);assert(n_jobs==5u);
    stop(app);

    // OPTION saves the next-start policy without touching the advanced interval or sending a flap command.
    app=start("0\n");
    app->event(0,35u,true);
    wait_s(app,1);assert(n_jobs==0u);
    assert(loadFlapSettings(kFlapRestartFile).release_on_start);
    assert(loadFlapSettings(kFlapResendFile).resend_s==300u);
    stop(app);
    app=start("1\n");
    wait_s(app,1);
    assert(!strcmp(all_args,"0 ") && app->flapMode_==0u && !app->releaseFlapPending_);
    wait_s(app,600);assert(n_jobs==1u);
    // A refused release is retried until it is confirmed; no force is sent meanwhile.
    stop(app);
    app=start("2\n");
    strcpy(reply,"P E NRC 22\nDONE\n");
    wait_s(app,3);
    assert(n_jobs>=2u && app->releaseFlapPending_ && !strstr(all_args,"2 "));
    strcpy(reply,"P E OK\nDONE\n");
    wait_s(app,2);
    assert(!app->releaseFlapPending_ && app->flapMode_==0u);
    const unsigned released=n_jobs;
    wait_s(app,600);assert(n_jobs==released && !strstr(all_args,"1 ") && !strstr(all_args,"2 "));
    stop(app);

    // restart=release with nothing forced: nothing is sent at all.
    app=start("0\n");
    wait_s(app,30);assert(n_jobs==0u);
    stop(app);

    // Choosing restore again takes effect on the next launch.
    app=start("0\n");
    app->event(0,34u,true);
    assert(!loadFlapSettings(kFlapRestartFile).release_on_start);
    wait_s(app,1);assert(n_jobs==0u);
    stop(app);
    app=start("2\n");
    wait_s(app,1);assert(!strcmp(all_args,"2 "));
    stop(app);

    // Force Open pressed with resend=300: the next send is 5 minutes later, also off the page.
    app=start("0\n");
    app->event(0,27u,true);
    wait_s(app,1);assert(!strcmp(all_args,"1 ") && app->flapMode_==1u);
    wait_s(app,298);assert(n_jobs==1u);
    wait_s(app,2);assert(n_jobs==2u);
    stop(app);

    prefs(0,0);unlink(MCODES_DATA_DIR "/MCodes-flap-mode");
    printf("MCodes flap settings: re-send interval, retry after a refusal and release at start passed.\n");
    return 0;
}
