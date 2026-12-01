// CarPlay hand-over after AirPlay mirroring. Phase 1 (probe, car-proven 2026-11-30 probe 2) + phase 2 (the fix, owner
// approved 2026-11-30; design: Projects/ID6_App_Installer/CARPLAY_HANDOVER_PHASE2_DESIGN_2026-11-30.md).
//
// Why: after AirPlay mirroring the phone accepts CarPlay's screen but never reopens its picture stream (camera-film /
// frozen CarPlay); leaving CarPlay and opening it again fixes it. Phase 2 asks the iDrive's own CarPlay service to
// borrow and give back the screen (see "Phase 2" below). The phase 1 path it relies on:
//  1. guard: the iDrive code and the CarPlay service's method table are exactly one of the builds that were decompiled
//     (kCphBuilds: the owner's car + 4 versions from PSdZData, Firmware_Analysis/HmiMain3D_versions). Read through
//     /proc/self/as, so a different build can never fault the read.
//  2. the thread the plugin starts on (onInit). Only if it is the iDrive's own thread "tHMI_App" are the iDrive's
//     proc unit and timer looked up there (getHmiProcUnit / getHmiTimer, libhmicom), as the iDrive itself does.
//  3. a one-shot iDrive timer (CHmiTimer::_setTimer, mutex-protected, callable from any thread) armed from the Airplay
//     app's own thread when its page opens. Its callback runs on the iDrive's thread; there it logs the thread name and
//     reads, without calling it, the CarPlay service the iDrive keeps under "IHmiCarPlayService" (only if this thread
//     already holds it: no new request is made). Field reads go through /proc/self/as too.
// Everything is logged to the shared trace ("Airplay cph ..."). Any mismatch or missing symbol: nothing more is done.
#ifndef CARPLAY_HANDOVER_H
#define CARPLAY_HANDOVER_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef bool (*CphReader)(uint32_t address,void* out,size_t size);

struct CphGuard { const char* name; uint32_t address; unsigned count; const uint32_t* words; };
// One iDrive HMI build (HmiMain3D) the fix knows exactly. Owner chose per-version tables (2026-11-30): the fix acts only
// on a build listed here, and only if every guard of that build matches the running code.
struct CphBuild {
    const char* name;
    uint32_t native_screen;      // requestNativeScreen(service, type): 5 borrow, 6 give back
    uint32_t vptr, vptr2;        // CHmiCarPlayService primary vtable and its second base (stored at +4)
    unsigned guard_count;
    const CphGuard* guards;
};

// Words from each ELF file. Function guards: the first 8 instructions. Vtable guard: every slot.
// The guarded code was checked in each build (Firmware_Analysis/HmiMain3D_versions): requestNativeScreen has the same
// cases (5 = transfer 3 borrow, 6 = transfer 4 give back, neither touches +0x88), the same fields (+0x14 proxy,
// proxy+0x58 == 2, +0x84, +0x88) and the same changeMode -> sendChangeModes -> proxy+0x4d40 path.
static const uint32_t kCphChangeMode[]={0xe92d4810u,0xe28db008u,0xe24dd01cu,0xe1a04000u,0xe590c02cu,0xe5900034u,0xe50b301cu,0xe59b3004u};
static const uint32_t kCphSendModes[]={0xe92d4ff0u,0xe59f32a8u,0xe28db020u,0xe24ddf65u,0xe1a04000u,0xe50b1198u,0xe593604cu,0xe2166001u};
// requestNativeScreen's first 8 words; word 6 (a logging field load) differs between builds.
#define CPH_NATIVE_SCREEN(w6) {0xe92d48f0u,0xe59f3434u,0xe28db014u,0xe24dde23u,0xe1a04000u,0xe1a06001u,w6,0xe2177001u}

// The owner's car, NBTevo_V20153I (HmiMain3D SHA256 DA1B705D...). Car-proven 2026-11-30.
static const uint32_t kCphCarNative[]=CPH_NATIVE_SCREEN(0xe5937084u);
static const uint32_t kCphCarRequestUi[]={0xe92d48f0u,0xe59f36d4u,0xe28db014u,0xe24dde31u,0xe1a05000u,0xe1a06001u,0xe59370f4u,0xe2177001u};
static const uint32_t kCphCarVtable[]={0x00441d28u,0x00441b08u,0x004413f4u,0x00441404u,0x00441450u,0x0044142cu,0x004434ccu,0x00447e5cu,
                                       0x0044143cu,0x0044502cu,0x0044858cu,0x00449130u,0x00449140u,0x00449150u,0x00448eb0u,0x00445c10u};
static const CphGuard kCphCarGuards[]={
    {"requestNativeScreen",0x00444bb4u,8,kCphCarNative},
    {"changeMode",0x00443238u,8,kCphChangeMode},
    {"sendChangeModes",0x00442d70u,8,kCphSendModes},
    {"requestCarPlayUI",0x00447e5cu,8,kCphCarRequestUi},
    {"vtable",0x02aa4958u,16,kCphCarVtable},
};
// PSdZData 4.41.10, swfl_00002720 (hmiMain) 007_001_016 (HmiMain3D SHA256 6f2e2cb2...). Not car-tested.
static const uint32_t kCph001016Native[]=CPH_NATIVE_SCREEN(0xe593705cu);
static const uint32_t kCph001016Vtable[]={0x00440c44u,0x00440a24u,0x00440310u,0x00440320u,0x0044036cu,0x00440348u,0x00441b04u,0x0044690cu,
                                          0x00440358u,0x004426bcu,0x00446fbcu,0x00447dc8u,0x00447dd8u,0x00447de8u,0x00443064u,0x00447ac4u};
static const CphGuard kCph001016Guards[]={
    {"requestNativeScreen",0x00442244u,8,kCph001016Native},
    {"changeMode",0x004421b0u,8,kCphChangeMode},
    {"sendChangeModes",0x00441ce8u,8,kCphSendModes},
    {"vtable",0x02a9a130u,16,kCph001016Vtable},
};
// 007_030_001 (418906bf...): the CarPlay interface grew to 18 slots (two new after processHardKey). Not car-tested.
static const uint32_t kCph030001Native[]=CPH_NATIVE_SCREEN(0xe5937084u);
static const uint32_t kCph030001Vtable[]={0x00456114u,0x00455ebcu,0x00455770u,0x00455780u,0x004557ccu,0x004557a8u,0x00457928u,0x0045c3dcu,0x004557b8u,
                                          0x004594d8u,0x0045cb80u,0x00455e98u,0x00455e7cu,0x0045d724u,0x0045d734u,0x0045d744u,0x0045d4a4u,0x0045a0bcu};
static const CphGuard kCph030001Guards[]={
    {"requestNativeScreen",0x00459060u,8,kCph030001Native},
    {"changeMode",0x00457694u,8,kCphChangeMode},
    {"sendChangeModes",0x004571ccu,8,kCphSendModes},
    {"vtable",0x02ae6b78u,18,kCph030001Vtable},
};
// 007_039_008 (73b094fc...). Not car-tested.
static const uint32_t kCph039008Native[]=CPH_NATIVE_SCREEN(0xe593708cu);
static const uint32_t kCph039008Vtable[]={0x004565bcu,0x00456364u,0x00455c18u,0x00455c28u,0x00455c74u,0x00455c50u,0x00457dd0u,0x0045ca10u,0x00455c60u,
                                          0x00459b4cu,0x0045d1b4u,0x00456340u,0x00456324u,0x0045dd58u,0x0045dd68u,0x0045dd78u,0x0045dad8u,0x0045a730u};
static const CphGuard kCph039008Guards[]={
    {"requestNativeScreen",0x004596d4u,8,kCph039008Native},
    {"changeMode",0x00457b3cu,8,kCphChangeMode},
    {"sendChangeModes",0x00457674u,8,kCphSendModes},
    {"vtable",0x02b05ab8u,18,kCph039008Vtable},
};
// 007_047_001 (601ebca3...). Not car-tested.
static const uint32_t kCph047001Native[]=CPH_NATIVE_SCREEN(0xe593708cu);
static const uint32_t kCph047001Vtable[]={0x00457198u,0x00456f40u,0x004567f4u,0x00456804u,0x00456850u,0x0045682cu,0x004589acu,0x0045d5ecu,0x0045683cu,
                                          0x0045a728u,0x0045dd90u,0x00456f1cu,0x00456f00u,0x0045e934u,0x0045e944u,0x0045e954u,0x0045e6b4u,0x0045b30cu};
static const CphGuard kCph047001Guards[]={
    {"requestNativeScreen",0x0045a2b0u,8,kCph047001Native},
    {"changeMode",0x00458718u,8,kCphChangeMode},
    {"sendChangeModes",0x00458250u,8,kCphSendModes},
    {"vtable",0x02b08698u,18,kCph047001Vtable},
};
#define CPH_GUARDS(g) sizeof g/sizeof g[0],g
static const CphBuild kCphBuilds[]={
    {"V20153I",0x00444bb4u,0x02aa4958u,0x02aa49a0u,CPH_GUARDS(kCphCarGuards)},
    {"2720_007_001_016",0x00442244u,0x02a9a130u,0x02a9a178u,CPH_GUARDS(kCph001016Guards)},
    {"2720_007_030_001",0x00459060u,0x02ae6b78u,0x02ae6bc8u,CPH_GUARDS(kCph030001Guards)},
    {"2720_007_039_008",0x004596d4u,0x02b05ab8u,0x02b05b08u,CPH_GUARDS(kCph039008Guards)},
    {"2720_007_047_001",0x0045a2b0u,0x02b08698u,0x02b086e8u,CPH_GUARDS(kCph047001Guards)},
};
static inline unsigned cph_build_count() { return sizeof kCphBuilds/sizeof kCphBuilds[0]; }

// Returns the number of this build's guards that match; fills `failed` with the first one that doesn't ("" if all do).
static inline unsigned cph_check_build(const CphBuild& build,CphReader read,char* failed,size_t size) {
    unsigned ok=0;
    if (size) failed[0]=0;
    for (unsigned g=0;g<build.guard_count;++g) {
        uint32_t words[32];
        const CphGuard& guard=build.guards[g];
        bool same=guard.count<=32 && read(guard.address,words,guard.count*4u) &&
                  memcmp(words,guard.words,guard.count*4u)==0;
        if (same) ++ok;
        else if (size && !failed[0]) snprintf(failed,size,"%s",guard.name);
    }
    return ok;
}
// The running iDrive's build: the only listed build whose every guard matches. 0 if none (or, impossibly, several).
static inline const CphBuild* cph_select_build(CphReader read) {
    const CphBuild* found=0;
    for (unsigned b=0;b<cph_build_count();++b) {
        char failed[32];
        if (cph_check_build(kCphBuilds[b],read,failed,sizeof failed)!=kCphBuilds[b].guard_count) continue;
        if (found) return 0;
        found=&kCphBuilds[b];
    }
    return found;
}

// What the timer callback saw of the service (all values read, never written).
struct CphService {
    uint32_t object, vptr, vptr2, proxy, proxy_state, last_native, borrow_count;
    bool read_ok;
};
// object: the service pointer. Offsets from the decompile: +0x14 the CarPlay proxy (its +0x58 == 2 when CarPlay is
// connected; requestNativeScreen only acts then), +0x84 the last native-screen type sent, +0x88 the borrow count.
static inline void cph_read_service(CphReader read,uint32_t object,CphService* s) {
    memset(s,0,sizeof *s);
    s->object=object;
    if (!object) return;
    s->read_ok=read(object,&s->vptr,4) && read(object+4u,&s->vptr2,4) && read(object+0x14u,&s->proxy,4) &&
               read(object+0x84u,&s->last_native,4) && read(object+0x88u,&s->borrow_count,4);
    if (s->read_ok && s->proxy) s->read_ok=read(s->proxy+0x58u,&s->proxy_state,4);
}
static inline bool cph_service_matches(const CphBuild* build,const CphService& s) {
    return build && s.read_ok && s.vptr==build->vptr && s.vptr2==build->vptr2;
}

// ---- Phase 2 (owner approved 2026-11-30 "Let's do it let's build"): when to nudge CarPlay. Pure, tested on the PC.
// After the phone mirrors (receiver picture_state=1), the next time the iDrive shows CarPlay (graphicalContext 2287,
// proven = the owner's CarPlay opens in test A) wait kCphCheckMs, then on tHMI_App borrow the screen
// (requestNativeScreen 5) and give it back kCphGiveBackMs later (6). Once per mirroring session.
static const int kCphCarPlayContext=2287;
// Other builds may number their screens differently, so CarPlay is also recognised by the widget the iDrive reports
// with it: every CarPlay open except the first after an iDrive start reports "eWidgetType_ProjectedUIWidget"
// (owner's pulls 2026-11-30: tA, p3, p4); the first reports GFXIDENTIFIER_INVALID.
static const char kCphProjectedWidget[]="eWidgetType_ProjectedUIWidget";
// Car run 2026-11-30 20:59 with 1500/500: worked (CarPlay live after), but the iDrive menu showed for ~0.55 s (it
// appeared 217 ms after the borrow) and the old picture for ~1.7 s first. Owner: "Try shorter" -> 700/150: give the
// screen back before the menu is drawn, if the phone still restarts its picture with the shorter gap (car test).
static const unsigned kCphCheckMs=700u, kCphGiveBackMs=150u;
enum CphPhase { kCphIdle=0, kCphWaiting=1, kCphBorrowed=2 };
enum CphCheck { kCphNothing=0, kCphBorrow=1, kCphLeftCarPlay=2, kCphBlocked=3, kCphServiceNotReady=4 };
struct CphPlan {
    bool need;        // the phone mirrored since the last nudge
    int phase;        // CphPhase
    int context;      // the iDrive screen on show (graphicalContext visibleContext)
    bool on_carplay;  // that screen is CarPlay (context 2287 or the projected-UI widget)
    bool blocked;     // reverse gear or parking sensors
    unsigned nudges;
};
static inline void cph_plan_reset(CphPlan* p) { p->need=false; p->phase=kCphIdle; p->context=-1; p->on_carplay=false; p->blocked=false; p->nudges=0; }
// graphicalContext says CarPlay: its screen number, or the projected-UI widget in its text.
static inline bool cph_is_carplay(int context,const char* text) {
    return context==kCphCarPlayContext || (text && strstr(text,kCphProjectedWidget));
}
static inline void cph_plan_mirrored(CphPlan* p) { p->need=true; }
static inline void cph_plan_blocked(CphPlan* p,bool blocked) { p->blocked=blocked; }
// The iDrive screen changed. true: arm the check timer (kCphCheckMs).
static inline bool cph_plan_context(CphPlan* p,int context,bool on_carplay) {
    p->context=context;
    p->on_carplay=on_carplay;
    if (!on_carplay || !p->need || p->phase!=kCphIdle || p->blocked) return false;
    p->phase=kCphWaiting;
    return true;
}
// The check timer fired (on tHMI_App). service_ready: CarPlay service found, connected, nothing borrowed.
// kCphBorrow: borrow now and arm the give-back. Anything else: nothing is done; the note stays for the next open.
static inline int cph_plan_check(CphPlan* p,bool service_ready) {
    if (p->phase!=kCphWaiting) return kCphNothing;
    p->phase=kCphIdle;
    if (!p->on_carplay) return kCphLeftCarPlay;
    if (p->blocked) return kCphBlocked;
    if (!service_ready) return kCphServiceNotReady;
    p->phase=kCphBorrowed;
    p->need=false;
    ++p->nudges;
    return kCphBorrow;
}
// The give-back timer fired. true: give the screen back now (always, once borrowed).
static inline bool cph_plan_give_back(CphPlan* p) {
    if (p->phase!=kCphBorrowed) return false;
    p->phase=kCphIdle;
    return true;
}
static inline const char* cph_check_name(int c) {
    switch (c) {
    case kCphBorrow: return "borrow";
    case kCphLeftCarPlay: return "left_carplay";
    case kCphBlocked: return "reverse_or_pdc";
    case kCphServiceNotReady: return "service_not_ready";
    default: return "nothing";
    }
}
static inline bool cph_service_ready(const CphBuild* build,const CphService& s) {
    return cph_service_matches(build,s) && s.proxy && s.proxy_state==2u && s.borrow_count==0u;
}

#if defined(__QNX__) && !defined(CPH_HOST_TEST)
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/types.h>
#include <unistd.h>

namespace cph {
typedef void* (*GetProcUnit)();
typedef void* (*GetTimer)(void*);
// ARM EABI: a member-function pointer is passed as two words (function, this-adjust * 2) in consecutive registers.
// The second unsigned is the REPEAT PERIOD in ms (0 = one-shot). Car run 2026-11-30 15:31: the probe passed the
// page generation (1, 2) there, so each page open added a timer firing every 1-2 ms on tHMI_App for good
// (1625 callbacks in 2 s in the trace, iDrive screens lagging). Proven from CHmiTimerSource::run, which re-inserts
// an entry whose period is non-zero.
typedef int (*SetTimer)(void* timer,void* object,void (*fn)(void*,unsigned,unsigned,unsigned short),int adjust,
                        unsigned ms,unsigned period_ms,unsigned short tag);
typedef void (*KillTimer)(void* timer,void* object,void (*fn)(void*,unsigned,unsigned,unsigned short),int adjust,int id);
typedef void* (*GetCache)(const char*);

typedef void (*NativeScreen)(void* service,int type);   // requestNativeScreen (ARM code, fixed address per build)
static const int kCphBorrowType=5, kCphGiveBackType=6;   // 5: transfer 3 (borrow), 6: transfer 4 (unborrow); neither
                                                         // touches the iDrive's own borrow count (+0x88)

struct State {
    int as_fd;
    const CphBuild* build;   // the running iDrive build (every guard matched), 0 = unknown: nothing is done
    bool on_hmi_thread;
    void* proc_unit;
    void* timer;
    SetTimer set_timer;
    KillTimer kill_timer;
    GetCache get_cache;
    volatile int check_id, give_back_id;   // ids of the armed one-shot timers, 0 when none
    uint32_t borrowed_service;             // the service borrowed from, for the give-back
    pthread_mutex_t lock;                  // guards plan, check_id, give_back_id, borrowed_service.
                                           // Never held while calling the iDrive (timer or CarPlay service).
    CphPlan plan;
};
static State state={-1,0,false,0,0,0,0,0,0,0,0,PTHREAD_MUTEX_INITIALIZER,{false,kCphIdle,-1,false,false,0}};

static bool read_self(uint32_t address,void* out,size_t size) {
    if (state.as_fd<0) return false;
    return pread64(state.as_fd,out,size,static_cast<off64_t>(address))==static_cast<ssize_t>(size);
}
static void thread_name(char* name,size_t size) {
    name[0]=0;
    if (pthread_getname_np(pthread_self(),name,static_cast<int>(size))!=EOK) snprintf(name,size,"?");
}

// The CarPlay service the iDrive keeps under "IHmiCarPlayService", only if this thread already holds it (the
// iDrive's own lookup minus its "request" step: cache->get() (vtable slot 2), then entry+8 = instance). Car-proven
// on tHMI_App 2026-11-30 (probe 2: cached=1, match=1).
static uint32_t find_service(int* cached) {
    uint32_t object=0;
    *cached=-1;
    if (!state.get_cache) return 0;
    void* cache=state.get_cache("IHmiCarPlayService");
    if (!cache) return 0;
    typedef void* (*Get)(void*);
    Get get=*reinterpret_cast<Get*>(*reinterpret_cast<char**>(cache)+8);
    void* entry=get(cache);
    *cached=entry ? 0 : -2;
    if (entry && read_self(reinterpret_cast<uint32_t>(entry)+8u,&object,4)) *cached=object ? 1 : 0;
    return object;
}
static bool on_idrive_thread() {
    char name[32];
    thread_name(name,sizeof name);
    return strcmp(name,"tHMI_App")==0;
}
typedef void (*TimerFn)(void*,unsigned,unsigned,unsigned short);
// Removes a one-shot timer from inside its own callback (belt and braces, as probe 2). Never under the lock.
static void kill_own(TimerFn fn,int id) {
    if (state.kill_timer && state.timer && id>0) state.kill_timer(state.timer,&state,fn,0,id);
}
static int set_one_shot(TimerFn fn,unsigned ms,unsigned short tag) {
    const int id=state.set_timer(state.timer,&state,fn,0,ms,0u,tag);   // period 0: one-shot (proven, probe 2)
    return id ? id : -1;
}
static void native_screen(uint32_t object,int type) {
    reinterpret_cast<NativeScreen>(state.build->native_screen)(reinterpret_cast<void*>(object),type);
}
static void give_back_now(const char* why) {
    pthread_mutex_lock(&state.lock);
    const bool go=cph_plan_give_back(&state.plan);
    const uint32_t object=state.borrowed_service;
    state.borrowed_service=0;
    pthread_mutex_unlock(&state.lock);
    if (!go || !object) return;
    CphService s;
    cph_read_service(read_self,object,&s);
    const bool ok=cph_service_matches(state.build,s) && s.proxy && s.proxy_state==2u;   // it only acts in state 2
    if (ok) native_screen(object,kCphGiveBackType);
    char event[160];
    snprintf(event,sizeof event,"cph fix give_back %s why=%s service=0x%x proxy_state=%u borrows=%u",
             ok ? "sent" : "skipped",why,object,s.proxy_state,s.borrow_count);
    trace_event("Airplay",event);
}

// Give-back timer (tHMI_App): always gives the screen back once borrowed.
static void on_give_back(void*,unsigned id,unsigned,unsigned short) {
    pthread_mutex_lock(&state.lock);
    const int armed=state.give_back_id;
    state.give_back_id=0;
    pthread_mutex_unlock(&state.lock);
    kill_own(on_give_back,armed>0 ? armed : static_cast<int>(id));
    give_back_now("timer");
}

// Check timer (tHMI_App): kCphCheckMs after CarPlay came on screen following a mirroring session.
static void on_check(void*,unsigned id,unsigned,unsigned short) {
    pthread_mutex_lock(&state.lock);
    const int armed=state.check_id;
    state.check_id=0;
    pthread_mutex_unlock(&state.lock);
    kill_own(on_check,armed>0 ? armed : static_cast<int>(id));
    char event[240];
    if (!on_idrive_thread()) {   // never call the CarPlay service from another thread
        pthread_mutex_lock(&state.lock);
        cph_plan_check(&state.plan,false);
        pthread_mutex_unlock(&state.lock);
        trace_event("Airplay","cph fix skipped why=not_idrive_thread");
        return;
    }
    int cached;
    const uint32_t object=find_service(&cached);
    CphService s;
    cph_read_service(read_self,object,&s);
    pthread_mutex_lock(&state.lock);
    const int result=cph_plan_check(&state.plan,cph_service_ready(state.build,s));
    const int context=state.plan.context;
    if (result==kCphBorrow) state.borrowed_service=object;
    pthread_mutex_unlock(&state.lock);
    snprintf(event,sizeof event,"cph fix check result=%s context=%d cached=%d service=0x%x match=%d proxy_state=%u "
             "borrows=%u last_native=%u",cph_check_name(result),context,cached,object,cph_service_matches(state.build,s) ? 1 : 0,
             s.proxy_state,s.borrow_count,s.last_native);
    trace_event("Airplay",event);
    if (result!=kCphBorrow) return;
    native_screen(object,kCphBorrowType);
    const int give=set_one_shot(on_give_back,kCphGiveBackMs,0x4347u);
    pthread_mutex_lock(&state.lock);
    state.give_back_id=give;
    pthread_mutex_unlock(&state.lock);
    snprintf(event,sizeof event,"cph fix borrow sent service=0x%x give_back_id=%d in_ms=%u",object,give,kCphGiveBackMs);
    trace_event("Airplay",event);
    if (give<=0) give_back_now("no_timer");   // the timer could not be armed: give it back straight away
}

// From onInit. Returns true when the timer is ready to arm.
static bool init() {
    char name[32],event[320],builds[160]="";
    thread_name(name,sizeof name);
    if (state.as_fd<0) state.as_fd=open("/proc/self/as",O_RDONLY);
    state.build=cph_select_build(read_self);
    for (unsigned b=0;b<cph_build_count();++b) {   // how far each known build matched, for the trace
        char failed[32],part[40];
        const unsigned ok=cph_check_build(kCphBuilds[b],read_self,failed,sizeof failed);
        snprintf(part,sizeof part,"%s%u/%u",b ? "," : "",ok,kCphBuilds[b].guard_count);
        strncat(builds,part,sizeof builds-strlen(builds)-1);
    }
    state.on_hmi_thread=strcmp(name,"tHMI_App")==0;
    GetProcUnit get_proc=0;
    GetTimer get_timer=0;
    if (state.build) {
        get_proc=reinterpret_cast<GetProcUnit>(dlsym(RTLD_DEFAULT,"_Z14getHmiProcUnitv"));
        get_timer=reinterpret_cast<GetTimer>(dlsym(RTLD_DEFAULT,"_Z11getHmiTimerP12IHmiProcUnit"));
        state.set_timer=reinterpret_cast<SetTimer>(dlsym(RTLD_DEFAULT,"_ZN9CHmiTimer9_setTimerEPvM15CDelegateTargetFvjjtEjjt"));
        state.kill_timer=reinterpret_cast<KillTimer>(dlsym(RTLD_DEFAULT,"_ZN9CHmiTimer10_killTimerEPvM15CDelegateTargetFvjjtEi"));
        state.get_cache=reinterpret_cast<GetCache>(dlsym(RTLD_DEFAULT,"_ZN9hmiplugin28getInstanceCacheByIdentifierEPKc"));
    }
    const bool syms=get_proc && get_timer && state.set_timer && state.kill_timer && state.get_cache;
    if (state.build && state.on_hmi_thread && syms) {
        state.proc_unit=get_proc();
        state.timer=state.proc_unit ? get_timer(state.proc_unit) : 0;
    }
    snprintf(event,sizeof event,"cph init tid=%d name=%s as=%d build=%s guards=%s syms=%d proc=%p timer=%p",
             static_cast<int>(pthread_self()),name,state.as_fd>=0 ? 1 : 0,state.build ? state.build->name : "unknown",
             builds,syms ? 1 : 0,state.proc_unit,state.timer);
    trace_event("Airplay",event);
    return state.timer!=0;
}

// From the Airplay app's thread: the receiver reported the phone mirroring.
static void mirrored() {
    if (!state.timer) return;
    pthread_mutex_lock(&state.lock);
    const bool first=!state.plan.need;
    cph_plan_mirrored(&state.plan);
    pthread_mutex_unlock(&state.lock);
    if (first) trace_event("Airplay","cph fix noted mirroring: next CarPlay open gets a nudge");
}
// From the Airplay app's thread: reverse gear or parking sensors on/off.
static void blocked(bool on) {
    pthread_mutex_lock(&state.lock);
    cph_plan_blocked(&state.plan,on);
    pthread_mutex_unlock(&state.lock);
}
// From the Airplay app's thread: the iDrive screen changed (graphicalContext visibleContext).
static void context(int visible_context,const char* text) {
    const bool carplay=cph_is_carplay(visible_context,text);
    if (!state.timer) {   // no iDrive timer (unknown build / not the iDrive thread at start): only track
        pthread_mutex_lock(&state.lock);
        state.plan.context=visible_context;
        state.plan.on_carplay=carplay;
        pthread_mutex_unlock(&state.lock);
        return;
    }
    pthread_mutex_lock(&state.lock);
    const bool arm=cph_plan_context(&state.plan,visible_context,carplay);
    pthread_mutex_unlock(&state.lock);
    if (!arm) return;
    const int id=set_one_shot(on_check,kCphCheckMs,0x4350u);
    pthread_mutex_lock(&state.lock);
    state.check_id=id;
    if (id<=0) cph_plan_check(&state.plan,false);   // not armed: back to idle, the note stays
    pthread_mutex_unlock(&state.lock);
    char event[96];
    snprintf(event,sizeof event,"cph fix armed check id=%d in_ms=%u context=%d",id,kCphCheckMs,visible_context);
    trace_event("Airplay",event);
}

// Before the plugin goes away: no callback into an unloaded library, and never leave the screen borrowed.
static void stop() {
    pthread_mutex_lock(&state.lock);
    const int check=state.check_id, give=state.give_back_id;
    state.check_id=state.give_back_id=0;
    const bool borrowed=state.plan.phase==kCphBorrowed;
    pthread_mutex_unlock(&state.lock);
    if (state.timer && state.kill_timer) {
        if (check>0) state.kill_timer(state.timer,&state,on_check,0,check);
        if (give>0) state.kill_timer(state.timer,&state,on_give_back,0,give);
        if (check>0 || give>0) trace_event("Airplay","cph timers killed");
    }
    if (borrowed) {
        if (on_idrive_thread()) give_back_now("stop");
        else trace_event("Airplay","cph fix stop while borrowed, not on the iDrive thread: give-back NOT sent");
    }
    state.timer=0;
}
}  // namespace cph
#else
namespace cph {   // host builds and tests: does nothing
static inline bool init() { return false; }
static inline void mirrored() {}
static inline void blocked(bool) {}
static inline void context(int,const char*) {}
static inline void stop() {}
}
#endif

#endif
