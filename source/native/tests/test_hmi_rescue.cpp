// src/hmi_rescue.h with real pthreads and real time, and a fake "tHMI_App" whose scheduling calls are
// recorded instead of reaching the OS. Checks: no action while writes are quick; one boost per stuck
// write, always restored; refusals (EPERM) logged and harmless; stop() joins promptly, even mid-boost.
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define HMI_RESCUE_TEST
static pthread_mutex_t log_lock=PTHREAD_MUTEX_INITIALIZER;
static char log_text[16384];
static void trace_event(const char*,const char* text){
    pthread_mutex_lock(&log_lock);
    strncat(log_text,text,sizeof log_text-strlen(log_text)-2);strcat(log_text,"\n");
    pthread_mutex_unlock(&log_lock);
}
static int app_priority=10, app_policy=SCHED_RR, set_calls=0, set_refusal=0, find_refusal=0;
static int boosted_seen=0;
static int rescue_find_app(int* tid){ if(find_refusal) return find_refusal; *tid=5; return 0; }
static int rescue_get(int tid,int* policy,struct sched_param* p){
    assert(tid==5); memset(p,0,sizeof *p); p->sched_priority=app_priority; *policy=app_policy; return 0;
}
static int rescue_set(int tid,int policy,const struct sched_param* p){
    assert(tid==5 && policy==app_policy); ++set_calls;
    if(set_refusal) return set_refusal;
    app_priority=p->sched_priority; if(app_priority==12) ++boosted_seen; return 0;
}
#include "../src/hmi_rescue.h"

static void sleep_ms(unsigned ms){ rescue_sleep_ms(ms); }
static bool logged(const char* what){
    pthread_mutex_lock(&log_lock); bool hit=strstr(log_text,what)!=0; pthread_mutex_unlock(&log_lock); return hit;
}
static void clear_log(){ pthread_mutex_lock(&log_lock); log_text[0]=0; pthread_mutex_unlock(&log_lock); }

int main(){
    rescue_start();
    assert(logged("rescue_watcher_started"));

    // 1. Normal writes (the car's slowest normal write took 32 ms): never touched.
    for(int i=0;i<20;++i){ rescue_write_begin(); sleep_ms(i%2 ? 5 : 30); rescue_write_end(); sleep_ms(20); }
    sleep_ms(300);
    assert(set_calls==0 && app_priority==10);

    // 2. A write stuck 600 ms, then returning: boosted to 12 while stuck, restored to 10 after.
    clear_log();
    rescue_write_begin();
    sleep_ms(500);
    assert(app_priority==12);                   // raised after >50 ms
    sleep_ms(100);
    rescue_write_end();
    sleep_ms(150);
    assert(app_priority==10 && boosted_seen==1);
    assert(logged("rescue_boost tid=5 prio=10->12") && logged("rescue_end write_returned") && logged("restore=ok"));

    // 3. A write that never returns within the 1 s cap: restored at the cap, and only ONE boost for it.
    clear_log();
    rescue_write_begin();
    sleep_ms(2600);
    assert(app_priority==10 && boosted_seen==2);
    assert(logged("rescue_end still_stuck") && logged("restore=ok"));
    rescue_write_end();

    // 4. EPERM: logged, nothing changed, nothing to restore.
    clear_log(); set_refusal=EPERM; const int calls=set_calls;
    rescue_write_begin(); sleep_ms(600); rescue_write_end();
    assert(app_priority==10 && set_calls==calls+1 && logged("stage=setschedparam") && logged("(EPERM)"));
    set_refusal=0;

    // 5. tHMI_App not found: logged, nothing touched.
    clear_log(); find_refusal=ESRCH; const int calls2=set_calls;
    rescue_write_begin(); sleep_ms(600); rescue_write_end();
    assert(set_calls==calls2 && logged("stage=find_tHMI_App"));
    find_refusal=0;

    // 6. Teardown in the middle of a boost: stop() waits for the restore, then the thread is gone.
    clear_log();
    rescue_write_begin(); sleep_ms(500); assert(app_priority==12);
    struct timespec a,b; clock_gettime(CLOCK_MONOTONIC,&a);
    rescue_stop();
    clock_gettime(CLOCK_MONOTONIC,&b);
    const long took=(b.tv_sec-a.tv_sec)*1000+(b.tv_nsec-a.tv_nsec)/1000000;
    assert(app_priority==10 && took<1300 && logged("restore=ok") && logged("rescue_watcher_stopped"));
    rescue_write_end();

    // 7. Another app already has tHMI_App raised when our write sticks: we wait instead of giving up,
    //    and boost ourselves once that app puts it back while our write is still stuck.
    rescue_start(); clear_log(); const int seen=boosted_seen;
    app_priority=12;                                  // the other app's boost
    rescue_write_begin(); sleep_ms(200);
    assert(logged("rescue_waiting") && !logged("rescue_boost"));
    app_priority=10;                                  // the other app restored it
    sleep_ms(60);
    assert(app_priority==12 && boosted_seen==seen+1 && logged("rescue_boost"));

    // 8. While we are boosting, the other app's restore lowers tHMI_App: we raise it again at once.
    app_priority=10;
    sleep_ms(30);
    assert(app_priority==12);
    rescue_write_end(); sleep_ms(40);
    assert(app_priority==10 && logged("rescue_end write_returned") && logged("reraised=1") && logged("restore=ok"));
    rescue_stop();

    // 9. Restartable (onInit after onFinalize), and stop with nothing stuck is quick.
    rescue_start(); clock_gettime(CLOCK_MONOTONIC,&a); rescue_stop(); clock_gettime(CLOCK_MONOTONIC,&b);
    assert((b.tv_sec-a.tv_sec)*1000+(b.tv_nsec-a.tv_nsec)/1000000<300);

    printf("hmi_rescue: quick writes ignored; stuck write boosted 10->12 and restored; one boost per stuck write;"
           " EPERM and missing thread logged; teardown mid-boost restores and joins in %ld ms;"
           " waits for and re-raises after another app's boost.\n",took);
    return 0;
}
