#include "gateway_selection.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    const char* succeeds;
    char attempts[2][16], cached[16];
    unsigned opens, commits;
} mock;
static int open_mock(void* context,const char* address) {
    mock* m=(mock*)context;
    assert(m->opens<2);
    strcpy(m->attempts[m->opens++],address);
    return m->succeeds && !strcmp(address,m->succeeds) ? 42 : -1;
}
static void commit_mock(void* context,const char* address) {
    mock* m=(mock*)context;
    ++m->commits; strcpy(m->cached,address);
}
int main(void) {
    gateway_selection choice;
    mock m={0,{{0},{0}},{0},0,0};
    gateway_select(&choice,"169.254.1.1","169.254.2.2");
    /* Advertising alone does not update the cache. Neither host responds. */
    assert(gateway_open(&choice,&m,open_mock,commit_mock)<0);
    assert(m.opens==2 && m.commits==0);
    assert(!strcmp(m.attempts[0],"169.254.2.2"));
    assert(!strcmp(m.attempts[1],"169.254.1.1"));
    /* Consecutive rediscovery failures must not promote a failed advertisement
     * to the fallback and forget the original saved endpoint. */
    gateway_select(&choice,choice.selected,"169.254.2.2");
    assert(!strcmp(choice.fallback,"169.254.1.1"));
    gateway_select(&choice,choice.selected,"169.254.4.4");
    assert(!strcmp(choice.fallback,"169.254.1.1"));
    memset(&m,0,sizeof m);
    assert(gateway_open(&choice,&m,open_mock,commit_mock)<0 && m.commits==0);
    gateway_select(&choice,choice.selected,0);
    assert(!strcmp(choice.selected,"169.254.1.1"));
    gateway_select(&choice,choice.selected,"169.254.2.2");
    /* New candidate fails, saved host works: keep it for future reconnects. */
    memset(&m,0,sizeof m); m.succeeds="169.254.1.1";
    assert(gateway_open(&choice,&m,open_mock,commit_mock)==42);
    assert(m.opens==2 && m.commits==0);
    assert(!strcmp(choice.selected,"169.254.1.1"));
    /* Periodic discovery aliases the selected buffer. Preserve its contents. */
    gateway_select(&choice,choice.selected,"169.254.3.3");
    assert(!strcmp(choice.fallback,"169.254.1.1"));
    memset(&m,0,sizeof m); m.succeeds="169.254.3.3";
    assert(gateway_open(&choice,&m,open_mock,commit_mock)==42);
    assert(m.opens==1 && m.commits==1 && !strcmp(m.cached,m.succeeds));
    memset(&m,0,sizeof m); m.succeeds="169.254.3.3";
    assert(gateway_open(&choice,&m,open_mock,commit_mock)==42 && m.commits==0);
    /* No advertisement: preserve the saved host without rewriting its file. */
    gateway_select(&choice,choice.selected,0);
    assert(!strcmp(choice.selected,"169.254.3.3") && !choice.fallback[0]);
    memset(&m,0,sizeof m); m.succeeds="169.254.3.3";
    assert(gateway_open(&choice,&m,open_mock,commit_mock)==42 && m.commits==0);
    /* Missing cache and failed discovery remain missing: no guessed address. */
    gateway_select(&choice,"",0);
    assert(!choice.selected[0] && !choice.fallback[0]);
    gateway_select(&choice,"169.254.100.100garbage",0);
    assert(!choice.selected[0]);
    /* Issue: 169.254.0.x and 169.254.255.x are ordinary gateway addresses (enet.go usableIP). */
    assert(gateway_usable(0xa9fe0001ul) && gateway_usable(0xa9feff01ul) && gateway_usable(0xa9fe00fful));
    assert(gateway_usable(0xa9fefffeul) && gateway_usable(0xa9fe6464ul));
    assert(!gateway_usable(0xa9fe0000ul) && !gateway_usable(0xa9fefffful));
    assert(!gateway_usable(0xc0a80001ul) && !gateway_usable(0xa9ff0001ul) && !gateway_usable(0));
    puts("Gateway selection: validate before cache, bounded fallback, alias-safe rediscovery.");
    return 0;
}
