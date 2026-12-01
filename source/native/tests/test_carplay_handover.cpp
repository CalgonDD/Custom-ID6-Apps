// Host test for src/carplay_handover.h: picking the running iDrive build from its guards (fake memory), the service
// read, and the phase 2 rules for when to borrow and give back CarPlay's screen.
#define CPH_HOST_TEST 1
#include "../src/carplay_handover.h"
#include <map>
#include <stdio.h>
#include <stdlib.h>

static std::map<uint32_t,uint32_t> memory;
static bool fake_read(uint32_t address,void* out,size_t size) {
    uint32_t* words=static_cast<uint32_t*>(out);
    for (size_t i=0;i<size/4;++i) {
        std::map<uint32_t,uint32_t>::const_iterator it=memory.find(address+4u*static_cast<uint32_t>(i));
        if (it==memory.end()) return false;   // like an unmapped address: pread fails
        words[i]=it->second;
    }
    return true;
}
static void load_build(const CphBuild& b) {
    memory.clear();
    for (unsigned g=0;g<b.guard_count;++g)
        for (unsigned i=0;i<b.guards[g].count;++i) memory[b.guards[g].address+4u*i]=b.guards[g].words[i];
}
static int failures=0;
static void check(bool ok,const char* what) {
    printf("%s %s\n",ok ? "ok  " : "FAIL",what);
    if (!ok) ++failures;
}

int main() {
    char failed[32],what[120];
    memory.clear();
    check(cph_select_build(fake_read)==0,"nothing mapped: no build");
    check(cph_check_build(kCphBuilds[0],fake_read,failed,sizeof failed)==0 && !strcmp(failed,"requestNativeScreen"),
          "nothing mapped: first failure named");

    // Each known build is recognised from its own code, and only from its own.
    for (unsigned b=0;b<cph_build_count();++b) {
        load_build(kCphBuilds[b]);
        const CphBuild* got=cph_select_build(fake_read);
        snprintf(what,sizeof what,"build %s: recognised",kCphBuilds[b].name);
        check(got==&kCphBuilds[b],what);
        for (unsigned o=0;o<cph_build_count();++o) {
            if (o==b) continue;
            if (cph_check_build(kCphBuilds[o],fake_read,failed,sizeof failed)==kCphBuilds[o].guard_count) {
                snprintf(what,sizeof what,"build %s memory also passes %s",kCphBuilds[b].name,kCphBuilds[o].name);
                check(false,what);
            }
        }
    }
    check(!strcmp(kCphBuilds[0].name,"V20153I") && kCphBuilds[0].native_screen==0x00444bb4u &&
          kCphBuilds[0].vptr==0x02aa4958u && kCphBuilds[0].vptr2==0x02aa49a0u,"owner's car build unchanged (car-proven values)");

    // One changed word anywhere in a build's guards: that build is refused.
    load_build(kCphBuilds[0]);
    memory[0x00443238u+12u]^=1u;
    check(cph_select_build(fake_read)==0 && cph_check_build(kCphBuilds[0],fake_read,failed,sizeof failed)==4 &&
          !strcmp(failed,"changeMode"),"car build, one changed word in changeMode: refused");
    load_build(kCphBuilds[2]);
    memory.erase(kCphBuilds[2].vptr+4u*17u);
    check(cph_select_build(fake_read)==0,"18-slot build, vtable cut short: refused");
    load_build(kCphBuilds[2]);
    memory[kCphBuilds[2].native_screen+24u]^=0x8u;
    check(cph_select_build(fake_read)==0,"18-slot build, requestNativeScreen word 6 changed: refused");

    // Service reads against the selected build.
    const CphBuild* car=&kCphBuilds[0];
    const CphBuild* newer=&kCphBuilds[4];
    load_build(*car);
    CphService s;
    cph_read_service(fake_read,0,&s);
    check(!s.read_ok && !cph_service_matches(car,s),"no service object: nothing read");
    const uint32_t object=0x09c43000u,proxy=0x0a000000u;
    memory[object]=car->vptr; memory[object+4]=car->vptr2; memory[object+0x14]=proxy;
    memory[object+0x84]=6; memory[object+0x88]=0; memory[proxy+0x58]=2;
    cph_read_service(fake_read,object,&s);
    check(s.read_ok && cph_service_matches(car,s) && s.proxy==proxy && s.proxy_state==2 && s.last_native==6,
          "service object read: vtables match, proxy state 2, last native 6");
    check(!cph_service_matches(newer,s) && !cph_service_matches(0,s),"car's service does not match another build or no build");
    memory[object]=newer->vptr; memory[object+4]=newer->vptr2;
    cph_read_service(fake_read,object,&s);
    check(cph_service_matches(newer,s) && !cph_service_matches(car,s),"newer build's service matches only that build");
    memory[object]=car->vptr; memory[object+4]=car->vptr2;
    memory.erase(proxy+0x58);
    cph_read_service(fake_read,object,&s);
    check(!s.read_ok && !cph_service_matches(car,s),"proxy unreadable: read fails, no match");

    // Service readiness for the fix: match + connected + nothing borrowed.
    memory[proxy+0x58]=2; memory[object+0x88]=0;
    cph_read_service(fake_read,object,&s);
    check(cph_service_ready(car,s),"ready: matching service, connected, no borrow");
    check(!cph_service_ready(0,s),"not ready: unknown build");
    memory[object+0x88]=1; cph_read_service(fake_read,object,&s);
    check(!cph_service_ready(car,s),"not ready: something else is borrowing the screen");
    memory[object+0x88]=0; memory[proxy+0x58]=1; cph_read_service(fake_read,object,&s);
    check(!cph_service_ready(car,s),"not ready: CarPlay not connected");
    memory[proxy+0x58]=2;

    // Recognising CarPlay on screen.
    check(cph_is_carplay(2287,"{\"graphicalContext\":{\"visibleContext\":2287,\"widgetType\":\"GFXIDENTIFIER_INVALID\"}}"),
          "CarPlay: screen 2287 (first open after a start)");
    check(cph_is_carplay(4100,"{\"graphicalContext\":{\"visibleContext\":4100,\"widgetType\":\"eWidgetType_ProjectedUIWidget\"}}"),
          "CarPlay: another number with the projected-UI widget");
    check(!cph_is_carplay(3,"{\"graphicalContext\":{\"visibleContext\":3,\"widgetType\":\"LT_Table_ID6L_Pad_Title\"}}") &&
          !cph_is_carplay(50059,0),"not CarPlay: menu, Airplay page");

    // Phase 2: when to nudge CarPlay.
    CphPlan p;
    cph_plan_reset(&p);
    check(!cph_plan_context(&p,kCphCarPlayContext,true),"no mirroring: CarPlay open is left alone");
    cph_plan_context(&p,3,false);
    cph_plan_mirrored(&p);
    check(!cph_plan_context(&p,50059,false),"mirrored, other screen: nothing armed");
    check(cph_plan_context(&p,kCphCarPlayContext,true),"mirrored, CarPlay opens: check armed");
    check(!cph_plan_context(&p,kCphCarPlayContext,true),"repeat report of the same CarPlay screen: no second check");
    check(!cph_plan_context(&p,3,false) && !cph_plan_context(&p,kCphCarPlayContext,true),"while waiting: no second check armed");
    check(cph_plan_check(&p,true)==kCphBorrow && p.phase==kCphBorrowed && !p.need,"check on CarPlay, service ready: borrow, note cleared");
    check(cph_plan_check(&p,true)==kCphNothing,"a stray second check does nothing");
    check(cph_plan_give_back(&p) && p.phase==kCphIdle,"give-back after borrow");
    check(!cph_plan_give_back(&p),"no second give-back");
    cph_plan_context(&p,3,false);
    check(!cph_plan_context(&p,kCphCarPlayContext,true),"next CarPlay open (no new mirroring): left alone");

    cph_plan_reset(&p); cph_plan_mirrored(&p);
    check(cph_plan_context(&p,4100,true),"other build: CarPlay recognised by widget, check armed");
    cph_plan_context(&p,3,false);
    check(cph_plan_check(&p,true)==kCphLeftCarPlay && p.need && p.phase==kCphIdle,"left CarPlay before the check: skipped, note kept");
    check(cph_plan_context(&p,kCphCarPlayContext,true),"  next CarPlay open: armed again");
    check(cph_plan_check(&p,false)==kCphServiceNotReady && p.need,"service not ready: skipped, note kept");

    cph_plan_reset(&p); cph_plan_mirrored(&p); cph_plan_blocked(&p,true);
    check(!cph_plan_context(&p,kCphCarPlayContext,true),"reverse/PDC when CarPlay opens: nothing armed");
    cph_plan_blocked(&p,false); cph_plan_context(&p,3,false);
    check(cph_plan_context(&p,kCphCarPlayContext,true),"  after reverse/PDC ends, next open: armed");
    cph_plan_blocked(&p,true);
    check(cph_plan_check(&p,true)==kCphBlocked && p.need,"reverse/PDC during the wait: skipped, note kept");
    cph_plan_blocked(&p,false);

    cph_plan_reset(&p); cph_plan_mirrored(&p); cph_plan_context(&p,kCphCarPlayContext,true);
    cph_plan_check(&p,true); cph_plan_context(&p,3,false);
    check(cph_plan_give_back(&p),"left CarPlay after the borrow: still given back");
    cph_plan_mirrored(&p); cph_plan_mirrored(&p); cph_plan_context(&p,kCphCarPlayContext,true);
    check(cph_plan_check(&p,true)==kCphBorrow && p.nudges==2,"mirrored again: one nudge for the new session");

    // The host build is inert.
    check(!cph::init(),"host: init does nothing");
    cph::mirrored(); cph::blocked(false); cph::context(kCphCarPlayContext,""); cph::stop();
    check(true,"host: mirrored/blocked/context/stop are no-ops");
    printf(failures ? "FAILED %d\n" : "ALL PASSED\n",failures);
    return failures ? 1 : 0;
}
